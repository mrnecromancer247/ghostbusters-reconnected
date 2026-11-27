// gbmp - window hotkeys: F11 or Alt+Enter toggles fullscreen / window; F8 the native renderer's
// ambient occlusion menu.
//
// The SDK applies `ui.fullscreen` live (UISystem watches the setting and calls the UI driver on
// its thread), so a toggle only flips the setting through the registry. A small host thread polls
// the keys while this instance's window is in the foreground (several instances on one PC each
// react only to their own window). The DXGI Alt+Enter handling is off in the SDK presenter, so the
// two do not fight.

#include "gbmp_hotkeys.h"

#include "nr/nr.h"

#include <rex/logging/log_category.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>

#include <windows.h>

#include <chrono>
#include <thread>

namespace gbmp::hotkeys {
namespace {

bool OwnWindowInFront() {
  const HWND w = GetForegroundWindow();
  if (!w) return false;
  DWORD pid = 0;
  GetWindowThreadProcessId(w, &pid);
  return pid == GetCurrentProcessId();
}

bool Down(int vk) {
  return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

void Run(rex::SettingsRegistry* registry) {
  bool was_pressed = false;
  bool ao_was_pressed = false;
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    const bool pressed = OwnWindowInFront() && (Down(VK_F11) || (Down(VK_MENU) && Down(VK_RETURN)));
    if (pressed && !was_pressed) {
      auto setting = registry->Find("ui.fullscreen");
      if (setting) {
        const bool now_full = (*setting)->GetText() == "true";
        auto result = registry->SetText("ui.fullscreen", now_full ? "false" : "true");
        REXLOG_INFO("gbmp: fullscreen {} ({})", now_full ? "off" : "on", result ? "ok" : "failed");
      }
    }
    was_pressed = pressed;
    // F8: the native renderer's graphics menu (AO, CAS, FXAA, MSAA, frame limit, FPS counter).
    const bool ao_pressed = OwnWindowInFront() && Down(VK_F8);
    if (ao_pressed && !ao_was_pressed) {
      gbmp::nr::ToggleAoMenu();
    }
    ao_was_pressed = ao_pressed;
  }
}

}  // namespace

void Start(rex::SettingsRegistry& registry) {
  static bool started = false;
  if (started) return;
  started = true;
  std::thread(Run, &registry).detach();
}

}  // namespace gbmp::hotkeys
