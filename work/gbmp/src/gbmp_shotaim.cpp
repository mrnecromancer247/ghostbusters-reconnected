// gbmp - a client's shots hit on the host what they hit on the client.
//
// The game sends a shotgun (createShotgunBlast) or railgun (createRailgunBlast) shot as a direction only; the
// host, which decides the damage, fires it again from its copy of the hunter at its own ghosts. The client saw
// the ghost a round trip (plus smoothing) ago, so a shot that hits on the client passes a moving ghost on the
// host: measured at 120 ms, about a third of the blast's pellets were lost (2026-12-22).
//
// gbmp.shot_compensation: the shooter finds the ghost its shot goes at and sends, just before the game's own
// message, which ghost (the game's network handle) and the vector from the ghost to the nearest point of the
// line of fire (message "GBMT" on the directory port, twice in case one is lost). The machine that owns the
// ghost turns the shot so that it passes its own ghost at the same vector. A miss stays a miss by as much.
// Flight, spread, walls and damage are the game's. Nothing changes when no ghost is near the line of fire, the
// message is lost or late, or the turn would be too large (kMaxTurnCos, kMaxShift: ghost teleported). Both players need it.
//
// The same for the Composite Particle System's slow exploding ball (createBFG, left trigger; the railgun is its
// right trigger): sub_8226A4F0 -> sub_82427568.
//
// The Boson Dart (createTorpedo, no direction in the message) is no projectile: 0.4 s after the trigger every
// machine sets off an explosion where its own copy of the proton beam ends (sub_8239C6F0: r4 +0 position, +0x0C
// radius, +0x20 hunter, +0x24 beam, +0x28 callback 82424D40). There the message carries the vector from the
// nearest ghost to the explosion, and the host sets it off at the same place by its own ghost. A dart that does
// not go off on the host at all (9 of 29 at 120 ms, 2026-12-22) is set off by the message. The beam itself
// is not touched. Key: kDart, the hunter's handle, a counter.
//
// The proton beam (gbmp.beam_compensation, 2026-12-26): every machine simulates every beam, only the host's hits
// count, and its copy of a client's beam misses small running targets: at 90 ms the host counted 90 of the 920
// hits a client saw on crawlers carrying a relic, so they got away with it. The client sends (message "GBMT" of 7
// words, kBeam) how much its beam has hurt each target so far; the host subtracts what it counted itself and
// deals the rest with the game's own getHurt. Every enemy but three bosses (kPartHurt); only damage, the capture
// stream itself is not touched.
//
// sub_8226A3D0 / sub_8226A460 (r3 hunter, r4 direction) = the shot's message, called on the shooter to send
// and on the others when it arrives; they then call sub_82429D08 / sub_82427128 (hooked in gbmp_hitlog.cpp,
// which calls ReAim). The direction arrives bit for bit, so it is the key that joins the two messages.

#include "gbmp_shotaim.h"

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"
#include "gbmp_transport.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <format>
#include <map>
#include <mutex>
#include <tuple>
#include <unordered_map>

#include <rex/logging/log_category.h>

namespace gbmp::shotaim {
namespace {

using rex::u32;
using rex::u8;

constexpr float kNear = 2.5f;       // the first ghost the line passes this close is what the shot goes at
constexpr float kFar = 8.0f;        // else the one at the smallest angle from the line, up to this (the blast
                                    // spreads, large ghosts are hit far from their origin)
constexpr float kMaxSlope = 0.6f;   // (tangent) kNear counts only within this angle: not a small ghost beside the muzzle
constexpr float kBehind = 3.0f;     // the muzzle can be inside a ghost at point-blank range: origin this far behind it
constexpr float kAnchor = 5.0f;     // the point of the line that is sent is at least this far from the muzzle: a
                                    // nearer one would turn the shot wildly for a small step of the hunter
constexpr float kFarBall = 20.0f;   // the same for the slow ball: it is fired well ahead of a moving ghost
constexpr float kRange = 200.0f;
constexpr float kMaxTurnCos = 0.9063f;  // 25 degrees
constexpr float kMaxShift = 6.0f;       // close by, a small step of the ghost is a large angle: allowed up to this
constexpr float kDartNear = 10.0f;  // a dart that goes off farther than this from every ghost is left alone
constexpr float kDartSame = 1.0f;   // not moved when it is about as close to the ghost here
constexpr double kDartKeep = 1.0;   // seconds; shorter than the time between two darts
constexpr double kDartHold = 0.1;   // the host's explosion waits this long for its message
constexpr double kDartWait = 0.25;  // a message waits this long for the host's explosion, then sets it off itself
constexpr double kDartForced = 0.7; // ... and one that still comes this soon after is dropped
constexpr u32 kDart = 0x44415254;   // "DART": no component of a unit vector
constexpr u32 kDartCallback = 0x82424D40;
constexpr double kKeep = 2.0;       // seconds a message waits for its shot (or a shot for its message)
constexpr u32 kHunterVt[] = {0x820444E0, 0x82044E08};

using Dir = std::array<u32, 3>;  // the direction's bits
struct Aim {
  Dir dir{};
  u32 handle = 0, handle_flag = 0;
  float offset[3]{};
  double at = 0;
  bool used = false;
};

std::mutex g_mutex;
std::unordered_map<u32, double> g_ghosts;
std::deque<Aim> g_aims;                          // received, waiting for their shot
std::deque<std::pair<Dir, double>> g_unmatched;  // shots fired before their message came
u32 g_used = 0, g_late = 0, g_far = 0, g_none = 0;

bool On() {
  static const bool on = gbmp::Settings().shot_compensation.Get();
  return on;
}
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
void Wr32(u8* base, u32 a, u32 v) {
  v = _byteswap_ulong(v);
  std::memcpy(base + a, &v, 4);
}
float RdF(const u8* base, u32 a) { return std::bit_cast<float>(Rd32(base, a)); }
bool Obj(u32 a) { return a >= 0x40000000 && (a < 0x80000000 || a >= 0xA0000000); }
float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// The game's network handle of an actor (sub_825FA150: r3 out {u32 id, u8 flag}, r4 actor), as in its own
// messages. Scratch below the caller's stack pointer, as a callee's frame would be.
void Handle(PPCContext& ctx, u8* base, u32 actor, u32& id, u32& flag) {
  PPCContext c = ctx;
  const u32 out = ctx.r1.u32 - 0x80;
  c.r1.u64 = ctx.r1.u32 - 0x100;
  c.r3.u64 = out;
  c.r4.u64 = actor;
  sub_825FA150(c, base);
  id = Rd32(base, out);
  flag = base[out + 4];
}

void Send(const Aim& aim) {
  u32 w[8] = {aim.dir[0], aim.dir[1], aim.dir[2], aim.handle, aim.handle_flag};
  for (u32 c = 0; c < 3; ++c) w[5 + c] = std::bit_cast<u32>(aim.offset[c]);
  std::vector<u8> data(sizeof(w));
  for (u32 i = 0; i < 8; ++i) {
    const u32 v = _byteswap_ulong(w[i]);
    std::memcpy(data.data() + 4 * i, &v, 4);
  }
  gbmp::net::SendShotAim(data);
}

// The shooter's side: called before the game sends the shot.
void SendAim(PPCContext& ctx, u8* base, const char* kind, float far_limit) {
  const u32 hunter = ctx.r3.u32, d = ctx.r4.u32;
  if (!On() || !Obj(hunter) || Rd32(base, hunter + 4) != 0) return;
  const u32 beam = Rd32(base, hunter + 0x2BCC80);
  if (!Obj(beam)) return;
  Aim aim;
  float dir[3], from[3];
  for (u32 c = 0; c < 3; ++c) {
    aim.dir[c] = Rd32(base, d + 4 * c);
    dir[c] = std::bit_cast<float>(aim.dir[c]);
    from[c] = RdF(base, beam + 0xD0 + 4 * c);
  }
  const float len = std::sqrt(Dot(dir, dir));
  if (!(len > 0.5f && len < 2.0f)) return;  // (a fake shot has no direction)
  for (float& v : dir) v /= len;
  u32 best = 0;
  float best_miss = 0, best_along = kRange, best_slope = 1e9f;
  bool best_near = false;
  for (u32 g : Ghosts()) {
    if (Rd32(base, g + 4) == 0) continue;  // our own ghost: this machine decides the hit itself
    float to[3], off[3];
    for (u32 c = 0; c < 3; ++c) to[c] = RdF(base, g + 120 + 4 * c) - from[c];
    const float along = Dot(to, dir);
    if (!(along > -kBehind && along < kRange)) continue;
    for (u32 c = 0; c < 3; ++c) off[c] = dir[c] * along - to[c];  // ghost -> nearest point of the line
    const float miss = std::sqrt(Dot(off, off));
    const float slope = miss / std::max(along, 0.5f);
    const bool close = miss < kNear && slope < kMaxSlope;
    if (best_near ? !(close && along < best_along) : !(close || (miss < far_limit && slope < best_slope))) continue;
    best = g, best_miss = miss, best_along = along, best_slope = slope, best_near = close;
    for (u32 c = 0; c < 3; ++c) aim.offset[c] = off[c] + dir[c] * std::max(0.0f, kAnchor - along);
  }
  if (!best) return;
  Handle(ctx, base, best, aim.handle, aim.handle_flag);
  if (!aim.handle) return;
  Send(aim);
  if (gbmp::Settings().hit_log.Get())
    REXLOG_INFO("gbmp-shot: {} aimed at ghost {:08X}/{}, {:.2f} off, {:.1f} away", kind, aim.handle, aim.handle_flag,
                best_miss, best_along);
}
// The shooter's dart goes off (r4 explosion): where, seen from the nearest ghost.
void SendDart(PPCContext& ctx, u8* base, u32 hunter) {
  static u32 count = 0;
  const u32 e = ctx.r4.u32;
  Aim aim;
  u32 best = 0;
  float best_dist = kDartNear;
  for (u32 g : Ghosts()) {
    if (Rd32(base, g + 4) == 0) continue;
    float off[3];
    for (u32 c = 0; c < 3; ++c) off[c] = RdF(base, e + 4 * c) - RdF(base, g + 120 + 4 * c);
    const float dist = std::sqrt(Dot(off, off));
    if (!(dist < best_dist)) continue;
    best = g, best_dist = dist;
    std::memcpy(aim.offset, off, sizeof(off));
  }
  if (best) {
    u32 id = 0, flag = 0;
    Handle(ctx, base, hunter, id, flag);
    Handle(ctx, base, best, aim.handle, aim.handle_flag);
    aim.dir = {kDart, id, ++count};
    if (id && aim.handle) Send(aim);
  }
  if (gbmp::Settings().hit_log.Get())
    REXLOG_INFO("gbmp-shot: dart went off, nearest ghost {:08X} at {:.2f}, radius {:.1f}", aim.handle, best_dist,
                RdF(base, e + 0x0C));
}

// The host's side of the dart, per hunter (game thread only).
struct Dart {
  bool held = false;  // went off here before the message came: waits for it a moment
  double held_at = 0, forced_at = -10;
  u32 what[11]{};     // the held explosion, as the game made it
};
std::unordered_map<u32, Dart> g_darts;

bool TakeDart(PPCContext& ctx, u8* base, u32 hunter, double min_age, Aim& aim) {
  u32 id = 0, flag = 0;
  Handle(ctx, base, hunter, id, flag);
  const double now = Now();
  std::lock_guard lock(g_mutex);
  for (Aim& a : g_aims)
    if (!a.used && a.dir[0] == kDart && a.dir[1] == id && now - a.at <= kDartKeep && now - a.at >= min_age) {
      a.used = true;
      aim = a;
      return true;
    }
  return false;
}

u32 OwnGhost(PPCContext& ctx, u8* base, const Aim& aim) {
  for (u32 g : Ghosts()) {
    u32 id = 0, flag = 0;
    Handle(ctx, base, g, id, flag);
    if (id == aim.handle && flag == aim.handle_flag) return Rd32(base, g + 4) == 0 ? g : 0;
  }
  return 0;
}

// Moves the explosion at e to the same place by the host's ghost.
void MoveDart(PPCContext& ctx, u8* base, u32 e, const Aim& aim) {
  const u32 beam = Rd32(base, e + 0x24), ghost = OwnGhost(ctx, base, aim);
  if (!Obj(beam)) return;
  if (!ghost) {
    if (gbmp::Settings().hit_log.Get())
      REXLOG_INFO("gbmp-shot: dart at ghost {:08X}: not found here or not ours, not moved", aim.handle);
    return;
  }
  float to[3], old_line[3], new_line[3], was[3];
  for (u32 c = 0; c < 3; ++c) {
    const float at = RdF(base, ghost + 120 + 4 * c), from = RdF(base, beam + 0xD0 + 4 * c);
    to[c] = at + aim.offset[c];
    old_line[c] = RdF(base, e + 4 * c) - from;
    new_line[c] = to[c] - from;
    was[c] = RdF(base, e + 4 * c) - at;
  }
  // The beam here must point roughly at the place and must not end (at a wall) well before it.
  const float old_len = std::sqrt(Dot(old_line, old_line)), new_len = std::sqrt(Dot(new_line, new_line));
  const float cosine = Dot(old_line, new_line) / std::max(0.01f, old_len * new_len);
  const float shift = new_len * std::sqrt(std::max(0.0f, 2.0f - 2.0f * cosine));
  const float here = std::sqrt(Dot(was, was)), there = std::sqrt(Dot(aim.offset, aim.offset));
  const bool good = here <= there + kDartSame;  // it hit the ghost here too: that place is on its surface
  const bool ok = (cosine >= kMaxTurnCos || (cosine > 0 && shift <= kMaxShift)) && old_len >= new_len - kMaxShift;
  REXLOG_INFO("gbmp-shot: dart at ghost {:08X}: {:.1f} from it here, {:.1f} for the shooter, {}", aim.handle, here,
              there, good ? "left as it is" : ok ? "moved" : "NOT moved, too far off or behind something");
  if (ok && !good)
    for (u32 c = 0; c < 3; ++c) Wr32(base, e + 4 * c, std::bit_cast<u32>(to[c]));
}

// The host's copy of the shooter's dart goes off (r4). True: not now.
bool TakeDartHere(PPCContext& ctx, u8* base, u32 hunter) {
  Dart& dart = g_darts[hunter];
  const double now = Now();
  if (now - dart.forced_at < kDartForced) {
    REXLOG_INFO("gbmp-shot: dart went off here {:.0f} ms after it was set off by its message, dropped",
                (now - dart.forced_at) * 1000);
    return true;
  }
  Aim aim;
  if (TakeDart(ctx, base, hunter, 0, aim)) {
    MoveDart(ctx, base, ctx.r4.u32, aim);
    return false;
  }
  if (dart.held) return false;
  dart.held = true;
  dart.held_at = now;
  for (u32 i = 0; i < 11; ++i) dart.what[i] = Rd32(base, ctx.r4.u32 + 4 * i);
  return true;
}

// Every frame for every beam (r3 on entry): held darts, and darts that did not go off here at all.
void TickDart(PPCContext& ctx, u8* base, u32 beam) {
  const u32 hunter = Rd32(base, beam + 0x94);
  if (!Obj(hunter) || Rd32(base, hunter + 4) == 0) return;
  Dart& dart = g_darts[hunter];
  const double now = Now();
  const u32 e = ctx.r1.u32 - 0x100;
  Aim aim;
  bool force = false;
  if (dart.held) {
    const bool found = TakeDart(ctx, base, hunter, 0, aim);
    if (!found && now - dart.held_at < kDartHold) return;
    dart.held = false;
    for (u32 i = 0; i < 11; ++i) Wr32(base, e + 4 * i, dart.what[i]);
    if (found)
      MoveDart(ctx, base, e, aim);
    else if (gbmp::Settings().hit_log.Get())
      REXLOG_INFO("gbmp-shot: dart without a message, not moved");
  } else {
    if (!TakeDart(ctx, base, hunter, kDartWait, aim)) return;
    const u32 ghost = OwnGhost(ctx, base, aim);
    REXLOG_INFO("gbmp-shot: dart at ghost {:08X} did not go off here, {}", aim.handle,
                ghost ? "set off by its message" : "the ghost is gone or not ours");
    if (!ghost) return;
    force = true;
    dart.forced_at = now;
    // As sub_8242B510 makes it.
    PPCContext c = ctx;
    c.r1.u64 = ctx.r1.u32 - 0x200;
    c.r3.u64 = beam;
    sub_82421130(c, base);
    const float strength = static_cast<float>(c.f1.f64) * RdF(base, 0x82ABEBA0);
    for (u32 i = 0; i < 11; ++i) Wr32(base, e + 4 * i, 0);
    for (u32 i = 0; i < 3; ++i)
      Wr32(base, e + 4 * i, std::bit_cast<u32>(RdF(base, ghost + 120 + 4 * i) + aim.offset[i]));
    Wr32(base, e + 0x0C, Rd32(base, 0x82ABEB98));
    Wr32(base, e + 0x10, std::bit_cast<u32>(strength));
    Wr32(base, e + 0x14, std::bit_cast<u32>(40.0f));
    Wr32(base, e + 0x20, hunter);
    Wr32(base, e + 0x24, beam);
    Wr32(base, e + 0x28, kDartCallback);
  }
  // The effect's name was in the caller's frame: the game's own string, by the hunter's upgrade.
  PPCContext c = ctx;
  c.r1.u64 = ctx.r1.u32 - 0x200;
  c.r3.u64 = hunter;
  c.r4.u64 = 0;
  sub_8226B350(c, base);
  const u32 level = c.r3.u32;
  Wr32(base, e + 0x18, Rd32(base, 0x82ABF068 + (level == 1 ? 4 : level == 2 ? 8 : 0)));
  c = ctx;
  c.r1.u64 = ctx.r1.u32 - 0x200;
  c.r3.u64 = Rd32(base, 0x82ABAD70);
  c.r4.u64 = e;
  __imp__sub_8239C6F0(c, base);
}

// ---- the beam ----
constexpr u32 kBeam = 0x4245414D;       // "BEAM", first word of its message (7 words: older builds want 8 and ignore it)
// getHurt (vtable +0xB0) of the bosses whose damage depends on the part that was hit (damage +0x58), which the
// message does not carry: CArchitect, COrreryBoss, 8206B9B0.
constexpr u32 kPartHurt[] = {0x8219E890, 0x822C9668, 0x8230BE28};
constexpr u32 kNoPlace = 0x838E3BC0;    // the position of a tether end that is not laid
constexpr double kTetherWait = 2.0;     // the second end's flight at its slowest: 200 units at 125 a second, and some
constexpr double kBeamSend = 0.05;      // seconds between two messages about a target
constexpr double kBeamPause = 1.0;      // a pause this long starts a new count
constexpr double kBeamWait = 0.1;       // the host's own hits get this long to come before the rest is added
constexpr double kBeamRecent = 0.3;     // host hits this shortly before a new count belong to it
constexpr float kBeamMax = 60.0f;       // most that is added at once (the beam does about 42 a second)

struct BeamSent {  // client, per target
  u32 burst = 0, type = 0, hunter = 0;
  float sum = 0, sent = 0;
  double last = -10, next = 0;
};
struct BeamTold {  // host, per hunter and target
  u32 burst = 0, type = 0;
  float mine = 0, forgiven = 0, added = 0, told = 0;
  std::deque<std::pair<double, float>> theirs;  // when it came, the client's count
  std::deque<std::pair<double, float>> recent;  // the host's own hits
  double last = 0, next_log = 0;
};
struct BeamNews {
  u32 hunter, ghost, flag, burst, type;
  float sum;
  double at;
};
std::unordered_map<u32, BeamSent> g_beam_sent;                    // game thread
std::map<std::tuple<u32, u32, u32>, BeamTold> g_beam_told;        // game thread
std::deque<BeamNews> g_beam_news;                                 // g_mutex
bool g_beam_adding = false;

bool BeamOn() {
  static const bool on = gbmp::Settings().beam_compensation.Get();
  return on;
}

bool BeamTarget(const u8* base, u32 victim) {
  const u32 hurt = Rd32(base, Rd32(base, victim) + 0xB0);
  return std::find(std::begin(kPartHurt), std::end(kPartHurt), hurt) == std::end(kPartHurt);
}

// Every hit on a character that the game took (strength as the weapon gave it).
void BeamHit(PPCContext& ctx, u8* base, u32 victim, u32 hunter, u32 type, float strength) {
  const double now = Now();
  const bool own_hunter = Rd32(base, hunter + 4) == 0, own_victim = Rd32(base, victim + 4) == 0;
  if (own_hunter == own_victim) return;
  if (own_hunter) {
    static u32 bursts = GetTickCount();
    BeamSent& s = g_beam_sent[victim];
    if (now - s.last > kBeamPause || s.hunter != hunter) s = {++bursts, type, hunter};
    s.sum += strength;
    s.type = type;
    s.last = now;
  } else {
    u32 hid = 0, hflag = 0, id = 0, flag = 0;
    Handle(ctx, base, hunter, hid, hflag);
    Handle(ctx, base, victim, id, flag);
    BeamTold& t = g_beam_told[{hid, id, flag}];
    t.mine += strength;
    t.last = now;
    t.recent.push_back({now, strength});
    while (now - t.recent.front().first > kBeamRecent) t.recent.pop_front();
  }
}

void SendBeam(PPCContext& ctx, u8* base, u32 hunter) {
  const double now = Now();
  for (auto it = g_beam_sent.begin(); it != g_beam_sent.end();) {
    BeamSent& s = it->second;
    if (s.sum > s.sent && now >= s.next && s.hunter == hunter) {
      u32 w[7] = {kBeam};
      u32 flag = 0;
      Handle(ctx, base, hunter, w[1], flag);
      Handle(ctx, base, it->first, w[2], w[3]);
      w[4] = s.burst;
      w[5] = std::bit_cast<u32>(s.sum);
      w[6] = s.type;
      std::vector<u8> data(sizeof(w));
      for (u32 i = 0; i < 7; ++i) {
        const u32 v = _byteswap_ulong(w[i]);
        std::memcpy(data.data() + 4 * i, &v, 4);
      }
      if (w[1] && w[2]) gbmp::net::SendShotAim(data);
      s.sent = s.sum;
      s.next = now + kBeamSend;
    }
    it = now - s.last > 5.0 ? g_beam_sent.erase(it) : std::next(it);
  }
}

// The damage as sub_8242B510 makes it.
void DealBeam(PPCContext& ctx, u8* base, u32 beam, u32 hunter, u32 victim, u32 type, float strength) {
  PPCContext c = ctx;
  const u32 info = (ctx.r1.u32 - 0x400) & ~0xFu;
  c.r1.u64 = info - 0x100;
  std::memset(base + info, 0, 0x140);
  c.r3.u64 = info;
  sub_823CB5D0(c, base);
  Wr32(base, info, Rd32(base, beam + 0x25A8C));
  Wr32(base, info + 4, 0x70);
  Wr32(base, info + 8, 2);
  Wr32(base, info + 0x0C, type);
  Wr32(base, info + 0x14, std::bit_cast<u32>(strength));
  Wr32(base, info + 0x24, hunter);
  Wr32(base, info + 0x28, hunter);
  Wr32(base, info + 0x30, victim);
  float d[3];
  for (u32 i = 0; i < 3; ++i) {
    const float from = RdF(base, beam + 0xD0 + 4 * i), at = RdF(base, victim + 120 + 4 * i);
    d[i] = at - from;
    Wr32(base, info + 0x18 + 4 * i, std::bit_cast<u32>(from));
    Wr32(base, info + 0x74 + 4 * i, std::bit_cast<u32>(at));
  }
  const float len = std::max(0.01f, std::sqrt(Dot(d, d)));
  for (u32 i = 0; i < 3; ++i) Wr32(base, info + 0x114 + 4 * i, std::bit_cast<u32>(d[i] / len));
  Wr32(base, info + 0x120, std::bit_cast<u32>(1.0f));
  base[info + 0x12D] = base[info + 0x12E] = base[info + 0x130] = 1;
  c = ctx;
  c.r1.u64 = info - 0x100;
  c.r3.u64 = victim;
  c.r4.u64 = info;
  g_beam_adding = true;
  rex::ppc::ResolveFunction(Rd32(base, Rd32(base, victim) + 0xB0))(c, base);
  g_beam_adding = false;
}

// gbmp.hit_log: every weapon's hits on characters this machine does not own both sides of, or owns ("own" /
// "copy" = whose hunter), as the game's getHurt took or refused them. Every 10 s.
void TallyHit(const u8* base, u32 hunter, u32 type, u32 kind, float a, float b, bool taken) {
  struct Tally {
    u32 taken = 0, refused = 0;
    double a = 0, b = 0;
  };
  static std::map<std::tuple<u32, u32, bool>, Tally> all;
  static double next = Now() + 10;
  Tally& t = all[{type, kind, Rd32(base, hunter + 4) != 0}];
  ++(taken ? t.taken : t.refused);
  if (taken) t.a += a, t.b += b;
  if (Now() < next) return;
  next = Now() + 10;
  for (const auto& [k, v] : all)
    REXLOG_INFO("gbmp-shot: weapon type {:X} kind {:X} by {}: taken {} refused {} strength {:.1f} + {:.1f}",
                std::get<0>(k), std::get<1>(k), std::get<2>(k) ? "copy" : "own", v.taken, v.refused, v.a, v.b);
}

// The host, every frame for a client's beam.
void AddBeam(PPCContext& ctx, u8* base, u32 beam, u32 hunter) {
  u32 hid = 0, hflag = 0;
  Handle(ctx, base, hunter, hid, hflag);
  const double now = Now();
  {
    std::lock_guard lock(g_mutex);
    for (auto it = g_beam_news.begin(); it != g_beam_news.end();) {
      if (it->hunter != hid) {
        it = now - it->at > 2.0 ? g_beam_news.erase(it) : std::next(it);
        continue;
      }
      BeamTold& t = g_beam_told[{hid, it->ghost, it->flag}];
      if (static_cast<rex::i32>(it->burst - t.burst) > 0 || t.burst == 0) {  // a new count
        float recent = 0;
        for (const auto& [at, strength] : t.recent)
          if (now - at <= kBeamRecent) recent += strength;
        t = {.burst = it->burst, .mine = recent, .recent = t.recent};
      }
      if (it->burst == t.burst && it->sum > t.told) {
        t.told = it->sum;
        t.type = it->type;
        t.last = now;
        t.theirs.push_back({it->at, it->sum});
      }
      it = g_beam_news.erase(it);
    }
  }
  for (auto it = g_beam_told.begin(); it != g_beam_told.end();) {
    const auto& [h, id, flag] = it->first;
    BeamTold& t = it->second;
    if (h != hid) {
      ++it;
      continue;
    }
    float theirs = -1;
    while (!t.theirs.empty() && now - t.theirs.front().first >= kBeamWait) {
      theirs = t.theirs.front().second;
      t.theirs.pop_front();
    }
    const float missed = theirs - t.mine - t.added - t.forgiven;
    if (theirs > 0 && missed > 0.01f) {
      Aim who;
      who.handle = id, who.handle_flag = flag;
      const u32 victim = OwnGhost(ctx, base, who);
      if (victim && BeamTarget(base, victim) && RdF(base, victim + 0x90E4) > 0) {
        const float now_added = std::min(missed, kBeamMax);
        t.added += now_added;
        t.forgiven += missed - now_added;
        DealBeam(ctx, base, beam, hunter, victim, t.type, now_added);
        if (gbmp::Settings().hit_log.Get() && now >= t.next_log) {
          t.next_log = now + 0.5;
          REXLOG_INFO("gbmp-shot: beam of {:08X} on {:08X}: the client counts {:.1f}, here {:.1f}, added {:.1f} so "
                      "far; hit points left {:.1f}", h, victim, theirs, t.mine, t.added, RdF(base, victim + 0x90E4));
        }
      } else {
        t.forgiven += missed;
      }
    }
    it = now - t.last > 5.0 ? g_beam_told.erase(it) : std::next(it);
  }
}

void TickBeam(PPCContext& ctx, u8* base, u32 beam) {
  if (!BeamOn() || !Obj(beam)) return;
  const u32 hunter = Rd32(base, beam + 0x94);
  if (!Obj(hunter)) return;
  if (Rd32(base, hunter + 4) == 0)
    SendBeam(ctx, base, hunter);
  else
    AddBeam(ctx, base, beam, hunter);
}

// Which ghosts an explosion (one of the game's 10 slots) has hit so far.
struct TetherWait {
  double since = 0, until = 0;
};
std::unordered_map<u32, TetherWait> g_tether_wait;  // game thread

bool TetherEnd(const u8* base, u32 tether, u32 end) {
  const u32 e = tether + 0x1A540 + 0x8C * end;
  if (Rd32(base, e)) return true;
  for (u32 c = 0; c < 3; ++c)
    if (RdF(base, e + 4 + 4 * c) != RdF(base, kNoPlace + 4 * c)) return true;
  return false;
}

struct Blast {
  float elapsed = 0;
  std::vector<u32> hit, refused;
};
std::unordered_map<u32, Blast> g_blasts;

}  // namespace

std::vector<u32> Ghosts() {
  std::vector<u32> out;
  const double now = Now();
  std::lock_guard lock(g_mutex);
  for (const auto& [a, seen] : g_ghosts)
    if (now - seen < 0.5) out.push_back(a);
  return out;
}

// From the movement hooks of gbmp_ghostmove.cpp (host: own ghosts, client: copies), every frame.
void SeeGhost(const u8* base, u32 actor) {
  const u32 vt = Rd32(base, actor);
  for (u32 h : kHunterVt)
    if (vt == h) return;
  std::lock_guard lock(g_mutex);
  if (g_ghosts.size() > 1024) g_ghosts.clear();
  g_ghosts[actor] = Now();
}

// A "GBMT" message (directory thread).
void TakeShotAim(const u8* p, size_t n) {
  if (n == 28) {
    u32 b[7];
    std::memcpy(b, p, sizeof(b));
    for (u32& v : b) v = _byteswap_ulong(v);
    const float sum = std::bit_cast<float>(b[5]);
    if (!BeamOn() || b[0] != kBeam || !(sum > 0 && sum < 1e5f) || (b[6] != 0 && b[6] != 0x0D)) return;
    std::lock_guard lock(g_mutex);
    if (g_beam_news.size() < 1024) g_beam_news.push_back({b[1], b[2], b[3], b[4], b[6], sum, Now()});
    return;
  }
  if (!On() || n < 32) return;
  u32 w[8];
  std::memcpy(w, p, sizeof(w));
  for (u32& v : w) v = _byteswap_ulong(v);
  Aim a;
  a.dir = {w[0], w[1], w[2]};
  a.handle = w[3];
  a.handle_flag = w[4];
  for (u32 c = 0; c < 3; ++c) {
    a.offset[c] = std::bit_cast<float>(w[5 + c]);
    if (!(std::fabs(a.offset[c]) <= kFarBall)) return;
  }
  a.at = Now();
  double late = -1;
  {
    std::lock_guard lock(g_mutex);
    while (!g_aims.empty() && (a.at - g_aims.front().at > kKeep || g_aims.size() > 64)) g_aims.pop_front();
    while (!g_unmatched.empty() && a.at - g_unmatched.front().second > kKeep) g_unmatched.pop_front();
    for (const Aim& x : g_aims)
      if (x.dir == a.dir) return;  // the second copy
    for (auto it = g_unmatched.begin(); it != g_unmatched.end(); ++it)
      if (it->first == a.dir) {
        late = a.at - it->second;
        g_unmatched.erase(it);
        ++g_late;
        break;
      }
    a.used = late >= 0;
    g_aims.push_back(a);
  }
  if (late >= 0) REXLOG_INFO("gbmp-shot: aim message came {:.0f} ms after its shot (not used)", late * 1000);
}

bool ReAim(PPCContext& ctx, u8* base, const char* kind) {
  const u32 beam = ctx.r3.u32, d = ctx.r4.u32;
  if (!On() || !Obj(beam)) return false;
  const u32 hunter = Rd32(base, beam + 0x94);
  if (!Obj(hunter) || Rd32(base, hunter + 4) == 0) return false;  // our own shot
  const Dir dir = {Rd32(base, d), Rd32(base, d + 4), Rd32(base, d + 8)};
  Aim aim;
  {
    const double now = Now();
    std::lock_guard lock(g_mutex);
    auto it = std::find_if(g_aims.begin(), g_aims.end(),
                           [&](const Aim& a) { return a.dir == dir && now - a.at <= kKeep; });
    if (it == g_aims.end()) {
      ++g_none;
      g_unmatched.push_back({dir, now});
      if (g_unmatched.size() > 64) g_unmatched.pop_front();
      if (gbmp::Settings().hit_log.Get()) REXLOG_INFO("gbmp-shot: {} without an aim message, not turned", kind);
      return false;
    }
    aim = *it;  // (stays for its second copy to be recognised; goes with age)
  }
  u32 ghost = 0;
  for (u32 g : Ghosts()) {
    u32 id = 0, flag = 0;
    Handle(ctx, base, g, id, flag);
    if (id == aim.handle && flag == aim.handle_flag) ghost = g;
  }
  if (!ghost || Rd32(base, ghost + 4) != 0) {  // gone, or another machine's to decide
    if (gbmp::Settings().hit_log.Get())
      REXLOG_INFO("gbmp-shot: {} at ghost {:08X}/{}: {}, not turned", kind, aim.handle, aim.handle_flag,
                  ghost ? "not ours" : "not found here");
    return false;
  }
  float old_dir[3], new_dir[3];
  for (u32 c = 0; c < 3; ++c) {
    old_dir[c] = std::bit_cast<float>(dir[c]);
    new_dir[c] = RdF(base, ghost + 120 + 4 * c) + aim.offset[c] - RdF(base, beam + 0xD0 + 4 * c);
  }
  const float len = std::sqrt(Dot(old_dir, old_dir)), dist = std::sqrt(Dot(new_dir, new_dir));
  if (!(len > 0.5f && dist > 0.5f)) return false;
  const float cosine = Dot(old_dir, new_dir) / (len * dist);
  const float degrees = std::acos(std::clamp(cosine, -1.0f, 1.0f)) * 57.29578f;
  const float shift = dist * std::sqrt(std::max(0.0f, 2.0f - 2.0f * cosine));  // at the ghost's distance
  const bool far_off = !(cosine >= kMaxTurnCos || (cosine > 0 && shift <= kMaxShift));
  ++(far_off ? g_far : g_used);
  REXLOG_INFO("gbmp-shot: {} at ghost {:08X} ({:.1f} away): {} {:.1f} degrees (re-aimed {}, too far {}, no message {}, "
              "late {})",
              kind, aim.handle, dist, far_off ? "NOT turned, it is off by" : "turned", degrees, g_used, g_far, g_none,
              g_late);
  if (far_off) return false;
  for (u32 c = 0; c < 3; ++c) Wr32(base, d + 4 * c, std::bit_cast<u32>(new_dir[c] / dist * len));
  return true;
}

// A client's tether whose second end is on a ghost. The client says "fired", "put the thrower away" and, when the end
// has landed, "it is on this ghost". The copy of the shot here sees only the world; with nothing behind the ghost it
// finds no second end, and the original drops the tether at "put away", before the last message. So a tether with
// one end laid waits for it; its own step then makes it pull. A tether the client really dropped goes after the wait.
void KeepTether(u8* base, u32 gadget) {
  static const bool on = gbmp::Settings().tether_wait.Get();
  const u32 tether = Rd32(base, gadget + 0x4D0), hunter = Rd32(base, gadget + 0x428);
  if (!on || Rd32(base, gadget + 0x430) != 2 || !Obj(tether) || !Obj(hunter) || Rd32(base, hunter + 4) == 0) return;
  if (Rd32(base, tether + 0x1A518) != 1 || !TetherEnd(base, tether, 0) || TetherEnd(base, tether, 1)) return;
  const double now = Now();
  g_tether_wait[tether] = {now, now + kTetherWait};
  Wr32(base, gadget + 0x4D0, 0);  // no longer in the thrower, as after a second end that was laid
}

void TickTether(PPCContext& ctx, u8* base, u32 tether) {
  const auto it = g_tether_wait.find(tether);
  if (it == g_tether_wait.end()) return;
  const double waited = Now() - it->second.since;
  const bool laid = TetherEnd(base, tether, 1);
  if (!laid && Now() < it->second.until) return;
  g_tether_wait.erase(it);
  if (gbmp::Settings().hit_log.Get())
    REXLOG_INFO("gbmp-shot: tether {:08X} waited {:.2f} s for its second end: {}", tether, waited,
                laid ? "it came" : "it did not come, dropped");
  if (laid) return;
  PPCContext c = ctx;
  c.r3.u64 = tether;
  sub_82442D10(c, base);
}

void ForgetTether(u32 tether) { g_tether_wait.erase(tether); }

}  // namespace gbmp::shotaim

// Test aid: GBMP_TEST_TETHER_SKY=1 on the host makes a client's second tether end find nothing here, as with open sky
// behind the ghost (r3 thrower: +0x438 = what the ray hit, an actor or 0, then the place).
REX_HOOK_RAW(sub_8222DFB0) {
  using namespace gbmp::shotaim;
  static const bool sky = std::getenv("GBMP_TEST_TETHER_SKY") != nullptr;
  const rex::u32 gadget = ctx.r3.u32, tether = sky ? Rd32(base, gadget + 0x4D0) : 0;
  const rex::u32 hunter = sky ? Rd32(base, gadget + 0x428) : 0;
  if (Obj(tether) && Obj(hunter) && Rd32(base, hunter + 4) != 0 && TetherEnd(base, tether, 0)) {
    REXLOG_WARN("gbmp-shot: TEST: tether {:08X}, second end sent into the sky (GBMP_TEST_TETHER_SKY)", tether);
    Wr32(base, gadget + 0x438, 0);
    for (rex::u32 c = 0; c < 3; ++c) Wr32(base, gadget + 0x43C + 4 * c, Rd32(base, kNoPlace + 4 * c));
  }
  __imp__sub_8222DFB0(ctx, base);
}
// The thrower's state (r3 thrower, r4 new state; 2 = laying a tether).
REX_HOOK_RAW(sub_82230DD0) {
  gbmp::shotaim::KeepTether(base, ctx.r3.u32);
  __imp__sub_82230DD0(ctx, base);
}
// getHurt that most ghost classes call first; it refuses a copy's hits before the common one below sees them.
REX_HOOK_RAW(sub_82246388) {
  using namespace gbmp::shotaim;
  const rex::u32 victim = ctx.r3.u32, info = ctx.r4.u32;
  if (Rd32(base, victim + 4) == 1) {
    const rex::u32 type = Rd32(base, info + 0x0C), hunter = Rd32(base, info + 0x28), kind = Rd32(base, info + 4);
    const float a = RdF(base, info + 0x10), b = RdF(base, info + 0x14);
    if (Obj(hunter) && (Rd32(base, hunter) == kHunterVt[0] || Rd32(base, hunter) == kHunterVt[1])) {
      if (gbmp::Settings().hit_log.Get()) TallyHit(base, hunter, type, kind, a, b, true);
      if (BeamOn() && kind == 0x70 && (type == 0 || type == 0x0D) && a + b > 0) {
        PPCContext c = ctx;
        BeamHit(c, base, victim, hunter, type, a + b);
      }
    }
  }
  __imp__sub_82246388(ctx, base);
}

REX_HOOK_RAW(sub_8226A3D0) {
  gbmp::shotaim::SendAim(ctx, base, "shotgun", gbmp::shotaim::kFar);
  __imp__sub_8226A3D0(ctx, base);
}
REX_HOOK_RAW(sub_8226A460) {
  gbmp::shotaim::SendAim(ctx, base, "railgun", gbmp::shotaim::kFar);
  __imp__sub_8226A460(ctx, base);
}
REX_HOOK_RAW(sub_8226A4F0) {
  gbmp::shotaim::SendAim(ctx, base, "ball", gbmp::shotaim::kFarBall);
  __imp__sub_8226A4F0(ctx, base);
}
// Explosions of every kind.
REX_HOOK_RAW(sub_8239C6F0) {
  using namespace gbmp::shotaim;
  if (On() && Rd32(base, ctx.r4.u32 + 0x28) == kDartCallback) {
    const u32 hunter = Rd32(base, ctx.r4.u32 + 0x20);
    if (Obj(hunter)) {
      if (Rd32(base, hunter + 4) == 0)
        SendDart(ctx, base, hunter);
      else if (TakeDartHere(ctx, base, hunter))
        return;
    }
  }
  __imp__sub_8239C6F0(ctx, base);
}
// The beam's frame.
REX_HOOK_RAW(sub_8242C438) {
  const rex::u32 beam = ctx.r3.u32;
  __imp__sub_8242C438(ctx, base);
  if (gbmp::shotaim::On()) gbmp::shotaim::TickDart(ctx, base, beam);
  gbmp::shotaim::TickBeam(ctx, base, beam);
}
// CCharacter's getHurt, called first by every class's own (r3 victim, r4 damage: +4 kind, +0x0C type, +0x10 / +0x14
// strength, +0x28 attacker). The beam: kind 0x70, type 0 (0x0D upgraded).
REX_HOOK_RAW(sub_82205770) {
  using namespace gbmp::shotaim;
  const rex::u32 victim = ctx.r3.u32, info = ctx.r4.u32;
  const rex::u32 type = Rd32(base, info + 0x0C), hunter = Rd32(base, info + 0x28), kind = Rd32(base, info + 4);
  const float a = RdF(base, info + 0x10), b = RdF(base, info + 0x14);
  const bool by_hunter = Obj(hunter) && (Rd32(base, hunter) == kHunterVt[0] || Rd32(base, hunter) == kHunterVt[1]);
  const bool beam = BeamOn() && !g_beam_adding && kind == 0x70 && (type == 0 || type == 0x0D) && by_hunter;
  const float strength = beam ? a + b : 0.0f;
  PPCContext before = ctx;
  __imp__sub_82205770(ctx, base);
  if (by_hunter && !g_beam_adding && gbmp::Settings().hit_log.Get())
    TallyHit(base, hunter, type, kind, a, b, ctx.r3.u8 != 0);
  if (beam && strength > 0 && ctx.r3.u8 != 0) BeamHit(before, base, victim, hunter, type, strength);
}
// The dart starts: on the host, why its copy does not.
REX_HOOK_RAW(sub_82426500) {
  using namespace gbmp::shotaim;
  const rex::u32 beam = ctx.r3.u32, hunter = Rd32(base, beam + 0x94);
  if (gbmp::Settings().hit_log.Get() && Obj(hunter))
    REXLOG_INFO("gbmp-shot: dart asked for, {} hunter: under way {}, wait {:.2f} s, heat state {}, mode {}, beam {}",
                Rd32(base, hunter + 4) ? "copy" : "own", base[beam + 0x164], RdF(base, beam + 0x168),
                Rd32(base, beam + 0x9C), Rd32(base, beam + 0x25AF0), Rd32(base, beam + 0x98));
  __imp__sub_82426500(ctx, base);
}
// A growing explosion (r5: +0 centre, +0x14 / +0x18 radius before / now, +0x24 seconds, +0x30 hunter, +0x38
// callback) touches something (r3: +0xB0 contacts of 0xB0 bytes, +0xB4 count; the last one: actor, +0x44 point).
// The game refuses a point nearer than the radius before, so a ghost right at the centre that the first frame did
// not touch is never hit. A client's dart: a ghost it has not hit yet counts at any distance.
REX_HOOK_RAW(sub_8239C1B0) {
  using namespace gbmp::shotaim;
  const rex::u32 list = ctx.r3.u32, e = ctx.r5.u32;
  if (!On() || !e || Rd32(base, e + 0x38) != kDartCallback) return __imp__sub_8239C1B0(ctx, base);
  const int count = static_cast<int>(Rd32(base, list + 0xB4));
  const rex::u32 contact = Rd32(base, list + 0xB0) + 0xB0 * std::max(0, count - 1);
  const rex::u32 actor = Rd32(base, contact), hunter = Rd32(base, e + 0x30);
  const auto ghosts = Ghosts();
  if (!Obj(hunter) || std::find(ghosts.begin(), ghosts.end(), actor) == ghosts.end())
    return __imp__sub_8239C1B0(ctx, base);

  Blast& blast = g_blasts[e];
  const float elapsed = RdF(base, e + 0x24);
  if (elapsed < blast.elapsed) blast = {};
  blast.elapsed = elapsed;
  const auto has = [&](const std::vector<rex::u32>& v) { return std::find(v.begin(), v.end(), actor) != v.end(); };
  const bool first = !has(blast.hit), copy = Rd32(base, hunter + 4) != 0;
  const rex::u32 before = Rd32(base, e + 0x14);
  float d[3];
  for (rex::u32 c = 0; c < 3; ++c) d[c] = RdF(base, contact + 0x44 + 4 * c) - RdF(base, e + 4 * c);
  const float dist = std::sqrt(Dot(d, d));
  const bool inside = dist < RdF(base, e + 0x14);
  if (first && inside && copy) Wr32(base, e + 0x14, 0);
  __imp__sub_8239C1B0(ctx, base);
  Wr32(base, e + 0x14, before);
  const bool taken = ctx.r3.u8 != 0;
  if (gbmp::Settings().hit_log.Get() && first && (taken || !has(blast.refused)))
    REXLOG_INFO("gbmp-shot: dart of the {} hunter touches ghost {:08X} {:.2f} from the centre, radius {:.2f} -> {:.2f}, "
                "{:.3f} s: {}{}", copy ? "copy" : "own", actor, dist, std::bit_cast<float>(before),
                RdF(base, e + 0x18), elapsed, taken ? "hit" : "refused", inside ? " (inside)" : "");
  if (taken) {
    if (first) blast.hit.push_back(actor);
  } else if (!has(blast.refused)) {
    blast.refused.push_back(actor);
  }
}
