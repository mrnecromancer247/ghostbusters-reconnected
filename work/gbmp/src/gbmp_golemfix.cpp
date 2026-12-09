// gbmp - KeyHead (Lost Island Survival) could not be targeted on a client.
//
// On a client the proton reticle did not turn red on KeyHead and its health ring did not show (the slime
// blower still showed it; the host had no problem). KeyHead is a golem: CBipedLarge (vtable 0x8200E290),
// Monster_Keyhead.cit, golem byte +0x2A14C set.
//
// Actor flags at +0x70, bits 0x04000000 and 0x02000000, are what the targeting checks read through the
// getters sub_82192508 (bit 0x04000000, CActor vtable slot 0x224) and sub_82192018 (bit 0x02000000).
// Ordinary monsters have them from the start. A golem gets them from its AI update, CBipedLarge vtable
// slot 0x440 (sub_821B9870, called from the character update sub_82200520 only when the character has a
// brain): golem byte +0x2A14C and active byte +0x9D94 set -> flags |= 0x06000000. Nothing clears them
// afterwards. A client runs no AI for the host's monsters, so its copy of KeyHead never got the bits and
// could not be targeted (a bug of the original; +0x9D94 itself does reach the client). Egyptian statues
// are not affected: their bits come with the activateStatue RPC (sub_821AF098).
// Found by comparing host / client memory of KeyHead (2026-12-09); setting the bits on the client made the
// reticle red and the ring visible.
//
// gbmp.golem_target_fix (default on): when one of the two getters returns false for a CBipedLarge whose
// golem and active bytes are set, the bits are set as the host's AI does, and true is returned. On the host
// the AI has already set them, so nothing changes there.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <cstring>
#include <string>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

namespace {

constexpr u32 kBipedLargeVtable = 0x8200E290;
constexpr u32 kGolemByte = 0x2A14C;
constexpr u32 kActiveByte = 0x9D94;
constexpr u32 kTargetBits = 0x06000000;

u32 Be32(const uint8_t* base, u32 at) {
  u32 v;
  std::memcpy(&v, base + at, 4);
  return _byteswap_ulong(v);
}

void Store32(uint8_t* base, u32 at, u32 value) {
  const u32 v = _byteswap_ulong(value);
  std::memcpy(base + at, &v, 4);
}

// Called after a getter returned false: true when the bits were missing on an active golem (now set).
bool FixGolem(uint8_t* base, u32 obj) {
  static const bool on = gbmp::Settings().golem_target_fix.Get();
  if (!on || obj < 0x40000000u) return false;
  if (Be32(base, obj) != kBipedLargeVtable) return false;
  if (!base[obj + kGolemByte] || !base[obj + kActiveByte]) return false;
  const u32 flags = Be32(base, obj + 0x70);
  if ((flags & kTargetBits) == kTargetBits) return false;
  Store32(base, obj + 0x70, flags | kTargetBits);
  const char* name = reinterpret_cast<const char*>(base + obj + 0x4C);
  REXLOG_INFO("gbmp-golem: {:08X} '{}' made targetable (flags {:08X} -> {:08X})", obj,
              std::string(name, strnlen(name, 31)), flags, flags | kTargetBits);
  return true;
}

}  // namespace

REX_HOOK_RAW(sub_82192508) {
  const u32 obj = ctx.r3.u32;
  __imp__sub_82192508(ctx, base);
  if (ctx.r3.u32 == 0 && FixGolem(base, obj)) ctx.r3.u64 = 1;
}

REX_HOOK_RAW(sub_82192018) {
  const u32 obj = ctx.r3.u32;
  __imp__sub_82192018(ctx, base);
  if (ctx.r3.u32 == 0 && FixGolem(base, obj)) ctx.r3.u64 = 1;
}
