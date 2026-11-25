// gbmp - project settings (scope "gbmp"), registered in GbmpApp::OnConfigure.
// Set on the command line, e.g. --gbmp.instance=1 --gbmp.gamertag=Ray --gbmp.xuid=0x000900004742000A,
// or via env REX_GBMP_INSTANCE / REX_GBMP_GAMERTAG / REX_GBMP_XUID.
#pragma once

#include <rex/setting.h>

#include <string>

namespace gbmp {

class GbmpSettings : public rex::SettingOwner {
 public:
  GbmpSettings() : SettingOwner("gbmp") {}

  REX_SETTING(rex::i32, instance, 0,
              "Instance number on this PC (0..7): default XUID/gamertag and, later, port offset",
              rex::Range{0, 7}, rex::kStartupOnly);
  REX_SETTING(std::string, xuid, "0",
              "Online XUID of user 0, hex (high 16 bits must be 0x0009). 0 = 0x0009000047420001 + instance",
              rex::kStartupOnly);
  REX_SETTING(std::string, gamertag, "",
              "Gamertag of user 0, up to 15 ASCII chars. Empty = GBPlayer<instance+1>", rex::kStartupOnly);
  REX_SETTING(bool, focus_input, true,
              "Gamepad input reaches the title only while this window has focus (several instances on one PC)");

  // ---- 5.2 direct UDP networking (gbmp_transport / gbmp_xnet) ----
  REX_SETTING(std::string, net_mode, "off", "off | host | join: direct UDP play without Xbox LIVE servers",
              rex::Allowed("off", "host", "join"), rex::kStartupOnly);
  REX_SETTING(std::string, join, "",
              "join mode: host address IP[:dir_port] (default dir_port = gbmp.dir_port of instance 0)",
              rex::kStartupOnly);
  REX_SETTING(std::string, bind_ip, "0.0.0.0", "Local IPv4 the real sockets bind to", rex::kStartupOnly);
  REX_SETTING(std::string, public_ip, "",
              "IPv4 put into this instance's XNADDR (what peers send to). Empty = first non-loopback IPv4",
              rex::kStartupOnly);
  REX_SETTING(rex::i32, port, 1000,
              "Real UDP port of the title's VDP socket (the title still sees 1000); + 10 * instance",
              rex::Range{1, 65000}, rex::kStartupOnly);
  REX_SETTING(rex::i32, dir_port, 3100, "UDP port of the session directory; + 10 * instance",
              rex::Range{1, 65000}, rex::kStartupOnly);

  // ---- FPS stage 2: rendering decoupled from the 30 Hz simulation (gbmp_frame.cpp) ----
  REX_SETTING(bool, decouple, true,
              "Simulation on a fixed 29.98 Hz clock with the engine's fixed step; frames drawn in between "
              "at gbmp.render_fps. false = the title's own pacing (two vblanks per frame)",
              rex::kStartupOnly);
  REX_SETTING(rex::i32, render_fps, 60,
              "Frames drawn per second in a match with gbmp.decouple (0 = no limit). Vsync is gpu.vsync",
              rex::Range{0, 1000});
  REX_SETTING(bool, interp_camera, true,
              "FPS stage 3: the camera of each drawn frame is interpolated between the last two simulation ticks "
              "(only what is drawn; the simulation keeps the tick's camera)");
  REX_SETTING(bool, interp_objects, true,
              "FPS stage 4: character, object and bone matrices of each drawn frame are interpolated between the "
              "last two simulation ticks (only what is drawn)");
  REX_SETTING(bool, interp_bones, true, "With interp_objects: blend skinned bone matrices between ticks");
  REX_SETTING(bool, interp_rigid, true, "With interp_objects: blend rigid model node matrices between ticks");
  REX_SETTING(bool, interp_effects, true,
              "FPS stage 5: effects (proton beam, ...) of each drawn frame are interpolated between the last two ticks");
  REX_SETTING(bool, interp_particles, true,
              "With interp_effects: particles drawn on their path between the last two ticks (position - "
              "velocity x (1 - alpha) x dt)");
  REX_SETTING(bool, effects_debug, false, "Diagnostics: capture effect data of two consecutive ticks to reports/run");
  REX_SETTING(bool, start_trace, false,
              "Diagnostics: log Net-Z job steps (session start / arbitration), their retries, the pre-match wait "
              "loop and CGame::loop with the main thread's frame state (gbmp-start lines)");
  REX_SETTING(bool, frame_log, true, "Log frame pacing statistics once per second (gbmp-frame lines)");
  REX_SETTING(rex::i32, decouple_check, 0,
              "Diagnostics: number of memory comparisons around render-only frames to log (0 = off)",
              rex::Range{0, 100});
};

/** The settings object (function-local static). */
GbmpSettings& Settings();

/** Resolved values for user 0 (computed once, after the settings are loaded). */
rex::u64 UserXuid();
const std::string& UserGamertag();

/** XUID that SDK 0.11 keeps internally for its single profile (src/xam/user_profile.cpp:25). */
constexpr rex::u64 kSdkProfileXuid = 0xB13EBABEBABEBABEull;

/** Online XUID check (xenia kernel.h IsOnlineXUID): high 16 bits == 0x0009. */
constexpr bool IsOnlineXuid(rex::u64 xuid) {
  return ((xuid >> 48) & 0xFFFF) == 0x9;
}

}  // namespace gbmp
