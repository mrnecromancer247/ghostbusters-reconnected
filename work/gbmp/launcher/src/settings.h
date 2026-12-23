// gbmp_launcher - launcher settings (user_data\settings.toml) and the GBReconnected.exe command line.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace launcher {

namespace fs = std::filesystem;

struct Paths {
  fs::path exe_dir;    // folder of GBReconnected_Launcher.exe (and GBReconnected.exe)
  fs::path data_dir;   // portable user_data folder (settings.toml, logs, backups)
  fs::path settings;   // data_dir / settings.toml
  fs::path logs;       // data_dir / logs
  fs::path backups;    // data_dir / backups
};

struct Settings {
  // Graphics
  std::string renderer = "native";  // native: gbmp.nr_primary + gpu.driver=null, frame limit 30/60;
                                    // emulated: the Xenos emulation (gpu.driver), always the console's 30 FPS
  double native_scale = 2.0;        // gbmp.nr_render_scale: 1, 1.5, 2, 3
  int render_scale = 2;             // emulated: gpu.resolution_scale_x/y: 1..3
  std::string api = "d3d12";        // emulated: gpu.driver: d3d12 | vulkan
  std::string adapter_name;         // empty = automatic
  uint64_t adapter_luid = 0;        // LUID when the adapter was chosen (changes on reboot; name is the fallback)
  bool fxaa = false;                // gpu.xenos.swap_post_effect
  bool vsync = true;                // gpu.vsync
  bool cas = true;                  // gpu.xenos.present_cas (AMD FidelityFX CAS, D3D12 only)
  double cas_sharpness = 0.0;       // gpu.xenos.present_cas_sharpness, 0..1
  bool nvidia_max_performance = true;  // NVIDIA driver profile for the game: Prefer maximum performance
                                       // (written by the launcher at Play, nvidia_profile.cpp)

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
  std::string net_adapter;          // gbmp.public_ip = this adapter's IPv4 at Play ("" = automatic)

  // Profile
  std::string gamertag;             // gbmp.gamertag
  std::string xuid;                 // gbmp.xuid, "0x0009..."; generated once per installation

  // Game
  std::string game_root = "game";   // title.game_root (relative to the exe folder or absolute)
  std::string user_root = "user";   // app.user_root: saves, statistics, achievements
  std::string after_play = "minimize";  // minimize | close | keep
  bool gold_pack = true;            // gbmp.gold_pack: Golden Proton Pack (Gold Pack DLC)
  bool jumpsuit = true;             // gbmp.jumpsuit: Ghostbusters II shoulder patch (Jumpsuit DLC)
  bool ghoul_mayor = true;          // gbmp.ghoul_mayor: the Mayor and the Ghoul (Ghoul/Mayor Heads DLC)
  bool peck_zombie = false;         // gbmp.peck_zombie: Peck and the Zombie (on the disc, no package); off by default

  // Input
  bool focus_input = true;          // gbmp.focus_input
  bool vibration = true;            // hid.vibration
  std::string buttons = "xbox";     // gbmp.buttons: xbox | playstation (prompts, achievement toasts, launcher colours)
  std::string controller;           // "" first pad (default) | "any" (hid.shared_pads) | hid.user_device spec
  double left_deadzone = 0.0;       // hid.left_stick_deadzone (0..1)
  double right_deadzone = 0.0;      // hid.right_stick_deadzone
  bool keyboard = true;             // gbmp.keyboard: keyboard and mouse control the player
  double mouse_sensitivity = 1.0;   // gbmp.mouse_sensitivity (0.05..10)
  bool mouse_invert = false;        // gbmp.mouse_invert
  std::map<std::string, std::string> keys;  // changed gbmp.key_<action> values (others: the game's defaults)

  // Launcher
  std::string language = "en";
  bool background = false;  // launcher_background.jpg behind the options

  bool operator==(const Settings&) const = default;
};

/** Resolves the portable folders; data_override comes from --data <dir> (testing a second profile). */
Paths MakePaths(const fs::path& data_override);

/** The native renderer's options, shared with the game's F8 menu: <exe dir>\GBReconnected_graphics.toml (written
 *  by the game when the menu changes something, read by it at the start; video.cpp SaveGraphicsFile). The
 *  launcher does not pass these on the command line, which would override the menu's choices. */
struct NativeGraphics {
  bool ao = true;
  int ao_quality = 2;          // 1 low, 2 medium, 3 high
  double ao_strength = 0.3;    // 0..1
  bool cas = true;
  double cas_sharpness = 0.5;  // 0..1
  bool fxaa = false;           // FXAA, SMAA and MSAA: one at a time
  int fxaa_quality = 2;        // 1..3
  bool smaa = false;
  int smaa_quality = 2;        // 1..3 (SMAA presets MEDIUM, HIGH, ULTRA)
  bool msaa = false;
  int msaa_samples = 4;        // 2, 4 (8 is no longer offered)
  // Neural AA (the F8 menu's): on (one at a time with FXAA / SMAA / MSAA), its type (upscaler "dlss" with
  // dlss_preset "E" / "K" = DLAA E / K, "fsr3", "fsr4") and each type's sharpness (fsr_sharpness: the one in use).
  bool fsr = false;
  std::string upscaler = "fsr4";
  std::string dlss_preset = "K";
  double fsr_sharpness = 0.85;
  double sharpness[4] = {0.2, 0.2, 0.85, 0.85};  // dlaa_e, dlaa_k, fsr3, fsr4
  std::string aspect = "16:9"; // 16:9 | 21:9 (the F8 menu's Aspect ratio; 32:9 / window only by gbmp.aspect)
  std::string hud = "edges";   // at 21:9 the HUD at the screen's edges, or "16:9": in the 16:9 area
  double render_scale = 0;     // 1, 1.5, 2, 3 (the F8 menu's Resolution; 0: not in the file); kept equal to
                               // Settings::native_scale, which the launcher passes as gbmp.nr_render_scale
  std::string vsync = "on";    // off | on | mailbox | adaptive (the F8 menu's V-Sync; only kept here)
  bool fps = true;             // FPS counter
  bool ping = true;            // other players' round trips under the counter (F8 menu)

  bool operator==(const NativeGraphics&) const = default;
};
fs::path NativeGraphicsFile(const Paths& paths);
/** false when the file does not exist (defaults kept). */
bool LoadNativeGraphics(const Paths& paths, NativeGraphics& g);
bool SaveNativeGraphics(const Paths& paths, const NativeGraphics& g, std::string& error);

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
