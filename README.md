# Ghostbusters Reconnected

Multiplayer for *Ghostbusters: The Video Game* (2009) on PC. A fan project, not affiliated with the rights holders. Version 1.0.0 (`work/gbmp/src/gbmp_version.h`).

Static recompilation of the multiplayer executable of **Ghostbusters: The Video Game** (Xbox 360, `ghost_360_MP.xex`, Title Update 2 = v2) into a native Windows program with the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). Goal: PC multiplayer with the **game's original network code** (Net-Z, DOEntity, 214 CRPCs). Xbox LIVE services are replaced by direct UDP between players by IP, without a server.

Multiplayer only: the campaign (`default.xex`) and emulators are not used.

> **No game files are included.** You need your own disc and TU2. XEX files, images, POD/PODLZX archives, videos, achievement texts/icons, generated code and third-party sources are excluded (`.gitignore`).

## Status

| Step | What | Status |
|---|---|---|
| 1 | Analysis of the v2 XEX, choice of ReXGlue | done (outside this repo; see HANDOFF, netcode_findings) |
| 2 | Build the rexglue CLI, init + codegen: 62,315 functions | done, `reports/step2_report.md` |
| 3 | Fix jump table at 0x82914D98 via the manifest, 0 unsealed functions | done, `reports/step3_report.md` |
| 4 | Build SDK and project, run to the MP menu (setjmp/longjmp, LIVE sign-in) | done, `reports/step4_log.md` |
| 5.0 | Profile (per-instance XUID/gamertag), windowed mode, 2 instances | done, `reports/step5_net.md` |
| 5.1 | Network reconnaissance: XSession, XNet, VDP sockets | done |
| 5.2 | Direct UDP without a server: instance 1 finds and joins instance 0's lobby | done (one PC, loopback) |
| 5.3 | Match: Player Match campaign played, client leave/rejoin | done (one PC, loopback) |
| 5.3b | Ranked Match crash (unfilled XSessionArbitrationRegister result) | fixed; Ranked campaign played, Most Wanted ghosts appear |
| 5.3c | LIVE statistics (Most Wanted, career cash, ranks) stored locally per XUID | done; persists across restarts |
| 5.4 | Two PCs on a LAN (host and client from a copied build, `dist/`) | joined and played, 2026-11-25; needs a different `gbmp.xuid` on each PC (the same XUID makes the client resolve the host to itself: "match failed") and `gbmp.public_ip` when a VPN adapter (Radmin, WARP) is present |
| 5.5 | Launcher `GBReconnected_Launcher.exe`; no Host/Join: `gbmp.net_mode=auto`, match search on every network adapter (LAN, Radmin, Hamachi, ...), host answers with the address of the adapter the search came in through | done 2026-11-26, `reports/launcher.md`; two instances on one PC found each other through LAN and Radmin and played |
| 5.6 | Smooth ghosts on clients (see below) | done 2026-11-28, `reports/remote_turn.md`; 4 players over Radmin: smooth, ~11 KB/s in, ~6 KB/s out per client |
| 5.7 | Players on PCs with several networks (home LAN + Radmin) see each other in any join order | done 2026-11-28, `reports/step5_net.md` 5.4; checked with three copies on one PC |
| — | Host migration | not tested |

### Smooth ghosts on clients

On the host every ghost moved smoothly, but on clients ghosts jerked: they crawled behind, then jumped
forward. Two causes, both in the original game:

1. **The host sent a ghost's movement rarely.** The ghost movement property uses its own dead-reckoning rule
   (`sub_821EDC80`): send only when the client's prediction (last position + velocity × time) is off by more
   than ~0.1 unit standing, ~1 unit at speed. That gave 3-8 updates a second, unevenly, sometimes nothing for
   0.8-2.3 s. The values themselves are right: the host sends the ghost's real position and physics velocity,
   not an AI target.
2. **The client could not keep up.** The client's own steering (`sub_821F83F0`) moves a copy at most ~0.4
   units a frame, while a ghost under a capture stream moves up to 3.4. The copy fell 3-5 units behind until
   the hard correction (5 units) snapped it forward: a sawtooth.

The fix:

- **Host** (`gbmp.ghost_send_hz`, default 60): the movement of ghosts the host owns is sent every frame,
  not by the dead-reckoning rule. Clients receive 45-50 updates a second per ghost. Ghostbusters (players)
  keep the original rule.
- **Client** (`gbmp.ghost_snap_distance` 0 + `gbmp.ghost_smooth_ms` 40): each frame a ghost copy is placed
  at a smoothed point that runs on with the received velocity and is pulled toward the real position (40 ms
  time constant), instead of steering behind it and snapping. A jump of more than 20 units (spawn,
  teleport) is taken at once. Applied to ghosts and other enemy copies only: Ghostbuster copies keep the
  original code (with it they showed white smoke around the other player and the trap lost its light).
- Cost: about 11 KB/s in and 6 KB/s out per client with four players (peak 25 KB/s).

All three settings set to the original values (`ghost_send_hz=0`, `ghost_snap_distance=5`,
`ghost_smooth_ms=0`) give back the original behaviour.

## Repository layout

- `work/gbmp/` — the ReXGlue project: `gbmp_manifest.toml` (analysis fixes: jump table, setjmp/longjmp), `CMakeLists.txt`, `src/`:
  - `main.cpp`: app and registration of the `gbmp.*` settings;
  - `gbmp_settings.*`: settings (instance, XUID, gamertag, network);
  - `gbmp_hooks.cpp`: LIVE sign-in, privileges, XUID/name/membership tier;
  - `gbmp_trace.cpp` + `gbmp_nettrace.inc`: tracing of XAM/kernel/XMsg/XNet/sockets;
  - `gbmp_transport.*`: transport layer (XNADDR, peer table, port/address translation, session directory, traffic stats);
  - `gbmp_xnet.inc`: XNet and XSession without a server (search, join, arbitration, stats messages);
  - `gbmp_stats.*`: local LIVE statistics store keyed by the title's XVC2 stats schema;
  - `gbmp_focus_input.inc`: gamepad input only for the focused window.
- `work/gbmp/launcher/` — `GBReconnected_Launcher.exe` (Dear ImGui on SDL3 + Direct3D 11): graphics (screen, renderer, image), network, profile (statistics, achievements, Most Wanted, post-job awards, resets with backup), game folder, input (keyboard keys with Reset to Defaults) and theme; starts `GBReconnected.exe` with them. Built by `launcher_build.bat`. Third-party components: `THIRD-PARTY-NOTICES.md`.
- `sdk_changes/` — patches to the ReXGlue SDK (diff + README each): 0001 WSAWaitForMultipleEvents (fWaitAll), 0002 socket address hooks, 0003 socket traffic hook, 0005 CAS present effect, 0006 frame pacing (display vblank source, frame latency limit, pacing event log), 0007 separate D3D12 / Vulkan shader storage files, 0008 CAS checkbox and sharpness slider in the settings overlay (F4), 0009 achievement toast animation (bottom centre) and unlock sound, 0010 achievement icon paths, 0011 achievement icon crash fix (texture ref), 0012 only_listed in achievements.toml, 0013 hid.user_device (pad of user 0). 0004 exists only on branch `fps-wip`.
- `tools/` — Python analysis scripts: XEX imports, function probe/disassembler, crash symbolization from the map file, xexp patching, stats schema dump (`spa_stats.py`), window snapshots.
- `reports/` — step reports, logs (except large ones), screenshots `reports/run/*.png`.
- `*.bat`, `run_gbmp.ps1` — build and run. **They hard-code `D:\DEV\GB360_MP_recompilation_ReXGlue` and the Visual Studio 18 Community path**; adjust them for another location.

## Requirements

Windows, Visual Studio 2026 (18) with Clang (tested clang 22.1.3), CMake ≥ 3.25 (tested 4.4.4), Ninja, Git, Python 3, Vulkan SDK ≥ 1.4.313 (needed at configure time even for D3D12). If the Vulkan SDK has no VMA component, use the VulkanMemoryAllocator v3.3.0 header in `deps/` (see below). All `cmake` calls run in an x64 environment (`vcvars64.bat`; the bat files do this). Windows Smart App Control blocks freshly built unsigned binaries (`rexglue.exe`, `GBReconnected.exe`); it had to be turned off on the test machine.

## How to reproduce

1. **SDK at commit ebac1cf + patches**
   ```bat
   git clone --recursive https://github.com/rexglue/rexglue-sdk.git rexglue-sdk
   cd rexglue-sdk
   git checkout ebac1cf
   git submodule update --init --recursive
   git apply ..\sdk_changes\0001-wsawaitformultipleevents-waitall\0001.diff
   git apply ..\sdk_changes\0002-socket-address-hooks\0002.diff
   git apply ..\sdk_changes\0003-socket-traffic-hook\0003.diff
   git apply ..\sdk_changes\0005-cas-present-effect\0005.diff
   git apply ..\sdk_changes\0006-frame-pacing\0006.diff
   git apply ..\sdk_changes\0007-separate-shader-storage\0007.diff
   git apply ..\sdk_changes\0008-cas-live-controls\0008.diff
   git apply ..\sdk_changes\0009-achievement-sound\0009.diff
   git apply ..\sdk_changes\0010-achievement-icon-path\0010.diff
   git apply ..\sdk_changes\0011-achievement-icon-texref\0011.diff
   git apply ..\sdk_changes\0012-achievement-only-listed\0012.diff
   cd ..
   ```
2. **VMA (if missing from the Vulkan SDK)**
   ```bat
   git clone --depth 1 --branch v3.3.0 https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git deps\VulkanMemoryAllocator
   ```
2a. **Native renderer dependencies** (branch `native-render`; needed by the gbmp build from stage 1 on):
   ```bat
   git clone --branch ng2 https://github.com/gamboozino/plume.git deps\plume
   git -C deps\plume checkout e1fdf55
   git -C deps\plume submodule update --init --depth 1
   git clone --branch ng2 https://github.com/gamboozino/XenosRecomp.git deps\XenosRecomp
   git -C deps\XenosRecomp checkout a940b38
   git -C deps\XenosRecomp submodule update --init --depth 1
   git -C deps\XenosRecomp apply ..\..\deps_changes\xenosrecomp\0001-binary-cache\0001.diff
   git -C deps\XenosRecomp apply ..\..\deps_changes\xenosrecomp\0002-float16-vertex-halves\0002.diff
   git -C deps\XenosRecomp apply ..\..\deps_changes\xenosrecomp\0003-relative-constant-mask\0003.diff
   git -C deps\XenosRecomp apply ..\..\deps_changes\xenosrecomp\0004-cube-operand-swizzle\0004.diff
   git clone https://github.com/KhronosGroup/Vulkan-Headers.git deps\Vulkan-Headers
   git -C deps\Vulkan-Headers checkout e3b1eec08173d6b825cd3ac88c885a63b621504a
   git clone https://github.com/iryoku/smaa.git deps\smaa
   git -C deps\smaa checkout 71c806a838bdd7d517df19192a20f0c61b3ca29d
   tools\nr\build_xenosrecomp.bat
   ```
   The shader cache is built from your own game files (after step 4):
   `powershell -ExecutionPolicy Bypass -File tools\nr\build_shader_cache.ps1`.
3. **Build and install the SDK**: `step2_build.bat` (configure preset `win-amd64` with `-DREXGLUE_VMA_INCLUDE_DIR=...` and build the CLI), then `step4_sdk.bat` (full Release build + `cmake --install` into `rexglue-sdk\out\install\win-amd64`).
4. **Game files (your own)**:
   - `ghost_360_MP.xex` from the disc + `ghost_360_MP.xexp` from TU2 → v2 XEX. The simplest way: build the launcher
     (`launcher_build.bat`) and run `GBReconnected_Setup.exe --source <disc .iso or folder> --update <TU package or .xexp>` next
     to a gbmp build (it writes `game\` and `metadata\`; reports/launcher.md section 10). The recipe: apply the
     patch (`tools/applyxexp.py ghost_360_MP.xex ghost_360_MP.xexp out.img` gives `.img` + `.hdr`), then set the
     header's file format info (option 0x3FF) to size 8, no encryption, no compression and append the image. The
     result is an XEX2 without encryption or compression, SHA1 `316f5f542fb408c137c4fc66ef734da619bd6e71`.
   - Put it at `work\game\default.xex`, next to the disc files (`*.POD`, `*.PODLZX`, `ghost_360.fpt`, `nxeart`, `xbox_banner.tga`, folder `video\`).
5. **Codegen and project build**
   ```bat
   cd work\gbmp
   ..\..\rexglue-sdk\out\install\win-amd64\bin\rexglue.exe codegen gbmp_manifest.toml
   ..\..\rexglue-sdk\out\install\win-amd64\bin\rexglue.exe init achievements ..\game\default.xex metadata
   python -I ..\..\tools\achievements_mp_only.py metadata
   cd ..\..
   step4_gbmp.bat configure
   step4_gbmp.bat build
   ```
   (`achievements_mp_only.py` keeps the 10 multiplayer achievements, ids 131..140, so the F7 overlay counts x / 10. `rexglue init` for the project is not needed: the manifest, CMake files and `src/` are in the repo. A full compile of the 141 generated files at -O3 takes a long time.)
6. **Run**
   - One instance: `powershell -File run_gbmp.ps1 -Name run01 -Instance 0 -Extra "--kernel.headless=true"`.
   - Network play on one PC:
     ```
     run_gbmp.ps1 -Name h -Instance 0 -NoWait -Extra "--kernel.headless=true --gbmp.net_mode=host --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1"
     run_gbmp.ps1 -Name c -Instance 1 -NoWait -Extra "--kernel.headless=true --gbmp.net_mode=join --gbmp.join=127.0.0.1:3100 --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1"
     ```
     Host: Create Match (Player or Ranked). Client: Player Match → find → join. Gamepad input goes only to the focused window.

## Settings (`gbmp.*`)

| Setting | Default | Meaning |
|---|---|---|
| `gbmp.instance` | 0 | instance number (default XUID/gamertag, port offset 10·N) |
| `gbmp.xuid` / `gbmp.gamertag` | `0x0009000047420001+N` / `GBPlayer<N+1>` | player profile |
| `gbmp.net_mode` | `auto` | `auto` (Create Match hosts, a match search asks every adapter's broadcast address, loopback and `gbmp.join`) / `host` / `join` / `off` |
| `gbmp.join` | — | host addresses `IP[:dir_port]`, comma-separated, that a search asks directly (networks without broadcast, e.g. Tailscale) |
| `gbmp.bind_ip` / `gbmp.public_ip` | `0.0.0.0` / route to the first `gbmp.join` address, else first non-loopback IPv4 | socket address / address in the own XNADDR (peers are reached at the address their packets come from; a host tells each client its address on that client's network; a peer that does not answer at its XNADDR address is probed at its other addresses and the other players are asked where they reach it). The launcher's "Network for the game" sets `public_ip` |
| `gbmp.port` | 1000 (+10·N) | real port of the title's VDP socket (the title sees 1000) |
| `gbmp.dir_port` | 3100 (+10·N) | session directory port |
| `gbmp.ghost_send_hz` | 60 | host: movement updates a second for the ghosts it owns (0 = the original dead-reckoning rule, 3-8 a second) |
| `gbmp.ghost_snap_distance` | 0 | client: distance at which a ghost copy is put on its target (0 = every frame; 5 = original) |
| `gbmp.ghost_smooth_ms` | 40 | client: time constant of the smoothed ghost position (0 = off) |
| `gbmp.focus_input` | true | gamepad input only for the focused window |
| `gbmp.late_frame_start` | false | start each frame (pad read, simulation, render) as late as its recent cost allows before the next Flip: about 14 ms less input latency, same 30 Hz simulation; less headroom for GPU-thread stalls |
| `gbmp.late_frame_margin_ms` | 6 | time kept free before the next Flip is due, on top of the slowest of the last 60 frames |
| `gbmp.frame_log` | false | per-second frame timing lines (`gbmp-frametime`) |
| `gbmp.pacing_ab` / `gbmp.pacing_ab_seconds` | — / 30 | measurement only: switch settings in turn (`a=b,c=d;e=f`) and mark them in `gpu.pacing_log` |

gbmp also sets two SDK defaults at the title layer (a config file or the command line still wins): `app.cache_root = <exe dir>\cache` (without it the SDK keeps no compiled shaders between runs and every session stutters on each new effect) and `gpu.vblank_source = display` (SDK patch 0006).

Set the environment variable `GBMP_TRACE=0` to silence the `gbmp_trace` logging. LIVE statistics are stored in `<app.user_root>\gbmp_stats2\<XUID>.txt`.

## Launcher

`GBReconnected_Launcher.exe` sits next to `GBReconnected.exe` and keeps its settings in `user_data\settings.toml`
(portable). Play starts the game with them as `--setting=value` arguments; `gbmp.toml` and the .bat
files still work without it. Players do not choose Host or Join: in the game, Create Match hosts and
a match search finds hosts on every network of the PC. Details, the meaning of the profile data
(rank table, Most Wanted bits) and the checks: `reports/launcher.md`.

The header shows the icon, the title, the version and, when GitHub has a newer release of
`gbmp::names::kGitHubRepo` (one request to api.github.com at start), an "Update to x.y.z" button that
opens its page. The Theme tab (Xbox 360 / PlayStation 3) sets the launcher's colours (green / blue), the game's button prompts and the achievement notifications (`gbmp.buttons`); with PlayStation 3 the Profile tab says Trophies. The frame limit is 60 FPS; 30 stays only in the game's F8 menu, marked experimental. Achievement 141 "Who You Gonna Call?" (every other one; added by this package, `src/gbmp_achievements.cpp`, its icon drawn by `launcher/art/make_platinum_icon.py`) is a platinum trophy / mythic achievement. The display
options (windowed / fullscreen, monitor) are on the Graphics tab.

## Display, frame rate and frame pacing

The title runs at 30 FPS, simulation included (one simulation step per Flip, every second guest
vblank). Measured on one PC (60 Hz monitor, RTX 3070 Laptop), see `reports/smooth30.md`:

- **60 Hz monitor (tested):** keep `gpu.vsync=true` (default) and `gpu.vblank_source=display`
  (gbmp default). Every frame is then shown for exactly 2 refreshes; with the plain timer source the
  phase drifts and every few minutes frames are shown for 1 or 3 refreshes for a while (judder).
- **120 Hz / 240 Hz (not tested):** `display` uses every 2nd / 4th display vblank, so each frame
  stays 4 / 8 refreshes; expected to be as even as 60 Hz.
- **144 / 165 Hz and other rates that are not a multiple of 60 (not tested):** 30 FPS cannot be
  shown evenly (144 / 30 = 4.8 refreshes per frame); `display` falls back to the timer. Switch the
  monitor to 120 Hz (or 60 Hz) for this game, or use VRR below.
- **VRR (G-Sync / FreeSync, not tested):** with fullscreen and VRR active, each Present starts a
  refresh, so `gpu.vblank_source=timer` (steady 33.33 ms on the host clock) should give even frames
  at any maximum refresh; `display` would tie the frames to the fixed maximum rate instead.
- Sharpening as in Xenia: settings overlay (F4) -> `gpu.xenos.present_cas` (AMD FidelityFX CAS,
  D3D12) and `gpu.xenos.present_cas_sharpness` (0..1), applied at once; "Save to config" keeps them.
- **Never use `gpu.vsync=false`**: the SDK then runs the guest vblank at 1 kHz and the title's
  simulation speeds up (88-104 steps per second measured).
- `gpu.driver=d3d12` (default) is smoother than `vulkan` on this machine: with warm shader storage
  6 GPU-thread stalls per match against 18; picture identical.
- The first match after a fresh install or a new GPU driver, and the first match on each of
  `gpu.driver=d3d12` / `vulkan`, stutters while shaders are compiled and stored in `<exe dir>\cache`
  (one file per backend since patch 0007); later matches load them.
- Resolution scale 3 on the test laptop (RTX 3070 Laptop): the GPU is at 100 % already in the menu
  and the title drops to ~25 FPS (GPU frame ~41 ms); scale 2 runs at 30 FPS with ~60 % GPU load.
  `gpu.d3d12.render_target_path=rov` made the menu at scale 3 fit (59 %, 30 FPS), but its first match
  stalled on pipeline compilation and was not evaluated further; `rtv` (default) is kept.
- Remaining single hitches of 0.15-0.9 s at wave changes ("Wave Complete!") are the title loading
  content (`MP_XB2SET`, `MP_XB2SOUND`) on its own thread, not presentation.

## Legal

This repository contains only original code, patches and reports. Game code and assets come only from your own legally obtained copies; code generated from the XEX is not included. Note: `tools/applyxexp.py` contains the publicly known Xbox 360 retail AES key (constant `RETAIL`) needed to decrypt the XEX.
