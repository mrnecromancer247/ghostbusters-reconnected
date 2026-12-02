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
  const u32 user_in = ctx.r3.u32;
  rex::pacing::Record(rex::pacing::Event::kTitleInput, ctx.r3.u32, ctx.r4.u32);
  if (original_fn) original_fn(ctx, base);
  if ((user_in & 0xFF) == 0 && state) {
    rex::u32 result = ctx.r3.u32;
    gbmp::keyboard::Apply(base, state, result);  // keyboard and mouse (only while focused)
    ctx.r3.u64 = result;
  }
  const bool blocked = ctx.r3.u32 == 0 && state && BlockInput();
  if (blocked) {
    std::memset(base + state + 4, 0, 12);  // neutral gamepad, packet number kept
  }
  if (gbmp::Settings().input_log.Get() && state && (user_in & 0xFF) == 0) {
    // X_INPUT_GAMEPAD (big endian): buttons u16, LT u8, RT u8, LX, LY, RX, RY i16.
    const u8* g = base + state + 4;
    auto s16 = [&](int o) { return static_cast<int16_t>((g[o] << 8) | g[o + 1]); };
    const u32 result = ctx.r3.u32;
    const u16 buttons = static_cast<u16>((g[0] << 8) | g[1]);
    const int lt = g[2], rt = g[3];
    const int lx = s16(4), ly = s16(6), rx = s16(8), ry = s16(10);
    // Coarse key: a log line per real change (buttons, trigger past half, stick octant / 1/4 steps).
    auto q = [](int v) { return v / 8192; };
    const u64 key = (u64(buttons) << 40) ^ (u64(lt > 127) << 39) ^ (u64(rt > 127) << 38) ^
                    (u64(q(lx) & 15) << 24) ^ (u64(q(ly) & 15) << 20) ^ (u64(q(rx) & 15) << 16) ^
                    (u64(q(ry) & 15) << 12) ^ (u64(blocked) << 8) ^ (result & 0xFF);
    static u64 last_key = ~0ull;
    static std::int64_t last_ms = 0;
    const std::int64_t now = static_cast<std::int64_t>(GetTickCount64());
    static u32 calls = 0;
    ++calls;
    if (key != last_key || now - last_ms >= 2000) {
      REXLOG_INFO("gbmp-input: result {:X} buttons {:04X} LT {} RT {} L {} {} R {} {} focus {} blocked {} ({} reads)", result,
                  buttons, lt, rt, lx, ly, rx, ry, HasFocus(), blocked, calls);
      last_key = key;
      last_ms = now;
      calls = 0;
    }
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
