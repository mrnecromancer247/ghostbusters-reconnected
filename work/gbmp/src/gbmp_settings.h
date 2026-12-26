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
  REX_SETTING(std::string, buttons, "xbox",
              "Button prompts: xbox (Xbox 360) or playstation (the PS3 art on the same disc)",
              rex::Allowed("xbox", "playstation"), rex::kStartupOnly);
  REX_SETTING(bool, xbox_text, false,
              "Keep 'Xbox LIVE' / 'Xbox 360' / 'Xbox' in the title's texts. false = replaced (online, "
              "Controller, ...)",
              rex::kStartupOnly);
  REX_SETTING(bool, gold_pack, true,
              "Golden Proton Pack when the Gold Pack DLC is in the dlc folder (the title's option is in the "
              "single player menu only)");
  REX_SETTING(bool, jumpsuit, true,
              "Ghostbusters II shoulder patch when the Ghostbusters Jumpsuit DLC is in the dlc folder (the "
              "title's option is in the single player menu only)");
  REX_SETTING(bool, ghoul_mayor, true,
              "The Mayor and the Ghoul among the multiplayer characters when the Ghoul/Mayor Heads DLC is in the "
              "dlc folder");
  REX_SETTING(bool, peck_zombie, false,
              "Peck and the Zombie among the multiplayer characters (their art is on the disc; no package). Off by default");
  REX_SETTING(bool, input_log, false,
              "Diagnostics: log user 0's gamepad state as the title reads it (gbmp-input lines) whenever it changes "
              "noticeably, with the window focus and the call's result");

  // ---- keyboard and mouse (gbmp_keyboard.cpp) ----
  // Each key_* value is a comma separated list of key names (the SDK's: W, Space, Shift, Escape,
  // Return, Up, LMB, RMB, MMB, Mouse4, Mouse5, WheelUp, WheelDown, ...); empty = unbound.
  REX_SETTING(bool, keyboard, true,
              "Keyboard and mouse control user 0 together with the gamepad (layout of the PC version; menus: "
              "arrows, Enter, Escape)");
  REX_SETTING(double, mouse_sensitivity, 1.0,
              "Mouse look speed: 1 = 0.002 rad (0.11 degrees) of aim per pixel of mouse motion",
              rex::Range{0.05, 10.0});
  REX_SETTING(bool, mouse_invert, false, "Mouse look: moving the mouse forward looks down");
  REX_SETTING(std::string, key_forward, "W", "Move forward (left stick up)");
  REX_SETTING(std::string, key_back, "S", "Move back (left stick down)");
  REX_SETTING(std::string, key_left, "A", "Move left (left stick left)");
  REX_SETTING(std::string, key_right, "D", "Move right (left stick right)");
  REX_SETTING(std::string, key_primary_fire, "LMB", "Primary fire (right trigger)");
  REX_SETTING(std::string, key_secondary_fire, "RMB", "Secondary fire / slam (left trigger)");
  REX_SETTING(std::string, key_proton_pack, "1", "Select the Proton Pack (d-pad up)");
  REX_SETTING(std::string, key_dark_matter, "2", "Select the Dark Matter Generator (d-pad left)");
  REX_SETTING(std::string, key_slime, "3", "Select the Plasm Distribution System (d-pad down)");
  REX_SETTING(std::string, key_meson, "4", "Select the Composite Particle System (d-pad right)");
  REX_SETTING(std::string, key_vent, "R", "Vent the Proton Pack (right shoulder)");
  REX_SETTING(std::string, key_capture_stream, "Shift", "Capture stream, held (left shoulder)");
  REX_SETTING(std::string, key_interact, "E", "Interact / pick up the trap / revive (A)");
  REX_SETTING(std::string, key_jump, "Space", "Jump / evade / sprint (B)");
  REX_SETTING(std::string, key_trap, "F", "Throw the ghost trap (X)");
  REX_SETTING(std::string, key_pke, "X", "PKE meter / paragoggles (Y)");
  REX_SETTING(std::string, key_pause, "Escape", "Pause menu in a match (Start)");
  REX_SETTING(std::string, key_field_guide, "Tab", "Field guide shortcut (Back)");
  REX_SETTING(std::string, key_menu_up, "Up", "Menus: up (d-pad up)");
  REX_SETTING(std::string, key_menu_down, "Down", "Menus: down (d-pad down)");
  REX_SETTING(std::string, key_menu_left, "Left", "Menus: left (d-pad left)");
  REX_SETTING(std::string, key_menu_right, "Right", "Menus: right (d-pad right)");
  REX_SETTING(std::string, key_menu_accept, "Return", "Menus: accept (A)");
  REX_SETTING(std::string, key_menu_back, "Escape,Backspace",
              "Menus: back (B). A key also bound to the pause menu acts as back while a menu is open");

  // ---- 5.2 direct UDP networking (gbmp_transport / gbmp_xnet) ----
  REX_SETTING(std::string, net_mode, "auto",
              "auto | host | join | off: direct UDP play without Xbox LIVE servers. auto: the title decides "
              "(Create Match publishes the session, a match search asks every network adapter and gbmp.join)",
              rex::Allowed("auto", "off", "host", "join"), rex::kStartupOnly);
  REX_SETTING(std::string, join, "",
              "Host addresses IP[:dir_port] separated by ',' that a match search asks directly (for networks "
              "without broadcast, e.g. Tailscale). join mode without it: broadcast like auto. Default dir_port = "
              "gbmp.dir_port of instance 0",
              rex::kStartupOnly);
  REX_SETTING(std::string, bind_ip, "0.0.0.0", "Local IPv4 the real sockets bind to", rex::kStartupOnly);
  REX_SETTING(std::string, public_ip, "",
              "IPv4 put into this instance's XNADDR. Empty = the route to the first gbmp.join address, else the "
              "first non-loopback IPv4. Peers are reached at the address their packets come from, and a host "
              "tells each client the address of the adapter its search came in through",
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
  REX_SETTING(rex::i32, native_hz, 0,
              "Experiment (with gbmp.decouple=false): the engine's own frame rate lock in a match, as the PC "
              "version's Lock to 30/60Hz menu item: simulation and rendering at this rate with real-time dt. "
              "0 = off", rex::Range{0, 240});
  REX_SETTING(bool, native_hz_vblank, true,
              "With native_hz 30 or less (the F8 menu's frame limit 30) and the native renderer: each frame's "
              "picture is presented twice, so V-Sync shows it exactly two refreshes and 30 fps moves evenly. "
              "The simulation's dt stays the real time");
  REX_SETTING(bool, swap_at_once, true,
              "In a match with native_hz over 30 and V-Sync Off, Adaptive or Mailbox: a frame that missed the "
              "console's vertical blank is swapped at once instead of at the next one (33 ms instead of 18)");
  REX_SETTING(bool, physics_real_time, true,
              "With native_hz over 30: the physics' two steps a frame cover the frame's real time (down to 30 "
              "fps, the console's step) instead of 1 / native_hz, so physics keeps its speed when the fps drops");
  REX_SETTING(bool, frame_wait_sleep, true,
              "The engine's frame rate wait sleeps on a high-resolution timer instead of polling the clock "
              "the whole time (less CPU load and heat; the last 0.8 ms is still the engine's own wait)");
  REX_SETTING(bool, measure, false,
              "Diagnostics: once a second in a match, log the game clock against real time and the camera's "
              "horizontal speed (gbmp-measure lines)");
  REX_SETTING(bool, native_hz_counters, true,
              "With native_hz: the engine's frame counters (AI visibility windows, streaming) keep counting "
              "30 a second");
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
  REX_SETTING(bool, ghost_interp, false,
              "Network copies of ghosts (client): the ghost's movement target is interpolated between the last "
              "two network samples (shown ~one sample interval, ~100-150 ms, behind the host) instead of "
              "standing still and jumping; the game's steering follows it (gbmp_ghostmove.cpp). Experimental: worse "
              "than the original with the host's uneven samples (1-9 a second)", rex::kStartupOnly);
  REX_SETTING(double, ghost_snap_distance, 0.0,
              "Network copies of ghosts (client): distance from the movement target past which the game puts "
              "the ghost there at once instead of steering (5 = the original; 0 = always: the copy follows the host's "
              "samples exactly, for use with ghost_send_hz on the host)", rex::Range{0.0, 100.0});
  REX_SETTING(double, ghost_smooth_ms, 33.34,
              "Network copies of ghosts (client): the copy's placement is moved on by the sample's velocity "
              "each frame and pulled to the host's target with this time constant in ms (0 = off); the game "
              "object itself is placed there (use with ghost_snap_distance 0 and ghost_send_hz on the host)",
              rex::Range{0.0, 500.0});
  REX_SETTING(double, ghost_send_hz, 60.0,
              "Ghosts on the host: send the ghost's movement (real position + velocity) at least this many "
              "times a second of game time instead of only when the clients' extrapolation drifts (0 = the "
              "original dead-reckoning rule, 3-8 a second; 60 = every frame)", rex::Range{0.0, 60.0});
  REX_SETTING(double, physics_send_hz, 30.0,
              "Moving physics objects on the host (thrown bottles, physics projectiles, debris): send their "
              "movement at least this many times a second of game time while they move instead of only when "
              "the clients' straight-line extrapolation drifts (0 = the original rule, a few times a second for "
              "an object on an arc; 60 = every frame; gbmp_physsend.cpp)", rex::Range{0.0, 60.0});
  REX_SETTING(double, physics_send_speed, 1.0,
              "Moving physics objects on the host: speed in units a second from which physics_send_hz applies "
              "(the object stays included 0.5 s after it slows down)", rex::Range{0.0, 100.0});
  REX_SETTING(double, physics_snap_distance, 0.0,
              "Network copies of moving physics objects (client: thrown objects, ghosts' lobbed energy balls): "
              "distance from the movement target past which the game puts the object there at once instead of "
              "steering (5 = the original: the copy flew on its own and was snapped back several units twice a "
              "flight; 0 = always: the copy follows the host's samples, for use with physics_send_hz on the host)",
              rex::Range{0.0, 100.0});
  REX_SETTING(bool, physics_send_log, false,
              "Diagnostics: every 5 s log per physics object class how often its movement was judged / sent / "
              "forced (host) and how often copies were applied and jumped (client) - gbmp-physsend lines",
              rex::kStartupOnly);
  REX_SETTING(bool, side_dodge_fix, true,
              "Ghoul and Mayor (Ghoul/Mayor Heads DLC): their skeleton files "
              "lack the multiplayer side jump with the proton pack, so they could not dodge left / right; use the "
              "single-player side jump animation for them (gbmp_animfix.cpp)", rex::kStartupOnly);
  REX_SETTING(bool, statue_wave_fix, true,
              "Survival, museum Egypt, wave 9 (host): statues no possessor ever entered cannot be destroyed, so the "
              "wave never ended once its possessors were all trapped (a bug of the original); then they are "
              "removed and the wave ends (gbmp_waves.cpp)", rex::kStartupOnly);
  REX_SETTING(bool, native_memory, true,
              "Performance: the game's memcpy / memmove / memset run as one host call each instead of the "
              "recompiled byte / word loops, with the same result (gbmp_memfast.cpp); false = original code",
              rex::kStartupOnly);
  REX_SETTING(bool, golem_target_fix, true,
              "Golems such as KeyHead (Lost Island Survival): on a client they could not be targeted (no red "
              "reticle, no health ring with the proton stream) because only the host's AI marks them "
              "targetable (a bug of the original); the client marks them as the host does (gbmp_golemfix.cpp)",
              rex::kStartupOnly);
  REX_SETTING(double, hunter_aim_hz, 30.0,
              "Hunters: how many times a second the own hunter's aim (upper body yaw / pitch) may be sent when it "
              "changes; the original is at most 15 a second and only past 1 degree (0 = original), 60 = every "
              "frame. The other players see the upper body move smoothly (gbmp_hunteraim.cpp)",
              rex::Range{0.0, 60.0}, rex::kStartupOnly);
  REX_SETTING(bool, ghost_send_log, false,
              "Diagnostics (host): every 5 s log how the ghosts' network movement value is captured, judged by "
              "its dead-reckoning send policy and packed, per ghost (gbmp-ghostsend lines)", rex::kStartupOnly);
  REX_SETTING(bool, shot_compensation, true,
              "A client's shotgun / railgun / slow ball shots and Boson Darts: the client tells the host which ghost a shot was fired at and "
              "how exactly, and the host fires it at its own ghost the same way, so that what hits on the "
              "client's screen does damage in spite of the ping (host and client both need it; "
              "gbmp_shotaim.cpp); false = the original", rex::kStartupOnly);
  REX_SETTING(bool, beam_compensation, true,
              "A client's proton beam: the client tells the host how much its beam hurt each enemy, and the host adds "
              "what its own copy of the beam missed (all but three bosses; host and client both need it; gbmp_shotaim.cpp); false = the original", rex::kStartupOnly);
  REX_SETTING(bool, tether_wait, true,
              "A client's slime tether with one end laid waits up to 2 s on the host for the message that names the "
              "ghost its second end is on, in place of being dropped when the client's thrower is put away (host; "
              "gbmp_shotaim.cpp); false = the original", rex::kStartupOnly);
  REX_SETTING(bool, hit_log, false,
              "Diagnostics (host and client): log the hunters' shotgun / railgun shots, their hits on ghosts and "
              "every change of the slime tethers (gbmp-hit lines, gbmp_hitlog.cpp)", rex::kStartupOnly);
  REX_SETTING(bool, net_update_log, false,
              "Diagnostics: every 5 s log how often Net-Z sends and receives UPDATE messages per duplicated "
              "object and dataset (gbmp-netupd lines)", rex::kStartupOnly);
  REX_SETTING(bool, frame_log, true, "Log frame pacing statistics once per second (gbmp-frame lines)");
  REX_SETTING(rex::i32, decouple_check, 0,
              "Diagnostics: number of memory comparisons around render-only frames to log (0 = off)",
              rex::Range{0, 100});

  REX_SETTING(std::string, pacing_ab, "",
              "Frame pacing A/B test: modes separated by ';', each a ','-list of setting=value pairs "
              "(e.g. gpu.vsync=true,gpu.vblank_source=display), applied in turn every pacing_ab_seconds "
              "and marked in gpu.pacing_log. Empty = off", rex::kStartupOnly);
  REX_SETTING(bool, late_frame_start, false,
              "Lower input latency: after each Flip, wait so the next frame (pad read, simulation, "
              "render) starts as late as its own recent cost allows before the next Flip is due. "
              "The title still flips every 2 guest vblanks, so the simulation rate does not change");
  REX_SETTING(rex::f64, late_frame_margin_ms, 6.0,
              "late_frame_start: time kept free before the next Flip is due, on top of the slowest "
              "of the last 60 frames", rex::Range{2.0, 30.0});
  REX_SETTING(rex::i32, pacing_ab_seconds, 30, "Seconds per pacing_ab mode", rex::Range{5, 3600},
              rex::kStartupOnly);

  // ---- native renderer, stage 0: D3D instrumentation (gbmp_d3dtrace.cpp); measures, changes nothing ----
  REX_SETTING(bool, d3d_stats, false,
              "Log D3D call counts once per second (gbmp-d3d lines): frames, draws, clears, resolves, tiling, "
              "exports, render target changes, shaders created");
  REX_SETTING(rex::i32, d3d_trace_frames, 0,
              "D3D trace: on F7 (or d3d_trace_after_s) write every D3D call, draw state and profiler zone of "
              "this many frames to <exe dir>\\d3dtrace\\trace_<n>.txt (tools/nr/trace_summary.py). 0 = off",
              rex::Range{0, 600});
  REX_SETTING(rex::i32, d3d_trace_after_s, 0,
              "D3D trace: also start one automatically this many seconds after the first frame (0 = only F7)",
              rex::Range{0, 36000});
  REX_SETTING(bool, d3d_dump_shaders, false,
              "Write every shader container the title creates to <exe dir>\\d3dtrace\\shaders\\<hash>.vs|ps "
              "(game data: never commit or distribute)");

  // ---- native renderer, stage 1 (src/nr) ----
  REX_SETTING(bool, nr_window, false,
              "Native renderer: open the comparison window (Vulkan through plume) beside the emulated one",
              rex::kStartupOnly);
  REX_SETTING(bool, nr_primary, false,
              "Native renderer as the game's renderer: it presents in the game window and the Xenos emulation "
              "draws nothing (start with --gpu.driver=null). Overrides nr_window",
              rex::kStartupOnly);
  REX_SETTING(std::string, nr_gpu, "",
              "Native renderer: part of the name of the Vulkan device to use (e.g. Intel, NVIDIA); empty = the "
              "fastest kind (discrete first). The devices found are listed in the log",
              rex::kStartupOnly);
  REX_SETTING(bool, nr_draw_worker, true,
              "Native renderer: the game's thread only records each Direct3D call; a thread of its own reads the "
              "game's state and draws (the game's main thread is the limit of the frame rate: this takes ~5 ms a "
              "frame off it). Env NG2_DRAW_WORKER=0/1 overrides",
              rex::kStartupOnly);
  REX_SETTING(bool, nr_sync_pipelines, false,
              "Native renderer: make a pipeline at the first draw that needs it (a short hitch the first time an "
              "effect appears) instead of in the background (the effect is left out until it is made). Pipelines "
              "made are listed in cache\gbmp_pipelines.bin and made in the background at the next start",
              rex::kStartupOnly);
  REX_SETTING(rex::i32, nr_interpolation, 0,
              "Native renderer: frame interpolation (ng2recomp's): pictures between the game's 30 frames a second "
              "from its own draws, constants part of the way. 0 off, 1 a picture each display refresh, 2 each "
              "second refresh, 3 one picture between the game's frames. Experimental",
              rex::Range{0, 3});
  REX_SETTING(std::string, aspect, "16:9",
              "Native renderer: aspect ratio of the picture. 16:9 (the original), 21:9 (64:27, 2560x1080 / "
              "3440x1440 class screens), 32:9, or window (the window's own shape, 16:9 to 32:9). Wider shows more "
              "at the sides (gbmp_aspect.cpp). The F8 menu changes 16:9 / 21:9 and keeps it in GBReconnected_graphics.toml",
              rex::Allowed("16:9", "21:9", "32:9", "window"), rex::kStartupOnly);
  REX_SETTING(rex::i32, nr_show_every, 1,
              "Native renderer: show only every n-th frame (the others are drawn, not presented). With "
              "nr_window and native_hz=60, 2 shows the same game at the console's 30 fps beside the emulated "
              "window at 60", rex::Range{1, 8}, rex::kStartupOnly);
  REX_SETTING(double, nr_render_scale, 1.0,
              "Native renderer: internal resolution, render targets at this many times the game's size each way "
              "(1, 1.5, 2-8; 1.5 is 1920x1080 from 720p)",
              rex::Range{1.0, 8.0}, rex::kStartupOnly);
  REX_SETTING(rex::i32, nr_ao, 2,
              "Native renderer: ambient occlusion (GTAO, contact shadows in corners and under objects) at the "
              "start. 0 off, 1 low, 2 medium (half resolution), 3 high (full resolution, about 4x the cost). "
              "F8 in the game opens a menu to change it",
              rex::Range{0, 3}, rex::kStartupOnly);
  REX_SETTING(double, nr_ao_strength, 0.3,
              "Native renderer: ambient occlusion strength at the start, 0-1 (1: full)",
              rex::Range{0.0, 1.0}, rex::kStartupOnly);
  REX_SETTING(bool, nr_cas, true,
              "Native renderer: contrast adaptive sharpening (CAS) of the picture, before the HUD, at the start",
              rex::kStartupOnly);
  REX_SETTING(double, nr_cas_sharpness, 0.2, "Native renderer: CAS sharpness at the start, 0-1",
              rex::Range{0.0, 1.0}, rex::kStartupOnly);
  REX_SETTING(rex::i32, nr_fxaa, 0,
              "Native renderer: FXAA on the picture, before the HUD, at the start (for old / integrated GPUs, "
              "where MSAA costs too much). 0 off, 1 low, 2 medium, 3 high",
              rex::Range{0, 3}, rex::kStartupOnly);
  REX_SETTING(rex::i32, nr_smaa, 0,
              "Native renderer: SMAA 1x on the picture, before the HUD, at the start (sharper edges than FXAA, "
              "cheaper than MSAA). 0 off, 1 low, 2 medium, 3 high (SMAA presets MEDIUM, HIGH, ULTRA). FXAA, SMAA "
              "and MSAA are one at a time",
              rex::Range{0, 3}, rex::kStartupOnly);
  REX_SETTING(bool, nr_fsr, false,
              "Native renderer: AMD FSR 3.1 upscaling / temporal anti-aliasing of the scene at the start (motion vectors "
              "from the camera and from objects that move on their own; needs amd_fidelityfx_loader_vk.dll and amd_fidelityfx_upscaler_vk.dll next to the "
              "executable). Replaces FXAA, SMAA and MSAA",
              rex::kStartupOnly);
  REX_SETTING(rex::i32, nr_fsr_mode, 0,
              "Native renderer: FSR mode at the start: 0 native (anti-aliasing only), 1 Quality (scene at 1/1.5 of the "
              "render scale), 2 Performance (1/2), 3 Ultra Performance (1/3); the scene's scale goes in halves and "
              "never below 1x (720p), so the nearest one that fits",
              rex::Range{0, 3}, rex::kStartupOnly);
  REX_SETTING(double, nr_fsr_sharpness, 0.5, "Native renderer: FSR's own sharpening (RCAS), 0 off - 1",
              rex::Range{0.0, 1.0}, rex::kStartupOnly);
  REX_SETTING(rex::i32, nr_msaa, 0,
              "Native renderer: MSAA samples for the game's multisampled targets at the start. 0 off (the F8 "
              "menu then offers 4x), 2 (the game's own), 4, 8 (8 only here: the F8 menu and the launcher offer 2x and 4x)",
              rex::Range{0, 8}, rex::kStartupOnly);
  REX_SETTING(rex::i32, nr_present_mode, 3,
              "Native renderer: V-Sync at the start. 0 off (Immediate: may tear), 1 on (FIFO), 2 Mailbox (the "
              "newest frame, no tearing), 3 Adaptive (FIFO, but a late frame is shown at once and may tear). A mode "
              "the display does not offer: 1. The game's speed does not change. The frame limit 30 always uses 1",
              rex::Range{0, 3}, rex::kStartupOnly);
  REX_SETTING(bool, nr_fps, true,
              "Native renderer: an FPS counter in the window's top-right corner (the F8 menu turns it off)",
              rex::kStartupOnly);
  REX_SETTING(std::string, nr_shader_cache, "",
              "Native renderer: shader cache built from the game files (tools/nr/build_shader_cache.ps1). "
              "Empty = <exe dir>\\cache\\gbmp_shaders.bin",
              rex::kStartupOnly);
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
