# Step 4: build and run, iteration log

English version of `reports/step4_log.md`.

## 4.0. Build
- SDK: `step4_sdk.bat`: `cmake --build out/build/win-amd64 --config Release -j 8` (444/444) + `cmake --install` → `rexglue-sdk\out\install\win-amd64` (local prefix from the preset, not system-wide). Logs: step4_sdk_build.log, step4_sdk_install.log. 2 warnings: lld-link ignores the ELF options `--version-script` and `--no-undefined` for SDL3.
- gbmp: `step4_gbmp.bat configure|build`, against the **installed** SDK (`-DREXSDK_DIR=` empty → `find_package`, `CMAKE_PREFIX_PATH=...out\install\win-amd64`), build dir `work\gbmp\out\build\win-amd64-sdk`. Plain ninja build: 151 steps, 0 warnings, codegen not rerun (`1 module(s) up to date`). Result: `Release\gbmp.exe` (41 MB) + SDK DLLs next to it.
- For crash analysis `-Xlinker /MAP:...gbmp.map` was added (cache variable `CMAKE_EXE_LINKER_FLAGS`, relink without recompiling). Symbolization: `tools\crash_sym.py gbmp.map <log>`.
- The step 3 tree `work\gbmp\out\build\win-amd64` (SDK through REXSDK_DIR) is no longer used.

## 4.1. Game root (`work\game`)
- default.xex = copy of `data\ghost_360_MP_v2_decrypted.xex` (SHA1 316f5f54…, matches).
- From the disc as a **copy** (not hard links, so writes to game:\ cannot touch the original): 31 top-level files (*.POD/*.PODLZX, ghost_360.fpt, nxeart, xbox_banner.tga) + `video\` (57 files incl. `video\mp\loading_*.ogv`). Sizes match file by file.
- Not copied: `MP_XB2PKG.part1-3.rar` (not game data), the disc `default.xex` (campaign), `ghost_360_MP.xex` (v1), `$SystemUpdate`, the empty `dual`.
- Mounts from the log: `game:` and `d:` → `\Device\Harddisk0\Partition1` = work\game. A `default.xexp` lookup (patch not found, expected: TU2 is already applied to the xex).
- At debug level the `filesystem` category does not log file opens. Seen explicitly: `game:\xbox_banner.tga` (string in sub_827460E8, xboxrun.cpp) and 39 calls `NtQueryInformationFile(XFileXctdCompressionInformation)` (SDK returns STATUS_INVALID_PARAMETER for all files).

## 4.2. Achievements
`rexglue init achievements game\default.xex gbmp\metadata` → 50 achievements, 50 icons + title.png. Run with `--metadata_root=work\gbmp\metadata` (not in the repo: extracted game assets).

## 4.3. Run
`run_gbmp.ps1 -Name runNN -Seconds N`: `--game_data_root=work\game --metadata_root=... --log.file_name=reports\run\runNN.log --log.console=false --log.level=info --log.categories.{xam,kernel,filesystem,title}=debug`. The SDK has no separate net category; networking logs to `xam`. GPU: D3D12, RTX 3070 Laptop.

### Iteration 1 (run01/run02): ACCESS_VIOLATION ~2 s after start
- `unhandled title read of 0x000001A4`, main thread `main`. Before that the asyncLoad, startup message, jobQueueWorker0/1 threads.
- Stack (run02, via the map): xstart → sub_82745E58 (xboxrun.cpp) → … → sub_827460E8 (`game:\xbox_banner.tga`) → 8292B958 → 8292B038 → 82931DD0 → **8292F270** → 8295D948 → 8295D590 → 8296A940 → **8295FCC8**.
- Analysis: 8296A940 = libjpeg `jpeg_consume_input` (cinfo->inputctl +0x1B8, marker +0x1BC; ERREXIT: `err->msg_code=0x3B/0x23; err->error_exit(cinfo)`), 8295FCC8 = `read_markers` (`unread_marker` +0x1A4, codes 0xC0..0xCF). 8292F270 calls **setjmp 0x829C4000**. libjpeg errors go to **longjmp 0x829C3CE0** (called from 0x8292C5E0/C764/C774, 0x8295CE14/CE68/CECC).
- Cause: the loader tries the banner (.tga) as a JPEG, `first_marker` → ERREXIT → guest longjmp. Without `setjmp_address`/`longjmp_address` in the manifest, longjmp does not unwind the host stack: execution returns into `read_markers` with registers from the jmp_buf (r31=0) → read of 0x1A4. Type: not a stub and not VFS, but unsupported setjmp/longjmp.
- Identification: 0x829C4000 stores f14–f31, r13–r31 (std), CR, LR, VMX through r3, `li r3,0`; 0x829C3CE0 restores them from r7=r3 and substitutes 1 for val==0.
- Fix (manifest): `setjmp_address = 0x829C4000`, `longjmp_address = 0x829C3CE0`. Codegen: 22 files rewritten, 12 sites → `ppc_setjmp`/`ppc_longjmp`, WARN/ERROR 0.

### Iteration 2 (run03/run04): no crash, screen "You must sign in to Xbox LIVE to continue"
- After the setjmp/longjmp fix: intro videos (TheoraFileThread1-3), XAudio, `XGIUserSetContextEx`. The process ran 120 s without crashing.
- The stub `XNetLogonGetTitleID` was called (`W cpu __imp__XNetLogonGetTitleID stub`, r3 = garbage).
- Window screenshots (tools\snap_window.ps1, only the gbmp window): run04_40s.png and run04_60s.png. The game renders the MP front end (D3D12) with its own dialog **"You must sign in to Xbox LIVE to continue"** (B Back to Single Player / A Continue).
- Cause: SDK 0.11 always reports sign-in state 1 = signed in locally (`include/rex/xam/user_profile.h:270`, `GetSigninState() const { return 1; }`), and `XamUserCheckPrivilege` writes `*result = 0`.
- Fix (src\gbmp_hooks.cpp, `REX_EXPORT` overrides the SDK symbol; the map shows the symbols from gbmp_hooks.cpp.obj):
  - `__imp__XamUserGetSigninState`: 2 (SignedInToLive) for user 0, else 0;
  - `__imp__XamUserCheckPrivilege`: `*result = 1` for user 0 / 0xFF (the game checks privilege 254 = multiplayer sessions);
  - `__imp__XNetLogonGetTitleID`: 0x494707F4.
- Also: in step4_gbmp.bat `exit /b %errorlevel%` inside `if (...)` returned rc=0 on build failure; fixed with goto labels. Earlier builds were checked in the logs (no `FAILED`).

### Iteration 3 (run05): LIVE sign-in passed, the game waits for a dialog answer
- Log: `XamUserGetSigninState(0) -> 2`, `XamUserCheckPrivilege(0, 254) -> 1`, `XGIUserSetContextEx(0, 0x8001, 3)`.
- `E xam Unimplemented XLIVEBASE message app=000000FC, msg=00058009` (SDK returns X_E_FAIL; the game continues).
- `XamShowMessageBoxUI` (2 buttons) = the SDK window "Select Storage Device" (run05_40s/70s.png), waits for a click.
- For automated runs: `--kernel.headless=true` (SDK: system dialogs return immediately).

### Iteration 4 (run06): **MP menu**
- Arguments as above + `--log.categories.core=debug --kernel.headless=true`.
- Log: MessageBox → `XamShowDeviceSelectorUI` (headless) → `XamUserWriteProfileSettings` x3 → `XamContentCreateEnumerator: added 0 items` → `XamUserCheckPrivilege(0,254) -> 1` → `XGIUserSetContextEx`.
- **run06_80s.png: MP menu**: Quick Match / Player Match / Custom Match / Create Match / Xbox LIVE Statistics / Options, hint "Quick Match - Search for and join any Ranked Match on Xbox LIVE.", "Back to Single Player (B)".
- Warnings/errors run06: `NtQueryInformationFile(XFileXctdCompressionInformation)` x202 (SDK: STATUS_INVALID_PARAMETER), `XLIVEBASE msg 0x00058009` x1, `XMA: Write to unknown register (0601)` x1, SDL: "8BitDo UM 2 Receiver has no gamepad mapping" x2. **The conclusion "the controller does not work through SDL" was wrong, see 4.5.**
- Not checked at that point: menu items (Quick/Player/Custom/Create Match lead to XSession*/XNet*, where the SDK has key/connect stubs), sound, running without `kernel.headless` with a real storage device choice.

## 4.5. Input: correction
- The owner passed the in-game dialog with an 8BitDo controller, i.e. input works.
- Only the SDL driver is active (`hid.drivers` default = `sdl3`). SDL logs "JoystickAdded: Controller (8BitDo UM 2 Receiver) has no gamepad mapping, so it will not be usable" twice, immediately followed by `New controller connected to user 0`. The warnings concern the receiver's HID joysticks without a mapping; one of its interfaces was accepted as a gamepad (user 0). Which one is not visible in the log.

## 4.6. Tracing before the dialog "DISCLAIMER: Played the Single Player Game Yet?"
- Tool: `src\gbmp_trace.cpp` (added to the project CMakeLists). 14 exports are overridden with wrappers: log arguments → call the SDK body from rexkernel.dll (`GetProcAddress("__imp__X")`) → log the result. Asynchronous results (XOVERLAPPED, MessageBox button, device id) are logged as `DONE` at the next traced call. The SDK is unchanged. Disable with env `GBMP_TRACE=0`.
- The SDK profile lives in `{app.user_root}\494707F4\profile\User\<setting_id>` (default `Release\user`). Title settings were already written there after run06, which is why the dialog did not appear in run07. run08/run09 used a clean `--app.user_root=work\user_run08|09`.
- The DISCLAIMER dialog is drawn by the game (not XAM): "Played the Single Player Game Yet? It'll show you how to play!", [Single Player] / [Continue to Xbox LIVE] (run08_10s.png, run08_40s.png). Last XAM call before it at 15:50:10.95, frame with the dialog at 15:50:14.7.

Sequence before the dialog (run08/run09, clean profile):
1. `XamUserReadProfileSettings(title=0, user=0, 27 ids)`, ~20 times (size query → 0x7A, then read → 0). Returned: system settings 10040013=0, 10040006=250, 402C0011=empty unicode, 10040005=0, 5004000B=f32 0, 10040012=1, 10040004=0, 1004000C=0, 1004000D=0, 1004000E=100, 10040018=0, 10040015=0, 10040022=1, 10040023=0, 10040024=0, 10040002=0, 10040026..29=0, 10040039=0, 10040038=0, 10040003=3, 4064000F='gamercard_picture_key' (all from=1); title settings 63E83FFF / 63E83FFE / 63E83FFD **from=0, not set**.
2. `XamUserReadProfileSettings(title=FFFE07D1, user=255, ids 1004000C/D/E, buf=0)` x4 → 0x7A, size=128. No second read with a buffer.
3. `XamUserReadProfileSettings(title=0, user=0, 9 ids: 10040018 10040015 10040022 10040003 10040024 10040002 63E83FFF/FE/FD)` → 0x7A, then 0.
4. `XamEnumerate` on handles F8000244, F80002B4 → 0, 50 items each: achievement enumerators, not saves.
5. `XLIVEBASE msg 0x00058009` → Unimplemented (X_E_FAIL).
6. `XamShowMessageBoxUI(user=255, 'Select Storage Device', [0] Select Storage Device / [1] Continue Without Saving)` → IO_PENDING; DONE: result=0, **button 0** (headless).
7. `XamShowDeviceSelectorUI(type=1 savegame, flags=0x200)` → IO_PENDING; DONE: result=0, **device_id=1**.
8. `XamUserWriteProfileSettings(title=0, user=0, 3)`: 63E83FFF binary 360 B, 63E83FFE binary 880 B, 63E83FFD binary 952 B (defaults; XUSER_DATA type byte in the write = 0, type from the id) → 0.
9. `XamContentCreateEnumerator(user=0, dev=0, **type=2 (marketplace/DLC)**, items=10)` → 0, handle F8000304; `XamEnumerate(F8000304)` → **0x12 (NO_MORE_FILES), 0 items**.
10. `XamUserCheckPrivilege(0, 254) -> 1`, `XGIUserSetContextEx(0, 0x8001, 3)` x2 → dialog.
- **Saves (content type 1) are neither read nor opened before the dialog.** Files: only `d:\*.POD/PODLZX`, `d:\video\*.ogv` (home.ogv, options.ogv), `game:\xbox_banner.tga`, all → 0.

After answering the dialog:
- Comparing the profile where the owner answered in run06 (`Release\user`, files from 15:38:57; run06 had a second XamUserWriteProfileSettings of 3 settings at 15:38:57.72) with the clean run09 shows **one byte difference: 63E83FFF offset 0x133: 1 vs 0**. 63E83FFE/63E83FFD are identical.
- Conclusion (from timing and the single difference; not verified in the game code): 63E83FFF[0x133] is the "DISCLAIMER answered" flag. With value 1 the dialog is not shown (run07).
