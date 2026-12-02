// gbmp - FPS stage 2: rendering decoupled from the 30 Hz simulation (gbmp_frame.cpp).
#pragma once

#include <rex/types.h>

#include <string>

namespace gbmp::frame {

/** True on the guest main thread while a render-only frame (no simulation tick) is drawn. */
bool InRenderOnlyPass();

/** Counts an outbound datagram (transport traffic hook); remembered when sent from a render-only frame. */
void NoteOutboundPacket();

/**
 * Interpolation factor of the frame being drawn now: (now - start of the last tick) / tick length,
 * clamped to 0..1. A frame shows the state between the previous tick (0) and the last tick (1), so
 * what is drawn lags the simulation by up to one tick and moves evenly between ticks.
 * 1 outside the decoupled match loop (draw the last tick's state).
 */
double Alpha();

/** Simulation ticks of the decoupled match loop so far (changes once per tick). */
rex::u64 TickCount();

/** True on the guest main thread inside the decoupled match loop (CGame::loop with gbmp.decouple). */
bool InMatchLoop();

/** True while the guest main thread is inside CGame::loop (a match, with or without decouple); any thread. */
bool InGameLoop();

/** The main thread's last presented frame (kind, age, match loop or not); callable from any thread. */
std::string DescribeMainFrame();

}  // namespace gbmp::frame
