// gbmp - FPS stage 2: rendering decoupled from the 30 Hz simulation (gbmp_frame.cpp).
#pragma once

#include <rex/types.h>

namespace gbmp::frame {

/** True on the guest main thread while a render-only frame (no simulation tick) is drawn. */
bool InRenderOnlyPass();

/** Counts an outbound datagram (transport traffic hook); remembered when sent from a render-only frame. */
void NoteOutboundPacket();

/**
 * Where the frame being drawn lies between the last two simulation ticks: 0 = the last tick's
 * state (also every frame drawn right after a tick), towards 1 = the next tick. For stages 3-5.
 */
double Alpha();

}  // namespace gbmp::frame
