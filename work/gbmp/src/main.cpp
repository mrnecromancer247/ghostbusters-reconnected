// gbmp - ReXGlue Recompiled Project

#include <rex/app/title_app.h>
#include <rex/logging/log_category.h>

#include <windows.h>

#include <filesystem>
#include <format>
#include <string>
#include <string_view>

#include "generated/default/gbmp_init.h"
#include "gbmp_dlc.h"
#include "gbmp_framelog.h"
#include "gbmp_hotkeys.h"
#include "gbmp_keyboard.h"
#include "gbmp_names.h"
#include "gbmp_settings.h"

namespace {

// Title-layer defaults: a config file, REX_* environment variables and the command line still win.
// - app.cache_root: the SDK keeps translated shaders and pipelines on disk only when it is set, and
//   its default is empty: every session then compiled every shader again on the GPU Commands
//   thread, one stall per new effect (reports/smooth30.md). Default <exe dir>\cache.
// - gpu.vblank_source: display, so the title's 30 FPS swaps keep one phase against the monitor
//   (SDK patch 0006; it falls back to the timer when the refresh is not a multiple of 60 Hz).
// - runtime.title_memory_mb: 0, no cap (the SDK's 480 is the console's). The title takes ~476 MiB at boot
//   and the native renderer's draw worker 4 MiB more of physical memory (its staging, counted against
//   the budget): a client ran out in a match (killing the big black slime ghost) and crashed on a null
//   malloc in the Net-Z allocator sub_824C8A80. Measured (2026-12-02, 5 matches; the memory trace used
//   is in commit 4d4e2bc, gbmp_memtrace.inc): a match adds 2-3.5 MiB (Net-Z and CRT heap, slowing down, partly given back after it), the same
//   with no cap; the title takes no more without one. Without a cap only the guest heaps' own sizes
//   stop it (512 MiB physical, ~1 GiB virtual each). gbmp-mem lines (gbmp_frame.cpp) log the use.
void ApplyTitleDefaults(rex::SettingsRegistry& settings) {
  if (auto set = settings.SetText(rex::SettingLayer::kTitle, "runtime.title_memory_mb", "0"); !set) {
    REXLOG_WARN("gbmp: default runtime.title_memory_mb not set: {}", set.error().message);
  }
  if (auto set = settings.SetText(rex::SettingLayer::kTitle, "gpu.vblank_source", "display"); !set) {
    REXLOG_WARN("gbmp: default gpu.vblank_source not set: {}", set.error().message);
  }
  // ui.title: the project's name and version (the SDK's default is the app name and its build label).
  if (auto set = settings.SetText(rex::SettingLayer::kTitle, "ui.title", gbmp::names::kTitle); !set) {
    REXLOG_WARN("gbmp: default ui.title not set: {}", set.error().message);
  }
  wchar_t exe[MAX_PATH] = {};
  if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
  const std::filesystem::path root = std::filesystem::path(exe).parent_path() / "cache";
  if (auto set = settings.SetText(rex::SettingLayer::kTitle, "app.cache_root", root.string()); !set) {
    REXLOG_WARN("gbmp: default app.cache_root not set: {}", set.error().message);
  }
}

// gbmp.toml and gbmp_graphics.toml of an install updated in place: to the new names before the SDK reads
// <exe dir>\GBReconnected.toml (gbmp_names.h).
int MigrateOldFiles() {
  wchar_t exe[MAX_PATH] = {};
  if (GetModuleFileNameW(nullptr, exe, MAX_PATH)) gbmp::names::MigrateOldFiles(std::filesystem::path(exe).parent_path());
  return 0;
}

}  // namespace

class GbmpApp : public rex::app::TitleApp {
 public:
  GbmpApp() : TitleApp((MigrateOldFiles(), gbmp::names::kApp), kPPCImageConfig) {}

 protected:
  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    if (auto base = TitleApp::OnConfigure(settings); !base) {
      return base;
    }
    ApplyTitleDefaults(settings);
    auto registered = settings.Register(gbmp::Settings());
    if (registered) {
      gbmp::hotkeys::Start(settings);
      gbmp::framelog::StartPacingAB(settings);
    }
    return registered;
  }

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    gbmp::keyboard::Start(GetInput());
    gbmp::dlc::Register(title);
    return TitleApp::OnTitleLaunch(title);
  }

  // GBReconnected.exe started by hand (double click) has no --game_data_root: the SDK shows its error in the game
  // window, which never appears, and the process quits after a few seconds with nothing on screen. Players then
  // clicked it again and again. A plain Windows message box says what happened and what to start instead.
  void ReportError(std::string_view message) override {
    if (message.find("game_data_root was not provided") == std::string_view::npos) {
      return TitleApp::ReportError(message);
    }
    rex::app::App::ReportError(message);  // the log line
    const std::string text = std::format(
        "{}\n\nError: {}\n\nStart the game with GBReconnected_Launcher.exe (in the same folder), not with "
        "GBReconnected.exe directly.",
        gbmp::names::kTitle, message);
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), n);
    MessageBoxW(nullptr, wide.c_str(), gbmp::names::kProductW, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
  }
};

REX_TITLE_APP(GbmpApp)
