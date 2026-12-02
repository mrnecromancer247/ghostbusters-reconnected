// gbmp - the project's public names (Ghostbusters Reconnected), shared by the game and the launcher.
//
// The program files were gbmp.exe / gbmp_launcher.exe / gbmp_setup.exe and the files next to them
// gbmp.toml / gbmp_graphics.toml up to 2026-12-02. MigrateOldFiles moves the old setting files of an
// install updated in place to the new names, once (an existing new file is never replaced). The
// gbmp.* setting names inside the files, the source prefixes and the cache file names stay gbmp.
#pragma once

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

#include "gbmp_version.h"

namespace gbmp::names {

inline constexpr char kProduct[] = "Ghostbusters Reconnected";
inline constexpr wchar_t kProductW[] = L"Ghostbusters Reconnected";
// Window titles: the name and the version (gbmp_version.h).
inline constexpr char kTitle[] = "Ghostbusters Reconnected " GBR_VERSION_STRING;
// The SDK app name: the config file <exe dir>\GBReconnected.toml and the default log name.
inline constexpr char kApp[] = "GBReconnected";
inline constexpr wchar_t kGameExe[] = L"GBReconnected.exe";
inline constexpr wchar_t kLauncherExe[] = L"GBReconnected_Launcher.exe";
inline constexpr wchar_t kSetupExe[] = L"GBReconnected_Setup.exe";
inline constexpr wchar_t kConfigFile[] = L"GBReconnected.toml";
inline constexpr wchar_t kGraphicsFile[] = L"GBReconnected_graphics.toml";
inline constexpr wchar_t kLogFile[] = L"GBReconnected.log";
// The GitHub repository whose releases the launcher checks for a newer version (owner/name).
inline constexpr char kGitHubRepo[] = "mrnecromancer247/ghostbusters-reconnected";

inline void MigrateOldFiles(const std::filesystem::path& exe_dir) {
  const std::pair<const wchar_t*, const wchar_t*> moves[] = {{L"gbmp.toml", kConfigFile},
                                                              {L"gbmp_graphics.toml", kGraphicsFile}};
  for (const auto& [from, to] : moves) {
    std::error_code ec;
    const std::filesystem::path old_file = exe_dir / from, new_file = exe_dir / to;
    if (std::filesystem::exists(old_file, ec) && !std::filesystem::exists(new_file, ec))
      std::filesystem::rename(old_file, new_file, ec);
  }
  // A config saved from the SDK's settings overlay keeps the old window title (ui.title =
  // 'gbmp [<build label>]'), which would win over the new default: that line is dropped.
  const std::filesystem::path config = exe_dir / kConfigFile;
  std::ifstream in(config, std::ios::binary);
  if (!in) return;
  std::stringstream kept;
  bool dropped = false;
  for (std::string line; std::getline(in, line);) {
    const size_t start = line.find_first_not_of(" \t");
    if (start != std::string::npos && line.compare(start, 15, "title = 'gbmp [") == 0) {
      dropped = true;
      continue;
    }
    kept << line << '\n';
  }
  in.close();
  if (dropped) std::ofstream(config, std::ios::binary | std::ios::trunc) << kept.str();
}

}  // namespace gbmp::names
