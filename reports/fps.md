# High frame rate through interpolation

Goal: the game simulation and Net-Z stay at a fixed 30 Hz, exactly as on the console; the screen is
drawn at the monitor's rate (`gbmp.render_fps` 60 / 120 / 144 / 165 / 0 = unlimited, vsync separate),
with the drawn state interpolated between the last two simulation ticks. Net-Z, CRPCs and game logic
are not changed; two players with different `render_fps` must stay in sync.

Work goes in stages, each one reported here, committed, then stop.

---

## Stage 1 - reconnaissance (2026-11-24)

No code of the game build was changed in this stage. Everything below comes from the generated code
(`work/gbmp/generated`), the image (`data/mp_v2.img`) and measurements of running `gbmp.exe`
processes (menu, and a Player Match between two instances on this PC played by the user).

### Tools (tools/fps/)

| tool | what it does |
|---|---|
| `cg.py`, `q.py`, `dis.py`, `ann.py`, `fof.py` | call graph of the generated C++ (direct calls only), callers / callees, comment-disassembly of a function annotated with profiler zones, strings and absolute loads |
| `idx.py`, `find.py`, `fn_strings.py` | xref index of the image (lis+addi), string search (copies of tools/ with local paths) |
| `sampler.py <pid> <map> <s> <hz> [thread]` | stack sampler: suspends threads, scans the host stack for return addresses into gbmp.exe (`gbmp.map`), prints self / inclusive counts and the most common call chains |
| `gmem.py` | guest memory reads (guest address + 0x100000000) |
| `fpsmon.py <pid> <s>` | flips/s from the engine's flip record, vblanks/s, CPU time per thread per flip |
| `zones_scan.py <pid>` | finds the title's own profiler zones (655 named zones) -> `zones.pkl`; list in `reports/fps_zones.txt` |
| `prof.py <pid> <s> <out>` | switches the title's own profiler on for N seconds and saves its event buffer |
| `ana.py`, `tree.py`, `phase.py` | per-zone ms/frame, the zone tree of one frame, which zones run in the simulation vs the render phase |
| `frames.py`, `wbyte.py` | engine dt / frame time values; one-byte guest write (used for the uncapped test) |

**The title's own profiler** is the main finding for later stages: every engine zone
(`CGame_simulate`, `CBaseView_renderScenes`, `rendd3d_waitForFence`, ...) calls `sub_8263AFE8`
with `id | 0x8000` at its begin and `id | 0x4000` at its end when the dword `0x843494D4` is 1.
Events go to a buffer of 800000 x 12 bytes at `0x83A218D0` (count at `0x83A218C8`; 2 in the flag =
buffer full): QPC (50 MHz, the two words swapped), then `thread << 24 | tls << 16 | id | flags`.
A gameplay frame writes ~35000 events, so captures are 0.4-0.5 s. It is switched on from outside
(`prof.py`) without rebuilding, and gives exact per-frame timings of the game's own phases.

### 1. Main loop, pacing, dt

The match runs `CGame::loop` (`sub_823AA9D8`, zone `CGame_loop`) on the guest main thread; the menu
has its own loop (`sub_8247D9B0` chain) ending in the same flip. One iteration of `CGame::loop`
(client, measured, zone tree of one frame):

```
  0.00  32.71 ms CGame_loop
  0.04   3.25 ms   CGameMP_simulate              <- simulation (vcall; CGameMP::simulate sub_823B64F0)
  0.05   3.23 ms     CGame_simulate               sub_823A7370
  0.11   0.06 ms       CGameMP_processNetworkSynchronization   (Net-Z sync, sub_823B6700)
  0.21   1.88 ms       CGame_simStepPrePhysics    (actors, AI, controls, script, presentation)
  2.09   0.07 ms       CGame_simStepPostPhysics   (sound engine)
  2.16   0.14 ms       CGame_simEndFrame          (CParticleFx_process, CTrifecta_process)
  3.29   1.63 ms   CBaseView_createDisplayList    <- render: visibility, camera, addToDisplayList
  4.92   0.04 ms   CPortalSet_processStreamingGeometry
  4.96   0.00 ms   CScorchManager_renderSpecialTexturesAndProcess
  4.96   5.42 ms   CBaseView_renderDisplayList    (shadow + main scene: D3D calls)
 10.38   0.08 ms   CPostProcessFx_render
 10.47   0.11 ms   COverlay_render                (HUD)
 10.58  21.83 ms   engine Flip (rendd3d_APIDLLtoggle)
 10.59   5.35 ms     rendd3d_waitForFence         (previous frame's GPU work)
                     ... ~16 ms waiting for the 2nd vblank ...
 32.41   0.27 ms   CRenderPacket_resetDynamicRenderPackets
```

Calls in the loop body, in order: `sub_823A1FB0` (game state / dialogs), `sub_823A9F50`
(`CGame_processKeys`), simulate (vcall), `sub_823A6280` (create display list), `sub_823A7768`
(streaming), `sub_82437018` (scorch textures), `sub_823A63B8` and `sub_82609F60` (render display
list, post FX, 2D, overlay, brightness and the Flip; both reach `sub_826E4598` -> **Flip
`sub_826F17E0`**, the exact split between them is for stage 2), then `sub_826A8E18`
(`CRenderPacket_resetDynamicRenderPackets`). Addresses of calls are from the generated code; the
order of the phases is from the profiler. Simulation and rendering are separate
calls on the same thread: no render thread, no render command queue (unlike UE3 in Army of Two).

**How 30 FPS is held** - only in the engine Flip `sub_826F17E0` (zone `rendd3d_APIDLLtoggle`):

1. wait for the previous frame's D3D fence (`[0x845DE0D8]`, `sub_8290ACB0`), polling with job help
   (`sub_82700250`) or `Sleep(1 ms)` (`sub_827560A0`);
2. **wait until the vblank counter `[0x845DDE9C]` is at least 2 past the one stored at the last
   flip `[0x845DE0D4]`** (skipped when the byte `[0x845DDDA0]` is non-zero). The counter is
   incremented only by the D3D vblank callback `sub_826EBEE0`; it is read only here;
3. D3D `Swap` `sub_82901C50` (-> `VdSwap`), insert fence `sub_8290AC78`, store frame times.

So the rate is "every second vblank". The SDK raises the vblank interrupt from its `GPU VSync`
thread at the title's refresh rate (60 Hz) when `gpu.vsync` is on, and **every 1 ms when it is
off**. Measured in the menu: vsync on -> 30.00 flips/s, 60 vblanks/s; `--gpu.vsync=false` ->
183 flips/s, 1000 vblanks/s, engine dt ~5 ms. **Today `gpu.vsync=false` runs the whole game,
simulation included, uncapped** - stage 2 has to replace this wait anyway.

**dt** is real time, not a fixed 1/30. `CGame::computeTime` `sub_823A10D8` ->
`CGameBase::computeFrameTime` `sub_826343E8` (zone `CGameBase_computeFrameTime`):

- the clock is `xb2int_getTime` `sub_82757DA8` = QPC * 1179648 / QPF (1179648 = 18 x 65536);
- optional spin limiter: waits until 1179648 / maxFps clock units passed (maxFps from
  `this+0x26520` when `this+0x26524` is set);
- dt in 1/65536 s units = elapsed / 18 (stored in `[0x844735A4]`; e.g. 2156 = 32.9 ms), clamped
  to `[0x820E0BAC]` = 4096 (62.5 ms), seconds in `this+416/+424` and `[0x84476730]`, game time
  sum `[0x844777E4]`;
- **the game has its own fixed-step mode**: if the byte `this+0x1D90B` is set, dt = 2186
  (= 33.36 ms, 29.98 Hz, i.e. 59.94 / 2) regardless of real time. A debug override at
  `0x82ABB208` (+8 flag, +4 fps) and a time scale (`sub_8265E940` / `sub_8265EF90`, slow motion)
  are applied after it.

### 2. Can the render pass run again without a new update?

Structurally yes: the render part of `CGame::loop` (create display list -> render display list ->
post / 2D / overlay -> Flip) only reads the simulated state. Zones that run in the render phase
(`phase.py` over the match captures, full list in the capture output) and touch state:

| place | phase | what it changes / risk | plan |
|---|---|---|---|
| Flip `sub_826F17E0` | render | vblank wait, flip counter `[0x845DE0E4]`, frame times `[0x845DE0CC..D0]`, fence | replace the vblank wait by the render limiter; counters are diagnostics |
| `CGameBase_computeFrameTime` | loop start | dt from real time, spin wait | sim iterations: fixed dt; render-only: not called |
| `CGame_processKeys` `sub_823A9F50`, `controls_processMenuControls` | loop start | input -> game | only on sim iterations |
| `COverlay_process` (in createDisplayList) | render | HUD timers / animation state | check: per-frame or per-tick state (stage 2 memory diff) |
| `CScorchManager_renderSpecialTexturesAndProcess` | render | scorch decal aging ("...AndProcess") | check; may need its process part only on ticks |
| `CDynamicLightProbe_update` | render | light probe smoothing over time | likely time-based, harmless; check |
| `CDeformableModelInstance_cacheAllMatrices`, `CSkeleton_computeMatricesForPose` | render (and sim) | bone matrices computed lazily and cached | idempotent per tick; it is also the bone hook |
| `CRenderPacket_resetDynamicRenderPackets` `sub_826A8E18` | after Flip | frees per-frame dynamic render packets | must find out who creates them (sim or render): if sim, reset only after the last draw of a tick |
| `CPortalSet_processStreamingGeometry`, async loading | render | streaming requests | harmless if repeated; check |
| `xb2int_getTime` (~5 calls per render pass) | render | wall-clock reads (material / UI animation) | fine: they animate smoothly by themselves |
| allocations (`CRemoteHeap_*`, `String_*`, `__tri_vsprintf`) | render | heap churn | none |

Not in the render phase (all `sim` in the captures): sound (`CSoundEngine_process`,
`CSoundCueInstance_*`), script (`DanteVirtualMachine_*`, `CGameBase_processScript`), Net-Z sync
(`CGameMP_processNetworkSynchronization`, `CGameMP_buildActorNetworkList`), AI, physics, particles
(`CParticleFx_process`), proton beam simulation (`CProtonBeam_process`, `_createSegments`,
`_generateControlPoints`, `_processNoiseOctaves`), slime / goo (`CGooBall_process`,
`CTether_process`), `CPostProcessFx_process` (bloom values; the CRPCs `net_setBloomIntensity` /
`Mult` / `Size` come from script on the simulation side, the render side only reads the values),
camera shake CRPCs, emitters, cloth, bone sims.

RNG: the game's rand state could not be pinned down statically (no MS CRT LCG constants in game
code; there is a `CRandom3DPath` in the sim). Army of Two lost lockstep sync because its draw
consumed the shared `rand()`; GB360 MP is Net-Z state replication, not lockstep, so render-side
random calls would not break the session, but they could change host-side outcomes. Stage 2 adds a
memory-diff check: run a render-only pass and compare the game's data/BSS (and the RNG state once
found) before and after; anything that changes is either restored or fixed.

### 3. Where the drawn transforms live

| what | where it is read for drawing | hook for interpolation |
|---|---|---|
| camera | `CBaseView_setupViewSettings` `sub_8274B520` (in createDisplayList): the view object's `+4` goes to `sub_826047F8` and `+16` to `sub_826103C8` (by their use: position and orientation), `+48` with a scaled float to `sub_826102E8` (projection, not checked), then `sub_82604D88(0x838E3BC0)` (not checked) | replace view `+4` / `+16` around `sub_8274B520`, put the tick's values back afterwards (sim never sees the drawn camera) |
| static / rigid models | `CModelInstance_addToDisplayList` -> `CModel_setupDisplayListData3` / `CModel_setupDisplayListDataCommon` copy the instance matrix into display list data | interpolate the matrix copied there, per instance pointer |
| characters (deformable) | `CDeformableModelInstance_addToDisplayList` / `_setupDisplayListData`; bones `CDeformableModelInstance_cacheAllMatrices` `sub_82657AF8` -> `CSkeleton_computeMatricesForPose` `sub_8267C2A8` (both run in render) | root matrix as above; bone palette after `cacheAllMatrices` |
| physics objects | `CPhysicsObjectBase_addToDisplayList` (1933 calls in 30 captured frames) | same as models |
| proton beam | sim: `CProtonBeam_createSegments` `sub_82423A18`, control points, noise; draw: `CProtonBeam_addToDisplayList` `sub_824295A0`, `CBeamEffect_render` | interpolate control points / beam start and end; noise stays per tick |
| particles | sim `CParticleFx_process` `sub_8268DD48`; draw `CParticleFx_addToDisplayList` `sub_8268DCE0` | per-emitter offset or hold (decide in stage 5) |
| slime / goo, tethers | `CGooBall_process`, `CTether_process`, `CTether_poseModel` (sim) | stage 5 |

Exact struct offsets of model / bone matrices are left for stages 3-4 (found with the same tools
plus a short runtime trace of the hook functions).

### 4. Cost of a frame (this PC)

PC: Intel i7-12700H, RTX 3070 Laptop GPU, 32 GB; the display is set to 1920x1080 @ 60 Hz (the
panel reports up to 240 Hz on the Intel adapter: set a high refresh rate in Windows before testing
144 / 165). Match measurements are **two instances on one PC** (host + client over loopback), so
each instance shares the CPU with the other one.

| where | main thread CPU / frame | SDK `GPU Commands` thread CPU / frame | notes |
|---|---|---|---|
| menu, 1 instance | 3.5 ms | 1.5 ms | 30.00 FPS |
| menu, `gpu.vsync=false` | 2.8 ms | 2.2 ms | 183 FPS, sim uncapped (see 1.) |
| match, host | 6.3-8.1 ms | 6.6-10.4 ms | 30 FPS |
| match, client | 6.3-10.7 ms | 6.6-15.4 ms | 30 FPS |

Engine profile of one client frame (ms/frame, average over 15 frames): simulate 3.0-3.8,
createDisplayList 1.2-1.6, renderDisplayList 2.3-5.4, post / 2D / overlay ~0.3, fence wait
5.4-9.5. **Uncapped test**: on the client in the match the vblank wait was switched off for a few
seconds (`[0x845DDDA0]` = 1, then back to 0): the loop ran at **60 FPS** (24 swaps in 0.4 s;
the monitor's 60 Hz vsync in the SDK presenter is the limit), `CGame_loop` 16.0 ms, of which the
fence wait 9.5 ms. The match continued normally after the test (back to 30.00 FPS).

A render-only frame costs about createDisplayList + renderDisplayList + post / overlay + Flip
overhead = **~4.5-7.5 ms on the guest main thread**, plus **~6.6-15 ms of PM4 -> D3D12
translation on the SDK `GPU Commands` thread** (the D3D12 GPU time itself was not measured). The
two overlap (one frame in flight through the fence), so the ceiling is about 1 / max(main, GPU
Commands): **~65-150 FPS, typically 70-100 with two instances on this laptop**. 60 and 120 are
realistic targets; 144 / 165 only in light scenes unless the SDK's command processor gets cheaper
(Army of Two had to write a native D3D12 renderer for that, see 5.). A single instance (the real
use case) should do better; stage 2 measures it directly with render-only frames.

### 5. What Army of Two (refs/ArmyOfTwoRecompilation) did, and what carries over

Read: `aot/docs/decoupling.md`, `aot/docs/native_renderer.md`, `aot/src/decouple.cpp`,
`interp_camera.cpp`, `interp_objects.cpp`.

- **Decoupling (decouple.cpp)**: a fixed simulation clock (`ao2_sim_hz`); a step runs when due,
  every other frame is render-only (only the viewport draw); more than 4 steps behind restarts the
  clock; `Alpha()` = how far the frame is past the last step. *Carries over directly* (our loop is
  simpler: no render thread).
- **RNG**: their draw consumed the shared `rand()` (UnrealScript in the HUD / camera) and desynced
  the lockstep after 25-40 s; fixed by saving and restoring both the shared and the per-thread rand
  state around every extra draw. *Carries over as a check* (memory diff in stage 2).
- **Camera (interp_camera.cpp)**: the view of each drawn frame is placed between the last two steps'
  views only inside the scene-view function the simulation never reads; the first view of a new step
  is that step's own; jumps over 1500 units (cuts, teleports, respawns) are not interpolated. *Same
  pattern for `CBaseView_setupViewSettings`.*
- **Objects / bones (interp_objects.cpp)**: matrices of the last two steps are kept per proxy, the
  in-between one is written around each draw and the step's own put back after; a proxy is only
  written while it still holds the remembered matrix (freed objects); jump threshold. *Same pattern
  for our display-list data and bone palettes.*
- **Online**: AoT is a lockstep, so both machines need the same sim rate (negotiated in the lobby).
  GB360 MP is state replication and our sim rate is fixed at 30 Hz on every machine, so nothing to
  negotiate; render rates may differ.
- **Native renderer**: they replaced the SDK's Xenos emulation with a native D3D12 renderer (weeks
  of work) to reach 150-190 FPS. Not planned here; noted as the way past the GPU Commands limit.
- **Not carried over**: camera prediction from raw mouse input (changes what the player sees ahead
  of the simulation; optional later, never touches the simulation), FOV / aspect / post effects.

### Plan

**Stage 2 - decoupling, no interpolation** (`src/gbmp_frame.cpp`, settings `gbmp.render_fps`,
`gbmp.decouple`, `gbmp.fps_overlay`):

- hook `CGame::computeTime` / `computeFrameTime`: a host 30 Hz clock decides whether this loop
  iteration is a **sim iteration** (fixed dt = one tick, at most N catch-up ticks, then the clock
  restarts like the console falling behind) or a **render-only iteration**;
- render-only iterations skip `processKeys` and the simulate vcall (`sub_823B64F0`), run the render
  calls and the Flip; `alpha` = time since the last tick / tick length is computed and published
  for stages 3-5 (unused in stage 2);
- Flip: the 2-vblank wait is replaced by the `render_fps` limiter (0 = none); the fence wait stays;
  vsync stays the SDK presenter's (`gpu.vsync`) - this also stops `gpu.vsync=false` from uncapping
  the simulation;
- `resetDynamicRenderPackets` / scorch / overlay handled per the table in 2. after checking who
  creates what;
- FPS / frame time counter: render FPS, sim ticks/s, frame ms, GPU Commands ms (overlay or window
  title + 1/s log line);
- checks: profiler capture shows exactly one `CGame_simulate` per 33.3 ms at any render_fps; game
  time `[0x844777E4]` and the round timer advance at wall speed; memory diff of a render-only pass;
  CRPC send hook counts zero CRPCs in render-only iterations; host and client with different
  `render_fps` (e.g. 120 vs 30) play a full round without desync / disconnect.

**Stage 3 - camera**: per-tick snapshot of view `+4` (position) and `+16` (orientation; lerp /
slerp after checking whether it is a 3x3 matrix or a quaternion), written around
`sub_8274B520`; jump threshold; MP check.

**Stage 4 - characters and objects**: matrices in display-list setup per instance pointer, then
bone palettes after `cacheAllMatrices`; teleports / respawns over a distance threshold are not
interpolated; freed-instance guard.

**Stage 5 - effects**: proton beam endpoints / control points, particles, slime; list what stays at
30 Hz.

### Risks for Net-Z

1. **Simulation rate drifting with render rate** (what `gpu.vsync=false` does today): Net-Z sync,
   CRPC rates and the game's dead reckoning would follow the frame rate. Mitigation: a hard 30 Hz
   clock, checked by the profiler capture and a ticks/s counter.
2. **Render pass side effects on simulated state** (table in 2.): divergence would be local, but the
   host is authoritative, so a host that draws more frames must not change gameplay state.
   Mitigation: memory diff test, restore or gate everything found.
3. **CRPCs from the render path**: none found (all CRPC-related code is in sim zones); verified at
   runtime in stage 2 by counting sends in render-only iterations.
4. **dt changes**: fixed 1/30 instead of measured ~1/30 with jitter. The game has its own fixed
   mode (2186 = 29.97 Hz); Net-Z keeps its own clocks (SessionClock, its threads), not the frame dt.
   Open question for stage 2: tick 1/30 s with dt 2185 (game time = wall time) vs the game's 2186.
5. **Catch-up**: a long frame (loading, hitch) makes several ticks due; capped, then the clock
   restarts (same effect as a slow console frame).
6. **Input latency**: interpolation shows the state one tick late (+up to 33 ms); input is still
   sampled at 30 Hz as on the console.
7. **Two instances on one PC** share CPU and GPU; real two-PC behaviour still to be checked
   (open since step 5.3).

### Estimate

Stage 2: 1-2 sessions (hooks, limiter, counter, MP check). Stage 3: ~1 session. Stage 4: 2-3
sessions (offsets, freed objects, bones). Stage 5: 1-2 sessions. Expected result on this PC: 60 FPS
everywhere, ~90-120 in typical match scenes for one instance, 144 / 165 in light scenes only, with
`render_fps` 0 / vsync options; the simulation and Net-Z unchanged at 30 Hz.

---

## Stage 2 - decoupling (IN PROGRESS, 2026-11-24)

Implemented, not yet verified in a match:

- `work/gbmp/src/gbmp_frame.cpp` / `.h`; settings `gbmp.decouple` (default true), `gbmp.render_fps`
  (default 60, 0 = no limit), `gbmp.frame_log`, `gbmp.decouple_check` (memory comparison diagnostics).
- Native fixed step is suitable: the byte CGameBase `+0x1D90B` (set by the game's own virtual setter
  `sub_82630AC0`, cleared at level init) makes `computeFrameTime` use dt = 2186. It is forced only for the
  duration of the computeTime call from `CGame::loop` (lr `0x823AAE70`) and put back, so the game's own
  use of it is untouched. The tick clock runs at exactly 2186/65536 s (29.98 Hz), so game time = wall time.
- `CGame::computeTime` (vtable +180, end of each loop iteration) waits for the next tick and draws
  render-only frames in between: `sub_823A6280` (display list) + `sub_823A63B8` (render, post, HUD,
  Flip). Skipped in them: input, simulate, streaming, scorch, end-of-frame counters (`sub_82609F60`),
  render packet reset. Engine RNG `[0x838E3BBC]` restored after each.
- Engine Flip: vblank wait always skipped (game's own skip byte `0x845DDDA0`); flips outside the match
  loop are paced by a 29.98 Hz host clock.
- Outbound packets sent during render-only frames are counted (transport traffic hook).

Verified so far: menu with `--gpu.vsync=false` now runs at 30.0 fps, frame 33.35 ms avg / 33.50 max
(run fps20; before the change 183 fps).

Left: match run at several render_fps, memory comparison (`--gbmp.decouple_check=3`), profiler check
(`tools/fps/simint.py`: one CGame_simulate per ~33.36 ms), host 120 / client 30 network test, final
report, and the stage 3 plan item (local player's camera turn from fresh input, positions interpolated
separately).
