// gbmp_launcher - NVIDIA driver profile for the game: Power management mode = Prefer maximum performance.
//
// Some laptops leave the GPU in a low clock state in the game (an RTX 4060 Laptop stayed at 780 MHz for a whole
// match: half the frame rate). The game alone in a maximum-performance profile in NVIDIA App did not help; the
// game and the launcher together did (the launcher applies it to both, ui.cpp NvidiaBoth). This writes the same
// per-program setting through NvAPI's driver settings (DRS) interface, as NVIDIA App / Profile Inspector do.
// Idea from mchughalex/rexglue-skate3 49641d2a.
#pragma once

#include <string>

namespace launcher {

struct NvidiaPowerResult {
  bool nvidia = false;  // nvapi64.dll (the NVIDIA driver) found and initialized
  bool ok = false;      // the request was carried out (or nothing had to change)
  bool set = false;     // after the call: the game's profile asks for maximum performance
  bool ours = false;    // the program's entry is in the profile this launcher creates
  std::string message;  // for the status line / log (English)
};

/** Reads the current state for exe_name (e.g. L"GBReconnected.exe"); changes nothing. */
NvidiaPowerResult QueryNvidiaPowerMode(const std::wstring& exe_name);

/** enable: the profile holding exe_name (a new "Ghostbusters Reconnected" profile when none does) gets
 *  Power management mode = Prefer maximum performance. disable: the setting is removed again, only from the
 *  profile this launcher created (a profile the user made in NVIDIA App is left alone). Saves only on change. */
NvidiaPowerResult ApplyNvidiaPowerMode(const std::wstring& exe_name, bool enable);

}  // namespace launcher
