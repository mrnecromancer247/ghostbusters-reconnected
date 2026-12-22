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
// gbmp.ghost_snap_distance (default 0 = placed on the target every frame; 5 = the original): the snap distance for network copies, the
// constant replaced during the call (a shared, read-only constant pool: page made writable once).

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <string>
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

// gbmp.ghost_smooth_ms: the copy's placement smoothed. The real target R = p + v * (now - arrival) of the
// newest real sample; the shown point S is moved on by v each frame and pulled towards R with the time
// constant tau (S += (R - S) * (1 - exp(-dt / tau))); the newest entry is rewritten to S with velocity 0, so
// the game's own target is S and (with ghost_snap_distance 0) the game object itself is put there - what is
// aimed at moves with the picture. A target more than kTeleport away is taken at once.
struct Smooth {
  float p[3]{}, v[3]{};  // the newest real sample
  double arrival = 0;
  float s[3]{};          // shown point
  double last = 0;
  u32 entry = 0;
  float written[3]{};
  bool active = false;
};
std::unordered_map<u32, Smooth> g_smooth;
u32 g_smooth_frames = 0, g_smooth_samples = 0, g_smooth_teleports = 0;
bool g_smooth_new = false;

void SmoothTarget(u8* base, u32 object, u32 property, double now, double tau) {
  g_smooth_new = false;
  const u32 entry = NewestSample(base, object, property);
  if (entry < 0x40000000) return;
  Smooth& m = g_smooth[object];
  float p[3], v[3];
  for (int c = 0; c < 3; ++c) p[c] = RdF(base, entry + 4 * c), v[c] = RdF(base, entry + 12 + 4 * c);
  for (int c = 0; c < 3; ++c)
    if (!std::isfinite(p[c]) || !std::isfinite(v[c])) return;
  const bool ours = m.active && entry == m.entry && p[0] == m.written[0] && p[1] == m.written[1] &&
                    p[2] == m.written[2] && v[0] == 0 && v[1] == 0 && v[2] == 0;
  if (!ours) {  // a real sample (new entry or new contents)
    std::memcpy(m.p, p, sizeof(p));
    std::memcpy(m.v, v, sizeof(v));
    m.arrival = now;
    m.entry = entry;
    g_smooth_new = true;
    ++g_smooth_samples;
  }
  const double age = std::min(now - m.arrival, 0.25);  // no extrapolation past 250 ms
  float r[3];
  for (int c = 0; c < 3; ++c) r[c] = m.p[c] + m.v[c] * static_cast<float>(age);
  const double dt = m.active ? std::clamp(now - m.last, 0.0, 0.1) : 0.0;
  float d2 = 0;
  for (int c = 0; c < 3; ++c) {
    const float pred = m.s[c] + m.v[c] * static_cast<float>(dt);
    d2 += (r[c] - pred) * (r[c] - pred);
  }
  if (!m.active || d2 > kTeleport * kTeleport) {
    std::memcpy(m.s, r, sizeof(r));
    if (m.active) ++g_smooth_teleports;
  } else {
    const float a = static_cast<float>(1.0 - std::exp(-dt / tau));
    for (int c = 0; c < 3; ++c) {
      const float pred = m.s[c] + m.v[c] * static_cast<float>(dt);
      m.s[c] = pred + (r[c] - pred) * a;
    }
  }
  m.last = now;
  m.active = true;
  ++g_smooth_frames;
  for (int c = 0; c < 3; ++c) {
    WrF(base, entry + 4 * c, m.s[c]);
    WrF(base, entry + 12 + 4 * c, 0.0f);
  }
  std::memcpy(m.written, m.s, sizeof(m.s));
}

}  // namespace
}  // namespace gbmp::ghostmove

using namespace gbmp::ghostmove;

namespace gbmp::shotaim {
void SeeGhost(const rex::u8* base, rex::u32 actor);
}

namespace gbmp::ghostmove {
void TrackRecv(const rex::u8* base, rex::u32 object, rex::u32 property, double now);
void TrackApply(const rex::u8* base, rex::u32 object, const float* before);
void TrackSmoothed(rex::u32 object, bool new_sample);
bool SendLogOn();
FILE* Csv();
}  // namespace gbmp::ghostmove

// Network movement of a flying character, every frame (r3 object, r4 property).
REX_HOOK_RAW(sub_821F83F0) {
  const u32 object = ctx.r3.u32;
  // Ghost copies only: the same function moves other flying-character copies (Ghostbusters, ...), and a
  // snap every frame shows their teleport effect (white smoke). Classes seen are logged once each.
  const bool any_remote = object >= 0x40000000 && Rd32(base, object + 4) != 0;
  const u32 vtable = any_remote ? Rd32(base, object) : 0;
  if (any_remote) {
    static std::unordered_map<u32, u32> seen;
    if (seen[vtable]++ == 0) REXLOG_INFO("gbmp-ghostmove: remote class vtable {:08X} (object {:08X})", vtable, object);
  }
  const bool remote = any_remote && vtable != 0x820444E0;
  if (remote) gbmp::shotaim::SeeGhost(base, object);
  const double now = Now();
  const double smooth_ms = gbmp::Settings().ghost_smooth_ms.Get();
  if (remote && smooth_ms > 0) {
    SmoothTarget(base, object, ctx.r4.u32, now, smooth_ms / 1000.0);
    if (SendLogOn()) TrackSmoothed(object, g_smooth_new);
  } else if (remote && SendLogOn()) {
    TrackRecv(base, object, ctx.r4.u32, now);
  }
  if (remote && smooth_ms <= 0 && gbmp::Settings().ghost_interp.Get()) Interpolate(base, object, ctx.r4.u32, now);
  const double snap = gbmp::Settings().ghost_snap_distance.Get();
  const bool patch_snap = remote && snap != 5.0;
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
    if (g_smooth_frames)
      REXLOG_INFO("gbmp-ghostmove: smoothed {} frames, {} real samples ({:.1f}/s), {} teleports", g_smooth_frames,
                  g_smooth_samples, g_smooth_samples / (now - g_stats), g_smooth_teleports);
    g_smooth_frames = g_smooth_samples = g_smooth_teleports = 0;
    if (g_smooth.size() > 4096) g_smooth.clear();
    g_samples = g_interpolated = g_teleports = 0;
    g_stats = now;
    if (g_tracks.size() > 4096) g_tracks.clear();
  }
  float before[3];
  const bool track = remote && SendLogOn();
  if (track)
    for (int c = 0; c < 3; ++c) before[c] = RdF(base, object + 120 + 4 * c);
  __imp__sub_821F83F0(ctx, base);
  if (track) TrackApply(base, object, before);
  if (patch_snap) {
    const u32 w = _byteswap_ulong(saved);
    std::memcpy(base + kSnapDistanceSq, &w, 4);
  }
}

// ---- gbmp.ghost_send_log (host diagnostics) -------------------------------------------------------------
// The ghost's movement property (registered by sub_821F8CA8; value object at actor +40060, data +8): capture
// sub_821EDE80 (value vtable 0x8201F3C0 +8: position actor +120 and the physics body's velocity), send policy
// sub_821EDC80 (dead reckoning: last sent p + v * t against the actor's position; send when the error squared
// >= 0.01 + max(|v|^2) / 900), pack sub_821EDF30 (six 16-bit values from actor +40068). Per master ghost
// (actor +4 == 0), every 5 s: how often each runs, the gaps between sends and what the packed value is.

namespace gbmp::ghostmove {
namespace {

struct RecvTrack {
  u32 applies = 0, samples = 0, unpacks = 0;
  u32 entry = 0;
  float p[3]{};
  double last = 0, max_gap = 0, max_jump = 0;
  u32 snaps = 0;                       // frames the copy was farther than 5 units from its target
  double max_lag = 0, sum_lag = 0;     // distance copy -> target before the call
  double max_move = 0;                 // the copy's own move in a frame
};
std::unordered_map<u32, RecvTrack> g_recv;
u32 g_unpacks = 0;

struct SendTrack {
  u32 captures = 0, asked = 0, sends = 0, packs = 0;
  double last_send = 0, max_gap = 0, sum_err_send = 0, max_err_hold = 0;
  double max_pack_pos_diff = 0, sum_pack_speed = 0;
  float pos[3]{};
  bool has_pos = false;
  double max_step = 0;  // largest per-capture position change on the host
  u32 big_steps = 0;    // captures that moved more than 1 unit
};
std::unordered_map<u32, SendTrack> g_send;
u32 g_forced = 0;
double g_send_window = 0;

bool SendLog() {
  static const bool on = gbmp::Settings().ghost_send_log.Get();
  return on;
}
bool Master(const u8* base, u32 actor) { return actor >= 0x40000000 && Rd32(base, actor + 4) == 0; }
float Dist(const u8* base, u32 a, u32 b) {
  float d2 = 0;
  for (int c = 0; c < 3; ++c) {
    const float d = RdF(base, a + 4 * c) - RdF(base, b + 4 * c);
    d2 += d * d;
  }
  return std::sqrt(d2);
}

void SendReport(double now) {
  if (g_send_window == 0) g_send_window = now;
  const double secs = now - g_send_window;
  if (secs < 5.0) return;
  std::string out;
  int n = 0;
  for (auto& [actor, t] : g_send) {
    if (!t.asked && !t.packs) continue;
    if (++n > 8) break;
    out += std::format(" [{:08X} capture {:.1f}/s asked {:.1f}/s send {:.1f}/s max gap {:.0f} ms err@send {:.2f} "
                       "max err held {:.2f} pack {:.1f}/s |pack-pos| max {:.3f} pack speed {:.1f} max frame step {:.2f} steps>1 {}]",
                       actor, t.captures / secs, t.asked / secs, t.sends / secs, t.max_gap * 1000,
                       t.sends ? t.sum_err_send / t.sends : 0.0, t.max_err_hold, t.packs / secs,
                       t.max_pack_pos_diff, t.packs ? t.sum_pack_speed / t.packs : 0.0, t.max_step, t.big_steps);
  }
  if (!out.empty()) REXLOG_INFO("gbmp-ghostsend: forced {:.1f}/s{}", g_forced / secs, out);
  g_forced = 0;
  std::string in;
  n = 0;
  for (auto& [actor, r] : g_recv) {
    if (!r.applies) continue;
    if (++n > 8) break;
    in += std::format(" [{:08X} apply {:.1f}/s new sample {:.1f}/s max gap {:.0f} ms max sample jump {:.2f} lag avg {:.2f} "
                      "max {:.2f} snaps {} max move {:.2f}]", actor, r.applies / secs, r.samples / secs,
                      r.max_gap * 1000, r.max_jump, r.applies ? r.sum_lag / r.applies : 0.0, r.max_lag, r.snaps,
                      r.max_move);
  }
  if (!in.empty()) REXLOG_INFO("gbmp-ghostrecv: unpack {:.1f}/s{}", g_unpacks / secs, in);
  g_unpacks = 0;
  for (auto& [actor, r] : g_recv)
    r.applies = r.samples = r.snaps = 0, r.max_gap = r.max_jump = r.max_lag = r.sum_lag = r.max_move = 0;
  if (g_recv.size() > 256) g_recv.clear();
  for (auto it = g_send.begin(); it != g_send.end();) {
    if (!it->second.asked && !it->second.packs) {
      it = g_send.erase(it);
      continue;
    }
    SendTrack& o = it->second;
    SendTrack fresh;
    fresh.last_send = o.last_send;
    std::memcpy(fresh.pos, o.pos, sizeof(fresh.pos));
    fresh.has_pos = o.has_pos;
    o = fresh;
    ++it;
  }
  g_send_window = now;
}

}  // namespace
}  // namespace gbmp::ghostmove

// Capture of the movement value (r3 value object, r4 actor).
REX_HOOK_RAW(sub_821EDE80) {
  const u32 actor = ctx.r4.u32;
  __imp__sub_821EDE80(ctx, base);
  if (SendLog() && Master(base, actor)) {
    SendTrack& t = g_send[actor];
    ++t.captures;
    float p[3];
    for (int c = 0; c < 3; ++c) p[c] = RdF(base, actor + 120 + 4 * c);
    if (t.has_pos) {
      const double d = std::sqrt((p[0] - t.pos[0]) * (p[0] - t.pos[0]) + (p[1] - t.pos[1]) * (p[1] - t.pos[1]) +
                                 (p[2] - t.pos[2]) * (p[2] - t.pos[2]));
      t.max_step = std::max(t.max_step, d);
      if (d > 1.0) ++t.big_steps;
    }
    std::memcpy(t.pos, p, sizeof(p));
    t.has_pos = true;
    if (Rd32(base, actor) != 0x820444E0)
      if (FILE* f = Csv())  // host: master ghost position per capture (new = 2)
        std::fprintf(f, "%.5f,%08X,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,0,0,0,2\n", Now(), actor, p[0], p[1], p[2], p[0],
                     p[1], p[2]);
  }
}

// Dead-reckoning send policy (r3 actor, r4 entity, r6 property index); r3 = send.
// gbmp.ghost_send_hz: for a master ghost (not a Ghostbuster, vtable 0x820444E0) the answer is forced to "send"
// once the time since the last send (actor +(10012 + index) * 4, game time, reset after a send) reaches
// 1 / hz. Only when the policy really ran (the time grew: an early "no" from vtable +72 is kept).
REX_HOOK_RAW(sub_821EDC80) {
  const u32 actor = ctx.r3.u32;
  const u32 timer = actor + (10012 + ctx.r6.u32) * 4;
  const bool ghost_master = Master(base, actor) && Rd32(base, actor) != 0x820444E0;
  if (ghost_master) gbmp::shotaim::SeeGhost(base, actor);
  const float before = ghost_master ? RdF(base, timer) : 0.0f;
  __imp__sub_821EDC80(ctx, base);
  if (ghost_master && !(ctx.r3.u32 & 0xFF)) {
    const double hz = gbmp::Settings().ghost_send_hz.Get();
    const float after = RdF(base, timer);
    if (hz > 0 && after > before && (hz >= 60.0 || after >= 0.999 / hz)) {
      ctx.r3.u64 = 1;  // "send"
      ++g_forced;
    }
  }
  if (!SendLog() || !Master(base, actor)) return;
  const double now = Now();
  SendTrack& t = g_send[actor];
  ++t.asked;
  const double err = Dist(base, actor + 648, actor + 120);  // predicted (p + v * t) vs the actor
  if (ctx.r3.u32 & 0xFF) {
    ++t.sends;
    t.sum_err_send += err;
    if (t.last_send) t.max_gap = std::max(t.max_gap, now - t.last_send);
    t.last_send = now;
  } else {
    t.max_err_hold = std::max(t.max_err_hold, err);
  }
  SendReport(now);
}

// Client: the newest received movement sample of a remote copy (called from the sub_821F83F0 hook).
namespace gbmp::ghostmove {
bool SendLogOn() { return SendLog(); }
// Per-frame CSV of every remote copy's movement (reports/run/ghostmove_<pid>.csv): time, object, position
// before / after the call, the target, whether a new sample arrived this frame.
FILE* Csv() {
  static FILE* f = [] {
    FILE* h = nullptr;
    const std::string path = std::format("D:/DEV/GB360_MP_recompilation_ReXGlue/reports/run/ghostmove_{}.csv",
                                         GetCurrentProcessId());
    if (fopen_s(&h, path.c_str(), "w") == 0 && h) std::fputs("t,obj,bx,by,bz,ax,ay,az,tx,ty,tz,new\n", h);
    return h;
  }();
  return f;
}
bool g_new_sample = false;
// With ghost_smooth_ms the entry holds the shown point: real samples are told by SmoothTarget.
void TrackSmoothed(u32 object, bool new_sample) {
  RecvTrack& r = g_recv[object];
  ++r.applies;
  g_new_sample = new_sample;
  if (new_sample) ++r.samples;
}

// After the call: target (prediction p + v * t) at +648; the copy's position before and after.
void TrackApply(const u8* base, u32 object, const float* before) {
  RecvTrack& r = g_recv[object];
  double lag2 = 0, move2 = 0;
  for (int c = 0; c < 3; ++c) {
    const double d = before[c] - RdF(base, object + 648 + 4 * c);
    const double m = RdF(base, object + 120 + 4 * c) - before[c];
    lag2 += d * d;
    move2 += m * m;
  }
  const double lag = std::sqrt(lag2);
  r.sum_lag += lag;
  r.max_lag = std::max(r.max_lag, lag);
  if (lag2 > 25.0) ++r.snaps;
  r.max_move = std::max(r.max_move, std::sqrt(move2));
  if (FILE* f = Csv())
    std::fprintf(f, "%.5f,%08X,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d\n", Now(), object, before[0],
                 before[1], before[2], RdF(base, object + 120), RdF(base, object + 124), RdF(base, object + 128),
                 RdF(base, object + 648), RdF(base, object + 652), RdF(base, object + 656), g_new_sample ? 1 : 0);
}
void TrackRecv(const u8* base, u32 object, u32 property, double now) {
  const u32 entry = NewestSample(base, object, property);
  if (entry < 0x40000000) return;
  RecvTrack& r = g_recv[object];
  ++r.applies;
  float p[3];
  for (int c = 0; c < 3; ++c) p[c] = RdF(base, entry + 4 * c);
  g_new_sample = false;
  if (entry != r.entry || p[0] != r.p[0] || p[1] != r.p[1] || p[2] != r.p[2]) {
    g_new_sample = true;
    ++r.samples;
    if (r.last) {
      r.max_gap = std::max(r.max_gap, now - r.last);
      const float d = std::sqrt((p[0] - r.p[0]) * (p[0] - r.p[0]) + (p[1] - r.p[1]) * (p[1] - r.p[1]) +
                                (p[2] - r.p[2]) * (p[2] - r.p[2]));
      r.max_jump = std::max<double>(r.max_jump, d);
    }
    r.last = now;
    r.entry = entry;
    std::memcpy(r.p, p, sizeof(p));
  }
  SendReport(now);
}
}  // namespace gbmp::ghostmove

// Unpack of a received movement value.
REX_HOOK_RAW(sub_821EDFB8) {
  if (SendLog()) ++g_unpacks;
  __imp__sub_821EDFB8(ctx, base);
}

// Pack of the movement value (r3 actor, r5 out): position at +40068, velocity at +40080.
REX_HOOK_RAW(sub_821EDF30) {
  const u32 actor = ctx.r3.u32;
  if (SendLog() && Master(base, actor)) {
    SendTrack& t = g_send[actor];
    ++t.packs;
    t.max_pack_pos_diff = std::max<double>(t.max_pack_pos_diff, Dist(base, actor + 40068, actor + 120));
    float v2 = 0;
    for (int c = 0; c < 3; ++c) v2 += RdF(base, actor + 40080 + 4 * c) * RdF(base, actor + 40080 + 4 * c);
    t.sum_pack_speed += std::sqrt(v2);
  }
  __imp__sub_821EDF30(ctx, base);
}
