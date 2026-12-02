# Step 5: networking, log by parts

## 5.0. Profile, windows, XLIVEBASE 0x00058009 (2026-11-24)

### Running (run_gbmp.ps1)
- Always windowed: `--ui.fullscreen=false --ui.window_width=1280 --ui.window_height=720`.
- `-Instance N` -> `--gbmp.instance=N`, its own `--app.user_root` (default `work\user_inst<N>`). A new folder is seeded once with a copy of `Release\user\494707F4` (a profile with the DISCLAIMER passed, 63E83FFF[0x133]=1) so that an automated start does not stop at the dialog.
- The SDK has no window position setting (the cvars have only size, monitor, fullscreen). The window is moved from outside: `SetWindowPos` by the process PID once the window appears. Default X=40+660*N, Y=40+60*N; `-X/-Y` can be given. `-NoWait` mode to keep two instances.
- Log: `reports\run\<Name>.log`, categories xam/kernel/filesystem/title/core = debug. gbmp_trace tracing is on (off: env GBMP_TRACE=0).
- tools\snap_window.ps1: added `-ProcId` to capture the window of a specific instance.

### Profile: XUID, gamertag, tier
- SDK 0.11: the profile XUID and name are hard-coded in the constructor (`src/xam/user_profile.cpp:25-26`: `0xB13EBABEBABEBABE`, `"User"`). No setters or cvars. The SDK uses this XUID internally: content paths (`xam_content.cpp`, `content_package.cpp`) and the "own profile" check in ReadProfileSettings by XUID (`xam_user.cpp:216`).
- New project settings (`src\gbmp_settings.h/.cpp`, `SettingOwner` class "gbmp", registered in `GbmpApp::OnConfigure`, `src\main.cpp`):
  - `gbmp.instance` (0..7, startup only);
  - `gbmp.xuid` (hex string; 0 -> `0x0009000047420001 + instance`; not an online XUID (top 16 bits != 0x0009, xenia's `IsOnlineXUID` criterion) -> warning and the default);
  - `gbmp.gamertag` (up to 15 characters; empty -> `GBPlayer<instance+1>`).
  Also settable through env `REX_GBMP_*` or in the config (SDK mechanism).
- Hooks (`src\gbmp_hooks.cpp`, confirmed by the map: symbols from gbmp_hooks.cpp.obj):
  - `XamUserGetXUID(user, mask, *xuid)`: user 0 -> the gbmp XUID, X_E_SUCCESS; 1..3 -> X_E_NO_SUCH_USER; >=4 / NULL -> X_E_INVALIDARG.
  - `XamUserGetName(user, buf, len)`: user 0 -> gamertag (<=15 + NUL, not more than len).
  - `XamUserGetMembershipTierFromXUID(xuid)`: the SDK had a stub (r3 = garbage). Now 6 (Gold, value `kSubscriptionTierGold` from xenia xam.h) for any online XUID (own and others), else 0.
  - `XamUserReadProfileSettings` by XUID (`src\gbmp_trace.cpp`, also works with GBMP_TRACE=0): the gbmp XUID in the list is temporarily replaced with the SDK XUID, restored after the call, and the xuid field in the results is set back to the gbmp XUID.
  - `XamUserGetSigninState` (2 = Live) and `XamUserCheckPrivilege` (1) - unchanged.
- The game **does not import** `XamUserGetSigninInfo` and `XamUserGetMembershipTier` (XamUser* imports: AreUsersFriends, CheckPrivilege, CreateAchievementEnumerator, CreateStatsEnumerator, GetMembershipTierFromXUID, GetName, GetOnlineCountryFromXUID, GetSigninState, GetXUID, ReadProfileSettings, WriteProfileSettings). No hooks for them: guest code does not call them. Internal SDK calls still see XUID `B13EBABEBABEBABE` (a limitation without an SDK change).
- `XamUserGetOnlineCountryFromXUID` stays an SDK stub (not called in run10).

### XMsg tracing (`src\gbmp_trace.cpp`)
Wrapped `XMsgStartIORequest`, `XMsgStartIORequestEx`, `XMsgInProcessCall`, `XMsgSystemProcessCall`: app, msg, overlapped, buffer before and after the call (up to 128 bytes), result, `DONE` for overlapped.

### Check: run10, two instances at once
`run_gbmp.ps1 -Name run10_i0 -Instance 0 -NoWait -Extra "--kernel.headless=true"` and the same with `-Instance 1`. Screenshots after 55 s, then stop.
- Both processes ran, windows 1280x720 (1296x759 with the frame) moved to (40,40) and (700,100), both in the MP menu (run10_i0.png, run10_i1.png).
- i0: `gbmp: instance=0 xuid=0009000047420001 gamertag='GBPlayer1'`; `XamUserGetXUID(0, mask=7) -> 0 xuid=0009000047420001`; `XamUserGetName(0) -> 'GBPlayer1'`.
- i1: `instance=1 xuid=0009000047420002 gamertag='GBPlayer2'`; GetXUID -> `0009000047420002`; GetName -> `'GBPlayer2'`.
- `XamUserGetMembershipTierFromXUID` and ReadProfileSettings by XUID were not called before the menu, so these branches were not exercised.
- XMsg before the menu (the same on both):
  - `XMsgInProcessCall(app=FE, msg=00021012)`, `XMsgInProcessCall(app=FA, msg=0007001B)` -> 0;
  - `XMsgStartIORequest(app=FB, msg=000B0006 XGIUserSetContextEx, len=24)` x5 -> 0;
  - `XMsgStartIORequest(app=FC, msg=00058009, buf=7023B9D0, len=16)` -> **0x80004005 (E_FAIL)**.

### XLIVEBASE 0x00058009
- Per xenia-netplay (`xlivebase_app.cc:241`) this is **XContentGetMarketplaceCounts**; request `X_CONTENT_GET_MARKETPLACE_COUNTS { user_index; title_id; content_categories; results_ptr }` (0x10).
- The game's parameters (both instances): `user_index=0, title_id=494707F4, content_categories=00000004, results_ptr=847B4574`. results before and after = `00000000 00000000 00000000 838E3BE8` (the SDK wrote nothing).
- SDK: `Unimplemented XLIVEBASE message` -> X_E_FAIL. The game continues (reaches the MP menu). xenia-netplay implements it (`XContentGetMarketplaceCounts`). Whether the game needs it was not found out; not implemented in 5.0.

### Changed / new files
work\gbmp\src: main.cpp (OnConfigure), gbmp_settings.h/.cpp (new), gbmp_hooks.cpp (GetXUID/GetName/TierFromXUID), gbmp_trace.cpp (XUID mapping, XMsg); work\gbmp\CMakeLists.txt (gbmp_settings.cpp in GBMP_HOST_SOURCES); run_gbmp.ps1; tools\snap_window.ps1.
Reference: `refs\xenia-netplay` = AdrianCassar/xenia-canary, branch netplay_canary_experimental, commit b16200a (2026-11-23), depth 1, sources only, not built or run.

---
## 5.1. Reconnaissance: "create a game" / "find a game" (2026-11-24)

### Done in code (project only)
- **XContentGetMarketplaceCounts (0x00058009)**: synchronous call -> 8 zero bytes in `results` (`X_OFFERING_CONTENTAVAILABLE_RESULT {new_offers, total_offers}`, as in xenia-netplay), return 0. Checked: `-> 0 (gbmp: zero counts)` on both instances, no more `Unimplemented XLIVEBASE` error.
- **Tracing** (`src\gbmp_nettrace.inc`, included in gbmp_trace.cpp):
  - XMsgStartIORequest(Ex): arguments, all pointer arguments with a 64-byte dump (address checked with VirtualQuery, no crashes), search for XUIDs in the arguments and behind pointers (0x0009... and the SDK's B13E...).
  - XNetStartup, XNetGetTitleXnAddr, XNetCreateKey/RegisterKey/UnregisterKey, XNetXnAddrToInAddr, XNetInAddrToXnAddr, XNetConnect, XNetGetConnectStatus, XNetUnregisterInAddr, XNetQosListen, XNetQosLookup (13 arguments, targets XNADDR/XNKID, *ppxnqos), XNetQosRelease, XNetGetOpt/SetOpt, XNetGetEthernetLinkStatus.
  - WSAStartup, socket (type/protocol, VDP=254), closesocket, bind, connect, getsockname, setsockopt/getsockopt, ioctlsocket, sendto/recvfrom, WSASendTo/WSARecvFrom (packet calls: the first 40, then every 1000th).
- **Input for two instances** (`src\gbmp_focus_input.inc`, setting `gbmp.focus_input`, default true): the SDK gives the gamepad to every window regardless of focus (docs devices/input.md). Hooks XamInputGetState/XamInputGetKeystrokeEx: in an unfocused window a neutral gamepad and X_ERROR_EMPTY. Trying `--hid.drivers=none` does not work: the SDK does not start ("no input driver started, and the app needs input").

### Scenario (run12, both instances on one PC, the user's gamepad)
- Instance 0 (GBPlayer1): Create Match -> lobby "GAME LOBBY / Instant / Player Match", GBPlayer1 (Zeddemore), 3 "Recruiting..." slots (run12_i0_end.png). The log also has searches: the user went into Player Match, which searches first and then creates.
- Instance 1 (GBPlayer2): Player Match -> search -> **"No Game Found"** (B Back / X Search Again / A Create Match) (run12_i1_end.png).

### Host: sequence (run12_i0.log; XSessionCreate x4: flags 0x3F x2, 0x2F x2)
1. `XMsgStartIORequest(app=FB, 0x000B0010 XSessionCreate, len=28, ovl)` -> IO_PENDING. Arguments (SDK layout): `session_ptr=30048010, flags=0x3F, public=4, private=0, user=0, session_info_ptr, nonce_ptr`.
   - The SDK handler only logs and returns success. **XSESSION_INFO (sessionID, hostAddress XNADDR, keyExchangeKey) and the nonce stay zero** (dump after the call: 64 zero bytes).
   - Flags per xenia (`SessionFlags`): 0x01 HOST, 0x02 PRESENCE, 0x04 STATS, 0x08 MATCHMAKING, 0x10 ARBITRATION, 0x20 PEER_NETWORK. So 0x3F = with arbitration, 0x2F = without. Inferred from the values, not checked in the game code.
2. `XNetCreateKey(kid, key)` -> **r3 = 1** (SDK stub, r3 = caller id). kid=`0000000040000000`, key = stack garbage. The game continues.
3. `socket(AF_INET, DGRAM, proto=254 VDP)` -> `ioctlsocket(FIONBIO=0x8004667E, 1)` (non-blocking) -> **`bind(0.0.0.0:1000)`** -> `getsockname` = 0.0.0.0:1000 -> `WSARecvFrom(..., overlapped)` -> -1 (pending).
4. `XNetGetTitleXnAddr` -> flags=4, **ina=127.0.0.1, online=0.0.0.0:0, enet=CCCCCCCCCCCC, abOnline=0** (SDK: loopback, constant MAC).
5. `0x000B0012 XSessionJoin` (local, synchronous): user_count=1, XUID arrays -> **`0009000047420001`** (ours).
6. `XNetQosListen(kid, data(0), bps=0, flags=1 ENABLE)` -> **0x65B ERROR_FUNCTION_FAILED** (the SDK always refuses). The game does not react.
7. Leaving the lobby: `closesocket`, `0x000B0011 XSessionDelete`.
- The host did not call `sendto`, `WSASendTo`, `XNetConnect`, `XNetRegisterKey`, `XNetXnAddrToInAddr`, `XNetQosLookup` (nobody connected).
- The `DONE ... result=` values for Create/Delete (e.g. 8214A07C) are unreliable: the overlapped is polled at the next traced call, by which time the game may have reused the memory.

### Search: sequence (run12_i1.log, 24 XSessionSearchEx across the two instances)
- Only `0x000B001C XSessionSearchEx` (len=36), SDK layout: `proc_index=4, user_index=0, num_results=5, num_props=0, num_ctx=2, props=0, ctx_ptr, results_buffer_size=6638, results_ptr, num_users=1`. Two requests per attempt: contexts `0x800A=1`, `0x800B=0` and `0x800B=1`.
- SDK: logs and X_E_SUCCESS, **does not touch the results buffer** (header with 0 results) -> "No Game Found".
- No network calls on the search side (no sockets, XNet or QoS): it never gets as far as a connection.

### Which XUID gets into XSession and the SDK handlers
- In all XMsg buffers and behind pointers only **`0009000047420001`** was found (16 hits, XSessionJoin user_xuids). **B13EBABEBABEBABE never appears.**
- The SDK handlers in `xgi_app.cpp` take XUIDs only from guest buffers (the profile's `GetXUID()` is not used in xgi_app/xlivebase_app; grep). **No SDK change for the XUID is needed.** The SDK's internal XUID stays in content paths and xam_user and does not affect networking.

### SDK gaps found
| What | SDK | The game needs |
|---|---|---|
| XSessionCreate 0x0010 | success, XSESSION_INFO/nonce not filled | sessionID, hostAddress, key, nonce |
| XSessionSearchEx 0x001C | success, 0 results | results with the host's XSESSION_INFO |
| XSessionLeave 0x0013 | **no handler** -> X_E_FAIL "Unimplemented XGI message" (xenia has one) | success |
| XNetCreateKey | stub, r3 = garbage | 0 + kid/key |
| XNetQosListen | always 0x65B | 0 |
| XNetGetTitleXnAddr | 127.0.0.1, MAC CC..., flags=4 | the instance's real address / port |
| XNetRegisterKey/XnAddrToInAddr/Connect/GetConnectStatus/QosLookup | stubs / partial | not called, needed for join |
| VDP | socket(254) -> UDP, WSASendTo/RecvFrom with VDP buffers exist | - |
| Two instances on one PC | both bind 0.0.0.0:1000 -> port conflict | port offset or different loopback IPs |

### Cross-check with netcode_findings.md and xenia-netplay
- netcode_findings: Net-Z `UDPTransport` with a "Transport Thread" and a scheduler job, PRUDP transport, NAT traversal / NATEcho in v2. What is observed (VDP DGRAM, non-blocking, bind 1000, an overlapped `WSARecvFrom` right away) is **compatible** with "receive in a separate thread / overlapped". That this socket is created by Net-Z UDPTransport specifically was not checked in code. The v1 function addresses from findings do not apply to v2.
- xenia-netplay (b16200a), for reference:
  - `XNetCreateKey`: `GenerateSessionId(XNKID_SYSTEM_LINK)` + `GenerateIdentityExchangeKey`, returns 0.
  - `XNetRegisterKey`: by kid type (systemlink / online peer / server), returns 0.
  - `XNetXnAddrToInAddr`: own MAC -> loopback / interface; otherwise `ina` (LAN) or `inaOnline` (Live).
  - `XNetConnect`: Sleep 150 ms + success; `XNetGetConnectStatus` = CONNECTED.
  - `XNetGetTitleXnAddr`: status STATIC|GATEWAY|DNS(|ONLINE), address from XLiveAPI.
  - VDP: socket(254) -> UDP + a vdp flag, WSASendTo: buffer 0 = length of the game data, buffer 1 = data.
  - XSession: `CreateHostSession` generates a sessionID (`XNKID_ONLINE_PEER`), nonce, hostAddress = the console's XNADDR and registers the session on a **master server** (`XLiveAPI::XSessionCreate`, REST). Search also goes through the server. 5.2 does not use a server.

---
## 5.2. Plan: direct UDP by IP without a server (plan only, implementation after consent)

Everything in project code (`src\`); Net-Z/DOEntity/CRPC untouched; the SDK unchanged (except the cases below, if needed, with approval).

### Settings (`gbmp.*`)
- `gbmp.net_mode` = `off` | `host` | `join` (default off = current behaviour).
- `gbmp.join` = `IP[:dirport]`: the host address for join mode.
- `gbmp.bind_ip` (default `0.0.0.0`) and `gbmp.public_ip` (default the interface's first IPv4; 127.0.0.1 on one PC).
- `gbmp.port_offset` (default `instance*10`): host port = guest port + offset (VDP 1000 -> 1000/1010...).
- `gbmp.dir_port` (default 3100 + offset): port of the "session directory" (see below).

### XNet (hooks, own implementations instead of stubs)
1. `XNetGetTitleXnAddr`: `ina = inaOnline = public_ip`, `wPortOnline = 1000+offset`, `abEnet` = unique (from XUID/instance), `abOnline` = XUID + instance (20 bytes). Status STATIC|GATEWAY|DNS|ONLINE (as xenia for Live).
2. `XNetCreateKey`: kid = random with the online-peer flag (as xenia `GenerateSessionId(XNKID_ONLINE_PEER)`), key = 16 random bytes, return 0. `XNetRegisterKey/UnregisterKey`: remember, 0.
3. Peer table: `XNetXnAddrToInAddr(XNADDR)` -> a **synthetic IN_ADDR** per peer (e.g. 10.255.0.N), mapped to the real `ip:wPortOnline` from the XNADDR; own XNADDR -> own address. `XNetInAddrToXnAddr` - reverse lookup. `XNetUnregisterInAddr` - removal. The synthetic address keeps two peers with the same IP (both instances on 127.0.0.1) apart; this matches the XNet model (IN_ADDR is opaque).
4. `XNetConnect` -> 0; `XNetGetConnectStatus` -> CONNECTED (2) for a known peer.
5. `XNetQosListen` -> 0 (keep data/flags). `XNetQosLookup`: synthesize XNQOS: for each target flags COMPLETE|TARGET_CONTACTED, low RTT, high bandwidth, data = the host's QosListen data (passed through the directory), signal the event. Return 0.

### Sockets: address and port translation (hooks on top of the SDK)
- `bind(P)` -> real `bind_ip:(P+offset)`; `getsockname` returns P to the guest.
- `sendto/WSASendTo(synthetic IN_ADDR:P)` -> real `ip:(P + peer offset)`.
- `recvfrom/WSARecvFrom`: source `ip:port` -> the peer's synthetic IN_ADDR and guest port.
- **Risk:** the SDK completes an overlapped `WSARecvFrom` (and the host uses exactly that) asynchronously and writes the source address later. The substitution has to happen on completion (`WSAGetOverlappedResult` / event). If that is unreliable without the SDK, a minimal SDK change is needed (an interception point for the source address in socket_object). I will describe it separately and do it only with consent.

### XSession without a server (intercepting XMsgStartIORequest app=FB in the project)
- Principle: fill the output structures **before** calling the SDK handler, then call it: the SDK completes the overlapped with success itself. For messages without an SDK handler (0x0013) complete through the `XMsgCompleteIORequest` export from rexkernel.dll (calling the SDK body, no SDK change).
- `0x0010 XSessionCreate`, HOST flag: XSESSION_INFO = {sessionID = the created/registered kid, hostAddress = own XNADDR, key}, nonce = random. The session is published in the directory. Without HOST (client): info from the search result, as the game passes it.
- `0x001C SearchEx` / `0x0016 Search` / `0x001B ByID` / `0x0060 ByIds` / `0x0065 Weighted`: in join mode a UDP request to the host's directory (`gbmp.join`) with a timeout. The answer - 0 or 1 `XSESSION_SEARCHRESULT` (XSESSION_INFO, open/filled slots, the host session's contexts and properties) into the game's buffer. Filter contexts (0x800A/0x800B): compare with the host's contexts or (first version) ignore.
- `0x0012 Join`, `0x0013 Leave`, `0x0014 Start`, `0x0015 End`, `0x0018 Modify`, `0x0011 Delete`, `0x001D GetDetails` (session members), `0x0025/0x0026 Write/FlushStats`, `0x001F ModifySkill`: success. Join/Leave update the member list for GetDetails and the directory.
- `0x001A ArbitrationRegister` (ranked, flags 0x3F) and `0x001E MigrateHost`: first stage - only Player/Custom Match (0x2F). Arbitration / migration after the basic scenario is checked.
- **Session directory**: a small UDP service in the project on the host's `dir_port` (a host thread): `GBMP-SEARCH` -> the host's current session (XSESSION_INFO, slots, contexts/properties, QoS data, the host's XUID/gamertag). No external server.

### XUID
No SDK change needed: the game itself puts `0009...` into the XSession buffers. The member list and the guests' XUIDs come from Join.

### Two instances on one PC
instance 0: `--gbmp.net_mode=host`; instance 1: `--gbmp.net_mode=join --gbmp.join=127.0.0.1:3100`. VDP ports 1000 and 1010, directory 3100/3110; synthetic IN_ADDRs keep the same IP apart.

### Implementation order and checks
1. XNet: TitleXnAddr/CreateKey/RegisterKey/QosListen. Check: XSESSION_INFO filled in the host's log, XNetCreateKey=0.
2. XSession: Create (HOST) + directory + SearchEx on the client. Check: the client lists GBPlayer1's session.
3. Client join: XnAddrToInAddr/Connect/QosLookup + socket translation. Check: the first VDP packets in both directions (sendto/WSARecvFrom in the trace), the player appears in the host's lobby.
4. Match start: Start/End/Delete/Leave and Net-Z traffic in the match.

### Needs a decision / consent
- A possible minimal SDK change for the source address of an overlapped WSARecvFrom (if interception in the project turns out unreliable).
- Windows Firewall: the first bind on a real interface may trigger a system firewall prompt. This is a system change; you give the permission.

---
## 5.2. Implementation: direct UDP without a server - **instance 1 joined instance 0's lobby** (2026-11-24)

### Result (run14, one PC, 127.0.0.1)
- Host (instance 0, `--gbmp.net_mode=host`): Create Match -> lobby. Client (instance 1, `--gbmp.net_mode=join --gbmp.join=127.0.0.1:3100`): Player Match -> "match found" (user) -> join.
- Screenshots `reports\run\run14_i0_found.png` and `run14_i1_found.png`: both show "GAME LOBBY / Campaign / Ranked Match", slots **GBPlayer1 (Spengler)** and **GBPlayer2 (Zeddemore)**, two "Recruiting..." slots.
- Arguments: both `--kernel.headless=true --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1` (loopback, no firewall prompt).

### Sequence (logs run14_i0.log / run14_i1.log, prefix `gbmp-net:`)
Host:
1. `transport started: mode=host ... vdp_port=1000 dir_port=3100 (bind ok)`.
2. `XSessionCreate HOST flags=3F slots 4+0 kid=802A8ED039FDA0EE nonce=DC71E6791DC70827` -> session published in the directory.
3. `XNetCreateKey -> 0`; `bind 0.0.0.0:1000 -> 127.0.0.1:1000 (proto 254)`; `XSessionJoinLocal` -> 1 filled.
4. `XNetQosListen(flags=4 SET_DATA, cb=14, data=4742506C61796572310000000001)` = "GBPlayer1" + 0x01. **Without passing this data to the client the game discarded the found session** (run13: "no matches found" although the session arrived). After passing it the match is found.
5. Client request -> `peer 10.255.0.1 = 127.0.0.1:1010 (dir 3110)`, `hello from 127.0.0.1:3110`, `XSessionJoinRemote count=1` -> 2 filled.

Client:
1. `transport started: mode=join ... vdp_port=1010 dir_port=3110 join=127.0.0.1:3100`.
2. SearchEx -> the directory answered: GBPlayer1's session (0009000047420001), 1/4 filled, 8 contexts, 4 properties -> 1 result.
3. `XNetQosLookup -> 0`, XNQOSINFO flags=0x0B (COMPLETE|TARGET_CONTACTED|DATA_RECEIVED), the host's 14 data bytes.
4. `XSessionCreate CLIENT flags=2E info=<host's XSESSION_INFO>` -> `bind 0.0.0.0:1000 -> 127.0.0.1:1010` -> `XNetXnAddrToInAddr(host) -> 10.255.0.1` (+HELLO to the host) -> `XSessionJoinLocal`, `XSessionJoinRemote`.
5. VDP traffic: host `send 10.255.0.1:1000 -> 127.0.0.1:1010`, client `recv 127.0.0.1:1000 -> 10.255.0.1:1000` (and back). The log gets the first 30 packets in each direction per instance, then every 1000th (no full count kept). The guest sees the sender `10.255.0.1:1000` (overlapped WSARecvFrom trace), `getsockname` -> `0.0.0.0:1000` on both.

### VDP framing
The game sends `WSASendTo` with **one** buffer whose first 2 bytes = length of the rest of the data (not two buffers, as the SDK comment says). Checked on every recorded send: **80 of 80** (40+40) - prefix = len-2. Data passes the SDK/UDP unchanged in both directions (the translation touches only address and port).

### Implementation
**Transport layer** `work\gbmp\src\gbmp_transport.h/.cpp` - the only place that decides where packets go and come from:
- own XNADDR: `ina = inaOnline = public_ip`, `wPortOnline` = the real VDP port, `abEnet = 02:47:42:<inst>:<xuid>`, `abOnline = "GBMP", ver, inst, dir_port, XUID, VDP port`;
- peer table: synthetic IN_ADDR `10.255.0.N` <-> real ip:port (two instances with the same 127.0.0.1 are not confused);
- SDK hooks (patch 0002): bind 1000 -> `gbmp.port + 10*instance`; send/receive through the table; getsockname -> 1000;
- session directory (UDP, `gbmp.dir_port + 10*instance`, own thread): `GBMQ` (request + the client's XNADDR) -> `GBMR` (session: XSESSION_INFO, slots, the host user's contexts/properties, XUID/gamertag, QoS data), `GBMH` (HELLO with the XNADDR).
- The game's packet I/O itself stays in the SDK sockets (UDP). Replacing UDP with another transport = replacing the hooks and the SDK I/O they wrap.

**XNet** (`src\gbmp_xnet.inc`, only when net_mode != off): TitleXnAddr (flags 0xE4), CreateKey (XNKID 0x80... online peer, random key, 0), Register/UnregisterKey -> 0, XnAddrToInAddr/InAddrToXnAddr through the table, Connect -> 0, GetConnectStatus -> CONNECTED for known peers, UnregisterInAddr, QosListen (keeps SET_DATA), QosLookup (XNQOS from the SDK allocator `XNetQosServiceLookup`, the host's data in a second 32-byte block - **a small leak per lookup**, event through the SDK's `WSASetEvent`).

**XSession** (same file, in the XMsgStartIORequest app=FB intercept): Create HOST - sessionID `0x80...` random non-zero, hostAddress = own XNADDR, key, nonce random non-zero, publish; Create CLIENT - info from the search; Join/Leave - count filled slots; **Leave (0x0013) -> success** through `XMsgCompleteIORequest` (the SDK has no handler); Delete -> unpublish; Search/SearchEx in join -> request to the directory, write `XSESSION_SEARCHRESULT`. The host user's contexts/properties are collected from XGIUserSetContextEx/PropertyEx.

**Settings** (`gbmp.*`): `net_mode` off|host|join, `join` IP[:dir_port], `bind_ip`, `public_ip`, `port` (1000, the real VDP port; the game sees 1000), `dir_port` (3100); both ports + 10*instance.

**SDK changes** (`sdk_changes\`, README in each folder):
- 0001 - WSAWaitForMultipleEvents: `fWaitAll` was passed as an NT WAIT_TYPE (WaitAll/WaitAny inverted). Fixed; these calls were not traced in this scenario - runtime effect not checked.
- 0002 - socket address hooks (bind/send/receive/getsockname), including the sender address of an asynchronous WSARecvFrom.

### Notes / not checked
- "Ranked Match" lobby (flags 0x3F, with ARBITRATION): `XSessionArbitrationRegister` and the match start were not checked yet (ready/Start, entering the game, host migration).
- The client session's nonce (`0x0000000006700004`) is the value the game passed itself (non-zero, so not overwritten). The host's nonce is random.
- `Unimplemented XLIVEBASE message 0x0005800E` (per xenia - XUserMuteListQuery) once on each instance; the game continued.
- Not checked: a real network (bind 0.0.0.0, another PC, firewall), more than two players, net_mode=off after patch 0002.

---
## 5.3. A match on one PC - **a campaign completed, leaving and rejoining work** (2026-11-24)

### Running (run15)
As in 5.2: instance 0 `--gbmp.net_mode=host`, instance 1 `--gbmp.net_mode=join --gbmp.join=127.0.0.1:3100`, both `--kernel.headless=true --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1`. Window screenshots every 15 s (`tools\snap_loop.ps1`, `reports\run\run15_snaps\`, 130 files).

### Result (per the user and the logs / screenshots)
- The user completed one campaign (Player Match, unranked); "everything is fine". The client disconnected and rejoined successfully.
- Screenshots:
  - `run15_match_host.png` / `run15_match_client.png` (16:55:41): both on the same map (library), **the same round timer 3:34**; the client sees the host with the "GBPlayer1" tag. Each has their own money ($639 / $3396).
  - `run15_roundover_client.png` (16:58:39): "ROUND OVER!" with 1st/2nd places.
  - `run15_after_rejoin_client.png` / `_host.png` (17:04:34): after rejoining, the client is in the match again (another map, beam firing, objective markers).
- Synchronization (both see each other, movement, firing, ghosts, traps, score) confirmed by the user. From the screenshots I see: a shared timer, the second player visible, combat. Ghosts and traps were not checked separately in the screenshots.

### XSession (Player Match, flags 0x2F - no ARBITRATION)
| | Host | Client |
|---|---|---|
| Create | 2 (HOST) | 4 (CLIENT, info = the host's session) |
| Join | 3 (Local 1, Remote 2: the client's join and rejoin) | 4 |
| Start (0x0014) | 2 (16:53:59, ...) | 4 |
| End (0x0015) | 2 (17:08:13) | 2 |
| Modify (0x0018) | 2 (17:08:07) | 2 |
| Leave (0x0013, our handler) | 1 (16:59:11: the client left, slots 2->1) | 1 (17:08:33) |
| Delete (0x0011) | 2 (unpublished 17:08:34) | 4 |
| XUserReadStats (0x0021) | 4 | - |
- **XSessionArbitrationRegister, XSessionWriteStats, XSessionFlushStats were not called** (Player Match). Ranked (0x3F, with arbitration) was not checked in 5.3.
- Rejoin: client 16:59:13 `XSessionCreate CLIENT` -> host 16:59:15 `XSessionJoinRemote`, slots 1->2 -> client 16:59:18 `XSessionStart`.
- `Unimplemented XLIVEBASE message 0x0005800E` remains (per xenia: XUserMuteListQuery): once on the host, twice on the client; no consequences.

### Net-Z traffic (VDP, guest port 1000), from `gbmp-net: traffic/s` (SDK patch 0003)
| Window | Host -> client | Client -> host | Gaps in the incoming stream |
|---|---|---|---|
| Gameplay 16:55:00-16:58:33 (214 s) | 27.6 pkt/s, 2135 B/s (peak 37 pkt, 3872 B/s) | 27.4 pkt/s, 1111 B/s (peak 39 pkt, 2768 B/s) | max 400 ms (host), 369 ms (client); seconds with a gap >200 ms: 6 / 4 of 214 |
| Whole session (911 s, incl. lobby/loading/results) | avg 23 pkt/s, 1826 B/s | avg 23 pkt/s, 1202 B/s | max 1166 / 1600 ms |
- Typical interval of incoming packets in play ~100 ms (~10 Hz per stream + acknowledgements -> ~27 packets/s).
- Gaps of 0.5-1.6 s fall on transitions: start/loading (16:53-16:54), the "ROUND OVER!" screen (from 16:58:34 traffic drops to 2-3 packets/s of 15-30 B), leave/rejoin (16:59), 17:02 (not marked by a screenshot), exit (17:08). Not losses.
- **Losses: 0.** Totals match byte for byte: host out 21180 pkt / 1 664 929 B = client in 21180 / 1 664 929; client out 21059 / 1 097 849 = host in 21059 / 1 097 849 (loopback).
- Net-Z errors: the log has not a single message of category `title` (the game's debug output): in the release build Net-Z apparently writes no diagnostics. No error / disconnect messages from the game; no crashes.
- CRPC/DOEntity are not separated: they are the content of the same Net-Z VDP packets. No parsing inside packets was done.

### WSAWaitForMultipleEvents (patch 0001)
- Host: ~197 000 calls (trace: the first 40, then every 1000th and all >=1 s). Pattern: 8 events, `wait_all=0`, `timeout=10`, results `0x102` (timeout), `0`, `1` (event index), plus 1 event with timeout=0.
- Index 1 with `wait_all=0` is possible only with WaitAny, so fix 0001 is actually in use. Before it, this call would have worked as WaitAll over 8 events.
- Longest wait 59 ms, no waits >=1 s. No hangs when leaving the match / lobby; both processes ran to the end.

### Changes in 5.3
- SDK patch **0003** (`sdk_changes\0003-socket-traffic-hook`): datagram size hook for statistics.
- `gbmp_transport.cpp`: counters and a per-second traffic log, the largest incoming gap, "traffic stopped".
- `gbmp_nettrace.inc`: WSAWaitForMultipleEvents trace with the wait duration.
- `tools\snap_loop.ps1`: periodic screenshots of the instances' windows.

### Not checked
- Ranked Match (XSession arbitration, WriteStats/FlushStats).
- Host migration (the host leaving mid-match).
- A real network / two PCs, latency and losses (none on loopback), more than two players.

---
## 5.3b. Ranked Match crash (2026-11-24): cause - an unfilled XSessionArbitrationRegister result; **fixed, Ranked works** (Most Wanted statistics are not saved, see below)

### Where and when (from the existing crash, run15)
After the Player Match campaign the user started Ranked in the same instances (run15). No need to reproduce: `reports\run\run15_i1.log` has a crash report.
- **Who:** the client (instance 1, GBPlayer2). The host did not crash (see below why).
- **Stage:** Ranked lobby, arbitration registration before the match start: 100 ms after `XSessionArbitrationRegister`.
- **Exception:** `ACCESS_VIOLATION`, `unhandled title read of 0x0006000D`, thread `XThread388C (F8000268)`, entry `0x8252C770`, 18:08:55.638.
- **Guest stack** (symbolized with `tools\crash_sym.py` via gbmp.map): `sub_825E24A0+0x20a` <- `sub_82554B38` <- `sub_82530D58` <- `sub_824EA950` <- `sub_824EAE28` <- `sub_824EB338` <- `sub_8252EBD8` <- `sub_8252ED38` <- `sub_8252ABA8` <- `sub_8252C770` (thread entry) <- `sub_829B05F8`. The exact guest PC inside `sub_825E24A0` was not recovered (no PDB with lines, only the map); the cause was established from the data, see below.
- **Host registers:** `rax = 0x6000D` (read address), `rdx = 0x403F7888` = registration overlapped + 4, `rbx/r12/r13/r15 = 0x825E24A8/0x825E253C/0x825E2578/0x825E2528` (guest addresses inside `sub_825E24A0`).

### Last calls before the crash (client)
1. 18:08:21 `XSessionJoinLocal` (0009000047420002), `XSessionJoinRemote` (0009000047420001), `XamUserCheckPrivilege(0, 252)` x3, `XGIUserSetContextEx(0, 0x8001, 2)`, `XamUserReadProfileSettings(title=FFFE07D1, ids 1004000C/D/E, overlapped)` -> ok, `XLIVEBASE 0x5800E` -> not implemented (X_E_FAIL).
2. 18:08:23 Net-Z traffic stops ("traffic stopped").
3. 18:08:55.537 **`XSessionArbitrationRegister`** (0x000B001A): `session=30085010, flags=0, nonce=7C88AE2987B02852, duration=0x12C (300 s), results_size=0xE08, results_ptr=4036CB38`. SDK: `return X_E_SUCCESS` without writing the result (`src/xam/app/xgi_app.cpp`, case 0x000B001A).
4. 18:08:55.569 overlapped completed; 18:08:55.638 crash.

### Cause (proof from the data)
- The results buffer `4036CB38` after the "successful" registration contains garbage: `0B080001 00060001 00000001 ...`.
- The game reads it as `XSESSION_REGISTRATION_RESULTS { count; registrants_ptr }` (layout per xenia-netplay `xnet.h:529-541`): `count = 0x0B080001`, `registrants_ptr = 0x00060001`.
- The field `XSESSION_REGISTRANT.num_users` is at offset +0xC: `0x00060001 + 0xC = 0x0006000D` - **exactly the crash address**.
- The host did the same registration (`XSessionArbitrationRegister(30049010, 0, 7C88AE2987B02852, 0x12C, 0xE08, 40421008)`), but the first word in its buffer happened to be `00000000` (0 registrants), so it did not crash. The same defect, different garbage.
- Other suspects from the list are not involved: the `__builtin_trap` in the 0x82914D98 switch did not fire (that would be a different exception); WriteStats/FlushStats were not called before the crash; XUserReadStats was called only by the host earlier, without consequences; QoS on entering Ranked worked (`XNetQosRelease` before Join). No REX_STUB calls returning garbage before the crash in the trace (`XNetXnAddrToMachineId`, an SDK stub, was not traced; see below).

### Fix (in project code, `work\gbmp\src\gbmp_xnet.inc`)
- Tracking session members: `XSessionCreate` resets the list, `XSessionJoin` adds (local -> own XUID, remote -> XUID from the array), `XSessionLeave` removes.
- `XSessionArbitrationRegister`: before calling the SDK, the game's buffer gets `XSESSION_REGISTRATION_RESULTS { n, ptr }` + `n` x `XSESSION_REGISTRANT { machine_id, trustworthiness=1, num_users=1, users_ptr }` + the XUID arrays, all inside the game's buffer (size checked; if too small, count=0). One machine per XUID, machine_id = `0xFA000000_<low 32 bits of the XUID>`, ordered by machine_id: the same list on every console (as from the server in xenia's `XSession::RegisterArbitration`, only without a server).
- `XNetXnAddrToMachineId` (SDK stub: "returns 1, writes no ID"): in net mode returns the same machine_id from the XUID embedded in our XNADDR (abOnline+8), otherwise 1 as the SDK.

### Why not checked
On build CMake reran codegen (the SDK had been reinstalled in 5.3), and running `rexglue-sdk\out\install\win-amd64\bin\rexglue.exe` **was blocked by Windows policy**: "was blocked by your organization's Device Guard policy".
- Log `Microsoft-Windows-CodeIntegrity/Operational`: events 3033/3077 for `rexglue.exe` at 19:52:26; blocks of other programs (Adobe Substance 3D Painter) at 19:21; the earliest 3077 event in the last 2000 records - 18:46:23.
- `Get-MpComputerStatus`: `SmartAppControlState = On`; `HKLM\...\CI\Policy VerifiedAndReputablePolicyState = 1`; DeviceGuard `UsermodeCodeIntegrityPolicyEnforcementStatus = 2` (enforced).
- So **Smart App Control** is on: it blocks unsigned binaries without reputation. New builds (`rexglue.exe`, a rebuilt `gbmp.exe`, SDK DLLs) fall under it. I did not bypass or disable the system protection without the user's decision.
- State: the fix is written, not built and not checked; Most Wanted ghosts in Ranked not checked.

### 5.3b, continued: check after Smart App Control was turned off

**Run run16: a crash again (my mistake in the fix).** Both instances crashed in the same place (`gbmp.exe+0x213944a`, `sub_825E24A0`), reading `0x0800000D` (host) and `0x0A86B35A` (client).
- Cause - wrong offsets in my handler: the size was read from +24 and the pointer from +28, while the layout (SDK `xgi_app.cpp` case 0x001A, xenia `XGI_SESSION_ARBITRATION`) is `obj +0, flags +4, nonce +8, duration +16, results_size +20, results_ptr +24`.
- In the log: `arbitration results not written ... (1077318360 bytes ...)`. The "buffer too small" branch then **wrote 8 zero bytes to someone else's address** (`0x40368044` / `0x838E0000`).
- Fixed: correct offsets; with suspicious arguments (size > 1 MB, unreadable buffer, not enough room) nothing is written.
- The member list is now kept separately per `session_ptr`. In run16 the host called `XSessionLeave` before the registration and the shared list lost one XUID (1 registrant on the host instead of 2). A detailed log was added for Join/Leave.

**Run run17: Ranked Match works.**
- No crashes. The user completed a Ranked campaign; **the Most Wanted ghost (the book, the first one) appeared and was captured**.
- The arbitration registration is identical on both sides:
  - host: `XSessionArbitrationRegister(session 30048010, results 403692D8, size 3592) -> 2 registrants: [FA00000047420001 xuid 0009000047420001] [FA00000047420002 xuid 0009000047420002]`
  - client: `(session 3007E010, results 40353F38, size 3592) -> 2 registrants`, the same list in the same order.
- Screenshots: `reports\run\run17_snaps\` (not in the repository; key frames not selected).

### New problem: the Most Wanted capture is not saved in the statistics
User: after the match, the first Most Wanted is not marked as captured in the statistics.

Facts from the run17 logs (host and client):
- **The game called neither `XSessionWriteStats` (0x0025) nor `XSessionFlushStats` (0x0026).** No other write channel either: the other XMsg are only 0x7001A/0x7001B, 0x21012, 0x58009, 0x5800E; no profile settings write after the match.
- `XUserReadStats` (0x0021): host 10 times, client 6. Requests: view 1, 15 columns (`0D 0C 07 08 09 0B 0A 12 13 11 15 16 14 05 06`) or 1 column `0F`; the players' XUIDs. SDK: `return X_E_SUCCESS` **without filling the result** (`xgi_app.cpp` case 0x000B0021). The results buffer comes back zeroed -> the game sees "0 views".
- Inference (not checked in the game code): statistics (including the Most Wanted mask, see HANDOFF: `captured | captured2 << 18`) are stored as Live stats. The game does not get the current values and does not write new ones. Why no write happens (previous values not loaded, a condition for a ranked session, or something else) was not established from the logs.

### Plan (5.3c, not implemented)
- A local Live stats store in the project: a file per XUID in `app.user_root`.
- `XUserReadStats` -> fill `XUSER_STATS_READ_RESULTS` (views -> rows per XUID -> columns with XUSER_DATA) from the store, zeros for missing ones.
- `XSessionWriteStats` / `XSessionFlushStats` -> save into the store for the local XUID.
- First check whether the game starts calling WriteStats when ReadStats returns a valid (zero) structure. Layouts per xenia-netplay.

---
## 5.3c. LIVE statistics: Most Wanted, career cash, ranks (2026-11-24)

### (a) Title profile settings 63E83FFF/FE/FD
- Comparison before/after a Ranked match with a Most Wanted capture (run17, and again run18 with reference copies before the match): on host and client **all three files are unchanged byte for byte** (mtime 15:38:57 = seeding), no profile settings write in the logs.
- Conclusion: Most Wanted progress, money etc. are stored **not in the profile but in the Xbox LIVE statistics** (XUserReadStats / XSessionWriteStats).

### What there was
- SDK: `XUserReadStats` (0x0021) - success without filling the result; `XSessionWriteStats` (0x0025) / `FlushStats` (0x0026) - success, nothing saved.
- With an empty read the game **did not call WriteStats at all** (run17: 0 calls).

### (b) XUserReadStats
- A full structure is returned (layouts per xenia-netplay `xnet.h`): `X_USER_STATS_READ_RESULTS {num_views, views}` -> `X_USER_STATS_VIEW {view_id, total_rows, num_rows, rows}` -> `X_USER_STATS_ROW` (0x30: xuid, rank, i64Rating, gamertag[16], num_columns, columns) -> `X_USER_STATS_COLUMN` (0x18: id, XUSER_DATA@+8). The buffer is zeroed, allocation aligned to 8.
- One row per requested XUID; rank = row number (non-zero); i64Rating = the stored column 0xFFFE; gamertag - own; requested columns from the store, otherwise INT64 0.
- **Result (run18): the game started calling `XSessionWriteStats` and `FlushStats`** at the end of the match. Each console writes for both participants (by XUID); the request layout is 24 bytes (as xenia: `{obj, pad, u64 xuid@+8, num_views@+16, views@+20}`), not 20 (as the SDK).

### (c) Store and schema
- The first version (run18) stored values by property ID (`0x2000xxxx & 0xFFFF`), while reads go by column ID -> the game got other values, totals were computed wrong (the book "with the other player", career cash 0, jobs).
- **The game's statistics schema** - the XDBF `XVC2` section in the XEX resources (`tools\spa_stats.py`, dump `reports\spa_stats_views.txt`): 14 views; each field has `property_id -> attribute_id` and an aggregation. The mapping is NOT the identity (view 1: a1<-p04, a2<-p01, a3<-p05, a4<-p06, aN<-p(N+2), a2E<-p7C, a37<-p38 ...). **All columns aggregate as LAST** - the game computes totals itself (read -> add -> write), so "last value" is correct.
- Fix: the schema is read at startup from `<title.game_root>\default.xex`; writes go by (view, attribute); the service column 0xFFFE -> the row's i64Rating. Properties outside the schema (view 0xFFFF0000: `1000800A/B`, TrueSkill) are skipped with a log line.
- Files: `<app.user_root>\gbmp_stats2\<XUID>.txt` (lines `view attr XUSER_DATA`). The first version (`gbmp_stats\`) is no longer used (data with wrong totals).

### (d) Check (run19 - 2 matches, run20 - restart)
- Career cash (view 1, attribute 6 <- property `0x20000008`):
  | | after match 1 | gained in match 2 | total |
  |---|---|---|---|
  | P1 | 19 765 | +60 890 | 80 655 |
  | P2 | 20 062 | +4 500 | 24 562 |
  The gain equals the match rating written to the leaderboard views (23/25 and 8/9) - the game read the previous values and added to them.
- Mask (view 1, attribute 3 <- property `0x20000005`): P1 `0x200000` -> `0x601080` (the old bit kept, new ones added) - looks like the Most Wanted mask; the mapping of bits to ghosts was not checked in code. User: the ghost was shown.
- **After a restart (run20) the statistics are kept**: the user sees $80 655 and $24 562. The user did not separately confirm the Most Wanted display after the restart (the mask value in the store file is the same, `0x601080`).
- "Next rank": P1 27 345, P2 83 438 - in both cases a $108 000 threshold. Rank table in the XEX (`0x82ABF364`, 28-byte records): rank 1 - $0, 2 - $108 000, 3 - $216 000, 4 - $324 000, 5 - $468 000, 6 - $612 000, 7 - $756 000, 8 - $900 000; the third field of the record changes at ranks 4 and 7 (presumably the suit / uniform - not checked in code). Both players are at rank 1 (< $108 000), so rank and suit do not change - expected behaviour.

### Limitations / not checked
- Each console keeps both players' statistics locally (both write the same values). On two PCs client and host will hold copies; the stores are not synchronized between PCs.
- The TrueSkill view 0xFFFF0000 (`1000800A/B`) is not saved (not in XVC2).
- The mapping of mask bits to specific ghosts was not analyzed.

## 5.4. Peers on PCs with several networks (2026-11-28)

### Problem (network test with friends, 4 players over Radmin VPN)
- First attempt: two players did not see each other (lobby and match: the last slot stayed "Recruiting..."), the
  other two saw everyone. One of the two (PlayerA) has a home LAN and Radmin; its `public_ip` was picked
  automatically (first non-loopback IPv4) = the LAN address 192.168.1.29, which went into its XNADDR.
- A peer is learned either directly (its query / hello: the packet's source address, always reachable) or
  from the XNADDR the game relays through the host (the address the peer put there itself). The host
  (PlayerC) had PlayerA's real Radmin address; PlayerB got PlayerA's XNADDR (LAN address, unreachable over Radmin)
  and its hello was lost; PlayerA never got PlayerB's address, so neither side could start. The owner saw PlayerA
  only because both are on the same LAN.
- Second attempt worked by luck of order (PlayerA joined the host directly, the next player received a packet
  from PlayerA first). New XUIDs and the Radmin "Private" profile were not the cause.
- PlayerB crashed in the first attempt (null read at guest 0x4 in sub_82290188, a network apply of a physics
  object, called through the Net-Z update path sub_82619F10); probably a consequence of the split view of
  the session, not proven.

### Fix (`work/gbmp/src/gbmp_transport.cpp`)
- Hello is answered (`GBMA`); the answer's source address confirms the peer. A peer known only from an
  XNADDR is "unconfirmed" and probed: hello again every 0.7 s at its address and its other addresses; after
  2 tries the confirmed peers are asked (`GBMW`) where they reach it, and they answer (`GBMI`) with that
  address first plus the peer's other addresses; up to 12 tries.
- Queries, hellos and answers carry the sender's own address list (all adapters); older builds ignore the
  tail and the new messages.
- After a confirmation the address is kept for 3 s (several answers to one probe do not move the peer back
  and forth). Incoming game packets are also matched against a peer's other known addresses (when only one
  peer has that address): a peer may send from another adapter than the one we send to.
- Launcher: Network tab, "Network for the game" (Automatic or an adapter by name; at Play its current IPv4
  is passed as `gbmp.public_ip`; Automatic passes nothing, so a hand-set `public_ip` in gbmp.toml stays).

### Check (three copies on one PC, native renderer)
- HostA hosts; BadB (`public_ip=192.0.2.1`) and BadC (`public_ip=192.0.2.2`), both unreachable, join in that
  order. BadC: "does not answer ... asked 1 peers" -> HostA "reaches it at 26.0.0.1 ..." -> "now at
  26.0.0.1:1010" in 2 s; all three see each other in the lobby, the match starts (arbitration of 3) and
  plays with no packets from unknown senders (max gap 36-47 ms) (reports/run/addr3c_i*.log).
- Not checked: two PCs on different networks; the launcher combo was not looked at (built only). All
  players need this build.

## Ping to the other players (2026-11-30)

The title shows no round trip: the Spark session list's "Ping Time" comes from QoS, which
`gbmp_xnet.inc` synthesizes (20 / 25 ms), and Net-Z's PRUDP measures its own round trip only for
retransmits. So the transport measures it: once a second, to every peer with VDP traffic in the
last 10 s, `GBMp` (own XNADDR, u64 sender time in us, gamertag) goes to the peer's directory port;
the peer answers `GBMo` with the same time and its gamertag (older builds ignore both: "-- ms").
Smoothed (0.75 / 0.25), `gbmp::net::PeerPings()`. The native renderer draws one row per peer under
the FPS counter (gamertag, ms; green < 80, yellow < 150, red); the F8 menu's "Ping" check box (under
"FPS counter", saved as `ping` in gbmp_graphics.toml; the launcher keeps the key) hides the rows.
