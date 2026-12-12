// gbmp_launcher - the launcher window (header, tabs Graphics, Network, Profile, Game, Input).
#pragma once

#include "dlc.h"
#include "game_files.h"
#include "profile.h"
#include "shader_cache.h"
#include "settings.h"
#include "system_info.h"
#include "update_check.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <windows.h>

#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace launcher {

class App {
 public:
  App(Paths paths, SDL_Window* window, std::string initial_tab = {}, bool play = false, bool build_shaders = false,
      bool first_run = false);
  ~App();

  /** Draws one frame of the UI; returns false when the launcher should close. */
  bool Frame();
  /** Saves settings if they changed (also on exit). */
  void SaveIfChanged();

 private:
  void TabGraphics();
  void GraphicsNative();
  void DlssSection();
  void GraphicsEmulated();
  void AdapterCombo();
  void IntegratedHint();
  /** Integrated GPU for the current renderer and adapter choice (automatic included). */
  bool OnIntegratedGpu() const;
  /** The Vulkan GPU the game will use (the chosen one, else a dedicated one first); null when none. */
  const GpuAdapter* GameGpu() const;
  /** Any NVIDIA RTX GPU in this PC (DLSS: the download offered). */
  bool AnyRtxGpu() const;
  /** Any NVIDIA GPU in this PC (the driver power mode row). */
  bool AnyNvidiaGpu() const;
  void NvidiaPowerRow();
  void ApplyNvidiaPower();
  void ApplyIntegratedPreset();
  void ShaderCacheStatus();
  void StartShaderBuild(bool play_after);
  void ShaderBuildPopup();
  void WelcomePopups();
  void SaveNativeIfChanged();
  void TakeNativeScale();
  /** Icon, title, version and the update button. */
  void Header();
  void TabNetwork();
  void TabProfile();
  void TabGame();
  void TabInput();
  void TabTheme();
  /** The PS3 theme is on: "Trophies" in place of "Achievements". */
  bool Trophies() const { return s_.buttons == "playstation"; }
  void BottomBar();
  void Popups();

  void RefreshGpus();
  void RefreshMonitors();
  void RefreshNetwork();
  void RefreshControllers();
  void ReloadProfile();
  void Play();
  std::wstring CommandLine(std::string& summary);
  void PollGame();
  ImTextureID Icon(const fs::path& png);
  /** A progress bar under an achievement, from the saved statistics. */
  void AchievementProgress(const Achievement& a);
  /** Tooltip of an achievement: what is done and what is missing. */
  void AchievementTooltip(const Achievement& a);
  /** The Most Wanted ghosts as the game's pictures; hovering one shows its conditions. */
  void MostWantedGrid();
  /** The window's background picture (launcher_background.jpg / .png next to the exe), drawn dimmed. */
  void DrawBackground();
  void Status(std::string text, bool error = false);
  /** "Update available" window: download and install the newer release, then restart the launcher. */
  void UpdatePopup();
  void RestartAfterUpdate();
  bool GameRunning() const { return running_count_ > 0; }
  void PollRunning(uint64_t now);
  void EndStuckPopup();

  Paths paths_;
  SDL_Window* window_;
  Settings s_, saved_;
  NativeGraphics ng_, ng_saved_;  // GBReconnected_graphics.toml (shared with the game's F8 menu)
  ShaderCacheInfo cache_;
  ShaderCacheBuilder builder_;
  bool play_after_build_ = false;
  bool open_build_popup_ = false;
  bool close_build_popup_ = false;
  std::string load_error_;

  std::vector<GpuAdapter> d3d12_, vulkan_;
  std::string vulkan_error_;
  std::vector<std::string> monitors_;
  std::vector<NetAdapter> net_;
  struct Controller {
    std::string label;
    std::string spec;  // hid.user_device value
    SDL_JoystickID id = 0;
  };
  void StickPreview();
  void KeyboardSection();
  std::string capturing_;     // gbmp.key_<action> waiting for a key ("" none)
  int capture_wait_ = 0;      // frames before the capture reads keys (the click that started it is let go)
  std::vector<SDL_Gamepad*> preview_pads_;  // pads shown (all of them for "Any controller")
  std::deque<ImVec2> trail_[2];  // recent raw positions of the left / right stick (-1..1)
  float max_reach_[2] = {};      // largest distance from the centre seen, per stick
  std::vector<SDL_JoystickID> preview_ids_;
  std::vector<Controller> controllers_;
  uint64_t controllers_ms_ = 0;
  std::optional<FirewallStatus> firewall_;

  Profile profile_;
  std::string profile_error_;
  bool profile_loaded_ = false;
  std::map<std::string, ImTextureID> icons_;
  ImTextureID background_ = 0;
  ImTextureID icon_ = 0;
  bool icon_tried_ = false;
  UpdateCheck update_;
  UpdateInstaller installer_;
  DlssInstaller dlss_;
  std::string dlss_error_;
  bool nv_queried_ = false;
  bool nv_error_ = false;
  bool nv_set_ = false;
  bool nv_ours_ = false;
  std::string nv_status_;
  bool confirm_update_ = false;
  std::string update_error_;
  int background_w_ = 0, background_h_ = 0;
  bool background_tried_ = false;
  // Most Wanted pictures (from the game's MP_XB2PKGART.PODLZX, loaded once).
  bool mw_tried_ = false;
  std::string mw_error_;
  std::vector<ImTextureID> mw_tex_;
  ImTextureID mw_busted_ = 0;
  int mw_hovered_ = -1;
  double mw_hover_since_ = 0;

  GameCheck game_check_;
  XexHasher hasher_;

  int running_count_ = 0;
  std::vector<GameProcess> running_;
  std::map<uint32_t, uint64_t> windowless_since_;  // pid -> first poll it had no window
  std::vector<uint32_t> stuck_;                    // windowless for 10 s: hung on exit or never started
  bool confirm_end_stuck_ = false;
  uint64_t last_poll_ms_ = 0;
  HANDLE game_process_ = nullptr;
  bool minimized_for_game_ = false;
  bool quit_ = false;
  std::string initial_tab_;  // --tab <name>: tab selected in the first frame
  bool play_at_start_ = false;  // --play
  bool build_at_start_ = false;  // --build-shaders
  int welcome_ = 0;  // first start (--first-run from the setup, or no settings.toml): 1 gamertag, 2 shaders

  std::string status_;
  bool status_error_ = false;

  // Popups
  std::optional<ResetKind> confirm_reset_;
  std::string pending_xuid_;      // XUID change waiting for the "move statistics" answer
  bool confirm_firewall_ = false;
  bool confirm_rebuild_ = false;  // "Rebuild shader cache" pressed on a usable cache
  std::optional<NetAdapter> confirm_private_;
  char host_input_[64] = {};
  char gamertag_input_[32] = {};
  char xuid_input_[32] = {};
  char game_root_input_[512] = {};
  char user_root_input_[512] = {};

  std::mutex dialog_mutex_;
  std::optional<std::string> dialog_result_;  // folder picked in the SDL dialog
  int dialog_target_ = 0;                     // 1 game root, 2 user root
  std::vector<std::filesystem::path> dlc_picked_;  // files picked in the "Add DLC..." dialog

  // DLC packages in <exe dir>\dlc (dlc.h)
  std::vector<DlcPackage> dlc_;
  std::vector<std::string> dlc_log_;  // result of the last "Add DLC..."
  void RefreshDlc();
};

}  // namespace launcher
