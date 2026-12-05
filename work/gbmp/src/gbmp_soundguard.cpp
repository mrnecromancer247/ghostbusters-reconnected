// gbmp - guard for a sound the host asks a client to play that the client's sound engine cannot find.
//
// DOGameRules::PlaySfx (Net-Z RMC method at protocol +64, sub_8276B288) carries an index into the game's
// sound list (sub_82208DD0); sub_827769C8 starts that sound (sub_82403640 -> HSound start sub_8268ED38 ->
// sound engine sub_827143B0 ... sub_827B3500). sub_8287C270 then, under the engine's lock ([[r3+48]+44]
// vtable +8 / +20), looks up the entry whose key ([entry]+0) equals key = r4 + 4 (r4 0: the engine's current
// one, [[[r3+48]+584]] when [r3+72] != 0) in its list at [r3+32] (node: +0 entry, +4 next) and reads
// [found+4] with no check: an entry that is not there reads guest address 4. A client crashed so on
// 2026-12-05 (v1.0.8, owner as a client, mid-match).
//
// The hook repeats the walk (reads only) before the call; when the original would read through a null
// pointer, the call is skipped (it returns 0 in all cases; nothing is locked yet) and a gbmp-guard line is
// logged with the last PlaySfx index.

#include "generated/default/gbmp_funcs.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <atomic>
#include <cstring>

namespace {

using rex::u32;
using rex::u8;

u32 Rd32(const u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}

constexpr u32 kNull = 0x10000;  // guest addresses below this are never valid
std::atomic<u32> g_last_sfx{0xFFFFFFFF};
std::atomic<u32> g_skipped{0};

// True when sub_8287C270 would find its entry (and so not read through a null pointer).
bool WouldFind(const u8* base, u32 self, u32 r4) {
  if (self < kNull) return false;
  u32 key_base = r4;
  if (r4 == 0 && Rd32(base, self + 72) != 0) {
    const u32 engine = Rd32(base, self + 48);
    if (engine < kNull) return false;
    const u32 current = Rd32(base, engine + 584);
    if (current < kNull) return false;
    key_base = Rd32(base, current);
  }
  const u32 key = key_base + 4;
  int guard = 0;
  for (u32 node = Rd32(base, self + 32); node != 0 && ++guard < 100000;) {
    if (node < kNull) return false;
    const u32 entry = Rd32(base, node + 0);
    if (entry < kNull) return false;  // the original reads [entry]
    if (Rd32(base, entry) == key) return true;
    node = Rd32(base, node + 4);
  }
  return false;
}

}  // namespace

// DOGameRules PlaySfx on a client (r4 = sound index): remembered for the guard's log line.
REX_HOOK_RAW(sub_827769C8) {
  g_last_sfx.store(ctx.r4.u32, std::memory_order_relaxed);
  __imp__sub_827769C8(ctx, base);
  g_last_sfx.store(0xFFFFFFFF, std::memory_order_relaxed);
}

REX_HOOK_RAW(sub_8287C270) {
  if (!WouldFind(base, ctx.r3.u32, ctx.r4.u32)) {
    const u32 n = ++g_skipped;
    if (n <= 20 || n % 100 == 0)
      REXLOG_WARN("gbmp-guard: sound engine entry not found (self {:08X}, r4 {:08X}, from {:08X}, PlaySfx index {}) - "
                  "skipped ({} so far)",
                  ctx.r3.u32, ctx.r4.u32, static_cast<u32>(ctx.lr),
                  static_cast<int32_t>(g_last_sfx.load(std::memory_order_relaxed)), n);
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_8287C270(ctx, base);
}
