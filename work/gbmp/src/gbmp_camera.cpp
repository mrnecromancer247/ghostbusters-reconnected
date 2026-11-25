// gbmp - FPS stage 3: camera interpolation for frames drawn between simulation ticks.
//
// CBaseView_setupViewSettings (sub_8274B520, called while the display list is created) hands a view
// object's camera to the renderer: position = view +4 (3 floats, to sub_826047F8) and orientation =
// view +16 (3 Euler angles in radians, to sub_826103C8 -> sub_826BD658 sin/cos -> matrix). The
// simulation sets them once per tick.
//
// Per view object the values of the last two ticks are kept (taken at the first setup call of a
// tick). Every drawn frame - the tick's own frame and the render-only frames after it - gets
// prev + (last - prev) * frame::Alpha() written into the view for the call; angles take the shorter
// way around. The tick's values are put back after the frame is rendered (sub_823A63B8), and only
// where the view still holds what was written (a freed view is not touched), so the simulation never
// reads a drawn camera. Not interpolated: a view's first tick, a view not set up in the previous tick,
// and a tick-to-tick move over kJumpDistance or a turn over kJumpAngle (cuts, respawns, teleports).

#include "generated/default/gbmp_funcs.h"
#include "gbmp_frame.h"
#include "gbmp_interp.h"
#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace gbmp::camera {
namespace {

using rex::u32;
using rex::u64;
using rex::u8;

constexpr u32 kViewPos = 4;     // 3 floats
constexpr u32 kViewAngles = 16; // 3 floats, radians
constexpr float kJumpDistance = 3.0f;  // per tick (90 units/s at 30 Hz)
constexpr float kJumpAngle = 1.0f;     // radians per tick
constexpr float kPi = 3.14159265358979f;

struct Vec3 {
  float v[3];
};

Vec3 ReadVec(const u8* base, u32 a) {
  Vec3 r;
  for (int i = 0; i < 3; ++i) {
    u32 w;
    std::memcpy(&w, base + a + 4 * i, 4);
    r.v[i] = std::bit_cast<float>(_byteswap_ulong(w));
  }
  return r;
}
void WriteVec(u8* base, u32 a, const Vec3& x) {
  for (int i = 0; i < 3; ++i) {
    const u32 w = _byteswap_ulong(std::bit_cast<u32>(x.v[i]));
    std::memcpy(base + a + 4 * i, &w, 4);
  }
}
bool Same(const Vec3& a, const Vec3& b) {
  return std::memcmp(a.v, b.v, sizeof(a.v)) == 0;
}
float WrapPi(float a) {
  while (a > kPi) a -= 2 * kPi;
  while (a < -kPi) a += 2 * kPi;
  return a;
}

struct ViewRec {
  u64 tick = ~0ull;  // tick of `pos` / `ang`
  Vec3 prev_pos{}, prev_ang{};
  Vec3 pos{}, ang{};  // the last tick's values (what the simulation set)
  bool interp = false;  // prev is the tick before `tick`, no jump between them
};

struct Written {
  u32 view;
  Vec3 tick_pos, tick_ang;  // put back
  Vec3 drawn_pos, drawn_ang;  // what was written (put back only while still there)
};

std::unordered_map<u32, ViewRec> g_views;
std::vector<Written> g_written;

struct Stats {
  double window_start = 0;
  u64 frames = 0, interpolated = 0, jumps = 0, drift = 0, freed = 0;
  float max_move = 0, max_turn = 0;
} g_stats;

double Now() {
  static const double inv = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return 1.0 / static_cast<double>(f.QuadPart);
  }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return static_cast<double>(c.QuadPart) * inv;
}

bool Enabled() {
  static const bool on = Settings().decouple.Get() && Settings().interp_camera.Get();
  return on;
}

void RestoreViews(u8* base) {
  for (const Written& w : g_written) {
    if (Same(ReadVec(base, w.view + kViewPos), w.drawn_pos) && Same(ReadVec(base, w.view + kViewAngles), w.drawn_ang)) {
      WriteVec(base, w.view + kViewPos, w.tick_pos);
      WriteVec(base, w.view + kViewAngles, w.tick_ang);
    } else {
      ++g_stats.freed;
    }
  }
  g_written.clear();
}

void LogStats() {
  const double now = Now();
  Stats& s = g_stats;
  if (s.window_start == 0) s.window_start = now;
  if (now - s.window_start < 5.0) return;
  if (Settings().frame_log.Get()) {
    REXLOG_INFO("gbmp-camera: {} view setups, {} interpolated, {} jumps not interpolated, {} drawn-camera "
                "changes outside ticks, {} views changed before restore; max move per tick {:.3f}, turn {:.3f} rad; "
                "{} views",
                s.frames, s.interpolated, s.jumps, s.drift, s.freed, s.max_move, s.max_turn, g_views.size());
  }
  s = Stats{};
  s.window_start = now;
}

// Called at the entry of CBaseView_setupViewSettings(view).
void BeforeSetup(u8* base, u32 view) {
  for (const Written& w : g_written)
    if (w.view == view) return;  // set up again in the same frame: already holds the drawn camera
  const u64 tick = frame::TickCount();
  ViewRec& r = g_views[view];
  const Vec3 pos = ReadVec(base, view + kViewPos);
  const Vec3 ang = ReadVec(base, view + kViewAngles);
  ++g_stats.frames;
  if (r.tick != tick) {
    // First setup of this view in the tick: the simulation's values for the tick.
    const bool consecutive = r.tick + 1 == tick;
    r.prev_pos = r.pos;
    r.prev_ang = r.ang;
    r.pos = pos;
    r.ang = ang;
    r.tick = tick;
    float move = 0, turn = 0;
    for (int i = 0; i < 3; ++i) {
      const float d = r.pos.v[i] - r.prev_pos.v[i];
      move += d * d;
      turn = std::max(turn, std::fabs(WrapPi(r.ang.v[i] - r.prev_ang.v[i])));
    }
    move = std::sqrt(move);
    r.interp = consecutive && move <= kJumpDistance && turn <= kJumpAngle;
    if (consecutive) {
      if (!r.interp) ++g_stats.jumps;
      g_stats.max_move = std::max(g_stats.max_move, move);
      g_stats.max_turn = std::max(g_stats.max_turn, turn);
    }
  } else if (!Same(pos, r.pos) || !Same(ang, r.ang)) {
    ++g_stats.drift;  // changed between ticks by the drawing itself: take it as the tick's value
    r.pos = pos;
    r.ang = ang;
  }
  if (!r.interp) return;
  const float a = static_cast<float>(frame::Alpha());
  Vec3 dp, da;
  for (int i = 0; i < 3; ++i) {
    dp.v[i] = r.prev_pos.v[i] + (r.pos.v[i] - r.prev_pos.v[i]) * a;
    da.v[i] = r.prev_ang.v[i] + WrapPi(r.ang.v[i] - r.prev_ang.v[i]) * a;
  }
  WriteVec(base, view + kViewPos, dp);
  WriteVec(base, view + kViewAngles, da);
  g_written.push_back({view, r.pos, r.ang, dp, da});
  ++g_stats.interpolated;
}

}  // namespace
}  // namespace gbmp::camera

using namespace gbmp::camera;

// CBaseView_setupViewSettings(view, ...): the drawn camera.
REX_HOOK_RAW(sub_8274B520) {
  if (Enabled() && gbmp::frame::InMatchLoop()) BeforeSetup(base, ctx.r3.u32);
  __imp__sub_8274B520(ctx, base);
}

// Create display list: anything left from an earlier frame is put back first.
REX_HOOK_RAW(sub_823A6280) {
  if (!g_written.empty()) RestoreViews(base);
  gbmp::interp::BeginDraw(base, ctx.r3.u32);
  gbmp::effects::BeginDraw(base);
  __imp__sub_823A6280(ctx, base);
}

// Render (display list, post FX, 2D, HUD): the frame is done with the camera.
REX_HOOK_RAW(sub_823A63B8) {
  __imp__sub_823A63B8(ctx, base);
  if (!g_written.empty()) RestoreViews(base);
  gbmp::effects::EndDraw(base);
  gbmp::interp::EndDraw(base);
  if (Enabled() && gbmp::frame::InMatchLoop()) LogStats();
}
