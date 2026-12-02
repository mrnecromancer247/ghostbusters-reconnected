// gbmp - keyboard and mouse as user 0's gamepad (gbmp_keyboard.cpp).
#pragma once

#include <rex/types.h>

namespace rex::hid {
class IInputSystem;
}

namespace gbmp::keyboard {

/** Called once the title runs: the SDK input system the keys and the mouse are read from. */
void Start(rex::hid::IInputSystem& input);

/**
 * XamInputGetState for user 0, after the SDK filled it: the keyboard and the mouse are merged into
 * the X_INPUT_STATE at `state` (guest address) while this window has focus. `result` is the call's
 * result; with no pad on user 0 it becomes success when a key or the mouse is used.
 */
void Apply(rex::u8* base, rex::u32 state, rex::u32& result);

/** Aim yaw / pitch setters from the hunter's turn: the mouse turn (radians) added to the value at value_addr. */
void AddMouseTurn(rex::u8* base, rex::u32 value_addr, bool yaw);

/** Capture stream input copy: the mouse as a stick merged into the look vector at vec_addr. */
void AddMouseStream(rex::u8* base, rex::u32 vec_addr);

/** The title ran its menu controls now (hook in gbmp_keyboard.cpp). */
void NoteMenuControls();

}  // namespace gbmp::keyboard
