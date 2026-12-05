// gbmp - how often a moving physics object (thrown bottles, ghosts' physics projectiles, debris) goes to the
// clients.
//
// The CPhysicsObject property table (sub_822D2348) registers the object's movement (+1264, 48 bytes) with its
// own send policy sub_822D13D8 (handler +12; the same dead-reckoning family as the ghosts' sub_821EDC80):
// the time since the last send at actor +(315 + index) * 4 grows by the frame time; the object is skipped while
// held (+328) or flagged (+640 bit 1) or asleep (sub_82693C10); it is sent once a second at least (1.0 at
// 0x82001C38), otherwise only when the clients' extrapolation p + v * t of the last sent sample (no gravity)
// is off by more than sqrt(0.01 + (v / 30)^2) (sub_822CFD00) or the rotation drifts. An object flying on an
// arc (gravity) drifts from that straight line quickly, so it was sent a few times a second, and the client
// (sub_822D19E8: drives the copy's body to the target with velocity = error * 30, puts it there at once past
// 5 units) showed it moving in steps - like the ghosts before gbmp.ghost_send_hz.
//
// gbmp.physics_send_hz (host, default 15; 60 = every frame; 0 = the original): for a master physics object that
// is moving faster than gbmp.physics_send_speed (and for 0.5 s after), the answer is forced to "send" once
// 1 / hz of game time has passed since the last send. Only when the policy really ran (the time grew), so a
// held or flagged object keeps the original answer. A resting object never moves, so it is never forced.
// gbmp.physics_send_log: every 5 s, per class, how many objects were forced / sent (host) and how often the
// copies were applied and jumped (client) - gbmp-physsend lines.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <string>
#include <unordered_map>

namespace gbmp::physsend {
namespace {

using rex::u32;
using rex::u8;

constexpr double kHold = 0.5;  // seconds an object stays "moving" after it was last fast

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

struct Motion {
  float p[3]{};
  double t = 0;
  double fast_until = 0;
  double seen = 0;
};
std::unordered_map<u32, Motion> g_motion;

struct ClassStats {
  u32 asked = 0, sent = 0, forced = 0;      // host
  u32 applies = 0, jumps = 0;               // client
  double max_jump = 0;
};
std::map<u32, ClassStats> g_stats;
double g_window = 0;

bool Log() {
  static const bool on = gbmp::Settings().physics_send_log.Get();
  return on;
}

void Report(double now) {
  if (g_window == 0) g_window = now;
  const double secs = now - g_window;
  if (secs < 5.0) return;
  std::string host, client;
  for (auto& [vt, s] : g_stats) {
    if (s.asked)
      host += std::format(" [{:08X} asked {:.1f}/s sent {:.1f}/s forced {:.1f}/s]", vt, s.asked / secs,
                          s.sent / secs, s.forced / secs);
    if (s.applies)
      client += std::format(" [{:08X} apply {:.1f}/s jumps>0.5 {} max frame move {:.2f}]", vt, s.applies / secs,
                            s.jumps, s.max_jump);
  }
  if (!host.empty()) REXLOG_INFO("gbmp-physsend: host{}", host);
  if (!client.empty()) REXLOG_INFO("gbmp-physsend: client{}", client);
  g_stats.clear();
  for (auto it = g_motion.begin(); it != g_motion.end();)
    it = now - it->second.seen > 10.0 ? g_motion.erase(it) : std::next(it);
  g_window = now;
}

// Per-frame trace of one object (only with physics_send_log): moving or held objects only, at most
// kTraceLines lines a session, so a throw can be followed on the host and on the client.
constexpr int kTraceLines = 4000;
struct TraceState {
  float p[3]{};
  u32 held = 0;
  bool seen = false;
};
std::unordered_map<u32, TraceState> g_trace;
int g_trace_lines = 0;
void Trace(const char* side, const u8* base, u32 actor, const char* extra) {
  if (g_trace_lines >= kTraceLines) return;
  TraceState& t = g_trace[actor];
  float p[3];
  for (int c = 0; c < 3; ++c) p[c] = RdF(base, actor + 120 + 4 * c);
  const u32 held = Rd32(base, actor + 328);
  float d2 = 0;
  for (int c = 0; c < 3; ++c) d2 += (p[c] - t.p[c]) * (p[c] - t.p[c]);
  const bool moved = !t.seen || d2 > 0.0001f;
  if (moved || held || held != t.held) {
    ++g_trace_lines;
    REXLOG_INFO("gbmp-physsend: trace {} {:08X} vt {:08X} pos {:.2f} {:.2f} {:.2f} step {:.2f} held {:08X} flags {:08X}{}",
                side, actor, Rd32(base, actor), p[0], p[1], p[2], t.seen ? std::sqrt(d2) : 0.0f, held,
                Rd32(base, actor + 640), extra);
  }
  std::memcpy(t.p, p, sizeof(p));
  t.held = held;
  t.seen = true;
}

}  // namespace
}  // namespace gbmp::physsend

using namespace gbmp::physsend;

// Dead-reckoning send policy of a physics object's movement (r3 actor, r4 entity, r6 property index); r3 = send.
REX_HOOK_RAW(sub_822D13D8) {
  const u32 actor = ctx.r3.u32;
  const u32 timer = actor + (315 + ctx.r6.u32) * 4;
  const bool master = actor >= 0x40000000 && Rd32(base, actor + 4) == 0;
  const float before = master ? RdF(base, timer) : 0.0f;
  __imp__sub_822D13D8(ctx, base);
  if (!master) return;
  const double now = Now();
  const double hz = gbmp::Settings().physics_send_hz.Get();
  Motion& m = g_motion[actor];
  float p[3];
  for (int c = 0; c < 3; ++c) p[c] = RdF(base, actor + 120 + 4 * c);
  if (m.t > 0) {
    const double dt = now - m.t;
    float d2 = 0;
    for (int c = 0; c < 3; ++c) d2 += (p[c] - m.p[c]) * (p[c] - m.p[c]);
    const double speed = dt > 0.001 ? std::sqrt(d2) / dt : 0.0;
    if (std::isfinite(speed) && speed >= gbmp::Settings().physics_send_speed.Get() && speed < 1000.0)
      m.fast_until = now + kHold;
  }
  std::memcpy(m.p, p, sizeof(p));
  m.t = m.seen = now;
  bool forced = false;
  if (!(ctx.r3.u32 & 0xFF) && hz > 0 && now < m.fast_until) {
    const float after = RdF(base, timer);
    if (after > before && (hz >= 60.0 || after >= 0.999 / hz)) {
      ctx.r3.u64 = 1;  // "send"
      forced = true;
    }
  }
  if (!Log()) return;
  Trace("host", base, actor, (ctx.r3.u32 & 0xFF) ? (forced ? " SENT(forced)" : " SENT") : "");
  ClassStats& s = g_stats[Rd32(base, actor)];
  ++s.asked;
  if (ctx.r3.u32 & 0xFF) ++s.sent;
  if (forced) ++s.forced;
  Report(now);
}

// Client: a copy's movement applied every frame (r3 actor). sub_822D19E8 steers the copy's body towards the
// newest sample's p + v * t and puts it there at once only past 5 units (25.0 at 0x82058138, shared read-only
// constant). Measured (reports/session_2026-12-05.md): with 30 samples a second arriving the copy of a lobbed
// energy ball still flew on its own, about half the host's speed and straight, and was snapped 5.6 units twice
// a flight. gbmp.physics_snap_distance (default 0) replaces the constant during the call for a copy that moves
// (or moved in the last 0.5 s), so the copy is put on the host's trajectory every frame - as for ghosts
// (gbmp.ghost_snap_distance). A resting copy keeps the original.
namespace gbmp::physsend {
namespace {
constexpr u32 kSnapDistanceSq = 0x82058138;
struct CopyMotion {
  float p[3]{};
  double moving_until = 0;
  bool seen = false;
};
std::unordered_map<u32, CopyMotion> g_copies;
double g_copies_clean = 0;
}  // namespace
}  // namespace gbmp::physsend

REX_HOOK_RAW(sub_822D19E8) {
  const u32 actor = ctx.r3.u32;
  if (actor < 0x40000000 || Rd32(base, actor + 4) == 0) return __imp__sub_822D19E8(ctx, base);
  const double now = Now();
  float b[3];
  for (int c = 0; c < 3; ++c) b[c] = RdF(base, actor + 120 + 4 * c);
  CopyMotion& m = g_copies[actor];
  if (m.seen) {
    float d2 = 0;
    for (int c = 0; c < 3; ++c) d2 += (b[c] - m.p[c]) * (b[c] - m.p[c]);
    if (d2 > 0.0001f) m.moving_until = now + kHold;
  }
  m.seen = true;
  const double snap = gbmp::Settings().physics_snap_distance.Get();
  const bool patch = snap != 5.0 && now < m.moving_until;
  u32 saved = 0;
  if (patch) {
    static const bool writable = [base] {
      DWORD old = 0;
      return VirtualProtect(base + (kSnapDistanceSq & ~0xFFFu), 0x1000, PAGE_READWRITE, &old) != 0;
    }();
    if (writable) {
      std::memcpy(&saved, base + kSnapDistanceSq, 4);
      const u32 w = _byteswap_ulong(std::bit_cast<u32>(static_cast<float>(snap * snap)));
      std::memcpy(base + kSnapDistanceSq, &w, 4);
    }
  }
  const u32 vt = Rd32(base, actor);
  __imp__sub_822D19E8(ctx, base);
  if (patch && saved) std::memcpy(base + kSnapDistanceSq, &saved, 4);
  for (int c = 0; c < 3; ++c) m.p[c] = RdF(base, actor + 120 + 4 * c);
  if (now - g_copies_clean > 10.0) {
    if (g_copies.size() > 4096) g_copies.clear();
    g_copies_clean = now;
  }
  if (!Log()) return;
  float d2 = 0;
  for (int c = 0; c < 3; ++c) {
    const float d = m.p[c] - b[c];
    d2 += d * d;
  }
  ClassStats& s = g_stats[vt];
  ++s.applies;
  const double d = std::sqrt(d2);
  if (d > 0.5) ++s.jumps;
  if (d > s.max_jump) s.max_jump = d;
  Trace("client", base, actor, patch ? " (on target)" : "");
  Report(now);
}

// Pack of the movement value (r3 actor, r5 out: twelve 16-bit values from actor +1272..+1316). Diagnostics:
// which sample a send really carries (the packed position against the actor's own position).
REX_HOOK_RAW(sub_822CFA70) {
  const u32 actor = ctx.r3.u32;
  if (Log() && g_trace_lines < kTraceLines && actor >= 0x40000000 && Rd32(base, actor) == 0x82058530) {
    ++g_trace_lines;
    REXLOG_INFO("gbmp-physsend: pack {:08X} sample {:.2f} {:.2f} {:.2f} actor {:.2f} {:.2f} {:.2f}", actor,
                RdF(base, actor + 1272), RdF(base, actor + 1276), RdF(base, actor + 1280), RdF(base, actor + 120),
                RdF(base, actor + 124), RdF(base, actor + 128));
  }
  __imp__sub_822CFA70(ctx, base);
}

// Unpack of a received movement value (r5 packed in, r6 value out: position at +0). Diagnostics.
REX_HOOK_RAW(sub_822CFB28) {
  const u32 out = ctx.r6.u32;
  __imp__sub_822CFB28(ctx, base);
  if (Log() && g_trace_lines < kTraceLines && out >= 0x10000) {
    ++g_trace_lines;
    REXLOG_INFO("gbmp-physsend: unpack -> {:08X} sample {:.2f} {:.2f} {:.2f}", out, RdF(base, out), RdF(base, out + 4),
                RdF(base, out + 8));
  }
}
