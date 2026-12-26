// gbmp - a client's shotgun / railgun shot re-aimed on the host at the ghost it was fired at (gbmp_shotaim.cpp).
#pragma once

#include <rex/ppc/hook.h>
#include <rex/types.h>

#include <vector>

namespace gbmp::shotaim {

/** Ghosts (flying characters but not hunters) whose network movement ran in the last 0.5 s. */
std::vector<rex::u32> Ghosts();

/**
 * Before a shot is fired on this machine (r3 beam, r4 direction): for another player's hunter, the direction
 * at r4 is replaced by the one that passes this machine's ghost as it passed the shooter's. True when changed.
 */
bool ReAim(PPCContext& ctx, rex::u8* base, const char* kind);

/** Before a tether's step (r3 tether): one that waits for its second end is dropped when that never comes. */
void TickTether(PPCContext& ctx, rex::u8* base, rex::u32 tether);
/** The tether is reset. */
void ForgetTether(rex::u32 tether);

}  // namespace gbmp::shotaim
