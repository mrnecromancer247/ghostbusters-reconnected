# gb360-mp-recomp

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
| — | Host migration, real network / two PCs, more than 2 players | not tested |

English versions of the step reports are in `reports/en/` (the Russian originals stay next to them in `reports/`).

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
- `sdk_changes/` — patches to the ReXGlue SDK (diff + README each): 0001 WSAWaitForMultipleEvents (fWaitAll), 0002 socket address hooks, 0003 socket traffic hook.
- `tools/` — Python analysis scripts: XEX imports, function probe/disassembler, crash symbolization from the map file, xexp patching, stats schema dump (`spa_stats.py`), window snapshots.
- `reports/` — step reports, logs (except large ones), screenshots `reports/run/*.png`; English versions in `reports/en/`.
- `*.bat`, `run_gbmp.ps1` — build and run. **They hard-code `D:\DEV\GB360_MP_recompilation_ReXGlue` and the Visual Studio 18 Community path**; adjust them for another location.

## Requirements

Windows, Visual Studio 2026 (18) with Clang (tested clang 22.1.3), CMake ≥ 3.25 (tested 4.4.4), Ninja, Git, Python 3, Vulkan SDK ≥ 1.4.313 (needed at configure time even for D3D12). If the Vulkan SDK has no VMA component, use the VulkanMemoryAllocator v3.3.0 header in `deps/` (see below). All `cmake` calls run in an x64 environment (`vcvars64.bat`; the bat files do this). Windows Smart App Control blocks freshly built unsigned binaries (`rexglue.exe`, `gbmp.exe`); it had to be turned off on the test machine.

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
   cd ..
   ```
2. **VMA (if missing from the Vulkan SDK)**
   ```bat
   git clone --depth 1 --branch v3.3.0 https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git deps\VulkanMemoryAllocator
   ```
3. **Build and install the SDK**: `step2_build.bat` (configure preset `win-amd64` with `-DREXGLUE_VMA_INCLUDE_DIR=...` and build the CLI), then `step4_sdk.bat` (full Release build + `cmake --install` into `rexglue-sdk\out\install\win-amd64`).
4. **Game files (your own)**:
   - `ghost_360_MP.xex` from the disc + `ghost_360_MP.xexp` from TU2 → v2 XEX. `tools/applyxexp.py ghost_360_MP.xex ghost_360_MP.xexp out.img` applies the patch and produces an image (`.img` + `.hdr`). How the decrypted, uncompressed `ghost_360_MP_v2_decrypted.xex` was rebuilt from that image is **not documented here** (done in step 1 outside this repo). The required file is an XEX2 without encryption or compression, SHA1 `316f5f542fb408c137c4fc66ef734da619bd6e71`.
   - Put it at `work\game\default.xex`, next to the disc files (`*.POD`, `*.PODLZX`, `ghost_360.fpt`, `nxeart`, `xbox_banner.tga`, folder `video\`).
5. **Codegen and project build**
   ```bat
   cd work\gbmp
   ..\..\rexglue-sdk\out\install\win-amd64\bin\rexglue.exe codegen gbmp_manifest.toml
   ..\..\rexglue-sdk\out\install\win-amd64\bin\rexglue.exe init achievements ..\game\default.xex metadata
   cd ..\..
   step4_gbmp.bat configure
   step4_gbmp.bat build
   ```
   (`rexglue init` for the project is not needed: the manifest, CMake files and `src/` are in the repo. A full compile of the 141 generated files at -O3 takes a long time.)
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
| `gbmp.net_mode` | `off` | `off` / `host` / `join` |
| `gbmp.join` | — | host `IP[:dir_port]` |
| `gbmp.bind_ip` / `gbmp.public_ip` | `0.0.0.0` / first non-loopback IPv4 | socket address / address in the XNADDR |
| `gbmp.port` | 1000 (+10·N) | real port of the title's VDP socket (the title sees 1000) |
| `gbmp.dir_port` | 3100 (+10·N) | session directory port |
| `gbmp.focus_input` | true | gamepad input only for the focused window |

Set the environment variable `GBMP_TRACE=0` to silence the `gbmp_trace` logging. LIVE statistics are stored in `<app.user_root>\gbmp_stats2\<XUID>.txt`.

## Legal

This repository contains only original code, patches and reports. Game code and assets come only from your own legally obtained copies; code generated from the XEX is not included. Note: `tools/applyxexp.py` contains the publicly known Xbox 360 retail AES key (constant `RETAIL`) needed to decrypt the XEX.
