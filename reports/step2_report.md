# Step 2: building the rexglue CLI and codegen of ghost_360_MP v2 (2026-11-24)

## 1. Environment (reports/env.txt)
- clang 22.1.3 (VS 18 Community, VC\Tools\Llvm\x64), cmake 4.4.4, ninja 1.13.2, git 2.56.1, Python 3.14.10.
- VULKAN_SDK=C:\VulkanSDK\1.4.363.0. 20 logical CPUs, 693 GB free on D:.
- The session was started from an **x86** Developer Prompt (`VSCMD_ARG_TGT_ARCH=x86`). The build went through `vcvars64.bat` (x64) in `step2_build.bat`.
- There was no step2.bat in the folder.

## 2. Building the CLI
- `git clone --recursive --depth 1 --shallow-submodules` -> commit `ebac1cf` (2026-11-14, "Release v0.11.0"), 2 min 24 s. Log: reports/clone.log.
- The 1st configure failed: `Could not find REXGLUE_VMA_INCLUDE_DIR using the following files: vk_mem_alloc.h` (thirdparty/CMakeLists.txt:201). The installed Vulkan SDK has no VMA component.
  Fix without installing anything system-wide: VMA v3.3.0 (header-only, commit 1d8f600) cloned into `deps\VulkanMemoryAllocator`, `-DREXGLUE_VMA_INCLUDE_DIR=.../deps/VulkanMemoryAllocator/include` added to configure.
  Alternative: add the VMA component to the Vulkan SDK with its installer (needs your consent).
- Commands: `step2_build.bat` (vcvars64 -> `cmake --preset win-amd64 -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_VMA_INCLUDE_DIR=...` -> `cmake --build out/build/win-amd64 --config Release --target rexglue -j 8`).
- Result: 559/559, 0 warnings, 3 min 29 s. Logs: reports/configure.log, reports/build.log.
- **rexglue.exe:** `rexglue-sdk\out\win-amd64\Release\rexglue.exe` (version `0.11.0.0-dev.unknown`). Next to it are rexkernel/rexxam/rexgpu/... .dll, which the CLI loads during codegen.

## 3. init + codegen
- `data\ghost_360_MP_v2_decrypted.xex` -> `work\game\default.xex`, SHA1 matches (316f5f54...6e71).
- `rexglue init --project-name gbmp --xex-path .\game\default.xex --project-root .\gbmp` -> rc=0 (reports/init.log).
- `rexglue --log-file ..\..\reports\codegen.log codegen gbmp_manifest.toml` -> rc=0, 353 s, `290 written`. Title ID 494707F4, Media ID 0672B336, Version 0.0.2.1, Filetime 2010-05-04.
- Rerun with `--log-level debug --ignore-stamp` (reports/codegen_debug.log): `0 written, 290 unchanged`, i.e. the output is deterministic.
- Generated: work\gbmp\generated\default, 141 gbmp_recomp.*.cpp files + headers, 153 MB.

## 4. Analysis results
| Metric | Value | Source |
|---|---|---|
| Functions generated | **62 315** (0x82190000-0x82A00CA0) | codegen.partition.json; 62 315 `DISCOVERED with` lines |
| Discover (before GapFill) | 34 335, fixed point at the 3rd iteration | debug log |
| Import thunks | 309, table from 0x82A00CAC | debug log |
| VTableScanner COL | 0 (no RTTI) | debug log |
| SEH | 119 functions share registers with an SEH funclet | debug log |
| Validation errors (UnresolvedCall / Millicode) | **0**: no `=== ANALYSIS ERRORS ===` block, written without `--force` | codegen.log |
| WARN in the log | **0** (no "Unresolved b target", "branches outside function", "Unable to decode", "runs off its end", "not in any code region") | codegen.log / debug |
| Jump tables recognized | 137 `switch` | generated code |
| Indirect tail `bctr` -> `REX_TAIL_INDIRECT_FUNC` | 615 | reports/bctr_indirect.txt |
| **Not sealed (unresolved jumps)** | **1 function: 0x82914D98** | `SealAllReady: sealed 62314, 1 could not seal` |

### 4.1. Problem: 0x82914D98 (gbmp_recomp.26.cpp)
- Debug log: `0x82914D98 cannot seal (3 unresolved)`: 0x82915110->0x82915148, 0x82915128->0x82915134, 0x82915130->0x82915138.
- Cause: the function has two `bctr` through a **byte** jump table without a bounds check: `clrlwi r10,r9,26` (index 0..63), `lbzx r0` from table **0x82137618**, target = 0x82914EC8 + byte*4. Codegen took 17 entries (case 0..16).
- Entry 13 (0x87) -> 0x829150E4. This is an address **inside the neighbouring function 0x829150C0** (right after its `bl 0x82913a18`; it has a different stack frame). Codegen copied that piece as `loc_829150E4`, but its branches to 0x82915134/38/48 did not get into the function.
- The generated code has `goto loc_82915148/34/38` without labels. **I expect a compile error at step 4** (not checked: the project has not been built yet).
- The table is up to 64 bytes (the next reference from code is only to 0x821376A0). Entries 17-20, 26, 33-38 also point past 0x82915038 (0x82915148...0x82915230). Not found out which is right: (a) 0x82914D98 is actually longer and the "functions" 0x82915038/0x829150C0/0x82915160 are wrong, or (b) some indices never occur. To be decided at step 3 with `[[switch_tables]]` / `[functions]` after analysis.

### 4.2. Checking the 615 indirect bctr for missed jump tables (tools/bctr_scan.py)
- 537: `lwz rX,N(rVtbl); mtctr; bctr`, virtual tail calls and calls through a pointer.
- 13 "indexed+bound" and 18 "indexed_load" by hand: all of them are an indexed object load followed by a vtable call. False positives.
- 0x82408730: the table before this `bctr` is recognized (`switch` 0..15).
- 0x82774E18: table 0x847F6840 is zero in the file (filled at runtime, 1 element); it is a call through a pointer.
- 0x8282C038 / 0x8282CAA8: tables 0x82112B88 (36) and 0x82112D58 (57), **all entries are function starts**, i.e. dispatch through a pointer. Correct.
- Result: no other missed jump tables found this way. The method is heuristic (window of 12 instructions).

## 5. xex imports vs the SDK (tools/xex_imports.py -> reports/imports.md)
xam.xex: 159 imports, xboxkrnl.exe: 165 (ver 201f2a00, min 201ccb00).
Classes: IMPL 252, STUB 48 (`REX_EXPORT_STUB*`), IMPL with a partial stub 9, variables 15.

**Important:** `REX_STUB` (include/rex/ppc/hook.h:80) only logs and **does not touch r3**. The return value = the first argument of the call. For functions where 0 = success this is a garbage result.

### Networking (NetDll / XNet), STUB
`getpeername`, `WSARecv`, `WSASend`, `WSAEventSelect`, **`XNetCreateKey`, `XNetRegisterKey`, `XNetUnregisterKey`, `XNetReplaceKey`, `XNetConnect`, `XNetGetConnectStatus`, `XNetUnregisterInAddr`**, `XNetServerToInAddr`, `XNetTsAddrToInAddr`, `XNetInAddrToServer`, `XNetQosLookup`, `XNetQosGetListenStats`, `XNetGetBroadcastVersionStatus`, `XNetSetOpt`, `XNetGetXnAddrPlatform`, `XNetGetSystemLinkPort`, `XNetLogonGetMachineID`, `XNetLogonGetTitleID`.
Partial: `XNetGetOpt`: option 1 implemented, the others `REX_XAM_STUB` + WSAEINVAL.
Implemented: WSAStartup/Cleanup, socket, closesocket, shutdown, ioctlsocket, set/getsockopt, getsockname, bind, connect, listen, accept, select, recv/recvfrom/WSARecvFrom, send/sendto/WSASendTo, inet_addr, WSA*Event, WSAGetOverlappedResult/CancelOverlappedIO, XNetStartup/Cleanup/Random, XNetXnAddrToInAddr, XNetInAddrToXnAddr, XNetInAddrToString, XNetXnAddrToMachineId, XNetDnsLookup/Release, XNetQosListen/ServiceLookup/Release, XNetGetTitleXnAddr, XNetGetDebugXnAddr, XNetGetEthernetLinkStatus, XNetSetSystemLinkPort.
Inference (not checked at runtime): the key chain and secure association (CreateKey/RegisterKey/Connect/GetConnectStatus) through which Net-Z on the 360 sets up a connection are not implemented in the SDK. This is the main work of step 5.

### XSession / XUser / XOnline
There are no direct `XSession*`/`XOnline*` imports: they go through `XMsgStartIORequest(Ex)`/`XMsgInProcessCall` (implemented) to the handlers in src/xam/app:
- xgi_app.cpp handles 0x000B0006...0x000B0065 (0x000B0010 is not named in the log, presumably SessionCreate; 0x000B0011 SessionDelete; 0x000B0012 is a generic "{}(...)" log, presumably Join/Leave; Start, End, Search(Ex/ByID/ByIds), Modify, GetDetails, MigrateHost, ArbitrationRegister, ModifySkill, WriteStats/FlushStats, XUserReadStats/ResetStatsView, XGIUser*). Stubs: XSessionGetInvitationData (0x000B0019), XInvalidateGamerTileCache (0x000B0036), 0x000B0071. Other IDs -> `X_E_FAIL` "Unimplemented XGI message". Which IDs the game actually sends was not checked.
- xlivebase_app.cpp: GetLogonId, GetNatType, GetServiceInfo, XPresenceInitialize. Stubs: Friends::Enumerate, XMessageGameInviteGetAcceptedInfo, 0x58046.
- XamUser* imports: implemented GetXUID, GetName, GetSigninState, CheckPrivilege, AreUsersFriends, ReadProfileSettings, CreateAchievement/StatsEnumerator, XamSessionCreateHandle/RefObjByHandle. STUB: GetMembershipTierFromXUID, GetOnlineCountryFromXUID. Partial: WriteProfileSettings.
- XNotifyGetNext/PositionUI implemented. XamVoiceSubmitPacket is a STUB.
- UI STUBs: XamShowSigninUIp, Friends/Messages/QuickChat/VoiceMail/Achievements/PlayerReview/Marketplace/Players/MessageCompose/GameInvite/FriendRequest/GamerCardUIForXUID/CustomMessageCompose/CustomPlayerList/MarketplaceDownloadItems/GoldUpgradeUI.

### Other (xboxkrnl / xam)
- STUB: MmLockAndMapSegmentArray, MmUnlockAndUnmapSegmentArray, VdQuerySystemCommandBuffer, VdSetSystemCommandBuffer, XamContentLaunchImage, XamContentInstall.
- Partial (`unimplemented` in the body): NtQueryInformationFile, NtQueryVolumeInformationFile, RtlCaptureContext, RtlUnwind, __C_specific_handler, XamContentResolve, XamShowDirtyDiscErrorUI.
- Variables: the SDK fills 13 of 15 (`SetVariable` in xboxkrnl_module.cpp / xboxkrnl_video.cpp). **Not filled: KeDebugMonitorData (89), KeCertMonitorData (614).** Consequences not checked.

## 6. Artifacts
- step2_build.bat (configure+build), deps\VulkanMemoryAllocator (VMA v3.3.0)
- tools\xex_imports.py, tools\bctr_scan.py
- reports\: env.txt, clone.log, configure.log, build.log, init.log, codegen.log, codegen_stdout.log, codegen_debug.log (10 MB), imports.md, bctr_indirect.txt
- work\gbmp\ (manifest, src, generated)

## 7. Proposals for step 3 (not done, waiting for consent)
1. Analyze 0x82914D98 / table 0x82137618: the real function bounds and number of entries. Then `[[switch_tables]]` (explicit list of labels) and/or `[functions]` (size of 0x82914D98, merging / splitting 0x82915038/0x829150C0/0x82915160).
2. Regenerate and check: `sealed 62315, 0 could not seal`.
