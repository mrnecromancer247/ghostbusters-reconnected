// gbmp - network copies of flying characters (ghosts) on a client: steady movement.
//
// A client moves a ghost copy with sub_821F83F0 every frame: the last received movement sample (history
// entry: position p at +0, velocity v at +12) gives the target p + v * t, and the ghost's body is steered
// to reach it (vtable +668, sub_8223C568). When the target is farther than 5 units (sqrt of the constant
// 25.0 at 0x8201CBA4) the copy is put there at once (vtable +632). A fast ghost - dashing, or pulled by a
// slime tether - trails its target by more than that all the time, so it jumped 6-10 units several
// times a second on clients while it moved smoothly on the host (reports/remote_turn.md).
//  1. gbmp.ghost_snap_distance (default 20): that distance for network copies, the constant replaced
//     during the call only (it sits in a shared constant pool, made writable once). The fix.
//  2. gbmp.ghost_predict (off; tried, no visible gain): between samples, the sample's velocity is set
//     so the target moves on with the velocity of the last two samples (samples without a velocity).
// The game's own steering, collision and corrections stay in charge, so the model and the part that is
// aimed at move together (unlike a draw-only smoothing, rejected).

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <bit>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace gbmp::ghostmove {
namespace {

using rex::u32;
using rex::u8;

constexpr u32 kTimeAccumulator = 40048;  // object +0x9C70 (sub_821F83F0: this + 0x10000 - 25488)
constexpr u32 kFrameStepGlobal = 0x82ABB46C;  // [ptr] +420: the frame's time step

struct Track {
  float p0[3]{}, p1[3]{};
  double t0 = 0, t1 = 0;
  int samples = 0;
  bool own_velocity = false;  // the last sample came with a velocity
  u32 entry = 0;
};
std::unordered_map<u32, Track> g_tracks;
u32 g_calls = 0, g_written = 0, g_samples = 0;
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

bool Enabled() {
  static const bool on = Settings().ghost_predict.Get();
  return on;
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

void Predict(u8* base, u32 object, u32 property) {
  ++g_calls;
  if (Rd32(base, object + 4) == 0) return;  // the master (host): its own movement
  const u32 entry = NewestSample(base, object, property);
  if (entry < 0x40000000) return;
  const double now = Now();
  Track& t = g_tracks[object];
  float p[3], v[3];
  for (int c = 0; c < 3; ++c) {
    p[c] = RdF(base, entry + 4 * c);
    v[c] = RdF(base, entry + 12 + 4 * c);
  }
  if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return;
  const bool fresh = t.samples == 0 || entry != t.entry || p[0] != t.p1[0] || p[1] != t.p1[1] || p[2] != t.p1[2];
  if (fresh) {
    ++g_samples;
    std::memcpy(t.p0, t.p1, sizeof(p));
    std::memcpy(t.p1, p, sizeof(p));
    t.t0 = t.t1;
    t.t1 = now;
    t.entry = entry;
    ++t.samples;
    t.own_velocity = std::fabs(v[0]) + std::fabs(v[1]) + std::fabs(v[2]) > 1e-3f;
  }
  if (t.own_velocity || t.samples < 2) return;
  const double interval = t.t1 - t.t0;
  float vel[3]{};
  if (interval > 0.02 && interval < 0.5) {
    for (int c = 0; c < 3; ++c) vel[c] = static_cast<float>((t.p1[c] - t.p0[c]) / interval);
    // A jump (respawn, teleport): no prediction.
    if (std::sqrt(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]) > 100.0f) vel[0] = vel[1] = vel[2] = 0;
  }
  const double tau = std::min(now - t.t1, 1.5 * interval);
  // The game's t this frame: the accumulator plus this frame's step (sub_821F83F0 adds it first).
  const u32 step_owner = Rd32(base, kFrameStepGlobal);
  const float game_t = RdF(base, object + kTimeAccumulator) + (step_owner ? RdF(base, step_owner + 420) : 0.0f);
  const float scale = game_t > 1e-4f ? static_cast<float>(tau) / game_t : 0.0f;
  for (int c = 0; c < 3; ++c) WrF(base, entry + 12 + 4 * c, vel[c] * scale);
  ++g_written;
}

}  // namespace
}  // namespace gbmp::ghostmove

using namespace gbmp::ghostmove;

// Hard correction distance: sub_821F83F0 puts the copy on its target at once (vtable +632) when the
// target is farther than sqrt([0x8201CBA4]) = 5 units; a fast ghost (dashing, pulled by a tether) lags
// that much behind its steering target all the time and jumps 6-10 units. gbmp.ghost_snap_distance
// replaces it during the call (the constant sits in a shared pool: put back right after).
constexpr u32 kSnapDistanceSq = 0x8201CBA4;

// Network movement of a flying character, every frame (r3 object, r4 property).
REX_HOOK_RAW(sub_821F83F0) {
  const double snap = gbmp::Settings().ghost_snap_distance.Get();
  const bool patch_snap = snap > 5.0 && ctx.r3.u32 >= 0x40000000 && Rd32(base, ctx.r3.u32 + 4) != 0;
  u32 saved = 0;
  if (patch_snap) {
    static const bool writable = [base] {
      // The constant pool is mapped read-only: allow writes on its page once.
      DWORD old = 0;
      return VirtualProtect(base + (kSnapDistanceSq & ~0xFFFu), 0x1000, PAGE_READWRITE, &old) != 0;
    }();
    if (!writable) return __imp__sub_821F83F0(ctx, base);
    saved = Rd32(base, kSnapDistanceSq);
    WrF(base, kSnapDistanceSq, static_cast<float>(snap * snap));
  }
  if (Enabled()) {
    Predict(base, ctx.r3.u32, ctx.r4.u32);
    const double now = Now();
    if (g_stats == 0) g_stats = now;
    if (now - g_stats >= 5.0) {
      if (g_calls) REXLOG_INFO("gbmp-ghostmove: {} calls, {} targets moved on, {} samples ({:.1f}/s)", g_calls,
                               g_written, g_samples, g_samples / (now - g_stats));
      g_calls = g_written = g_samples = 0;
      g_stats = now;
      if (g_tracks.size() > 4096) g_tracks.clear();
    }
  }
  __imp__sub_821F83F0(ctx, base);
  if (patch_snap) {
    const u32 w = _byteswap_ulong(saved);
    std::memcpy(base + kSnapDistanceSq, &w, 4);
  }
}
