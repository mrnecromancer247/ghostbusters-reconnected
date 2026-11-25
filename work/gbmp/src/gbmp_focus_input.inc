// gbmp - gamepad input only for the focused instance (included at the end of gbmp_trace.cpp).
// SDK: gamepads keep reporting without window focus (docs devices/input.md), so with two instances
// on one PC both would react to the same pad. With gbmp.focus_input (default true) an unfocused
// instance sees a neutral pad and no keystrokes. The SDK body still runs, so its queues drain.

namespace gbmp::trace {

bool HasFocus() {
  HWND fg = GetForegroundWindow();
  DWORD pid = 0;
  if (fg) GetWindowThreadProcessId(fg, &pid);
  return pid == GetCurrentProcessId();
}

bool BlockInput() {
  return gbmp::Settings().focus_input.Get() && !HasFocus();
}

}  // namespace gbmp::trace

// XamInputGetState(user_index, flags, X_INPUT_STATE*): packet_number (4) + X_INPUT_GAMEPAD (12).
REX_HOOK_RAW(__imp__XamInputGetState) {
  static PPCFunc* const original_fn = Original("__imp__XamInputGetState");
  const u32 state = ctx.r5.u32;
  rex::pacing::Record(rex::pacing::Event::kTitleInput, ctx.r3.u32, ctx.r4.u32);
  if (original_fn) original_fn(ctx, base);
  if (ctx.r3.u32 == 0 && state && BlockInput()) {
    std::memset(base + state + 4, 0, 12);  // neutral gamepad, packet number kept
  }
}

// XamInputGetKeystrokeEx(u32* user_index, flags, X_INPUT_KEYSTROKE*)
REX_HOOK_RAW(__imp__XamInputGetKeystrokeEx) {
  static PPCFunc* const original_fn = Original("__imp__XamInputGetKeystrokeEx");
  const u32 keystroke = ctx.r5.u32;
  if (original_fn) original_fn(ctx, base);
  if (ctx.r3.u32 == 0 && BlockInput()) {
    if (keystroke) std::memset(base + keystroke, 0, 8);
    ctx.r3.u64 = 0x10D2;  // X_ERROR_EMPTY: no keystroke for an unfocused window
  }
}
