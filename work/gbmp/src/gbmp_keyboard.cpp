// gbmp - keyboard and mouse as user 0's gamepad.
//
// The layout is the PC version's (WASD, mouse look, LMB / RMB fire, 1-4 equipment, R vent, Shift
// capture stream, E interact, Space jump, F trap, X PKE meter, Escape pause); the menus take the
// arrows (d-pad), Enter (A) and Escape / Backspace (B). Every key is a gbmp.key_* setting.
//
// The keys and the mouse come from the SDK input system (window events of the game window). They are
// merged into what XamInputGetState gives the title for user 0, so a gamepad keeps working beside
// them: buttons combine, each trigger and stick axis takes the larger value.
//
// The SDK's own keyboard pad (hid.mnk_mode) is not used: it matches modifiers exactly, so with Shift
// held (the capture stream) no other key would press anything, and a bare Shift cannot be bound.
//
// Escape is both the pause menu (Start, as on the PC) and back in menus (B). Which one is decided
// when the key goes down and kept until it is released (Start opens the pause menu, which must not
// then read B from the same press). A menu counts as open outside the match (CGame::loop) and while
// the title runs its menu controls (controls::processMenuControls, sub_82754F88) in a match.
//
// The mouse turns the aim directly, not through the right stick. The hunter's turn
// (sub_82267680) takes the look stick through a square curve (sub_822595F8), a deadzone, a speed
// cap (pi..3*pi rad/s by the profile's sensitivity) and a 50 ms ramp of the turn speed: right for a
// stick, mush for a mouse. Here the mouse motion since the last turn is added, in radians, to the new
// aim yaw / pitch the turn hands to their setters (sub_8228A500 yaw, sub_8228A568 pitch, which clamp
// and replicate them), only from those call sites. The stick keeps its own path. In a match the
// pointer is locked to the window (hidden, motion as deltas); in menus and with F8 open it is free.

#include "gbmp_keyboard.h"

#include "generated/default/gbmp_funcs.h"
#include "gbmp_frame.h"
#include "gbmp_settings.h"
#include "nr/nr.h"

#include <rex/hid/input_system.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace gbmp::keyboard {
namespace {

using rex::u16;
using rex::u32;
using rex::u64;
using rex::u8;
using rex::i64;
using rex::VirtualKey;

// XINPUT_GAMEPAD buttons.
constexpr u16 kDpadUp = 0x0001, kDpadDown = 0x0002, kDpadLeft = 0x0004, kDpadRight = 0x0008;
constexpr u16 kStart = 0x0010, kBack = 0x0020, kLeftShoulder = 0x0100, kRightShoulder = 0x0200;
constexpr u16 kA = 0x1000, kB = 0x2000, kX = 0x4000, kY = 0x8000;

enum class Target { kButton, kLeftTrigger, kRightTrigger, kStickUp, kStickDown, kStickLeft, kStickRight };

enum Action : int {
  kForward, kBackward, kLeft, kRight, kPrimaryFire, kSecondaryFire, kProtonPack, kDarkMatter, kSlime, kMeson,
  kVent, kCaptureStream, kInteract, kJump, kTrap, kPke, kPause, kFieldGuide, kMenuUp, kMenuDown, kMenuLeft,
  kMenuRight, kMenuAccept, kMenuBack, kActionCount
};

struct ActionInfo {
  Target target;
  u16 button;
  rex::Setting<std::string>& (*setting)();
};

#define GBMP_KEY(name) [](void) -> rex::Setting<std::string>& { return Settings().name; }
const std::array<ActionInfo, kActionCount> kActions = {{
    {Target::kStickUp, 0, GBMP_KEY(key_forward)},
    {Target::kStickDown, 0, GBMP_KEY(key_back)},
    {Target::kStickLeft, 0, GBMP_KEY(key_left)},
    {Target::kStickRight, 0, GBMP_KEY(key_right)},
    {Target::kRightTrigger, 0, GBMP_KEY(key_primary_fire)},
    {Target::kLeftTrigger, 0, GBMP_KEY(key_secondary_fire)},
    {Target::kButton, kDpadUp, GBMP_KEY(key_proton_pack)},
    {Target::kButton, kDpadLeft, GBMP_KEY(key_dark_matter)},
    {Target::kButton, kDpadDown, GBMP_KEY(key_slime)},
    {Target::kButton, kDpadRight, GBMP_KEY(key_meson)},
    {Target::kButton, kRightShoulder, GBMP_KEY(key_vent)},
    {Target::kButton, kLeftShoulder, GBMP_KEY(key_capture_stream)},
    {Target::kButton, kA, GBMP_KEY(key_interact)},
    {Target::kButton, kB, GBMP_KEY(key_jump)},
    {Target::kButton, kX, GBMP_KEY(key_trap)},
    {Target::kButton, kY, GBMP_KEY(key_pke)},
    {Target::kButton, kStart, GBMP_KEY(key_pause)},
    {Target::kButton, kBack, GBMP_KEY(key_field_guide)},
    {Target::kButton, kDpadUp, GBMP_KEY(key_menu_up)},
    {Target::kButton, kDpadDown, GBMP_KEY(key_menu_down)},
    {Target::kButton, kDpadLeft, GBMP_KEY(key_menu_left)},
    {Target::kButton, kDpadRight, GBMP_KEY(key_menu_right)},
    {Target::kButton, kA, GBMP_KEY(key_menu_accept)},
    {Target::kButton, kB, GBMP_KEY(key_menu_back)},
}};
#undef GBMP_KEY

using Clock = std::chrono::steady_clock;

rex::hid::IInputSystem* g_input = nullptr;
std::mutex g_mutex;  // the state below (XamInputGetState may come from several guest threads)

std::array<std::vector<VirtualKey>, kActionCount> g_keys;
std::array<std::string, kActionCount> g_key_text;
Clock::time_point g_next_parse{};

// Escape (any key of both key_pause and key_menu_back): the button chosen when it went down.
std::array<u16, 256> g_latched{};  // per key: 0 = up, else kStart or kB

// Mouse motion (pixels) not yet turned into aim, and when a consumer (the turn, the capture stream)
// last took it.
std::atomic<float> g_mouse_dx{0.0f}, g_mouse_dy{0.0f};
std::atomic<i64> g_mouse_taken_ms{0};
// Mouse speed (pixels per second), smoothed over ~kSpeedTau: the capture stream's stick. The title's
// own (PC) mouse axis averages two samples for the same reason: per-read deltas come in uneven
// bursts (a read with no motion between two with motion), a stick made of them jerks.
constexpr double kSpeedTau = 0.05;
std::atomic<float> g_mouse_vx{0.0f}, g_mouse_vy{0.0f};
Clock::time_point g_speed_last{};
// Last capture-stream input update: while it runs, the mouse pulls the ghost and does not turn.
std::atomic<i64> g_stream_ms{0};
i64 g_wheel_until_up = 0, g_wheel_until_down = 0;  // ms ticks a wheel turn keeps its key pressed

u32 g_packet_extra = 0;
u64 g_last_key = ~0ull;
rex::PointerMode g_pointer = rex::PointerMode::kFree;

std::atomic<i64> g_menu_controls_ms{0};  // last processMenuControls call (GetTickCount64)

i64 NowMs() {
  return static_cast<i64>(GetTickCount64());
}

bool OwnWindowInFront() {
  const HWND w = GetForegroundWindow();
  if (!w) return false;
  DWORD pid = 0;
  GetWindowThreadProcessId(w, &pid);
  return pid == GetCurrentProcessId();
}

// processMenuControls runs every frame of a match too (input_log, 2026-12-02), so it does not tell
// the pause menu apart; until a pause-menu signal is found, a match counts as no menu.
bool InMenu() {
  return !gbmp::frame::InGameLoop();
}

void ParseKeys() {
  const auto now = Clock::now();
  if (now < g_next_parse) return;
  g_next_parse = now + std::chrono::milliseconds(500);
  for (int i = 0; i < kActionCount; ++i) {
    std::string text = kActions[i].setting().Get();
    if (text == g_key_text[i] && !(g_keys[i].empty() && !text.empty())) continue;
    std::vector<VirtualKey> keys;
    std::string_view rest = text;
    while (!rest.empty()) {
      const size_t comma = rest.find(',');
      std::string_view item = rest.substr(0, comma);
      rest = comma == std::string_view::npos ? std::string_view() : rest.substr(comma + 1);
      while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
      while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
      if (item.empty()) continue;
      const VirtualKey key = g_input->ParseVirtualKey(item);
      if (key == VirtualKey::kNone) {
        REXLOG_WARN("gbmp-keys: unknown key '{}' in gbmp.{}", item, kActions[i].setting().GetName());
        continue;
      }
      keys.push_back(key);
    }
    g_key_text[i] = std::move(text);
    g_keys[i] = std::move(keys);
  }
}

bool KeyDown(VirtualKey key, i64 now_ms) {
  switch (key) {
    case VirtualKey::kLButton: return g_input->IsButtonDown(rex::MouseButton::kLeft);
    case VirtualKey::kRButton: return g_input->IsButtonDown(rex::MouseButton::kRight);
    case VirtualKey::kMButton: return g_input->IsButtonDown(rex::MouseButton::kMiddle);
    case VirtualKey::kXButton1: return g_input->IsButtonDown(rex::MouseButton::kX1);
    case VirtualKey::kXButton2: return g_input->IsButtonDown(rex::MouseButton::kX2);
    case VirtualKey::kWheelUp: return now_ms < g_wheel_until_up;
    case VirtualKey::kWheelDown: return now_ms < g_wheel_until_down;
    case VirtualKey::kShift:
      return g_input->IsKeyDown(VirtualKey::kShift) || g_input->IsKeyDown(VirtualKey::kLShift) ||
             g_input->IsKeyDown(VirtualKey::kRShift);
    case VirtualKey::kControl:
      return g_input->IsKeyDown(VirtualKey::kControl) || g_input->IsKeyDown(VirtualKey::kLControl) ||
             g_input->IsKeyDown(VirtualKey::kRControl);
    case VirtualKey::kMenu:
      return g_input->IsKeyDown(VirtualKey::kMenu) || g_input->IsKeyDown(VirtualKey::kLMenu) ||
             g_input->IsKeyDown(VirtualKey::kRMenu);
    default: return g_input->IsKeyDown(key);
  }
}

bool Contains(const std::vector<VirtualKey>& keys, VirtualKey key) {
  return std::find(keys.begin(), keys.end(), key) != keys.end();
}

void SetPointer(rex::PointerMode mode) {
  if (mode == g_pointer) return;
  g_pointer = mode;
  g_input->SetPointerMode(mode);
}

struct Pad {
  u16 buttons = 0;
  u8 lt = 0, rt = 0;
  float lx = 0, ly = 0, rx = 0, ry = 0;  // -1..1
};

Pad ReadKeyboard(bool menu) {
  Pad pad;
  const i64 now_ms = NowMs();
  if (const rex::i32 wheel = g_input->TakeWheel(); wheel != 0) {
    (wheel > 0 ? g_wheel_until_up : g_wheel_until_down) = now_ms + 60;
  }
  float ly = 0, lx = 0;
  // Keys bound to both the pause menu and menu back: decided at the press, held until the release.
  for (int i : {kPause, kMenuBack}) {
    for (VirtualKey key : g_keys[i]) {
      const u16 index = static_cast<u16>(key);
      if (index >= 256 || !Contains(g_keys[i == kPause ? kMenuBack : kPause], key)) continue;
      if (!KeyDown(key, now_ms)) {
        g_latched[index] = 0;
      } else if (!g_latched[index]) {
        g_latched[index] = menu ? kB : kStart;
      }
    }
  }
  for (int i = 0; i < kActionCount; ++i) {
    const ActionInfo& a = kActions[i];
    bool down = false;
    for (VirtualKey key : g_keys[i]) {
      const u16 index = static_cast<u16>(key);
      if ((i == kPause || i == kMenuBack) && index < 256 && g_latched[index]) {
        if (g_latched[index] == a.button) down = true;
        continue;
      }
      if (i == kMenuBack && !menu) continue;  // back only in menus (Backspace is not a jump)
      if (KeyDown(key, now_ms)) down = true;
    }
    if (!down) continue;
    switch (a.target) {
      case Target::kButton: pad.buttons |= a.button; break;
      case Target::kLeftTrigger: pad.lt = 0xFF; break;
      case Target::kRightTrigger: pad.rt = 0xFF; break;
      case Target::kStickUp: ly += 1; break;
      case Target::kStickDown: ly -= 1; break;
      case Target::kStickLeft: lx -= 1; break;
      case Target::kStickRight: lx += 1; break;
    }
  }
  if (lx != 0 && ly != 0) {  // diagonal: full length, not 1.41
    lx *= 0.7071f;
    ly *= 0.7071f;
  }
  pad.lx = lx;
  pad.ly = ly;
  return pad;
}

rex::i16 ReadS16(const u8* p) {
  return static_cast<rex::i16>((p[0] << 8) | p[1]);
}
void WriteS16(u8* p, rex::i16 v) {
  p[0] = static_cast<u8>(static_cast<u16>(v) >> 8);
  p[1] = static_cast<u8>(v);
}
rex::i16 Merge(rex::i16 pad, float key) {
  const int k = static_cast<int>(std::lround(std::clamp(key, -1.0f, 1.0f) * 32767.0f));
  return std::abs(k) > std::abs(static_cast<int>(pad)) ? static_cast<rex::i16>(k) : pad;
}

// Radians per pixel at gbmp.mouse_sensitivity 1.
constexpr double kRadiansPerPixel = 0.002;

float ReadBeFloat(const u8* p) {
  const u32 v = (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3];
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
void WriteBeFloat(u8* p, float f) {
  u32 v;
  std::memcpy(&v, &f, 4);
  p[0] = u8(v >> 24);
  p[1] = u8(v >> 16);
  p[2] = u8(v >> 8);
  p[3] = u8(v);
}

// The mouse turn for this aim update: yaw (true) or pitch, in radians; the pixels are used up.
float TakeMouseTurn(bool yaw) {
  g_mouse_taken_ms.store(NowMs(), std::memory_order_relaxed);
  if (!Settings().keyboard.Get()) return 0.0f;
  const float pixels = (yaw ? g_mouse_dx : g_mouse_dy).exchange(0.0f, std::memory_order_relaxed);
  if (NowMs() - g_stream_ms.load(std::memory_order_relaxed) < 100) return 0.0f;
  double turn = pixels * kRadiansPerPixel * Settings().mouse_sensitivity.Get();
  if (!yaw && Settings().mouse_invert.Get()) turn = -turn;  // pitch grows downwards: dy < 0 (forward) looks up
  return static_cast<float>(turn);
}

}  // namespace

// Capture stream: while a ghost is held, the look stick does not turn the aim but pulls the ghost
// (sub_822756E0 copies the hunter's look vector, +0x9990: [0] up/down, [1] left/right, into the
// stream's input). There the mouse acts as a stick again: its smoothed speed, ~800 px/s = full.
void AddMouseStick(u8* base, u32 vec_addr) {
  const i64 now = NowMs();
  g_mouse_taken_ms.store(now, std::memory_order_relaxed);
  g_stream_ms.store(now, std::memory_order_relaxed);
  if (!Settings().keyboard.Get()) return;
  const double scale = Settings().mouse_sensitivity.Get() / 800.0;
  const float sx = static_cast<float>(std::clamp(g_mouse_vx.load(std::memory_order_relaxed) * scale, -1.0, 1.0));
  float sy = static_cast<float>(std::clamp(g_mouse_vy.load(std::memory_order_relaxed) * scale, -1.0, 1.0));  // dy < 0 (forward) = up
  if (Settings().mouse_invert.Get()) sy = -sy;
  u8* v = base + vec_addr;
  const float stick_y = ReadBeFloat(v), stick_x = ReadBeFloat(v + 4);
  auto merge = [](float stick, float mouse) {
    return std::abs(mouse) > std::abs(stick) ? mouse : stick;
  };
  WriteBeFloat(v, merge(stick_y, sy));
  WriteBeFloat(v + 4, merge(stick_x, sx));
}

// The aim setters, from the hunter's turn only: the mouse turn is added to the value handed over.
void AddMouseTurn(u8* base, u32 value_addr, bool yaw) {
  if (!value_addr) return;
  const float turn = TakeMouseTurn(yaw);
  if (turn == 0.0f) return;
  u8* p = base + value_addr;
  WriteBeFloat(p, ReadBeFloat(p) + turn);
}

void AddMouseStream(u8* base, u32 vec_addr) {
  AddMouseStick(base, vec_addr);
}

void NoteMenuControls() {
  g_menu_controls_ms.store(NowMs(), std::memory_order_relaxed);
}

void Start(rex::hid::IInputSystem& input) {
  g_input = &input;
  REXLOG_INFO("gbmp-keys: keyboard and mouse {}", Settings().keyboard.Get() ? "on" : "off (gbmp.keyboard)");
}

void Apply(u8* base, u32 state, u32& result) {
  if (!g_input || !state || !Settings().keyboard.Get()) return;
  std::lock_guard lock(g_mutex);
  ParseKeys();
  const bool menu = InMenu();
  const bool focused = OwnWindowInFront();
  const bool f8 = gbmp::nr::AoMenuOpen();
  const bool active = focused && !f8;
  SetPointer(active && !menu ? rex::PointerMode::kLocked : rex::PointerMode::kFree);

  Pad pad;
  const rex::PointerDelta motion = g_input->TakeMotion();
  if (active) {
    pad = ReadKeyboard(menu);
  } else {
    g_latched.fill(0);
  }
  // Mouse look: kept for the next turn of the hunter; dropped in menus, and when no turn took it for
  // a while (the pause menu, a cut scene): it would turn the aim all at once afterwards.
  const auto now = Clock::now();
  const double dt = std::min(0.25, std::chrono::duration<double>(now - g_speed_last).count());
  g_speed_last = now;
  if (active && !menu && NowMs() - g_mouse_taken_ms.load(std::memory_order_relaxed) < 200) {
    g_mouse_dx.store(g_mouse_dx.load(std::memory_order_relaxed) + motion.dx, std::memory_order_relaxed);
    g_mouse_dy.store(g_mouse_dy.load(std::memory_order_relaxed) + motion.dy, std::memory_order_relaxed);
    // Speed: decays with kSpeedTau, each pixel adds 1/kSpeedTau (a steady speed reads as itself).
    const double decay = std::exp(-dt / kSpeedTau);
    g_mouse_vx.store(static_cast<float>(g_mouse_vx.load(std::memory_order_relaxed) * decay + motion.dx / kSpeedTau),
                     std::memory_order_relaxed);
    g_mouse_vy.store(static_cast<float>(g_mouse_vy.load(std::memory_order_relaxed) * decay + motion.dy / kSpeedTau),
                     std::memory_order_relaxed);
  } else {
    g_mouse_dx.store(0.0f, std::memory_order_relaxed);
    g_mouse_dy.store(0.0f, std::memory_order_relaxed);
    g_mouse_vx.store(0.0f, std::memory_order_relaxed);
    g_mouse_vy.store(0.0f, std::memory_order_relaxed);
  }
  const bool any = pad.buttons || pad.lt || pad.rt || pad.lx || pad.ly || pad.rx || pad.ry;
  if (result != 0) {
    if (!any) return;
    // No pad on user 0 (hid.user_device names one that is not plugged in): the keyboard is the pad.
    std::memset(base + state, 0, 16);
    result = 0;
  }

  // X_INPUT_STATE (big endian): packet number u32, buttons u16, LT u8, RT u8, LX, LY, RX, RY i16.
  u8* g = base + state + 4;
  const u16 buttons = static_cast<u16>(((g[0] << 8) | g[1]) | pad.buttons);
  g[0] = static_cast<u8>(buttons >> 8);
  g[1] = static_cast<u8>(buttons);
  g[2] = std::max(g[2], pad.lt);
  g[3] = std::max(g[3], pad.rt);
  WriteS16(g + 4, Merge(ReadS16(g + 4), pad.lx));
  WriteS16(g + 6, Merge(ReadS16(g + 6), pad.ly));
  WriteS16(g + 8, Merge(ReadS16(g + 8), pad.rx));
  WriteS16(g + 10, Merge(ReadS16(g + 10), pad.ry));

  // The packet number changes whenever the keyboard's part changes, as a pad's does.
  const u64 key = (u64(pad.buttons) << 48) ^ (u64(pad.lt) << 40) ^ (u64(pad.rt) << 32) ^
                  (u64(u16(std::lround(pad.lx * 100))) << 24) ^ (u64(u16(std::lround(pad.ly * 100))) << 16) ^
                  (u64(u16(std::lround(pad.rx * 1000))) << 8) ^ u64(u16(std::lround(pad.ry * 1000)));
  if (key != g_last_key) {
    g_last_key = key;
    ++g_packet_extra;
    if (Settings().input_log.Get()) {
      REXLOG_INFO("gbmp-keys: buttons {:04X} LT {} RT {} L {:.2f} {:.2f} R {:.2f} {:.2f} menu {} (in match {}, "
                  "menu controls {} ms ago)",
                  pad.buttons, pad.lt, pad.rt, pad.lx, pad.ly, pad.rx, pad.ry, menu, gbmp::frame::InGameLoop(),
                  NowMs() - g_menu_controls_ms.load(std::memory_order_relaxed));
    }
  }
  u8* p = base + state;
  const u32 packet = ((u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3]) + g_packet_extra;
  p[0] = static_cast<u8>(packet >> 24);
  p[1] = static_cast<u8>(packet >> 16);
  p[2] = static_cast<u8>(packet >> 8);
  p[3] = static_cast<u8>(packet);
}

}  // namespace gbmp::keyboard

// controls::processMenuControls (zone controls_processMenuControls): the title runs its menu
// controls; while it does, Escape is back (B) rather than the pause menu.
REX_HOOK_RAW(sub_82754F88) {
  gbmp::keyboard::NoteMenuControls();
  __imp__sub_82754F88(ctx, base);
}

// Aim yaw setter (field, &value): from the hunter's turn (sub_82267680), the normal turn and the
// lock-on approach.
REX_HOOK_RAW(sub_8228A500) {
  const u32 lr = static_cast<u32>(ctx.lr);
  if (lr == 0x82267CFC || lr == 0x82267CD0) gbmp::keyboard::AddMouseTurn(base, ctx.r4.u32, true);
  __imp__sub_8228A500(ctx, base);
}

// Aim pitch setter (field, &value), clamped by the game: from the hunter's turn.
REX_HOOK_RAW(sub_8228A568) {
  if (static_cast<u32>(ctx.lr) == 0x82267D58) gbmp::keyboard::AddMouseTurn(base, ctx.r4.u32, false);
  __imp__sub_8228A568(ctx, base);
}

// Vector copy (dst, src) if changed: from the capture stream's input update (sub_822756E0, local
// hunter), the look vector is given the mouse as a stick for the copy and put back after it.
REX_HOOK_RAW(sub_8228A648) {
  if (static_cast<u32>(ctx.lr) != 0x82275AD0 || !ctx.r4.u32) {
    __imp__sub_8228A648(ctx, base);
    return;
  }
  const u32 src = ctx.r4.u32;
  u8 before[8];
  std::memcpy(before, base + src, 8);
  gbmp::keyboard::AddMouseStream(base, src);
  __imp__sub_8228A648(ctx, base);
  std::memcpy(base + src, before, 8);
}
