// gbmp - host memcpy / memmove / memset for the game's CRT routines (idea: himdo/fable-2-recomp 020607d6).
//
// The game's CRT copy routines are called from everywhere. Recompiled, they move 1-8 bytes per guest
// instruction, and since 0019 (relaxed memory access) their call-free loops keep volatile accesses, so
// clang cannot vectorize them. Here each call becomes one host memcpy / memmove / memset on guest RAM.
//
//   sub_827E7850  memcpy(r3 dst, r4 src, r5 n) -> r3 = dst. Saves dst with `std r3,-8(r1)` and reloads
//                 it at the end; copies forward (byte head to align dst, 8-byte / 128-byte blocks, word or
//                 byte-assembled words when src is misaligned, byte tail).
//   sub_827E7D80  memmove: `cmpw r3,r4` (signed); equal -> return; dst < src -> `b memcpy`; otherwise a
//                 backward copy. r3 = dst at the end on every path.
//   sub_827E7E40  memset(r3 dst, r4 value, r5 n): byte head with the low byte of r4, then a word built by
//                 two rlwimi (byte 1 = byte 0, then high half = low half: always four copies of the low
//                 byte), byte tail. r3 untouched.
//
// Same result as the guest code:
// - Guest memory is one flat host block when REX_PHYSICAL_OFFSET_IN_CODE is 0 (our build: the generated
//   code itself addresses base + ea for every access); otherwise a range touching 0xE0000000+ runs the
//   original. A range wrapping past 4 GB runs the original.
// - memcpy with overlap: forward copy with dst < src gives exactly memmove's result (every source byte is
//   read before a store can reach it); dst > src overlapping runs the original (its result depends on the
//   block sizes).
// - memmove: the guest version is a correct memmove except for its signed compare; a pair whose signed and
//   unsigned order differ (one address >= 0x80000000, one below) cannot overlap unless the ranges straddle
//   0x80000000, and those run the original.
// - Only volatile registers (r4-r12, ctr, cr, xer) differ afterwards; callers of these hand-written CRT
//   routines cannot rely on them.
//
// gbmp.native_memory (default on, startup only) switches it off for A/B comparison.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <cstdint>
#include <cstring>

#include <rex/ppc/hook.h>

namespace {

bool Enabled() {
  static const bool on = gbmp::Settings().native_memory.Get();
  return on;
}

// [a, a + n) is one contiguous host block in the same addressing the generated code uses.
inline bool Flat(uint32_t a, uint32_t n) {
  const uint64_t end = uint64_t(a) + n;
  if (end > 0x100000000ull) return false;
#if defined(REX_PHYSICAL_OFFSET_IN_CODE) && REX_PHYSICAL_OFFSET_IN_CODE
  if (end > 0xE0000000ull) return false;
#endif
  return true;
}

inline void StoreDstOnStack(PPCContext& ctx, uint8_t* base) {  // std r3,-8(r1)
  const uint64_t v = __builtin_bswap64(ctx.r3.u64);
  std::memcpy(base + static_cast<uint32_t>(ctx.r1.u32 - 8), &v, 8);
}

}  // namespace

REX_HOOK_RAW(sub_827E7850) {
  const uint32_t d = ctx.r3.u32, s = ctx.r4.u32, n = ctx.r5.u32;
  if (!Enabled() || !Flat(d, n) || !Flat(s, n) || (d > s && uint64_t(s) + n > d)) {
    __imp__sub_827E7850(ctx, base);
    return;
  }
  StoreDstOnStack(ctx, base);
  if (n) std::memmove(base + d, base + s, n);  // memmove: overlap with d < s (see above)
  ctx.r3.u64 = d;
}

REX_HOOK_RAW(sub_827E7D80) {
  const uint32_t d = ctx.r3.u32, s = ctx.r4.u32, n = ctx.r5.u32;
  if (!Enabled() || !Flat(d, n) || !Flat(s, n)) {
    __imp__sub_827E7D80(ctx, base);
    return;
  }
  if (static_cast<int32_t>(d) < static_cast<int32_t>(s)) {
    sub_827E7850(ctx, base);  // the guest's `b memcpy`, through the hook above
    return;
  }
  if (d == s) return;
  // Signed and unsigned order differ only across 0x80000000; keep those pairs on the original.
  if ((d ^ s) & 0x80000000u) {
    __imp__sub_827E7D80(ctx, base);
    return;
  }
  if (n) std::memmove(base + d, base + s, n);
  ctx.r3.u64 = d;
}

REX_HOOK_RAW(sub_827E7E40) {
  const uint32_t d = ctx.r3.u32, n = ctx.r5.u32;
  if (!Enabled() || !Flat(d, n)) {
    __imp__sub_827E7E40(ctx, base);
    return;
  }
  if (n) std::memset(base + d, static_cast<int>(ctx.r4.u32 & 0xFF), n);
}
