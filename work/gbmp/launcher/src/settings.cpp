// gbmp_launcher - launcher settings (see settings.h).

#include "settings.h"

#include "../../src/gbmp_names.h"

#include <windows.h>
#include <bcrypt.h>

#include <format>
#include <fstream>
#include <sstream>

#define TOML_EXCEPTIONS 0
#include <toml.hpp>

namespace launcher {

Paths MakePaths(const fs::path& data_override) {
  Paths p;
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  p.exe_dir = fs::path(exe).parent_path();
  gbmp::names::MigrateOldFiles(p.exe_dir);  // gbmp.toml, gbmp_graphics.toml of an install updated in place
  p.data_dir = data_override.empty() ? p.exe_dir / "user_data"
                                     : (data_override.is_absolute() ? data_override : p.exe_dir / data_override);
  p.settings = p.data_dir / "settings.toml";
  p.logs = p.data_dir / "logs";
  p.backups = p.data_dir / "backups";
  std::error_code ec;
  fs::create_directories(p.data_dir, ec);
  return p;
}

fs::path Resolve(const Paths& paths, const std::string& path) {
  fs::path p = fs::path(reinterpret_cast<const char8_t*>(path.c_str()));
  return p.is_absolute() ? p : paths.exe_dir / p;
}

namespace {

template <typename T>
void Get(const toml::table& t, std::string_view section, std::string_view key, T& out) {
  if (auto v = t[section][key].value<T>()) out = *v;
}

}  // namespace

bool Load(const Paths& paths, Settings& s, std::string& error) {
  if (!fs::exists(paths.settings)) return false;
  auto result = toml::parse_file(paths.settings.u8string());
  if (!result) {
    error = std::format("{} (line {})", result.error().description(), result.error().source().begin.line);
    return false;
  }
  const toml::table& t = result.table();
  int64_t i = 0;
  auto get_int = [&](std::string_view sec, std::string_view key, int& out) {
    i = out;
    Get(t, sec, key, i);
    out = static_cast<int>(i);
  };
  Get(t, "graphics", "renderer", s.renderer);
  Get(t, "graphics", "native_scale", s.native_scale);
  get_int("graphics", "render_scale", s.render_scale);
  Get(t, "graphics", "api", s.api);
  Get(t, "graphics", "adapter_name", s.adapter_name);
  std::string luid;
  Get(t, "graphics", "adapter_luid", luid);
  s.adapter_luid = luid.empty() ? 0 : std::strtoull(luid.c_str(), nullptr, 0);
  Get(t, "graphics", "fxaa", s.fxaa);
  Get(t, "graphics", "vsync", s.vsync);
  Get(t, "graphics", "cas", s.cas);
  Get(t, "graphics", "cas_sharpness", s.cas_sharpness);
  Get(t, "graphics", "nvidia_max_performance", s.nvidia_max_performance);

  Get(t, "display", "fullscreen", s.fullscreen);
  get_int("display", "window_width", s.window_width);
  get_int("display", "window_height", s.window_height);
  Get(t, "display", "monitor", s.monitor_name);
  Get(t, "display", "letterbox", s.letterbox);

  get_int("network", "port", s.port);
  get_int("network", "dir_port", s.dir_port);
  get_int("network", "instance", s.instance);
  if (auto arr = t["network"]["hosts"].as_array()) {
    s.hosts.clear();
    for (auto& e : *arr)
      if (auto v = e.value<std::string>()) s.hosts.push_back(*v);
  }

  Get(t, "network", "adapter", s.net_adapter);

  Get(t, "profile", "gamertag", s.gamertag);
  Get(t, "profile", "xuid", s.xuid);

  Get(t, "game", "game_root", s.game_root);
  Get(t, "game", "user_root", s.user_root);
  Get(t, "game", "after_play", s.after_play);
  Get(t, "game", "gold_pack", s.gold_pack);
  Get(t, "game", "jumpsuit", s.jumpsuit);
  Get(t, "game", "ghoul_mayor", s.ghoul_mayor);
  Get(t, "game", "peck_zombie", s.peck_zombie);

  Get(t, "input", "focus_input", s.focus_input);
  Get(t, "input", "vibration", s.vibration);
  Get(t, "input", "buttons", s.buttons);
  if (s.buttons != "playstation") s.buttons = "xbox";
  Get(t, "input", "controller", s.controller);
  Get(t, "input", "left_deadzone", s.left_deadzone);
  Get(t, "input", "right_deadzone", s.right_deadzone);
  Get(t, "input", "keyboard", s.keyboard);
  Get(t, "input", "mouse_sensitivity", s.mouse_sensitivity);
  Get(t, "input", "mouse_invert", s.mouse_invert);
  s.keys.clear();
  if (auto keys = t["input"]["keys"].as_table())
    for (auto& [k, v] : *keys)
      if (auto text = v.value<std::string>()) s.keys[std::string(k.str())] = *text;

  Get(t, "launcher", "language", s.language);
  Get(t, "launcher", "background", s.background);

  s.render_scale = std::clamp(s.render_scale, 1, 3);
  s.renderer = "native";  // (the emulation is no longer offered; an old "emulated" setting moves to native)
  s.native_scale = std::clamp(s.native_scale, 1.0, 3.0);
  if (s.api != "d3d12" && s.api != "vulkan") s.api = "d3d12";
  s.instance = std::clamp(s.instance, 0, 7);
  s.left_deadzone = std::clamp(s.left_deadzone, 0.0, 1.0);
  s.cas_sharpness = std::clamp(s.cas_sharpness, 0.0, 1.0);
  s.right_deadzone = std::clamp(s.right_deadzone, 0.0, 1.0);
  s.mouse_sensitivity = std::clamp(s.mouse_sensitivity, 0.05, 10.0);
  return true;
}

bool Save(const Paths& paths, const Settings& s, std::string& error) {
  toml::array hosts;
  for (const auto& h : s.hosts) hosts.push_back(h);
  toml::table keys;
  for (const auto& [action, text] : s.keys) keys.insert(action, text);
  toml::table t{
      {"graphics", toml::table{{"renderer", s.renderer},
                               {"native_scale", s.native_scale},
                               {"render_scale", s.render_scale},
                               {"api", s.api},
                               {"adapter_name", s.adapter_name},
                               {"adapter_luid", std::format("0x{:016X}", s.adapter_luid)},
                               {"fxaa", s.fxaa},
                               {"vsync", s.vsync},
                               {"cas", s.cas},
                               {"cas_sharpness", s.cas_sharpness},
                               {"nvidia_max_performance", s.nvidia_max_performance}}},
      {"display", toml::table{{"fullscreen", s.fullscreen},
                              {"window_width", s.window_width},
                              {"window_height", s.window_height},
                              {"monitor", s.monitor_name},
                              {"letterbox", s.letterbox}}},
      {"network", toml::table{{"port", s.port}, {"dir_port", s.dir_port}, {"instance", s.instance}, {"hosts", hosts},
                                          {"adapter", s.net_adapter}}},
      {"profile", toml::table{{"gamertag", s.gamertag}, {"xuid", s.xuid}}},
      {"game", toml::table{{"game_root", s.game_root},
                           {"user_root", s.user_root},
                           {"after_play", s.after_play},
                           {"gold_pack", s.gold_pack},
                           {"jumpsuit", s.jumpsuit},
                           {"ghoul_mayor", s.ghoul_mayor},
                           {"peck_zombie", s.peck_zombie}}},
      {"input", toml::table{{"focus_input", s.focus_input},
                            {"vibration", s.vibration},
                            {"buttons", s.buttons},
                            {"controller", s.controller},
                            {"left_deadzone", s.left_deadzone},
                            {"right_deadzone", s.right_deadzone},
                            {"keyboard", s.keyboard},
                            {"mouse_sensitivity", s.mouse_sensitivity},
                            {"mouse_invert", s.mouse_invert},
                            {"keys", keys}}},
      {"launcher", toml::table{{"language", s.language}, {"background", s.background}}},
  };
  std::error_code ec;
  fs::create_directories(paths.data_dir, ec);
  const fs::path tmp = paths.settings.string() + ".tmp";
  {
    std::ofstream f(tmp, std::ios::trunc);
    if (!f) {
      error = "cannot write " + tmp.string();
      return false;
    }
    f << "# gbmp launcher settings (written by GBReconnected_Launcher.exe)\n\n" << t << "\n";
  }
  fs::rename(tmp, paths.settings, ec);
  if (ec) {
    error = ec.message();
    return false;
  }
  return true;
}

fs::path NativeGraphicsFile(const Paths& paths) {
  return paths.exe_dir / gbmp::names::kGraphicsFile;
}

bool LoadNativeGraphics(const Paths& paths, NativeGraphics& g) {
  if (!fs::exists(NativeGraphicsFile(paths))) return false;
  auto result = toml::parse_file(NativeGraphicsFile(paths).u8string());
  if (!result) return false;
  const toml::table& t = result.table();
  auto flag = [&](const char* key, bool& out) {
    if (auto v = t[key].value<bool>()) out = *v;
    else if (auto i = t[key].value<int64_t>()) out = *i != 0;
  };
  auto number = [&](const char* key, double& out) {
    if (auto v = t[key].value<double>()) out = *v;
  };
  auto integer = [&](const char* key, int& out) {
    if (auto v = t[key].value<double>()) out = static_cast<int>(*v);
  };
  flag("ao", g.ao);
  integer("ao_quality", g.ao_quality);
  number("ao_strength", g.ao_strength);
  flag("cas", g.cas);
  number("cas_sharpness", g.cas_sharpness);
  flag("fxaa", g.fxaa);
  integer("fxaa_quality", g.fxaa_quality);
  flag("smaa", g.smaa);
  integer("smaa_quality", g.smaa_quality);
  flag("msaa", g.msaa);
  integer("msaa_samples", g.msaa_samples);
  flag("fsr", g.fsr);
  if (auto v = t["upscaler"].value<std::string>()) g.upscaler = *v == "dlss" || *v == "fsr3" ? *v : "fsr4";
  if (auto v = t["dlss_preset"].value<std::string>()) g.dlss_preset = *v == "E" ? "E" : "K";
  number("fsr_sharpness", g.fsr_sharpness);
  {
    const char* keys[4] = {"sharpness_dlaa_e", "sharpness_dlaa_k", "sharpness_fsr3", "sharpness_fsr4"};
    for (int i = 0; i < 4; ++i) {
      number(keys[i], g.sharpness[i]);
      g.sharpness[i] = std::clamp(g.sharpness[i], 0.0, 1.0);
    }
  }
  if (auto v = t["aspect"].value<std::string>()) g.aspect = *v;
  if (auto v = t["hud"].value<std::string>()) g.hud = *v == "16:9" ? "16:9" : "edges";
  number("render_scale", g.render_scale);
  if (auto v = t["vsync"].value<std::string>())
    g.vsync = *v == "off" || *v == "adaptive" ? *v : "on";  // ("mailbox" of 1.2.0: On, as the game)
  flag("fps", g.fps);
  flag("ping", g.ping);
  // The game's own limits (video.cpp LoadGraphicsFile).
  g.ao_quality = std::clamp(g.ao_quality, 1, 3);
  g.ao_strength = std::clamp(g.ao_strength, 0.0, 1.0);
  g.cas_sharpness = std::clamp(g.cas_sharpness, 0.0, 1.0);
  g.fxaa_quality = std::clamp(g.fxaa_quality, 1, 3);
  g.smaa_quality = std::clamp(g.smaa_quality, 1, 3);
  g.msaa_samples = g.msaa_samples >= 4 ? 4 : 2;
  if (g.render_scale > 0) g.render_scale = std::clamp(g.render_scale, 1.0, 3.0);
  if (g.fsr) g.fxaa = g.smaa = g.msaa = false;  // (the game's order: neural AA kept, then MSAA, then SMAA)
  if (g.msaa) g.fxaa = g.smaa = false;
  if (g.smaa) g.fxaa = false;
  return true;
}

bool SaveNativeGraphics(const Paths& paths, const NativeGraphics& g, std::string& error) {
  // The same text the game writes (video.cpp SaveGraphicsFile).
  const std::string text = std::format(
      "# gbmp graphics options, written by the F8 menu. --gbmp.nr_* options on the command line win over these.\n"
      "ao = {}\nao_quality = {}\nao_strength = {:.2f}\ncas = {}\ncas_sharpness = {:.2f}\n"
      "fxaa = {}\nfxaa_quality = {}\nsmaa = {}\nsmaa_quality = {}\nmsaa = {}\nmsaa_samples = {}\n"
      "fsr = {}\nupscaler = \"{}\"\ndlss_preset = \"{}\"\nfsr_sharpness = {:.2f}\n"
      "sharpness_dlaa_e = {:.2f}\nsharpness_dlaa_k = {:.2f}\nsharpness_fsr3 = {:.2f}\nsharpness_fsr4 = {:.2f}\n"
      "aspect = \"{}\"\nhud = \"{}\"\nrender_scale = {:g}\nvsync = \"{}\"\nfps = {}\nping = {}\n",
      g.ao, g.ao_quality, g.ao_strength, g.cas, g.cas_sharpness, g.fxaa, g.fxaa_quality, g.smaa, g.smaa_quality,
      g.msaa, g.msaa_samples, g.fsr, g.upscaler, g.dlss_preset, g.fsr_sharpness, g.sharpness[0], g.sharpness[1],
      g.sharpness[2], g.sharpness[3], g.aspect, g.hud, g.render_scale > 0 ? g.render_scale : 2.0, g.vsync, g.fps, g.ping);
  const fs::path file = NativeGraphicsFile(paths);
  const fs::path tmp = file.string() + ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) {
      error = "cannot write " + tmp.string();
      return false;
    }
    f << text;
  }
  std::error_code ec;
  fs::rename(tmp, file, ec);
  if (ec) {
    error = ec.message();
    return false;
  }
  return true;
}

std::string FormatXuid(uint64_t xuid) {
  return std::format("0x{:016X}", xuid);
}

bool ParseXuid(const std::string& text, uint64_t& xuid) {
  char* end = nullptr;
  xuid = std::strtoull(text.c_str(), &end, 0);
  return end && *end == 0 && ((xuid >> 48) & 0xFFFF) == 0x9 && (xuid & 0xFFFFFFFFFFFFull) != 0;
}

std::string NewXuid() {
  uint64_t r = 0;
  while ((r & 0xFFFFFFFFFFFFull) == 0)
    BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&r), sizeof(r), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
  return FormatXuid((0x0009ull << 48) | (r & 0xFFFFFFFFFFFFull));
}

bool ValidGamertag(const std::string& tag) {
  if (tag.empty() || tag.size() > 15) return false;
  for (unsigned char c : tag)
    if (c < 32 || c > 126) return false;
  return true;
}

}  // namespace launcher
