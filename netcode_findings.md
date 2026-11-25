# Ghostbusters X360 MP - network layer (ghost_360_MP_1.xex)

Image: ghost_360_MP_1.xex (XEX2, basic compression, not encrypted), base 0x82000000.
Confidence: **confirmed** = read in the disassembler / strings; **inference** = interpretation.

## Layers (confirmed by strings and references from code)
| Layer | Where | What |
|---|---|---|
| Game networking (Proton) | `engine/network/network.cpp` (fn 0x821cb360), `net_buffer.cpp` (0x822d2878), `DOEntityDDL.cpp` (0x821cd8e0), `DOGameRulesDDL.cpp` (0x822b9b10), `DOTalkerDDL.cpp` | Creating the NetZ object ("Error Creating NetZ Duplicated Object"), the qBuffer buffer, DDL schemas |
| Net-Z, replication | `DuplicatedObject.cpp` (0x82319ae0, 0x8231ab90, 0x8231b1f8), ObjDupProtocol (0x82327ac8..0x82327cf0), `BandwidthCounter.cpp` (0x82369888) | master / duplica, datasets |
| Receiving UPDATE | fn 0x8232e0b0 | reads the handle (u32) and dataset number (u8), logs "UPDATE message for object %x (%s), dataset %d (%s)", passes on to 0x8231d000 |
| Xbox Live sessions | NetZXSessionManager.cpp (0x8239e648..), HostSession 0x823a5b10, Search 0x823a6148.., Join 0x823a6aa8.., StartGame 0x823a77b0.., EndGame 0x823a8138, HostMigration 0x823a8760/0x823a8898, DeleteSession 0x823a8a90.. | step state machines (Step*) for create, search, join, start, migration |

## Data model (confirmed from the DDL in .data 0x7f3000-0x816000)
- `DOEntity`: handle:int32, dynamic:bool, owner:int32, `reliable: ReliableBuffer{qBuffer}`, `unreliable: UnreliableBuffer{qBuffer}`, entityType.
- Net-Z dataset attributes: `station_filter`, `update_perf_counter`, `basic_update_protocol`, `unreliable`, `upon_request_filter`; the list of valid attributes also has `extrapolation_filter` (string 0x827f3fa8), but no use by the game in DOEntity was found.
- The qBuffer size is limited to 16 bits ("The size of a qBuffer exceeds 16 bits", referenced from 0x8234f570).
- The content of a qBuffer is defined by the game itself; there is no schema at the Net-Z level.

## Game RPCs (confirmed by counting)
- In X360 MP: **214** `*_CRPC_*` names; in the PC build: 39; 3 names in common. So **211 network RPCs exist only in X360 MP** (list: crpc_mp_only.txt).
- Examples: `CCharacter_CRPC_netStopFiring`, `net_dieNow`, `net_authDieNow`, `netSetStretchRemaining`, `netStartAttachedEffect`, `CActorBase_CRPC_netWarpTo`, `netEnableProxy`, `netKillMe`, `CActor_CRPC_netSpawn`, `CBiped_CRPC_netStartBeingPossessed`, `CMinionGenerator_CRPC_dieNowAuthoritative`.
- The PC exe (Steam, Epic and 2009) keeps: `PositionData`, `OrientData`, `movementRequestNet`, `modelNetData` (2-3 times each) and 23 "Increase RPC data size" checks.

## Inference (not checked in code)
- The original: replicated actor fields (position, orientation, model) + a large set of per-class RPCs for events (death, firing, effects, spawn, migration). It has master and proxy notions (`netEnableProxy`, `dieNowAuthoritative`).
- gbforge uses its own UDP and "relaying of native calls" instead of Net-Z. But the 211 network handlers are missing from the PC code, so some events (firing, death, ghost effects) have to be emulated, and the behaviour differs from the console.

## Not found out
Send rate of the unreliable buffers; format (quantization) of PositionData/OrientData; whether the game uses extrapolation; serialization of `StatsUpdate`/`StationDataUpdate`; values of the job / gameState enums.

## Addendum: transport, scheduler, bundling
Confirmed in the disassembler (addresses in the MP_1 image):
- Net-Z scheduler: `Scheduler::Dispatch` (fn 0x82327438). If more than a threshold passes between two calls (global 0x827F37B4, value **1000**), it logs "A long delay has been observed between two calls to Scheduler::Dispatch (N ms)". So Net-Z is meant as a regularly called handler with a 1 s threshold, not "once per frame waiting for the frame".
- The UDP transport (fn 0x8236C5C8) creates two objects at once: a thread named "Transport Thread" and a scheduler job "UDPTransport::TransportJob". There are counters "UDP Incoming Queue Size" / "UDP Outgoing Queue Size". **Inference (not checked):** socket receive and send run on a separate thread, the queues are processed in a scheduler job. gbforge, on the contrary, reads the socket from the game frame.
- Bundling: `BundlingPolicy.cpp` (fn 0x82357698). The constructor stores **0x32 (50)** in field +0x38; the field is read by fn 0x823575A0. The unit is not confirmed (looks like a bundling interval in ms).
- Protocol messages: UPDATE, RMC_CALL/RMC_RESPONSE, ACTION, FETCH, DELETE, EOS, MESSAGE_BUNDLE, CALL_OUTCOME; PRUDP transport (packet types SYN, CONNECT, DATA, ROUTE, DISCONNECT, PING, USER, RAW), RC4, zlib; counters "reliable packets rexmit", "unreliable packets xmit".
- Property names (`PositionData`, `hitPoints`, `CCharacter_CRPC_*`) have no direct references from code; the property tables are indirect, so the PositionData/OrientData format was not obtained this way.

## Addendum 2: replicated variables (PC exe, Steam, x64, has RTTI)
Confirmed in the disassembler and RTTI:
- The PC build keeps network variable classes with value history (`CNetVar_*` + `C*_NetHistory`, base `CNetworkHistory`) for: `CActorBase`: pos, orient; `CCharacter`: PositionData, OrientData, iAimDir, modelNetData, movementRequestNet; `CGhostbuster`: aimHeading, aimPitch, hackMultiplayerProtonBeamPos, iWrangleSpringForce, wrangleStruggleAngle, wrangleStrugglePct; `CHuman`: gunPoiseAimedPct; `CGhost`: trappedStatePacket; `CPhysicsObject`/`CCarEffects`: MovementData.
- `PositionData` (CCharacter+0xCC78, size 0x18 = 24 bytes): three position floats (copied from the actor +0x54..+0x5C) and three velocity floats (virtual call, slot +0x1C8). Function 0x84600 (PC, RVA).
- `OrientData` (CCharacter+0xCD10, size 0x18): three floats from the actor (+0xA4..+0xAC) and three floats from a second call (apparently angular velocity). Function 0x84670 (PC, RVA).
- `modelNetData` - 0xA8 bytes (CCharacter+0xC914). These sizes come from the property registration (fn 0x6D820).
- Each variable has a ring history of values (`CNetworkHistory`, allocates count x 0x600 bytes). This confirms the scheme: keep samples and interpolate between them on the receiver.
- Inference (not checked): the original replicates position together with velocity, so the receiver can extrapolate movement. gbforge, judging by its strings, pulls the copy towards the host with a fixed factor of 1/30 per frame.
- Not found: how often samples are recorded and the wire format (quantization). The samples themselves are float32 without quantization.
- Caution: these variable names are not among gbforge's strings, but that proves nothing (it may work by addresses).

## DOEntityDDL (fn 0x821cd8e0), fully analyzed
- A DOEntity in Net-Z consists of THREE datasets with one member each: 1 = `EntityType` (`entityType`), 2 = `ReliableBuffer` (`reliable`), 3 = `UnreliableBuffer` (`unreliable`). Strings at 0x8212d230/23c/24c/2ac/2b8/2c4. There are no typed position, rotation or aim fields at the Net-Z level.
- The whole game state is packed by the game itself into two opaque qBuffers (size limit: 16 bits): reliable (RPCs and events) and unreliable (positions and other state, updated continuously).
- Consequence: the console's data model (a buffer of samples parsed by the receiver) matches the idea of `CNetworkHistory` on PC. The difference is probably not in the model but in how often and over which transport the buffer is sent (Net-Z Scheduler + BundlingPolicy), and in the RPC layer.
- Status: dataset structure (confident); the send rate of the unreliable buffer and the parsing of its content were not found (hypothesis: bundling interval 50, unit unknown).

---
## Addendum: Title Update 2 (ghost_360_MP.xex v1 -> v2)

`ghost_360_MP.xexp` was applied to ghost_360_MP.xex (all 57 patch blocks passed SHA1, keys / digest matched). Script: `applyxexp.py`.

| | v1 (disc) | v2 (after TU2) |
|---|---|---|
| Image | 0x2778000 | 0x29b0000 |
| .text | 6.7 MB | 8.9 MB (+30%) |
| Source tree | c:\p4vug\proton\... | d:\ghost_mp\... (rebuilt) |

What changed in networking:
- The CRPC set and DO classes are **identical** (214 / 15). TU2 did not change the game's replication protocol.
- The Net-Z library was rebuilt with a newer version (Quazal 1998-2009): added XNATTraversalEngine / NATEcho, BandwidthCounter, SessionClock, "packet loss!" / "time discontinuity" detection, PRUDPEndPoint.
- Consequence: the Net-Z / BundlingPolicy analysis of v1 holds at the game level, but transport and timings should be checked in v2. Use v2 for the restoration.
- default.xexp was not applied: the original default.xex is missing (digest 5b70f406...).
- STFS layout fixed: after the first group there is a level-1 table (page 171), L0 tables at 0, 172, 343, ...; the old extraction broke at block 170.
