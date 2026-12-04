// gbmp - side dodge with the proton pack for the extra multiplayer characters.
//
// A hunter's animations come from its skeleton file. The usual hunters (skeletal\gb_player, spengler,
// stantz, venkman, zeddemore .skb in MP_COMMON) list 539 animations; the extra characters (mp_ghoul,
// mp_mayor, mp_grant, mp_jason, mp_peck, mp_zombie, mp_ethereal_*) list 517: the multiplayer additions
// tw_jump_aimed_proton_left/right_start and 20 gestures are missing (a data bug of the original).
//
// At load (sub_8226FF40) the hunter's animation enum (name table 0x82A15330, 210 names) is mapped to the
// model's animations by sub_826D58A8, one name lookup each through sub_82678B40 (r4 = name, -1 = not
// found). For those characters TW_JUMP_AIMED_PROTON_RIGHT_START / LEFT_START (enum 122 / 123) give -1,
// so the jump selector sub_82279700 has no side jump with the proton pack: the character dodges forward
// and back but not left / right (with a gadget or no weapon the side jumps are other names and work).
//
// gbmp.side_dodge_fix (default on): when one of those two names is not found, the same name without "TW_"
// (the string itself + 3: JUMP_AIMED_PROTON_RIGHT_START, i.e. jump_aimed_proton_right_start.ani, present in
// every skeleton) is looked up instead. Characters that have the TW_ animations are not changed.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

REX_HOOK_RAW(sub_82678B40) {
  const u32 name = ctx.r4.u32;
  const bool side_jump = static_cast<u32>(ctx.lr) == 0x826D59CC && (name == 0x8203F378 || name == 0x8203F39C);
  if (!side_jump) {
    __imp__sub_82678B40(ctx, base);
    return;
  }
  const u32 r3 = ctx.r3.u32, r5 = ctx.r5.u32;
  __imp__sub_82678B40(ctx, base);
  if (static_cast<int32_t>(ctx.r3.u32) != -1 || !gbmp::Settings().side_dodge_fix.Get()) return;
  ctx.r3.u64 = r3;
  ctx.r4.u64 = name + 3;  // "TW_JUMP_..." -> "JUMP_..."
  ctx.r5.u64 = r5;
  ctx.lr = 0x826D59CC;
  __imp__sub_82678B40(ctx, base);
  REXLOG_INFO("gbmp-animfix: {} side jump missing, using the non-TW animation ({})",
              name == 0x8203F378 ? "right" : "left", static_cast<int32_t>(ctx.r3.u32));
}
