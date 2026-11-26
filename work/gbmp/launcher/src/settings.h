// gbmp_launcher - launcher settings (user_data\settings.toml) and the gbmp.exe command line.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace launcher {

namespace fs = std::filesystem;

struct Paths {
  fs::path exe_dir;    // folder of gbmp_launcher.exe (and gbmp.exe)
  fs::path data_dir;   // portable user_data folder (settings.toml, logs, backups)
  fs::path settings;   // data_dir / settings.toml
  fs::path logs;       // data_dir / logs
  fs::path backups;    // data_dir / backups
};

struct Settings {
  // Graphics
  int render_scale = 2;             // gpu.resolution_scale_x/y: 1..3
  std::string api = "d3d12";        // gpu.driver: d3d12 | vulkan
  std::string adapter_name;         // empty = automatic
  uint64_t adapter_luid = 0;        // LUID when the adapter was chosen (changes on reboot; name is the fallback)
  bool fxaa = false;                // gpu.xenos.swap_post_effect
  bool vsync = true;                // gpu.vsync
  bool cas = true;                  // gpu.xenos.present_cas (AMD FidelityFX CAS, D3D12 only)
  double cas_sharpness = 0.0;       // gpu.xenos.present_cas_sharpness, 0..1

  // Display
  bool fullscreen = false;          // ui.fullscreen
  int window_width = 1280;          // ui.window_width
  int window_height = 720;          // ui.window_height
  std::string monitor_name;         // empty = primary display; resolved to ui.monitor at launch
  bool letterbox = true;            // gpu.xenos.present_letterbox (keep 16:9)

  // Network
  int port = 1000;                  // gbmp.port
  int dir_port = 3100;              // gbmp.dir_port
  int instance = 0;                 // gbmp.instance (several copies on one PC)
  std::vector<std::string> hosts;   // gbmp.join: addresses a match search asks directly (Tailscale, ...)

  // Profile
  std::string gamertag;             // gbmp.gamertag
  std::string xuid;                 // gbmp.xuid, "0x0009..."; generated once per installation

  // Game
  std::string game_root = "game";   // title.game_root (relative to the exe folder or absolute)
  std::string user_root = "user";   // app.user_root: saves, statistics, achievements
  std::string after_play = "minimize";  // minimize | close | keep

  // Input
  bool focus_input = true;          // gbmp.focus_input
  std::string controller;           // "" first pad (default) | "any" (hid.shared_pads) | hid.user_device spec
  double left_deadzone = 0.0;       // hid.left_stick_deadzone (0..1)
  double right_deadzone = 0.0;      // hid.right_stick_deadzone

  // Launcher
  std::string language = "en";

  bool operator==(const Settings&) const = default;
};

/** Resolves the portable folders; data_override comes from --data <dir> (testing a second profile). */
Paths MakePaths(const fs::path& data_override);

/** Loads settings.toml (missing keys keep their defaults); false when the file does not exist. */
bool Load(const Paths& paths, Settings& s, std::string& error);
bool Save(const Paths& paths, const Settings& s, std::string& error);

/** New online XUID (high 16 bits 0x0009, 48 random bits), formatted "0x0009XXXXXXXXXXXX". */
std::string NewXuid();
bool ParseXuid(const std::string& text, uint64_t& xuid);
std::string FormatXuid(uint64_t xuid);
/** Gamertag rules of gbmp: 1..15 printable ASCII characters. */
bool ValidGamertag(const std::string& tag);

fs::path Resolve(const Paths& paths, const std::string& path);  // relative -> exe_dir / path

}  // namespace launcher
