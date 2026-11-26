// gbmp - window hotkeys (gbmp_hotkeys.cpp): F11 or Alt+Enter toggles fullscreen / window.
#pragma once

namespace rex {
class SettingsRegistry;
}

namespace gbmp::hotkeys {

/** Starts the hotkey thread once; `registry` must outlive the app (the app's settings registry). */
void Start(rex::SettingsRegistry& registry);

}  // namespace gbmp::hotkeys
