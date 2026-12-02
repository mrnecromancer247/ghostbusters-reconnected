// gbmp_setup - the first step for a new player: picks the disc (image or files) and Title Update 2,
// installs the game files next to GBReconnected.exe (install.h) and starts the launcher, which asks for the
// gamertag and builds the shader cache.
#pragma once

#include "install.h"

#include <SDL3/SDL.h>

#include <mutex>
#include <optional>
#include <string>

namespace launcher {

class SetupApp {
 public:
  SetupApp(fs::path exe_dir, SDL_Window* window, fs::path source, fs::path update, bool auto_install);
  bool Frame();

 private:
  void PickSource(bool folder);
  void PickUpdate();
  void SetSource(const fs::path& p);
  void SetUpdate(const fs::path& p);
  void StartLauncher();

  fs::path exe_dir_;
  SDL_Window* window_;
  fs::path source_, update_;
  SourceProbe source_probe_;
  UpdateProbe update_probe_;
  bool installed_ = false;     // game\default.xex already there
  bool reinstall_ = false;
  bool auto_install_ = false;  // --install: start at once with the inputs found
  Installer installer_;
  bool done_ = false;
  bool quit_ = false;

  std::mutex dialog_mutex_;
  std::optional<std::string> dialog_result_;
  int dialog_target_ = 0;  // 1 source, 2 update
};

}  // namespace launcher
