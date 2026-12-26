// gbmp - diagnostics for "a client's shot / tether does not work on a ghost" (gbmp.hit_log, off by default).
// Only reads and logs, changes nothing in the game. Run it on the host and on the client and compare.
//
// Shots: the RPCs createShotgunBlast / createRailgunBlast carry only a direction; every machine fires the shot
// again from its own copy of the hunter (sub_82429D08 / sub_82427128: r3 beam, r4 direction; beam +0x94
// hunter, +0x9C mode, +0xD0 muzzle; f1 = -1 when refused). Ghost health is the host's. Logged: origin,
// direction and how far from the ray the nearest ghosts are; then every hit of such a shot (getHurt, damage
// info +0x0C: 8 = shotgun, 0x10 = railgun, 0x11 = the slow ball of createBFG, 0x18 = Boson Dart; +0x10 strength, +0x28 attacker).
//
// Tethers: sub_824462D0 (r3 tether) every frame. State +0x1A518 (1 = being laid, 3 = contracting), ends at
// +0x1A540 + 0x8C * i (actor or 0, then a world position), "still flying" bytes +0x1A690 + 0x3F8 * i, gadget
// +0x1A538 (hunter at +0x428). Only the machine that owns the ghost (the host) pulls it. Every change is
// logged, and while contracting the ghost's position twice a second.
//
// Thief relics (CStealableObject; Twisted Stacks Thief, 2026-12-26: "the candelabras do not drop the relic"): state
// +0x5CC (1 safe, 2 dropped, 3 held, 4 stolen for good), holder +0x560; sub_82310F38 = its step, on every machine.
// Logged on every change and, while held, 4 times a second with the holder's hit points (+0x90E4) and place and how
// many beam hits of whose hunter this machine counted on it. A crawler (CScuttler) dies only where it is owned.
// A hunter or ghost with +4 == 0 is owned by this machine ("own"), otherwise it is a copy.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"
#include "gbmp_shotaim.h"

#include <windows.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <map>
#include <unordered_map>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

namespace gbmp::hitlog {
namespace {

using rex::u32;
using rex::u8;

bool On() {
  static const bool on = gbmp::Settings().hit_log.Get();
  return on;
}
double Now() { return static_cast<double>(GetTickCount64()) / 1000.0; }
u32 Rd32(const u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}
float RdF(const u8* base, u32 a) { return std::bit_cast<float>(Rd32(base, a)); }
bool Obj(u32 a) { return a >= 0x40000000 && (a < 0x80000000 || a >= 0xA0000000); }  // (hunters, ghosts: 0xE.. / 0xF..)

std::string Name(const u8* base, u32 actor) {
  if (!Obj(actor)) return "-";
  const char* n = reinterpret_cast<const char*>(base + actor + 0x4C);
  return std::format("{:08X} '{}' {}", actor, std::string(n, strnlen(n, 31)), Rd32(base, actor + 4) ? "copy" : "own");
}
std::string Pos(const u8* base, u32 a) {
  return std::format("({:.1f} {:.1f} {:.1f})", RdF(base, a), RdF(base, a + 4), RdF(base, a + 8));
}

bool IsGhost(u32 a) {
  const std::vector<u32> g = gbmp::shotaim::Ghosts();
  return std::find(g.begin(), g.end(), a) != g.end();
}

struct TetherSeen {
  u32 state = 0, end[2]{}, fly[2]{};
  bool set[2]{};
  double next_pos = 0;
};
std::unordered_map<u32, TetherSeen> g_tethers;

TetherSeen ReadTether(const u8* base, u32 t) {
  TetherSeen s;
  s.state = Rd32(base, t + 0x1A518);
  for (u32 i = 0; i < 2; ++i) {
    const u32 e = t + 0x1A540 + 0x8C * i;
    s.end[i] = Rd32(base, e);
    s.set[i] = s.end[i] || RdF(base, e + 4) != 0 || RdF(base, e + 8) != 0 || RdF(base, e + 12) != 0;
    s.fly[i] = base[t + 0x1A690 + 0x3F8 * i];
  }
  return s;
}

std::string End(const u8* base, u32 t, const TetherSeen& s, u32 i) {
  if (!s.set[i]) return "none";
  const char* fly = s.fly[i] ? " FLYING" : "";
  if (!Obj(s.end[i])) return std::format("world {}{}", Pos(base, t + 0x1A544 + 0x8C * i), fly);
  const u32 a = s.end[i];
  // The fields sub_824462D0 checks for a character: stamina (+0x9BA4 > 0), +0x908C, list +0x2D4.
  std::string extra;
  if (IsGhost(a))
    extra = std::format(" tetherable {:.2f} f908C {:X} n2D4 {} tethers {}", RdF(base, a + 0x9BA4),
                        Rd32(base, a + 0x908C), static_cast<int>(Rd32(base, a + 0x2D4)),
                        static_cast<int>(Rd32(base, a + 0x320)));
  return std::format("{} at {}{}{}", Name(base, a), Pos(base, a + 120), extra, fly);
}

void LogTether(const u8* base, u32 t, const char* why) {
  const TetherSeen s = ReadTether(base, t);
  const u32 gadget = Rd32(base, t + 0x1A538);
  const u32 hunter = Obj(gadget) ? Rd32(base, gadget + 0x428) : 0;
  REXLOG_INFO("gbmp-hit: tether {:08X} {} state {} time left {:.2f} hunter {} | A {} | B {}", t, why, s.state,
              RdF(base, t + 0x1A51C), Name(base, hunter), End(base, t, s, 0), End(base, t, s, 1));
}

void CheckTether(const u8* base, u32 t) {
  if (!Obj(t)) return;
  TetherSeen s = ReadTether(base, t);
  auto it = g_tethers.find(t);
  if (it == g_tethers.end()) {
    if (s.state == 0) return;
    it = g_tethers.emplace(t, TetherSeen{}).first;
  }
  TetherSeen& old = it->second;
  const bool changed = s.state != old.state || std::memcmp(s.end, old.end, sizeof(s.end)) ||
                       std::memcmp(s.fly, old.fly, sizeof(s.fly)) || std::memcmp(s.set, old.set, sizeof(s.set));
  const double now = Now();
  s.next_pos = old.next_pos;
  if (changed) {
    LogTether(base, t, "change");
    s.next_pos = now + 0.5;
  } else if (s.state != 0 && now >= s.next_pos) {
    LogTether(base, t, "still");
    s.next_pos = now + 0.5;
  }
  old = s;
}

void LogShot(const u8* base, const char* kind, u32 beam, const float* sent, const float* dir, u32 mode, double result) {
  const u32 hunter = Rd32(base, beam + 0x94);
  float o[3], len = 0;
  for (u32 c = 0; c < 3; ++c) o[c] = RdF(base, beam + 0xD0 + 4 * c), len += dir[c] * dir[c];
  len = std::sqrt(len);
  std::string near_text;
  if (len > 0.001f) {
    struct Near {
      float miss, along;
      u32 a;
    };
    std::vector<Near> list;
    for (u32 a : gbmp::shotaim::Ghosts()) {
      float d[3], along = 0, d2 = 0;
      for (u32 c = 0; c < 3; ++c) {
        d[c] = RdF(base, a + 120 + 4 * c) - o[c];
        along += d[c] * dir[c] / len;
        d2 += d[c] * d[c];
      }
      if (along > 0) list.push_back({std::sqrt(std::max(0.0f, d2 - along * along)), along, a});
    }
    std::sort(list.begin(), list.end(), [](const Near& x, const Near& y) { return x.miss < y.miss; });
    for (size_t i = 0; i < list.size() && i < 2; ++i)
      near_text += std::format(" | {} {:.2f} off the ray at {:.1f}", Name(base, list[i].a), list[i].miss, list[i].along);
  }
  REXLOG_INFO("gbmp-hit: shot {} by {} mode {} {} from ({:.1f} {:.1f} {:.1f}) dir ({:.3f} {:.3f} {:.3f}){}", kind,
              Name(base, hunter), mode, result < 0 ? "REFUSED" : "fired", o[0], o[1], o[2], sent[0], sent[1], sent[2],
              near_text);
}

// Every 15 s: how often each hook ran, so that a silent log can be told from "nothing happened".
std::map<std::tuple<u32, u32, std::string>, std::pair<u32, double>> g_hurts;
u32 g_runs[3]{};  // tether steps, shots, getHurt of ghosts (any weapon)
void Alive() {
  static double next = 0;
  const double now = Now();
  if (now < next) return;
  next = now + 15.0;
  REXLOG_INFO("gbmp-hit: alive: tether steps {}, shots {}, ghost hits of any kind {}, ghosts in sight {}", g_runs[0],
              g_runs[1], g_runs[2], gbmp::shotaim::Ghosts().size());
  // every weapon's hits, by the damage info's type (+0x0C) / kind (+0x04) and whose hunter fired
  for (const auto& [key, v] : g_hurts)
    REXLOG_INFO("gbmp-hit: total hits type {:X} kind {:X} by {}: {} strength {:.1f}", std::get<0>(key),
                std::get<1>(key), std::get<2>(key), v.first, v.second);
}

void Shot(const char* kind, PPCContext& ctx, u8* base, void (*original)(PPCContext&, u8*)) {
  const u32 beam = ctx.r3.u32, d = ctx.r4.u32;
  u8 sent[12];
  std::memcpy(sent, base + d, sizeof(sent));  // the direction as sent: the key to compare host and client logs
  const float dir[3] = {RdF(base, d), RdF(base, d + 4), RdF(base, d + 8)};
  const bool turned = gbmp::shotaim::ReAim(ctx, base, kind);
  const float fired[3] = {RdF(base, d), RdF(base, d + 4), RdF(base, d + 8)};
  const u32 mode = On() ? Rd32(base, beam + 0x9C) : 0;
  original(ctx, base);
  if (turned) std::memcpy(base + d, sent, sizeof(sent));
  if (!On()) return;
  ++g_runs[1];
  if (Obj(beam)) LogShot(base, kind, beam, dir, fired, mode, ctx.f1.f64);
}

void Hurt(PPCContext& ctx, const u8* base) {
  if (!On()) return;
  ++g_runs[2];
  const u32 actor = ctx.r3.u32, info = ctx.r4.u32;
  if (!Obj(actor) || info < 0x10000) return;
  const u32 weapon = Rd32(base, info + 0x0C), attacker = Rd32(base, info + 0x28);
  auto& total = g_hurts[{weapon, Rd32(base, info + 4), Obj(attacker) ? (Rd32(base, attacker + 4) ? "copy" : "own") : "-"}];
  ++total.first;
  total.second += RdF(base, info + 0x10);
  if (weapon != 8 && weapon != 0x10 && weapon != 0x11 && weapon != 0x18) return;
  REXLOG_INFO("gbmp-hit: HIT {} {} strength {:.1f} by {}", weapon == 8 ? "shotgun" : weapon == 0x10 ? "railgun" : weapon == 0x11 ? "ball" : "dart", Name(base, actor),
              RdF(base, info + 0x10), Name(base, Rd32(base, info + 0x28)));
}

// Hits on crawlers since the last line about them, by whose hunter: [0] own, [1] copy (count, strength).
struct CrawlerHits {
  u32 n[2]{};
  double strength[2]{};
  double next = 0;
};
std::unordered_map<u32, CrawlerHits> g_crawlers;

std::string TakeHits(u32 actor) {
  CrawlerHits& h = g_crawlers[actor];
  std::string s = std::format("hits by own {} ({:.1f}) by copy {} ({:.1f})", h.n[0], h.strength[0], h.n[1], h.strength[1]);
  for (u32 i = 0; i < 2; ++i) h.n[i] = 0, h.strength[i] = 0;
  return s;
}
std::string Holder(const u8* base, u32 a) {
  if (!Obj(a)) return "nobody";
  return std::format("{} hp {:.1f}/{:.0f} at {} relic {:08X}", Name(base, a), RdF(base, a + 0x90E4),
                     RdF(base, a + 0x90E8), Pos(base, a + 120), Rd32(base, a + 0x9CCC));
}

void CrawlerHurt(PPCContext& ctx, u8* base) {
  const u32 actor = ctx.r3.u32, info = ctx.r4.u32;
  if (!On() || !Obj(actor) || info < 0x10000) return __imp__sub_822F1440(ctx, base);
  Hurt(ctx, base);
  const u32 attacker = Rd32(base, info + 0x28), kind = Rd32(base, info + 4), type = Rd32(base, info + 0x0C);
  const float before = RdF(base, actor + 0x90E4);
  __imp__sub_822F1440(ctx, base);
  const float after = RdF(base, actor + 0x90E4), strength = RdF(base, info + 0x10) + RdF(base, info + 0x14);
  const u32 side = Obj(attacker) && Rd32(base, attacker + 4) ? 1 : 0;
  CrawlerHits& h = g_crawlers[actor];
  ++h.n[side], h.strength[side] += strength;
  const double now = Now();
  if (now >= h.next || (before > 0 && after <= 0)) {
    h.next = now + 0.25;
    REXLOG_INFO("gbmp-relic: crawler {} hurt {:.1f} -> {:.1f} type {:X} kind {:X} by {} returned {} | {}",
                Holder(base, actor), before, after, type, kind, Name(base, attacker), ctx.r3.u32 & 0xFF, TakeHits(actor));
  }
}

struct RelicSeen {
  u32 state = ~0u, holder = 0;
  double next = 0;
};
void CheckRelic(const u8* base, u32 r, const char* why) {
  static std::unordered_map<u32, RelicSeen> relics;
  if (!On() || !Obj(r)) return;
  RelicSeen& o = relics[r];
  const u32 state = Rd32(base, r + 0x5CC), holder = Rd32(base, r + 0x560);
  const double now = Now();
  const bool changed = state != o.state || holder != o.holder;
  if (!changed && !(Obj(holder) && now >= o.next)) return;
  REXLOG_INFO("gbmp-relic: relic {} {} state {} at {} held by {}{}{}", Name(base, r), changed ? why : "still", state,
              Pos(base, r + 120), Holder(base, holder), Obj(holder) ? " | " : "", Obj(holder) ? TakeHits(holder) : "");
  if (changed && Obj(o.holder) && o.holder != holder)
    REXLOG_INFO("gbmp-relic: relic {:08X} was held by {}", r, Holder(base, o.holder));
  o = {state, holder, now + 0.25};
}

}  // namespace

}  // namespace gbmp::hitlog

using namespace gbmp::hitlog;

REX_HOOK_RAW(sub_82429D08) { Shot("shotgun", ctx, base, __imp__sub_82429D08); }
REX_HOOK_RAW(sub_82427128) { Shot("railgun", ctx, base, __imp__sub_82427128); }
REX_HOOK_RAW(sub_82427568) { Shot("ball", ctx, base, __imp__sub_82427568); }

REX_HOOK_RAW(sub_824462D0) {
  const u32 tether = ctx.r3.u32;
  gbmp::shotaim::TickTether(ctx, base, tether);
  if (On()) ++g_runs[0], Alive(), CheckTether(base, tether);  // what the messages of this frame changed
  __imp__sub_824462D0(ctx, base);
  if (On()) CheckTether(base, tether);  // what the tether's own step changed
}

// netNotifyTetherHitActor applied to a copy's tether (r3 tether, r4 actor, r5 end).
REX_HOOK_RAW(sub_824418C0) {
  const u32 tether = ctx.r3.u32, actor = ctx.r4.u32, end = ctx.r5.u32;
  if (On()) REXLOG_INFO("gbmp-hit: tether {:08X} message: end {} is on {}", tether, end ? "B" : "A", Name(base, actor));
  __imp__sub_824418C0(ctx, base);
}

// A tether is taken away (r3 tether): while it pulls, by what (the guest call chain) and where its ends are.
REX_HOOK_RAW(sub_82442878) {
  const u32 tether = ctx.r3.u32;
  if (On() && Obj(tether) && Rd32(base, tether + 0x1A518) == 3) {
    std::string chain = std::format("{:08X}", static_cast<u32>(ctx.lr));
    u32 sp = ctx.r1.u32;
    for (int i = 0; i < 9; ++i) {  // back chain at 0(sp), saved LR at -8 of the frame above
      const u32 up = Rd32(base, sp);
      if (up <= sp || up - sp > 0x10000) break;
      chain += std::format(" {:08X}", Rd32(base, up - 8));
      sp = up;
    }
    LogTether(base, tether, "PULL ENDS");
    REXLOG_INFO("gbmp-hit: tether {:08X} ended by {}", tether, chain);
  }
  gbmp::shotaim::ForgetTether(tether);
  __imp__sub_82442878(ctx, base);
}

// getHurt of the ghost classes (CActor vtable +0xB0).
REX_HOOK_RAW(sub_8221E208) { Hurt(ctx, base); __imp__sub_8221E208(ctx, base); }
REX_HOOK_RAW(sub_821B0E00) { Hurt(ctx, base); __imp__sub_821B0E00(ctx, base); }
REX_HOOK_RAW(sub_821B7EA0) { Hurt(ctx, base); __imp__sub_821B7EA0(ctx, base); }
REX_HOOK_RAW(sub_8222B1B0) { Hurt(ctx, base); __imp__sub_8222B1B0(ctx, base); }
REX_HOOK_RAW(sub_822F1440) { CrawlerHurt(ctx, base); }
REX_HOOK_RAW(sub_822F6DC8) { Hurt(ctx, base); __imp__sub_822F6DC8(ctx, base); }  // Slimer
REX_HOOK_RAW(sub_822C4050) { Hurt(ctx, base); __imp__sub_822C4050(ctx, base); }
REX_HOOK_RAW(sub_822ADFB8) { Hurt(ctx, base); __imp__sub_822ADFB8(ctx, base); }

// Thief relics: the step (r3 relic), taking (r3 relic, r4 thief), letting go (r3 relic, r4 = stolen for good).
REX_HOOK_RAW(sub_82310F38) {
  const u32 relic = ctx.r3.u32;
  __imp__sub_82310F38(ctx, base);
  CheckRelic(base, relic, "change");
}
REX_HOOK_RAW(sub_82310E60) {
  const u32 relic = ctx.r3.u32, stolen = ctx.r4.u32 & 0xFF, lr = static_cast<u32>(ctx.lr);
  if (On())
    REXLOG_INFO("gbmp-relic: relic {} let go, stolen {} (from {:08X}), was held by {}", Name(base, relic), stolen, lr,
                Obj(relic) ? Holder(base, Rd32(base, relic + 0x560)) : "?");
  __imp__sub_82310E60(ctx, base);
  CheckRelic(base, relic, "let go");
}
// A crawler falls to pieces (r3).
REX_HOOK_RAW(sub_822F0A50) {
  if (On()) REXLOG_INFO("gbmp-relic: crawler {} SHATTERS", Holder(base, ctx.r3.u32));
  __imp__sub_822F0A50(ctx, base);
}
