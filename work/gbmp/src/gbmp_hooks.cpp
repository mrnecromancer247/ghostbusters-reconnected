// gbmp - ReXGlue Recompiled Project
//
// Project-level overrides of SDK exports. A strong definition of an `__imp__` export symbol here
// replaces the SDK body/stub (see SDK docs: codegen/hooks.md, kernel/xam/forward.h).

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <algorithm>
#include <cstring>
#include <string>

#include <rex/logging/log_category.h>
#include <rex/memory/mapped_ptr.h>
#include <rex/ppc/hook.h>

namespace gbmp {

using rex::u32;

constexpr u32 kTitleId = 0x494707F4;  // ghost_360_MP, from the XEX header

// XUSER_SIGNIN_STATE: 0 = not signed in, 1 = signed in locally, 2 = signed in to Xbox LIVE.
// SDK 0.11 always reports 1 (user_profile.h: GetSigninState() returns 1); the MP title then shows
// "You must sign in to Xbox LIVE to continue". Report LIVE for user 0 only.
constexpr u32 kSignedInToLive = 2;

u32 XamUserGetSigninState_hook(u32 user_index) {
  const u32 state = user_index == 0 ? kSignedInToLive : 0;
  REXLOG_DEBUG("gbmp: XamUserGetSigninState({}) -> {}", user_index, state);
  return state;
}

// XamUserCheckPrivilege(user_index, privilege, BOOL* result). SDK writes *result = 0 (no privilege,
// e.g. no multiplayer). Grant every privilege to user 0 / XUSER_INDEX_ANY (0xFF).
u32 XamUserCheckPrivilege_hook(u32 user_index, u32 privilege, ::MappedU32 result) {
  constexpr u32 kErrorSuccess = 0;
  constexpr u32 kErrorInvalidParameter = 0x57;
  constexpr u32 kErrorNoSuchUser = 0x525;
  if (user_index != 0xFF && user_index >= 4) {
    return kErrorInvalidParameter;
  }
  if (user_index != 0xFF && user_index != 0) {
    return kErrorNoSuchUser;
  }
  if (result) {
    *result = 1;
  }
  REXLOG_DEBUG("gbmp: XamUserCheckPrivilege({}, {}) -> 1", user_index, privilege);
  return kErrorSuccess;
}

// SDK: REX_EXPORT_STUB (r3 left as garbage). Returns the title ID of the logged-on title.
u32 XNetLogonGetTitleID_hook() {
  return kTitleId;
}

// ---- 5.0 profile identity (XUID / gamertag / membership tier) from gbmp.* settings ----

constexpr u32 kXSuccess = 0x00000000;        // X_E_SUCCESS
constexpr u32 kXInvalidArg = 0x80070057;     // X_E_INVALIDARG
constexpr u32 kXNoSuchUser = 0x80070525;     // X_E_NO_SUCH_USER
constexpr u32 kTierNone = 0;                 // xenia xam.h AccountSubscriptionTier
constexpr u32 kTierGold = 6;

void StoreU64(rex::u8* base, u32 addr, rex::u64 v) {
  v = _byteswap_uint64(v);
  std::memcpy(base + addr, &v, 8);
}

}  // namespace gbmp

REX_EXPORT(__imp__XamUserGetSigninState, gbmp::XamUserGetSigninState_hook)
REX_EXPORT(__imp__XamUserCheckPrivilege, gbmp::XamUserCheckPrivilege_hook)
REX_EXPORT(__imp__XNetLogonGetTitleID, gbmp::XNetLogonGetTitleID_hook)

// XamUserGetXUID(user_index, type_mask, XUID* xuid). SDK returns its fixed 0xB13EBABEBABEBABE.
REX_HOOK_RAW(__imp__XamUserGetXUID) {
  const u32 user = ctx.r3.u32, mask = ctx.r4.u32, out = ctx.r5.u32;
  u32 result;
  rex::u64 xuid = 0;
  if (!out) {
    result = gbmp::kXInvalidArg;
  } else if (user >= 4) {
    result = gbmp::kXInvalidArg;
  } else if (user != 0) {
    result = gbmp::kXNoSuchUser;
  } else {
    xuid = gbmp::UserXuid();
    result = gbmp::kXSuccess;
  }
  if (out) gbmp::StoreU64(base, out, xuid);
  REXLOG_DEBUG("gbmp: XamUserGetXUID({}, mask={}) -> {:08X} xuid={:016X}", user, mask, result, xuid);
  ctx.r3.u64 = result;
}

// XamUserGetName(user_index, char* buffer, buffer_len). SDK returns "User".
REX_HOOK_RAW(__imp__XamUserGetName) {
  const u32 user = ctx.r3.u32, buf = ctx.r4.u32, len = ctx.r5.u32;
  u32 result = gbmp::kXSuccess;
  if (user >= 4) {
    result = gbmp::kXInvalidArg;
  } else if (user != 0) {
    result = gbmp::kXNoSuchUser;
  } else if (buf && len) {
    const std::string& tag = gbmp::UserGamertag();
    const u32 n = std::min<u32>(std::min<u32>(len, 16) - 1, static_cast<u32>(tag.size()));
    std::memcpy(base + buf, tag.data(), n);
    base[buf + n] = 0;
  }
  REXLOG_DEBUG("gbmp: XamUserGetName({}, len={}) -> {:08X} '{}'", user, len, result,
               user == 0 ? gbmp::UserGamertag() : std::string());
  ctx.r3.u64 = result;
}

// XamUserGetMembershipTierFromXUID(XUID) -> tier. SDK: REX_EXPORT_STUB (r3 = garbage = high XUID
// word). Gold for any online XUID (own and remote players), none otherwise.
REX_HOOK_RAW(__imp__XamUserGetMembershipTierFromXUID) {
  const rex::u64 xuid = ctx.r3.u64;
  const u32 tier = gbmp::IsOnlineXuid(xuid) ? gbmp::kTierGold : gbmp::kTierNone;
  REXLOG_DEBUG("gbmp: XamUserGetMembershipTierFromXUID({:016X}) -> {}", xuid, tier);
  ctx.r3.u64 = tier;
}
