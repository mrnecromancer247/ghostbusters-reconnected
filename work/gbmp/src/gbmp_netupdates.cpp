// gbmp - diagnostics (gbmp.net_update_log): how often Net-Z sends and receives UPDATE messages per
// duplicated object and dataset (remote ghosts move in steps on a client: reports/remote_turn.md).
//  - send: sub_825366E8 (r4 = the duplicated object, r6 = dataset index) builds the UPDATE message
//    (sub_824F6BE8 creates message type 2); called by the dataset update sub_825378D0;
//  - receive: sub_824D4A78 (r4 -> object handle u32, r5 = dataset index), called by the UPDATE
//    handler sub_824F6C38 (message type 2 in the dispatcher sub_824FAA88's jump table).
// Every 5 s: per direction, the number of objects updated and, for the most updated ones, updates per
// second and the median / maximum interval. Changes nothing.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"
#include "nr/nr.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace gbmp::netupdates {
namespace {

using rex::u32;
using rex::u8;

struct Track {
  std::vector<double> times;
};

std::mutex g_mutex;
std::map<std::pair<u32, u32>, Track> g_sent, g_received;  // (object, dataset)
std::map<std::pair<u32, u32>, u32> g_requests;  // (return address, object) -> calls of the dataset update
double g_window = 0;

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
  static const bool on = Settings().net_update_log.Get();
  return on;
}

std::string Summary(std::map<std::pair<u32, u32>, Track>& m, double secs) {
  std::vector<std::pair<size_t, std::pair<u32, u32>>> order;
  size_t total = 0;
  std::map<u32, size_t> per_dataset;
  for (auto& [k, t] : m) {
    order.push_back({t.times.size(), k});
    total += t.times.size();
    per_dataset[k.second] += t.times.size();
  }
  std::sort(order.rbegin(), order.rend());
  std::string out = std::format("{} objects, {:.1f} updates/s (", m.size(), total / secs);
  for (auto& [d, n] : per_dataset) out += std::format("ds{} {:.1f}/s ", d, n / secs);
  out += ")";
  for (size_t i = 0; i < order.size() && i < 6; ++i) {
    auto& t = m[order[i].second].times;
    std::vector<double> gaps;
    for (size_t j = 1; j < t.size(); ++j) gaps.push_back((t[j] - t[j - 1]) * 1000.0);
    std::sort(gaps.begin(), gaps.end());
    const double med = gaps.empty() ? 0 : gaps[gaps.size() / 2], mx = gaps.empty() ? 0 : gaps.back();
    out += std::format("; {:08X}/ds{} {:.1f}/s med {:.0f} max {:.0f} ms", order[i].second.first, order[i].second.second,
                       t.size() / secs, med, mx);
  }
  return out;
}

void Note(std::map<std::pair<u32, u32>, Track>& m, u32 object, u32 dataset) {
  const double now = Now();
  std::lock_guard lock(g_mutex);
  if (g_window == 0) g_window = now;
  m[{object, dataset}].times.push_back(now);
  if (now - g_window >= 5.0) {
    const double secs = now - g_window;
    if (!g_sent.empty()) REXLOG_INFO("gbmp-netupd: sent {}", Summary(g_sent, secs));
    if (!g_received.empty()) REXLOG_INFO("gbmp-netupd: received {}", Summary(g_received, secs));
    if (!g_requests.empty()) {
      std::string r;
      for (auto& [k, n] : g_requests) r += std::format(" {:08X}<-{:08X}:{:.1f}/s", k.second, k.first, n / secs);
      REXLOG_INFO("gbmp-netupd: dataset update requests (object<-return address):{}", r);
    }
    g_requests.clear();
    g_sent.clear();
    g_received.clear();
    g_window = now;
  }
}

u32 Rd32(const u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}

void NoteRequest(u32 lr, u32 object) {
  std::lock_guard lock(g_mutex);
  ++g_requests[{lr, object}];
}

}  // namespace
}  // namespace gbmp::netupdates

using namespace gbmp::netupdates;

// UPDATE message built for (object r4, dataset r6).
REX_HOOK_RAW(sub_825366E8) {
  if (Enabled()) Note(g_sent, ctx.r4.u32, ctx.r6.u32 & 0xFF);
  __imp__sub_825366E8(ctx, base);
}

// UPDATE received for (handle [r4], dataset r5).
REX_HOOK_RAW(sub_824D4A78) {
  if (Enabled() && ctx.r4.u32) Note(g_received, Rd32(base, ctx.r4.u32), ctx.r5.u32 & 0xFF);
  __imp__sub_824D4A78(ctx, base);
}

// The dataset update (calls the UPDATE send): who asks for it (return address) and for which object.
REX_HOOK_RAW(sub_825378D0) {
  if (Enabled()) NoteRequest(static_cast<u32>(ctx.lr), ctx.r3.u32);
  __imp__sub_825378D0(ctx, base);
}

// DOEntity's dataset update (Net-Z generated: datasets 1-3 in turn); reached through the thunk
// sub_8261C370 (a plain branch), so the return address is the game's code that asks for it.
REX_HOOK_RAW(sub_8261C1A0) {
  if (Enabled()) NoteRequest(static_cast<u32>(ctx.lr), 0xE0000000u | (ctx.r3.u32 & 0x0FFFFFFF));
  __imp__sub_8261C1A0(ctx, base);
}

// Net-Z's update of a whole duplicated object (calls sub_8261C1A0): who asks for it.
REX_HOOK_RAW(sub_824D06B0) {
  if (Enabled()) NoteRequest(static_cast<u32>(ctx.lr), 0xD0000000u | (ctx.r3.u32 & 0x0FFFFFFF));
  __imp__sub_824D06B0(ctx, base);
}

// A network property's send policy (descriptor r3: callback +12, float parameter +44, int parameter +48;
// called with the time in f1): per descriptor, how often it is asked and says "send".
namespace gbmp::netupdates {
namespace {
struct Policy {
  u32 callback = 0, param_int = 0;
  float param = 0;
  u32 asked = 0, yes = 0;
};
std::map<u32, Policy> g_policies;
double g_policy_window = 0;
float RdFloat(const u8* base, u32 a) {
  const u32 v = Rd32(base, a);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
}  // namespace
}  // namespace gbmp::netupdates

REX_HOOK_RAW(sub_8261C558) {
  const u32 desc = ctx.r3.u32;
  __imp__sub_8261C558(ctx, base);
  if (!Enabled()) return;
  const double now = Now();
  std::lock_guard lock(g_mutex);
  Policy& p = g_policies[desc];
  p.callback = Rd32(base, desc + 12);
  p.param = RdFloat(base, desc + 44);
  p.param_int = Rd32(base, desc + 48);
  ++p.asked;
  if (ctx.r3.u32 & 0xFF) ++p.yes;
  if (g_policy_window == 0) g_policy_window = now;
  if (now - g_policy_window >= 5.0) {
    const double secs = now - g_policy_window;
    std::string out;
    for (auto& [d, q] : g_policies)
      out += std::format(" [{:08X} cb {:08X} p {:.3f} i {} asked {:.1f}/s send {:.1f}/s]", d, q.callback, q.param,
                         q.param_int, q.asked / secs, q.yes / secs);
    REXLOG_INFO("gbmp-netupd: send policies:{}", out);
    g_policies.clear();
    g_policy_window = now;
  }
}

// Crash guard: the network apply of a physics object's position / velocity / rotation (r3 = the object,
// r4 / r5 / r6 = the values; called on the Net-Z update path sub_82619F10 -> sub_822906A8) reads the
// object's body [obj+0x428] and then [body+4] (0x82290210, lwz r11,1064(r31)): a client crashed there
// once with the body null (reports/step5_net.md, first 4-player attempt, likely while the session's
// players saw each other differently). The calls before that read do not set +0x428. With no body the
// update is skipped (the next one, a few frames later, applies), logged the first time per object and
// then every 100th time.
REX_HOOK_RAW(sub_82290188) {
  const rex::u32 object = ctx.r3.u32;
  if (object && _byteswap_ulong(*reinterpret_cast<const rex::u32*>(base + object + 0x428)) == 0) {
    static std::mutex mutex;
    static std::map<rex::u32, rex::u32> skipped;  // object -> skipped updates
    std::lock_guard lock(mutex);
    const rex::u32 n = ++skipped[object];
    if (n == 1 || n % 100 == 0)
      REXLOG_WARN("gbmp-guard: network update of object {:08X} without a body (+0x428 = 0) skipped ({} so far, "
                  "from {:08X})",
                  object, n, static_cast<rex::u32>(ctx.lr));
    return;
  }
  __imp__sub_82290188(ctx, base);
}

// Guard: the local player's slot in the session's player table (sub_8261D048: the 4 slots of 36 bytes at
// +16, matched against the local station id from sub_8261C9E0; 0 when the local station is not there).
// Four of its five callers check for 0; the multiplayer bookkeeping in sub_823B6700 (CCharacter) reads
// [slot+28] right after the call (return address 0x823B6770) without a check: a client crashed there on
// 2026-12-05 (owner, v1.0.8, a match with a degraded link: 5-8 packets a second from the host). For that
// call only, a missing slot is answered with a zeroed dummy slot: [+28] = 0 < 2 takes the function's own
// early exit, the same as when fewer than two players are counted.
REX_HOOK_RAW(sub_8261D048) {
  const rex::u32 lr = static_cast<rex::u32>(ctx.lr);
  __imp__sub_8261D048(ctx, base);
  if (ctx.r3.u32 != 0 || lr != 0x823B6770) return;
  static const rex::u32 dummy = gbmp::nr::AllocGuestSystem(64);  // zeroed, never written by the game
  if (!dummy) return;
  static std::atomic<rex::u32> count{0};
  const rex::u32 n = ++count;
  if (n <= 10 || n % 100 == 0)
    REXLOG_WARN("gbmp-guard: local player not in the session's player table (sub_823B6700) - skipped ({} so far)", n);
  ctx.r3.u64 = dummy;
}

// Guard: damage to a physics object (sub_822D2C28, CPhysicsObject; r3 object, r4 damage info) reads the
// object's definition [obj+1008] (+116 and more) without a check. A client crashed there on 2026-12-05
// (friend's log, v1.0.8, read of guest 0x74) while applying a network update from the host (Net-Z
// sub_82619F10 -> sub_82628D88): the object had no definition on that client (not set up yet or being torn
// down). Without one the call returns 0 at once, as the function's own early exit (0x822D2E3C) does.
REX_HOOK_RAW(sub_822D2C28) {
  const rex::u32 object = ctx.r3.u32;
  if (object >= 0x10000 && _byteswap_ulong(*reinterpret_cast<const rex::u32*>(base + object + 1008)) == 0) {
    static std::atomic<rex::u32> count{0};
    const rex::u32 n = ++count;
    if (n <= 10 || n % 100 == 0)
      REXLOG_WARN("gbmp-guard: damage to physics object {:08X} without a definition (+1008 = 0) skipped ({} so far, "
                  "from {:08X})",
                  object, n, static_cast<rex::u32>(ctx.lr));
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_822D2C28(ctx, base);
}
