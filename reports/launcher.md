# Launcher (`gbmp_launcher.exe`) and adapter-independent networking

Date: 2026-11-26. Branch: `main`. Sources: `work/gbmp/launcher/`, build `launcher_build.bat`,
game-side changes in `work/gbmp/src/gbmp_transport.*`, `gbmp_xnet.inc`, `gbmp_nettrace.inc`,
`gbmp_settings.*`. Run logs and screenshots: `reports/run/launcher/`.

## 1. What was built

A separate `gbmp_launcher.exe` next to `gbmp.exe` (copied into `dist\gbmp\`). It keeps its settings in
the portable folder `user_data\settings.toml` next to the exe and starts the game with them as
`--setting=value` arguments (also written to `user_data\logs\last_launch.txt`). `gbmp.exe`, `gbmp.toml`
and the `.bat` files of the package keep working without the launcher.

- UI: Dear ImGui 1.92.5 in an SDL3 window, drawn with Direct3D 11. The SDK builds SDL3 with
  `SDL_RENDER OFF` (the game presents with D3D12/Vulkan itself), so SDL's 2D renderer is not
  available; Direct3D 11 is part of Windows, so no new dependency. ImGui, toml++ and stb come from the
  SDK's `thirdparty/`, SDL3 from the installed SDK package. Executable 1.6 MB.
- Interface language: English. Every string goes through `T("...")`; a translation is a file
  `lang\<code>.toml` next to the exe (`"English text" = "translation"`) chosen on the Game tab or in
  `settings.toml` `[launcher] language`. The UI font (Segoe UI) covers Cyrillic, so a Russian file
  can be added later without code changes.
- Command line: `--data <folder>` (another user_data folder, e.g. a second profile on one PC),
  `--tab <name>` (first tab), `--play` (start the game with the saved settings at once).

### Reference and license

`refs/crackdown-xbox360-recompiled` (cloned read-only, commit 33ab1b6) is **GPL-2.0**: not
compatible with MIT, so it was used only as an example of what a ReXGlue launcher exposes. No code
was copied; see `THIRD-PARTY-NOTICES.md` (new) for the components the launcher does use.

## 2. Tabs

| Tab | Contents | Passed to the game |
|---|---|---|
| Graphics | render scale x1/x2/x3 (720p/1440p/2160p); API D3D12 / Vulkan; video adapter from the real list (DXGI `EnumAdapters1` / `vkEnumeratePhysicalDevices`), stored as **name + LUID** and resolved to the index at launch (LUID first, then name, else automatic); FXAA; VSync (with a warning: off speeds the game up) | `gpu.resolution_scale_x/y`, `gpu.driver`, `gpu.d3d12.adapter` or `gpu.vulkan.device`, `gpu.xenos.swap_post_effect`, `gpu.vsync` |
| Display | windowed / fullscreen, window size (presets + custom), monitor (stored by name, resolved to the SDL display index), 16:9 letterbox | `ui.fullscreen`, `ui.window_width/height`, `ui.monitor`, `gpu.xenos.present_letterbox` |
| Network | how matches are found (no settings needed); optional host addresses for networks without broadcast; this PC's addresses per adapter with Windows network profile, broadcast capability and Copy; Windows Firewall check; ports and instance | `gbmp.net_mode=auto`, `gbmp.join`, `gbmp.port`, `gbmp.dir_port`, `gbmp.instance` |
| Profile | gamertag; XUID (show, enter, generate new, move statistics on change); hunter rank and career money; ghosts trapped; 10 achievements with icons; 20 Most Wanted ghosts; resets with backup | `gbmp.gamertag`, `gbmp.xuid` |
| Game | game folder with checks (`default.xex`, SHA-256 against the TU2 multiplayer xex, 20 archives); user folder; after Play: minimize / close / keep; language | `title.game_root`, `title.metadata_root`, `app.user_root` |
| Input | input only while focused; left/right stick deadzone | `gbmp.focus_input`, `hid.left/right_stick_deadzone` |

Buttons: **Play** (game starts with `GBMP_TRACE=0` like the .bat files; the launcher minimizes and
comes back when the game exits, or closes, per setting) and **Open logs folder** (`user_data\logs`,
the game log is `user_data\logs\gbmp.log`). Settings are saved as they change.

First run: XUID and gamertag are taken from `play_solo.bat` / `host_lan.bat` / `join_lan.bat` in
the same folder when present (so existing statistics stay visible); otherwise a new online XUID
(`0x0009` + 48 random bits) is generated once and the gamertag defaults to the Windows user name.

Nothing in the system is changed without a button: "Allow gbmp.exe through the firewall..." and
"Make Private..." show a confirmation with the exact command and then start an elevated `netsh` /
`Set-NetConnectionProfile` (UAC prompt).

## 3. Networking without Host / Join

Decision (with the user): no Host/Join choice. New setting value `gbmp.net_mode=auto` (now the
default; `host`, `join`, `off` still work, so the .bat files are unchanged):

- The title decides the role: `XSessionCreate` with `XSESSION_CREATE_HOST` (Create Match) publishes
  the session in the directory; `XSessionSearch(Ex)` (match search) asks the network.
- **Search** (`net::Search`): one query to the directed broadcast address of every active IPv4
  adapter (`GetAdaptersAddresses`, address | ~mask; `/31` and `/32` have none, e.g. Tailscale or WARP),
  to loopback (other instances on this PC), each on the directory ports of instances 0..7, plus the
  addresses in `gbmp.join` (now a comma-separated list, for networks without broadcast). Answers are
  collected for 1 s; one result per session (the first answer wins, the same host answering through
  LAN and VPN is a duplicate); up to the number of results the title asks for (several hosts now
  appear in the in-game list, previously one).
- **Host answer**: only a host with a published session answers (clients that search at the same time
  stay silent). The host XNADDR inside XSESSION_INFO carries the address of the adapter the query came
  in through (route lookup: a UDP socket `connect`ed to the client, `getsockname`), so a LAN client
  gets the LAN address and a Radmin / Hamachi client the VPN address. The client additionally
  registers the host at the address the answer came from.
- **Peers** are identified by the gbmp part of their XNADDR (abOnline: XUID, instance, ports), not
  by its IPv4, so the same player reached through different adapters (or announced in-band with
  another IPv4) maps to one peer. A query only adds an unknown peer; a hello (sent by the client to
  the host address it picked, from the adapter its game traffic uses) moves a known peer there.
  Without this, a client searching over LAN + Radmin made the host's entry jump to whichever query
  came last (seen in the first match log, fixed afterwards).
- In join mode `gbmp.public_ip` now defaults to the local address on the route to the host, so the
  `PUBLIC_IP` workaround for Radmin/WARP is no longer needed.
- QoS: `XNetQosLookup` now answers every target with that host's QoS data (the host gamertag the
  title needs). The SDK's XNQOS block holds one target, so blocks of `kQosBlockSize` (16 targets +
  their data) are taken from the title heap with `XamAlloc` on demand and reused; `XNetQosRelease` of
  such a block only marks it free. Old traces show the title releases one of its two lookups per
  search and keeps the other (the joined session), so the pool stays small; before, every lookup
  leaked a 32-byte data block.
- The host still listens on 0.0.0.0 (all adapters).

## 4. Profile data (from the code)

- **Statistics layout**: `tools/stat_names.py` lists the 168 statistics in registration order
  (`sub_82439D78` calls in the static initializers; output `reports/stat_names.txt`). Persisted ones
  are packed into view 1 attributes 1..61, then view 2. It reproduces every attribute known before
  (stats_version 0x01, player_rank 0x05, player_money 0x06, ghosts_trapped 0x0D,
  mostwanted_ghost_captured 0x0F, special_17 view 2 0x14, mostwanted_ghost_captured2 view 2 0x18).
- **Money**: `player_money` (view 1 attr 6) is the career money written in Ranked matches.
  `player_campaign_money` exists but is not persisted (only during a campaign), so the launcher shows
  career money; the leaderboard views 8/9 carry the same value as their rating.
- **Ranks**: money thresholds from the rank table `0x82ABF364` (20 records), names from the pointer
  table `0x82ABF2B4`, which lists the string ids `PlayerRank_InternGhostbuster` ...
  `PlayerRank_GhostbusteroftheYear` in rank order. The localized display texts are in the language
  POD, which `tools/pzx.py` could not unpack (LZX block type 0), so the names are the ids written as
  words (Intern Ghostbuster, Rookie, Greenhorn, Supernatural Investigator, Novice Ghostbuster,
  Paranormal Examiner, Slime Collector, Spook Spotter, Spirit Trapper, Ghostbuster, Proton Slinger,
  Slimer Snagger, Phantom Blaster, Ecto Exterminator, Elite Ghostbuster, Wraith Wrangler, Soul Hunter,
  Specter Slayer, Defender of New York, Ghostbuster of the Year). The stored rank is shown; the rank
  the game will set from the money at the end of the next job is shown when it differs.
- **Most Wanted bits**: the capture handler `sub_82452DB0(stats, player, n)` sets bit `n` of
  `mostwanted_ghost_captured` when `n < 18` ([0x82098C64] = 18), else bit `n - 18` of
  `mostwanted_ghost_captured2` when `n < 20` ([0x82098C60] = 20), else (n <= 39) the DLC mask. `n` is
  the ghost object's `+2348`, stored by `sub_823AFA50` from the index it passes to `sub_82401228`
  (the Most Wanted table `0x82ABCB08`). So bit = table index. The names per index (four chains of
  four - library, Times Square, museum, cemetery - then the four slimers) are the table order from
  `reports/achievements_test.md`; that order was taken from the runtime table then and was not
  re-read here.
- **Achievements**: the multiplayer build awards only ids 131..140 (`reports/achievements_test.md`),
  i.e. 10, as listed in `metadata/achievements.toml`. Unlocks: `<user_root>\achievements\494707F4.toml`
  (one file, not per XUID).
- **Resets** (statistics, achievements, Most Wanted only, money and rank only, everything): first a
  copy of `gbmp_stats2\` and the achievements file to `user_data\backups\<date-time>-<what>\` (with a
  README on restoring), then the change; partial resets set the values to 0 and keep the rest. XUID
  change offers to move `gbmp_stats2\<old>.txt` to the new XUID (with a backup). All of this, and
  reading the profile, is disabled while any `gbmp.exe` runs.

## 5. Checks

All on this PC (RTX 3070 Laptop + Intel Iris Xe; adapters Ethernet 192.168.1.2/24, Radmin VPN
26.30.231.73/8, Cloudflare WARP 172.16.0.2/32).

1. **Settings reach the game** (game started by `gbmp_launcher --data <test> --play`; gbmp.exe now
   logs a `gbmp: settings ...` line with the effective values):
   | Run | Launcher | Game log |
   |---|---|---|
   | A | D3D12, adapter "Intel(R) Iris(R) Xe Graphics", x1, FXAA, left deadzone 0.15 | `DXGI adapter: Intel(R) Iris(R) Xe Graphics`, `gpu.d3d12.adapter=1 gpu.resolution_scale_x=1 ... swap_post_effect=fxaa ... hid.left_stick_deadzone=0.15` |
   | B | Vulkan, adapter "NVIDIA ...", x3 | `Vulkan device 'NVIDIA GeForce RTX 3070 Laptop GPU'`, `gpu.driver=vulkan gpu.vulkan.device=0 gpu.resolution_scale_x=3` |
   | C | D3D12, automatic, x2 | `DXGI adapter: NVIDIA ...`, `gpu.d3d12.adapter=-1 ... scale 2`, `gbmp.net_mode=auto` |
   Logs: `reports/run/launcher/settings_*.log`. On the Intel GPU the first start spends ~30 s
   creating pipelines from the shader storage before the title starts.
2. **Match of two instances on one PC without Host/Join**: two launcher profiles (instance 0
   "HostTest", instance 1 "JoinTest"), both `net_mode=auto`. The user created the match in the
   instance-1 window and joined from the instance-0 window (the roles came from the game, as
   intended) and played. Search: `search sent to 23 addresses, 3 answers, 1 sessions`; answers from
   26.30.231.73 (Radmin broadcast), 192.168.1.2 (LAN broadcast) and 127.0.0.1, the last two marked
   duplicate; the host answered each query with that adapter's address
   (`host address 26.30.231.73` / `192.168.1.2` / `127.0.0.1`); QoS lookup returned the host data;
   traffic flowed both ways. Logs: `reports/run/launcher/match_i0.log`, `match_i1.log`. The peer
   "jump" seen in this log was fixed afterwards (section 3); the fixed build was not run in a match
   again.
3. **Profile**: `gbmp_launcher_tests` (console target, not shipped) on a copy of `dist\gbmp\user`,
   XUID 0x0009000047420001: 19 checks passed (`reports/run/launcher/profile_test.txt`) - load (money
   100 174, rank 1, 20 ghosts trapped, 2/10 achievements, 1 Most Wanted), rank thresholds, backup
   contents, Most Wanted reset keeps money, money/rank reset keeps other values, XUID move, full reset
   with backup.
4. **System information** (read only, `gbmp_launcher_tests --system`,
   `reports/run/launcher/system_report.txt`): D3D12 and Vulkan lists with the same LUIDs, adapters with
   broadcast and profile (Radmin and Ethernet Private, WARP Public /32 without broadcast), firewall:
   the Windows-created rule "gbmp" allows gbmp.exe UDP on Private and Public, not Domain.
5. **UI**: screenshots of all tabs `reports/run/launcher/tab_*.png` (first run in `dist\gbmp` took
   XUID `0x000900004742000B` and gamertag `GBPlayer-PC2` from the .bat files; SHA-256 of
   `default.xex` matched the TU2 multiplayer xex; 20/20 archives).

After the match, two changes were made (peer update rule, growable QoS block pool); the final build
was started once through the launcher (transport `mode=auto`, settings line, no errors in 25 s) but
not run in a match again.

Not checked: two PCs (LAN and VPN between two machines), Hamachi / ZeroTier / Tailscale (not
installed here), the elevated firewall / Private buttons (they change the system; not pressed),
fullscreen on a second monitor (one monitor), a match with the final build.

## 6. Two PCs, crashes, match-type filter (2026-11-26, later)

**Two PCs** (PC1: RTX 3070 Laptop, LAN 192.168.1.2 + Radmin 26.30.231.73; PC2: RTX 4060 Laptop,
LAN 192.168.1.29 + Radmin 26.59.12.178), both started from the launcher, `net_mode=auto`, no
Host/Join choice. Logs: `reports/run/launcher/twopc_pc1.log`, `twopc_pc2.log` (PC2's file starts
with PC1's earlier runs: the folder was copied together with `user_data`).

- 00:43-01:02: PC2 hosted a Ranked match, PC1's search found it (through Radmin), joined;
  arbitration with 2 registrants, about 19 minutes of play.
- 01:05: PC1 hosted a **Ranked** match (flags 0x3F). PC2 searched for a **Player Match** and was
  offered it: answers through LAN 192.168.1.2 and Radmin (duplicate dropped), the host gave each the
  matching adapter address, hello moved PC2's peer entry to the LAN address. PC2 created its client
  session without arbitration (0x2E); the host waited for PC2's arbitration, PC2 left after a minute
  (PC2: black screen; PC1: the match did not start).
- Cause: the directory search did not compare the match type. The fix existed only on branch
  `fps-wip` (5708345, for the old `QueryHost`); it is now in `net::Search`: the search's
  `X_CONTEXT_GAME_TYPE` (0x800A: 0 ranked, 1 standard) is compared with the host's context and a
  session of the other type is not offered (one `not offered` warning per session in the log).
  Not yet re-tested on two PCs.

**Crashes on the Intel Iris Xe** (PC1, `gpu.d3d12.adapter=1`):

1. `user_data` log 00:21 (now in `twopc_pc1.log`, first run): Ranked lobby -> leave -> 3 searches ->
   Player Match: ACCESS_VIOLATION in the Net-Z thread, `sub_824D44B8+0x306` (creating a duplicated
   object: the class factory table `sub_824EC5D0` returned NULL, its vtable was called). The same
   sequence with tracing on (`intel_tdr.log`) did not crash; not reproduced, cause unknown (timing
   on the slow GPU is a guess, not shown).
2. `intel_tdr.log` 00:30: after the Player Match was created and loading began,
   `D3D12 device removed: 0x887A0006 DEVICE_HUNG (TDR)`, then abort in the GPU Commands thread. The
   game ran at 6-7 FPS on this GPU. Integrated Intel Xe is not usable for this game here.

A third crash (01:17, copy started from a removable drive F:, same build) is known only from the
Windows event log: ACCESS_VIOLATION at `gbmp.exe+0x1046d84` = `sub_824B7E30+0x244` (list / transform
update code, not network); its log stayed on the removed drive.

**Search wait**: each search waits the whole 1 s for broadcast answers, on the title's thread, so the
game stalls for that second when the player presses search again. A background answer cache (no
stall) was built and dropped at the user's request: a shorter synchronous wait would miss hosts with
a high ping (VPN 300+ ms), and the user prefers finding every host to the short stall.

## 7. Host migration (2026-11-26, one PC, 3-4 instances)

Instances started from the launcher (test profiles Player1..4, instances 0..3, x1, D3D12, RTX 3070);
the runs with tracing were started with the same arguments and `GBMP_TRACE` on. The host leaving is
seen by the clients as `XSessionLeaveRemote` of the host XUID; after migration one client sends
the game state (traffic out much larger than in) and the others receive it. Logs:
`reports/run/launcher/migration_*.log`.

| Run | Players | Host left by | Tracing | Result |
|---|---|---|---|---|
| Ranked | 3 | game menu | off | migrated: Player2 became host after ~8 s of low traffic, played on |
| Player Match | 4 | game menu | off | **no migration**: within 0.7 s the clients also dropped each other, ~2 s later every client showed the dirty-disc error (`XamShowDirtyDiscErrorUI`) |
| Player Match | 3 | closing the window | on | migrated (Player2), ~6 s pause |
| Player Match | 3 | game menu | on | migrated (Player2), ~4 s pause |
| Player Match | 4 | game menu | on | migrated (Player2) |

- After a Ranked migration the new host does not publish the session: Ranked matches cannot be
  joined in progress, so that is expected. Whether a Player Match can be joined after migration
  was not tested.
- The dirty-disc error comes from one place, `sub_82797548`: a file read loop with retries that
  calls `sub_824BF1B8` -> `XamShowDirtyDiscErrorUI` when the read keeps failing. Just before it the
  clients failed to open `d:\art\ui\` (empty file name; failed opens of directories such as
  `d:\world\en\` are common and harmless). Which read failed is not known (no tracing in that run);
  the error did not appear in any earlier log and was not reproduced in three traced runs. Open:
  possibly timing (the moment of the match the host left in, or tracing changing the timing).

## 8. Deferred ideas (2026-11-26, not implemented)

### Several copies of the game on one PC

Today this works by hand: `gbmp_launcher.exe --data player2` (a separate user_data folder with its
own settings, XUID and gamertag) and Instance = 1 on the Network tab. Without that, a second copy
started from the same launcher uses the same ports (1000 / 3100: its directory bind fails, the
match is not found, the Net-Z socket may fail) and the same XUID (joining fails, as seen on two PCs
with equal XUIDs). Playing two people on one PC is expected to be rare, so the options below were
put off by the user:

1. **Warning only (smallest)**: on Play, if a gbmp.exe is already running, tell the user that a
   second copy needs its own profile (`--data`) and instance.
2. **Automatic instance**: on Play, test UDP ports `port + 10*N` / `dir_port + 10*N` and take the
   first free N (setting "Instance: Auto (default) / 0-7").
3. **Automatic second-copy profile** (with 2): copy N gets XUID = main XUID + N and gamertag
   = main gamertag + "-(N+1)" (cut to 15 characters). Deterministic, so its statistics
   (`gbmp_stats2\<XUID>.txt`) persist between runs; but the profile follows the start order, not a
   person, and changes when the main XUID changes. Achievements are shared anyway (one file per
   title in the SDK).
4. **Named player profiles** (preferred if this is ever needed): Profile tab gets a player list
   (Add / Remove); each profile has its own gamertag, random XUID, statistics and optionally its own
   controller (`hid.user_device`); graphics / display / network stay shared. A second launcher
   window picks a profile that is not already in game and a free instance. Profiles persist in
   settings.toml, so each person keeps their identity whatever the start order.

### Other open items

- ~~Launcher warning for integrated Intel GPUs~~: done in section 9 (hint + preset button).
- The unreproduced Player Match migration failure (section 7): clients dropped each other, then
  `XamShowDirtyDiscErrorUI` from the read-retry loop `sub_82797548`; needs a traced repro.
- Not tested: joining a Player Match after host migration (the new host does not publish the
  session; only the creator of a session publishes it).
- Not tested: choosing a specific controller (`hid.user_device`, SDK patch 0013) in the game itself
  (no pad was connected when the launcher side was finished; the stick preview works).

## 9. Native renderer, shader cache step, F8 options (2026-11-27)

The launcher was written before the native renderer (reports/native_render_recon.md 6-7). Now:

### Renderer choice (Graphics tab)

| Renderer | Command line from the launcher |
|---|---|
| **Native** (default, also for an existing settings.toml without the key) | `gbmp.nr_primary=true gpu.driver=null gbmp.decouple=false gbmp.nr_gpu=<Vulkan device name or empty> gbmp.nr_render_scale=1/1.5/2/3 gpu.vsync=true` |
| Xbox 360 GPU emulation | as before (`gpu.driver=d3d12/vulkan`, adapter index, `gpu.resolution_scale`, FXAA, CAS, VSync, letterbox) **plus `gbmp.decouple=false`**: the console's 30 FPS. Above 30 the emulation lights characters wrongly (report 7.7) and the between-jobs menu plays too fast |

Both: `hid.vibration` (new check box on the Input tab). The adapter is still stored as name + LUID;
for the native renderer it is resolved in the Vulkan list and passed by name (`gbmp.nr_gpu` matches a
part of the name); automatic = the game's choice (a dedicated GPU first). The 16:9 letterbox box is
greyed for the native renderer (it keeps 16:9 itself).

### Options shared with the F8 menu

Frame limit 30/60, ambient occlusion (on, low/medium/high, strength), CAS (on, sharpness), anti-aliasing
(off / MSAA 2x-4x-8x / FXAA low-medium-high, one or the other) and the FPS counter are read from and
written to `<exe dir>\gbmp_graphics.toml`, the file the game's F8 menu keeps (video.cpp
`LoadGraphicsFile` / `SaveGraphicsFile`, same text). They are **not** passed as `--gbmp.nr_*` /
`--gbmp.native_hz`: given on the command line they would override the menu's choices at every start.
The frame limit reaches the game through the file's `frame_limit` (the game sets `gbmp.native_hz`).
While a gbmp.exe runs these controls are greyed (the menu owns the file); after it exits the launcher
reads the file again. The file is written before a native Play if it does not exist yet, so the game
always gets a `frame_limit` (without one `native_hz` stays 0 = console pacing while the menu says 60).

### Shader cache step (owner decision: built on the player's PC before Play)

`src/shader_cache.cpp`, no Python: the same inputs and filters as `tools/nr/build_shader_cache.ps1`.

1. `default.xex` (the player's decrypted TU2 file is uncompressed: the image starts at 0x6000, 4-aligned,
   so scanning the raw file finds the same containers as `data/mp_v2.img`) and the `.mtb/.pkg/.bst` files
   of MP_XB2PKGART, MP_XB2SET, MP_XB2PKG and XB2PKGART `.PODLZX`. The archives are memory-mapped and
   decoded per 128 KB LZX chunk on demand (podx's decoder; the odd-pad switch in `lzxd_xmem.c` is now per
   thread, `lzxd_xmem_set_no_odd_pad`), files in ~16 MB batches on up to 8 threads, so no unpacked
   archive is written to disk (MP_XB2PKG alone is 1.8 GB unpacked). Containers are checked as
   `mtb_shaders.check` does and each distinct one is written once to `%TEMP%\gbmp_shaders_<pid>`.
2. `shadercompiler\XenosRecomp.exe` (+ `dxcompiler.dll`, `fmt.dll`, `shader_common.h`, copied next to the
   launcher by its CMake post-build step) runs below normal priority in a kill-on-close job object; its
   "Recompiling shaders... N%" lines drive the progress bar. Output `cache\gbmp_shaders.new.bin`, renamed
   to `cache\gbmp_shaders.bin` at the end; the temporary folder is removed.
3. `cache\gbmp_shaders.stamp`: name, size and write time of default.xex, the four archives,
   XenosRecomp.exe and shader_common.h. A different stamp = "Out of date" and Play rebuilds. A cache
   without a stamp (built by the developer script) counts as usable.

Play with the native renderer and no usable cache opens the progress window, builds, then starts the
game; Cancel stops it (XenosRecomp terminated). Graphics tab: cache state + Build/Rebuild button.
`gbmp_launcher --build-shaders` starts a build at once.

**Check (the development laptop):** build from the launcher 7 min 32 s (container
extraction under a minute, the rest XenosRecomp). Result compared with the developer cache of the same
inputs: **11,982 = 11,982 entries, the same hashes, every entry's masks equal, same file size
(73,079,919 bytes).**

### Integrated GPU hint

`GpuAdapter.integrated` from the Vulkan device type (the D3D12 list takes it from the Vulkan device with
the same LUID). When the chosen (or the automatically picked) adapter is integrated: a warning (emulation:
far too slow, use the native renderer; native: keep it light) and the button "Use the settings for an
integrated GPU" = native, scale x1, frame limit 30, FXAA medium, MSAA off, AO off, CAS on. Checked with
Iris Xe chosen under the emulation (screenshot: hint shown, `gpu.d3d12.adapter = 1`).

### Package

`dist\gbmp` updated: gbmp.exe and DLLs from the current build (native renderer, 4db53eb), the launcher,
`shadercompiler\`, README (renderer section, F8), THIRD-PARTY-NOTICES (XenosRecomp MIT, DXC NCSA, {fmt}
MIT; libmspack now also in the launcher). No shader cache is shipped.

### Not checked yet

- Play from the launcher into a native match (game launched only on the owner's command): expected
  `gbmp: settings` / `gbmp-nr: shader cache ... 11982 shaders` / `video: graphics options from ...` lines
  in `user_data\logs\gbmp.log`.
- Peak memory of a build was not measured (each thread holds one archived file at a time; XenosRecomp
  holds all containers and their SPIR-V).

## 10. Setup for a new player: `gbmp_setup.exe` (2026-11-27)

Owner's scenario: a new player opens one file, gives the disc and Title Update 2, the game is installed
next to it, then the launcher asks for the gamertag (XUID generated) and builds the shaders.

### Package

`tools/make_package.ps1` -> `dist\gbmp_package` (87 MB, no game files, no profile, no .bat files with the
owner's XUID): gbmp.exe + SDK DLLs, `gbmp_setup.exe`, `gbmp_launcher.exe`, `rexglue.exe` (SDK CLI, for the
achievements metadata), `shadercompiler\`, VC++ runtime, README (`tools/package_readme.txt`), LICENSE,
THIRD-PARTY-NOTICES.

### gbmp_setup.exe (same window code as the launcher, built with `GBMP_SETUP`; `src/setup.cpp`, `src/install.cpp`)

1. **Disc**: an `.iso` (XDVDFS: the game partition at 0xFD90000 = XGD2, also tried 0x2080000 XGD3,
   0x18300000 XGD1, 0 = XISO; directory trees read directly, no extraction tool) or a folder with the
   disc's files. Needs `ghost_360_MP.xex` and the 20 archives of `kGameAssets`.
2. **Title Update 2**: the STFS package (`TU_14KE1VK_...G1`, read-only layout: block b at page
   b + b/170 + 1 (+1 from block 170), hash-table chain for non-consecutive files; the same layout as
   `tools/stfs_ex.py`) or a loose `ghost_360_MP.xexp`.
   Both are prefilled when they lie next to the setup (or one folder up).
3. **Install**:
   - `default.xex` first (a wrong disc / update fails before anything is copied): `tools/applyxexp.py` in C++
     (AES-128-CBC with the retail key and SHA-1 through BCrypt; "basic" decompression; header + image delta
     records; LZX with the old bytes as window reference = libmspack with the new `lzxd_xmem_set_reference`,
     because its `lzxd_set_reference_data` only accepts LZX DELTA streams), then the file format header set
     to size 8 / no encryption / no compression - **the step 1 recipe found now**: `default.xex` = patched
     header with that change + patched image. Checked against `kXexTu2Sha256`.
   - The disc's root files except `default.xex` (campaign), `ghost_360_MP.xex` and `*.rar`, plus `video\`,
     copied to `game\` (`.part` then rename; same-size files skipped on a repeated install; free space checked).
   - `rexglue.exe init achievements game\default.xex metadata`, then the multiplayer filter of
     `tools/achievements_mp_only.py` (ids 131-140, `only_listed = true`); the tool's `logs\` folder removed.
   - Starts `gbmp_launcher.exe --first-run` and closes.
   Command line for tests: `gbmp_setup --source <iso|folder> --update <TU|xexp> [--install]`.

### Launcher first start (`--first-run`, or no settings.toml)

"Welcome" window: gamertag (prefilled from the Windows user name, 1-15 printable ASCII), the generated XUID
with a note; Continue (or Enter) -> "Shaders" window: Build now (the progress window of section 9) / Later
(then Play builds them).

### Checks (this PC)

- Install from the redump ISO + the TU package: **about 16 s** (files in the OS cache) for 88 files 6.1 GB +
  default.xex; then the launcher opened with the Welcome window.
- `game\` against `work\game`: same 89 files, **all byte-identical** (default.xex included).
  `metadatachievements.toml` (apart from the generation time) and all 51 icons identical to `dist\gbmp\metadata`.
- The folder made by extract-xiso is accepted as well (88 files, the `.rar` parts left out).
- Welcome -> Enter -> Shaders prompt seen (screenshots); the shader build itself is section 9.

### Not done / open

- Games on Demand (SVOD) downloads are not read: no sample to test with. Archives (.zip/.7z/.rar) must be
  unpacked first.
- Russian texts: none yet (English UI as the launcher).
- Not run end to end by the owner yet: new package -> setup -> launcher -> shaders -> match.

