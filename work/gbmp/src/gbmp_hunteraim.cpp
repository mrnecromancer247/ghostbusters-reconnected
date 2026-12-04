// gbmp - how often a hunter's aim (upper body yaw / pitch) goes to the other players.
//
// A remote hunter's upper body (aim yaw, clamped +-50, and pitch; animation parameters set every frame
// from the network values) only moves when a new aim sample arrives and is held in between
// (reports/remote_turn.md). The CGhostbuster property table (sub_8226DCA8) gives the two aim
// properties, aimHeading (+0x2BC91C) and aimPitch (+0x2BC920), the generic send policy sub_825FB2A8
// through sub_8261C458 (handler +12 policy, +44 tolerance, +48 rate cap) with a tolerance of 1 degree
// (0.01745 at 0x8203A2BC) and a cap of 15 sends a second (sub_825F91B8: at least 1/15 s since the last
// send). Measured: the copy's pitch changed ~7 times a second. All the hunter's other properties in that
// table have no cap (-1).
//
// gbmp.hunter_aim_every_frame (default on): at registration the two calls get no cap (-1: sub_825F91B8
// says "send" for i <= 0) and a tolerance of 0, so a changed aim is sent every frame like the other
// properties. Off = the original 15 a second / 1 degree. Read once when the table is built (game start).

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

REX_HOOK_RAW(sub_8261C458) {
  const u32 lr = static_cast<u32>(ctx.lr);
  // Return addresses of the aimHeading / aimPitch policy calls in sub_8226DCA8.
  if ((lr == 0x8226E05C || lr == 0x8226E108) && gbmp::Settings().hunter_aim_every_frame.Get()) {
    REXLOG_INFO("gbmp-hunteraim: {} send policy: cap {} -> none, tolerance {:.5f} -> 0",
                lr == 0x8226E05C ? "aimHeading" : "aimPitch", static_cast<int32_t>(ctx.r6.u32), ctx.f1.f64);
    ctx.r6.u64 = static_cast<u64>(-1);
    ctx.f1.f64 = 0.0;
  }
  __imp__sub_8261C458(ctx, base);
}
