// gbmp_discerror.cpp - Who stops the game with the "disc read error" screen.
//
// Clients end on a black screen when the host leaves a Protection match (2026-12-13): the title shows
// "Disconnected / Unable to load map", then the loop sub_82797548 sees the byte [0x847B2E2D] set and calls
// sub_824BF1B8, which calls XamShowDirtyDiscErrorUI (the SDK never returns from it). The byte is set in
// sub_826F5DA8 (when [0x845DDD9C] != 0). Trace: each call of sub_826F5DA8 and of the wrapper is logged with
// its guest call chain (saved LR at -8 of each frame along the back chain at [r1]).
#include "generated/default/gbmp_funcs.h"

#include <cstring>
#include <string>
#include <format>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

namespace {

using rex::u32;
using rex::u8;

u32 Be32(u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}

bool Guest(u32 a) { return a >= 0x10000 && a < 0xE0000000u; }

std::string CallChain(PPCContext& ctx, u8* base) {
  std::string out = std::format("{:08X}", static_cast<u32>(ctx.lr));
  u32 frame = ctx.r1.u32;
  for (int i = 0; i < 12 && Guest(frame); ++i) {
    const u32 next = Be32(base, frame);
    if (!Guest(next) || next <= frame) break;
    const u32 lr = Be32(base, next - 8);
    out += std::format(" < {:08X}", lr);
    frame = next;
  }
  return out;
}

}  // namespace

REX_HOOK_RAW(sub_826F5DA8) {
  const u32 trigger = Be32(base, 0x845DDD9C);
  const u8 before = base[0x847B2E2D];
  REXLOG_WARN("gbmp-discerror: sub_826F5DA8 [845DDD9C]={:08X} [8436B678]={} flag {} r3={:08X} chain {}", trigger,
              base[0x8436B678], before, ctx.r3.u32, CallChain(ctx, base));
  __imp__sub_826F5DA8(ctx, base);
  if (base[0x847B2E2D] != before) REXLOG_WARN("gbmp-discerror: flag [847B2E2D] {} -> {}", before, base[0x847B2E2D]);
}

REX_HOOK_RAW(sub_824BF1B8) {
  REXLOG_WARN("gbmp-discerror: disc error screen requested, [847B37BC]={:08X} chain {}", Be32(base, 0x847B37BC),
              CallChain(ctx, base));
  __imp__sub_824BF1B8(ctx, base);
}
