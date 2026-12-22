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
#include <cstring>
#include <deque>
#include <format>
#include <mutex>
#include <unordered_map>

#include <rex/logging/log_category.h>

namespace gbmp::shotaim {
namespace {

using rex::u32;
using rex::u8;

constexpr float kNear = 2.5f;       // the first ghost the line passes this close is what the shot goes at
constexpr float kFar = 8.0f;        // else the closest one, up to this (the blast spreads)
constexpr float kFarBall = 20.0f;   // the same for the slow ball: it is fired well ahead of a moving ghost
constexpr float kRange = 200.0f;
constexpr float kMaxTurnCos = 0.9063f;  // 25 degrees
constexpr float kMaxShift = 6.0f;       // close by, a small step of the ghost is a large angle: allowed up to this
constexpr double kKeep = 2.0;       // seconds a message waits for its shot (or a shot for its message)
constexpr u32 kHunterVt[] = {0x820444E0, 0x82044E08};

using Dir = std::array<u32, 3>;  // the direction's bits
struct Aim {
  Dir dir{};
  u32 handle = 0, handle_flag = 0;
  float offset[3]{};
  double at = 0;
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
  float best_miss = far_limit, best_along = kRange;
  bool best_near = false;
  for (u32 g : Ghosts()) {
    if (Rd32(base, g + 4) == 0) continue;  // our own ghost: this machine decides the hit itself
    float to[3], off[3];
    for (u32 c = 0; c < 3; ++c) to[c] = RdF(base, g + 120 + 4 * c) - from[c];
    const float along = Dot(to, dir);
    if (!(along > 0 && along < kRange)) continue;
    for (u32 c = 0; c < 3; ++c) off[c] = dir[c] * along - to[c];  // ghost -> nearest point of the line
    const float miss = std::sqrt(Dot(off, off));
    const bool close = miss < kNear;
    if (best_near ? !(close && along < best_along) : !(close || miss < best_miss)) continue;
    best = g, best_miss = miss, best_along = along, best_near = close;
    std::memcpy(aim.offset, off, sizeof(off));
  }
  if (!best) return;
  Handle(ctx, base, best, aim.handle, aim.handle_flag);
  if (!aim.handle) return;
  u32 w[8] = {aim.dir[0], aim.dir[1], aim.dir[2], aim.handle, aim.handle_flag};
  for (u32 c = 0; c < 3; ++c) w[5 + c] = std::bit_cast<u32>(aim.offset[c]);
  std::vector<u8> data(sizeof(w));
  for (u32 i = 0; i < 8; ++i) {
    const u32 v = _byteswap_ulong(w[i]);
    std::memcpy(data.data() + 4 * i, &v, 4);
  }
  gbmp::net::SendShotAim(data);
  if (gbmp::Settings().hit_log.Get())
    REXLOG_INFO("gbmp-shot: {} aimed at ghost {:08X}/{}, {:.2f} off, {:.1f} away", kind, aim.handle, aim.handle_flag,
                best_miss, best_along);
}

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
    for (auto it = g_unmatched.begin(); it != g_unmatched.end(); ++it)
      if (it->first == a.dir) {
        late = a.at - it->second;
        g_unmatched.erase(it);
        ++g_late;
        break;
      }
    if (late < 0) {
      for (const Aim& x : g_aims)
        if (x.dir == a.dir) return;  // the second copy
      g_aims.push_back(a);
    }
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

}  // namespace gbmp::shotaim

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
