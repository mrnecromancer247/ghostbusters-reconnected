// gbmp - frame timing log and frame pacing A/B test (gbmp_framelog.cpp).
#pragma once

namespace rex {
class SettingsRegistry;
}

namespace gbmp::framelog {

/** Starts the gbmp.pacing_ab thread once when the setting is not empty. */
void StartPacingAB(rex::SettingsRegistry& registry);

}  // namespace gbmp::framelog
