// gbmp - network copies of flying characters (ghosts) on a client: interpolated movement.
//
// A client moves a ghost copy with sub_821F83F0 every frame: the newest received movement sample (history
// entry: position p at +0, velocity v at +12) gives the target p + v * t, and the ghost's body is steered
// to reach it (vtable +668, sub_8223C568); a target farther than 5 units (sqrt of 25.0 at 0x8201CBA4)
// puts the ghost there at once (vtable +632). Samples come ~6-10 times a second, often without a
// velocity, so the target stood still and then jumped: a fast ghost (dashing, pulled by a slime tether)
// lagged more than 5 units and was snapped 6-10 units several times a second (reports/remote_turn.md).
//
// gbmp.ghost_interp (default off; tried: worse, the host's samples are too uneven - 1-9 a second): the copy is shown one sample interval in the past - before each call
// the newest entry's position is replaced by the point between the previous and the newest sample,
// moved on with the time since the newest one arrived (at the next sample it has reached the newest),
// and its velocity by 0, so the game's target is that point. The target moves continuously and never
// ahead of what the host sent: the game's own steering follows it, nothing is snapped, and the model
// and the part that is aimed at move together (unlike a draw-only smoothing, rejected). Cost: the copy
// trails the host by about one sample interval (~100-150 ms). The real samples are kept here; a new one
// is recognized by a new history entry or a position other than the one written.
// gbmp.ghost_snap_distance (default 5 = the original): the snap distance for network copies, the
// constant replaced during the call (a shared, read-only constant pool: page made writable once).

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace gbmp::ghostmove {
namespace {

using rex::u32;
using rex::u8;

constexpr u32 kSnapDistanceSq = 0x8201CBA4;
constexpr float kTeleport = 20.0f;  // a sample this far from the previous one: shown at once

struct Track {
  float p0[3]{}, p1[3]{};  // the previous and the newest real sample
  double t0 = 0, t1 = 0;   // when they arrived
  int samples = 0;
  u32 entry = 0;
  float written[3]{};      // what was put into the entry last
  bool has_written = false;
};
std::unordered_map<u32, Track> g_tracks;
u32 g_samples = 0, g_interpolated = 0, g_teleports = 0;
double g_stats = 0;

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

u32 Rd32(const u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}
float RdF(const u8* base, u32 a) { return std::bit_cast<float>(Rd32(base, a)); }
void WrF(u8* base, u32 a, float v) {
  const u32 w = _byteswap_ulong(std::bit_cast<u32>(v));
  std::memcpy(base + a, &w, 4);
}

// The newest entry of the property's sample history (sub_8261C4E8 + sub_826F9D30 with 0, 0).
u32 NewestSample(const u8* base, u32 object, u32 property) {
  const u32 table = Rd32(base, object + 20);
  if (table < 0x40000000) return 0;
  const u32 history = Rd32(base, table + (Rd32(base, property + 32) + 55) * 4);
  if (history < 0x40000000) return 0;
  const u32 size = Rd32(base, history + 12), head = Rd32(base, history + 0), count = Rd32(base, history + 4);
  if (static_cast<int32_t>(size) <= 0 || count == 0 || static_cast<int32_t>(head) < 0) return 0;
  return Rd32(base, history + 8) + head * size;
}

void Interpolate(u8* base, u32 object, u32 property, double now) {
  const u32 entry = NewestSample(base, object, property);
  if (entry < 0x40000000) return;
  Track& t = g_tracks[object];
  float p[3];
  for (int c = 0; c < 3; ++c) p[c] = RdF(base, entry + 4 * c);
  if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return;
  const bool same_as_written = t.has_written && entry == t.entry && p[0] == t.written[0] && p[1] == t.written[1] &&
                               p[2] == t.written[2];
  const bool same_as_newest = entry == t.entry && p[0] == t.p1[0] && p[1] == t.p1[1] && p[2] == t.p1[2];
  if (t.samples == 0 || (!same_as_written && !same_as_newest)) {
    ++g_samples;
    std::memcpy(t.p0, t.samples ? t.p1 : p, sizeof(p));
    std::memcpy(t.p1, p, sizeof(p));
    t.t0 = t.samples ? t.t1 : now;
    t.t1 = now;
    t.entry = entry;
    ++t.samples;
    t.has_written = false;
  }
  float x[3];
  std::memcpy(x, t.p1, sizeof(x));
  const double interval = t.t1 - t.t0;
  const float jump = std::sqrt((t.p1[0] - t.p0[0]) * (t.p1[0] - t.p0[0]) + (t.p1[1] - t.p0[1]) * (t.p1[1] - t.p0[1]) +
                               (t.p1[2] - t.p0[2]) * (t.p1[2] - t.p0[2]));
  if (jump > kTeleport) {
    if (!t.has_written) ++g_teleports;
  } else if (t.samples >= 2 && interval > 0.02 && interval < 0.6) {
    const float a = static_cast<float>(std::clamp((now - t.t1) / interval, 0.0, 1.0));
    for (int c = 0; c < 3; ++c) x[c] = t.p0[c] + (t.p1[c] - t.p0[c]) * a;
    ++g_interpolated;
  }
  for (int c = 0; c < 3; ++c) {
    WrF(base, entry + 4 * c, x[c]);
    WrF(base, entry + 12 + 4 * c, 0.0f);
  }
  std::memcpy(t.written, x, sizeof(x));
  t.has_written = true;
}

}  // namespace
}  // namespace gbmp::ghostmove

using namespace gbmp::ghostmove;

// Network movement of a flying character, every frame (r3 object, r4 property).
REX_HOOK_RAW(sub_821F83F0) {
  const u32 object = ctx.r3.u32;
  const bool remote = object >= 0x40000000 && Rd32(base, object + 4) != 0;
  const double now = Now();
  if (remote && gbmp::Settings().ghost_interp.Get()) Interpolate(base, object, ctx.r4.u32, now);
  const double snap = gbmp::Settings().ghost_snap_distance.Get();
  const bool patch_snap = remote && snap > 5.0;
  u32 saved = 0;
  if (patch_snap) {
    static const bool writable = [base] {
      DWORD old = 0;
      return VirtualProtect(base + (kSnapDistanceSq & ~0xFFFu), 0x1000, PAGE_READWRITE, &old) != 0;
    }();
    if (!writable) return __imp__sub_821F83F0(ctx, base);
    saved = Rd32(base, kSnapDistanceSq);
    WrF(base, kSnapDistanceSq, static_cast<float>(snap * snap));
  }
  if (g_stats == 0) g_stats = now;
  if (now - g_stats >= 5.0) {
    if (g_samples)
      REXLOG_INFO("gbmp-ghostmove: {} samples ({:.1f}/s), {} frames interpolated, {} teleports", g_samples,
                  g_samples / (now - g_stats), g_interpolated, g_teleports);
    g_samples = g_interpolated = g_teleports = 0;
    g_stats = now;
    if (g_tracks.size() > 4096) g_tracks.clear();
  }
  __imp__sub_821F83F0(ctx, base);
  if (patch_snap) {
    const u32 w = _byteswap_ulong(saved);
    std::memcpy(base + kSnapDistanceSq, &w, 4);
  }
}
