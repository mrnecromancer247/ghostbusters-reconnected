# Ghostbusters X360 MP — network layer (ghost_360_MP_1.xex)

English version of `netcode_findings.md` (step 1 analysis of the v1 image).

Image: ghost_360_MP_1.xex (XEX2, basic compression, unencrypted), base 0x82000000.
Confidence: **confirmed** = read in the disassembler/strings; **inference** = interpretation.

## Layers (confirmed by strings and code references)
| Layer | Where | What |
|---|---|---|
| Game networking (Proton) | `engine/network/network.cpp` (fn 0x821cb360), `net_buffer.cpp` (0x822d2878), `DOEntityDDL.cpp` (0x821cd8e0), `DOGameRulesDDL.cpp` (0x822b9b10), `DOTalkerDDL.cpp` | NetZ object creation ("Error Creating NetZ Duplicated Object"), qBuffer, DDL schemas |
| Net-Z, replication | `DuplicatedObject.cpp` (0x82319ae0, 0x8231ab90, 0x8231b1f8), ObjDupProtocol (0x82327ac8..0x82327cf0), `BandwidthCounter.cpp` (0x82369888) | master/duplica, datasets |
| UPDATE receive | fn 0x8232e0b0 | reads handle (u32) and dataset number (u8), logs "UPDATE message for object %x (%s), dataset %d (%s)", passes to 0x8231d000 |
| Xbox LIVE sessions | NetZXSessionManager.cpp (0x8239e648..), HostSession 0x823a5b10, Search 0x823a6148.., Join 0x823a6aa8.., StartGame 0x823a77b0.., EndGame 0x823a8138, HostMigration 0x823a8760/0x823a8898, DeleteSession 0x823a8a90.. | step state machine (Step*) for create, search, join, start, migration |

## Data model (confirmed by DDL in .data 0x7f3000–0x816000)
- `DOEntity`: handle:int32, dynamic:bool, owner:int32, `reliable: ReliableBuffer{qBuffer}`, `unreliable: UnreliableBuffer{qBuffer}`, entityType.
- Net-Z dataset attributes: `station_filter`, `update_perf_counter`, `basic_update_protocol`, `unreliable`, `upon_request_filter`; the list of allowed attributes also has `extrapolation_filter` (string 0x827f3fa8), but its use in DOEntity was not found.
- qBuffer size is limited to 16 bits ("The size of a qBuffer exceeds 16 bits", referenced from 0x8234f570).
- The qBuffer contents are defined by the game itself; there is no schema at the Net-Z level.

## Game RPCs (confirmed by counting)
- X360 MP: **214** `*_CRPC_*` names; PC build: 39; 3 names in common. So **211 network RPCs exist only in X360 MP** (list: crpc_mp_only.txt).
- Examples: `CCharacter_CRPC_netStopFiring`, `net_dieNow`, `net_authDieNow`, `netSetStretchRemaining`, `netStartAttachedEffect`, `CActorBase_CRPC_netWarpTo`, `netEnableProxy`, `netKillMe`, `CActor_CRPC_netSpawn`, `CBiped_CRPC_netStartBeingPossessed`, `CMinionGenerator_CRPC_dieNowAuthoritative`.
- The PC exe (Steam, Epic and 2009) keeps: `PositionData`, `OrientData`, `movementRequestNet`, `modelNetData` (2–3 times each) and 23 "Increase RPC data size" checks.

## Inference (not verified in code)
- Original: replicated actor fields (position, orientation, model) + a large per-class RPC set for events (death, firing, effects, spawn, migration). There are master and proxy notions (`netEnableProxy`, `dieNowAuthoritative`).
- gbforge uses its own UDP and "relaying of native calls" instead of Net-Z. But the 211 network handlers are missing from the PC code, so some events (firing, death, ghost effects) have to be emulated and behavior diverges from the console.

## Not established
Send rate of unreliable buffers; format (quantization) of PositionData/OrientData; whether the game uses extrapolation; serialization of `StatsUpdate`/`StationDataUpdate`; job/gameState enum values.

## Addendum: transport, scheduler, bundling
Confirmed in the disassembler (addresses in the MP_1 image):
- Net-Z scheduler: `Scheduler::Dispatch` (fn 0x82327438). If more than a threshold passes between two calls (global 0x827F37B4, value **1000**), it logs "A long delay has been observed between two calls to Scheduler::Dispatch (N ms)". So Net-Z is designed as a regularly called handler with a 1 s threshold, not "once per frame waiting for the frame".
- UDP transport (fn 0x8236C5C8) creates two objects: a thread named "Transport Thread" and a scheduler job "UDPTransport::TransportJob". Counters "UDP Incoming Queue Size" / "UDP Outgoing Queue Size" exist. **Inference (not verified):** socket receive/send runs in a separate thread and queue processing in a scheduler job. gbforge, in contrast, reads the socket from the game frame.
- Bundling: `BundlingPolicy.cpp` (fn 0x82357698). The constructor stores **0x32 (50)** at field +0x38; the field is read in fn 0x823575A0. Unit not confirmed (looks like a bundling interval in ms).
- Protocol messages: UPDATE, RMC_CALL/RMC_RESPONSE, ACTION, FETCH, DELETE, EOS, MESSAGE_BUNDLE, CALL_OUTCOME; PRUDP transport (packet types SYN, CONNECT, DATA, ROUTE, DISCONNECT, PING, USER, RAW), RC4, zlib; counters "reliable packets rexmit", "unreliable packets xmit".
- Property names (`PositionData`, `hitPoints`, `CCharacter_CRPC_*`) have no direct code references; property tables are indirect, so the PositionData/OrientData format was not obtained this way.

## Addendum 2: replicated variables (PC exe, Steam, x64, has RTTI)
Confirmed in the disassembler and RTTI:
- The PC build keeps network variable classes with value history (`CNetVar_*` + `C*_NetHistory`, base `CNetworkHistory`) for: `CActorBase`: pos, orient; `CCharacter`: PositionData, OrientData, iAimDir, modelNetData, movementRequestNet; `CGhostbuster`: aimHeading, aimPitch, hackMultiplayerProtonBeamPos, iWrangleSpringForce, wrangleStruggleAngle, wrangleStrugglePct; `CHuman`: gunPoiseAimedPct; `CGhost`: trappedStatePacket; `CPhysicsObject`/`CCarEffects`: MovementData.
- `PositionData` (CCharacter+0xCC78, size 0x18 = 24 bytes): three position floats (copied from actor +0x54..+0x5C) and three velocity floats (virtual call, slot +0x1C8). Function 0x84600 (PC, RVA).
- `OrientData` (CCharacter+0xCD10, size 0x18): three floats from the actor (+0xA4..+0xAC) and three floats from a second call (apparently angular velocity). Function 0x84670 (PC, RVA).
- `modelNetData` — 0xA8 bytes (CCharacter+0xC914). Sizes taken from property registration (fn 0x6D820).
- Each variable has a ring history of values (`CNetworkHistory`, allocates count×0x600 bytes). This confirms the scheme: store samples and interpolate on the receiving side.
- Inference (not verified): the original replicates position together with velocity, so the receiver can extrapolate movement. gbforge, judging by its strings, "pulls" the copy toward the host with a fixed factor of 1/30 per frame.
- Not found: sample write rate and wire format (quantization). The samples themselves are unquantized float32.
- Caution: these variable names are absent from gbforge's strings, which proves nothing (it may work by addresses).

## DOEntityDDL (fn 0x821cd8e0), fully analyzed
- A DOEntity in Net-Z consists of THREE datasets with one member each: 1 = `EntityType` (`entityType`), 2 = `ReliableBuffer` (`reliable`), 3 = `UnreliableBuffer` (`unreliable`). Strings at 0x8212d230/23c/24c/2ac/2b8/2c4. No typed position, rotation or aim fields at the Net-Z level.
- All game state is packed by the game into two opaque qBuffers (16-bit size limit): reliable (RPCs and events) and unreliable (positions and other continuously updated state).
- Hence the console data model (a buffer of samples parsed by the receiver) matches the idea of `CNetworkHistory` on PC. The difference is probably not the model but how often and over which transport the buffer is sent (Net-Z Scheduler + BundlingPolicy), and the RPC layer.
- Status: dataset structure (confident); unreliable buffer send rate and content parsing not found (hypothesis: bundling interval 50, unit unknown).

---
## Addendum: Title Update 2 (ghost_360_MP.xex v1 → v2)

`ghost_360_MP.xexp` applied to ghost_360_MP.xex (all 57 patch blocks passed SHA1, keys/digest matched). Script: `applyxexp.py`.

| | v1 (disc) | v2 (after TU2) |
|---|---|---|
| Image | 0x2778000 | 0x29b0000 |
| .text | 6.7 MB | 8.9 MB (+30%) |
| Source tree | c:\p4vug\proton\... | d:\ghost_mp\... (rebuild) |

Network changes:
- CRPC set and DO classes are **identical** (214 / 15). TU2 did not change the game replication protocol.
- The Net-Z library was rebuilt newer (Quazal 1998-2009): adds XNATTraversalEngine / NATEcho, BandwidthCounter, SessionClock, "packet loss!" / "time discontinuity" detection, PRUDPEndPoint.
- Consequence: the Net-Z/BundlingPolicy analysis of v1 holds at the game level, but transport and timings must be checked on v2. Use v2 for the reconstruction.
- default.xexp not applied: the original default.xex is missing (digest 5b70f406…).
- STFS layout fixed: after the first group there is a level 1 table (page 171), L0 tables at 0,172,343,…; the old extraction broke at block 170.
