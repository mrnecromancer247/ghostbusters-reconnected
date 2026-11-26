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

## Stage 2 - decoupling, no interpolation (2026-11-25)

Code: `work/gbmp/src/gbmp_frame.cpp` / `.h` (hooks), `gbmp_settings.h` (settings), one line in
`gbmp_transport.cpp` (packet counter). Tools: `tools/fps/simint.py`; `gmem.py` now finds the guest
memory base itself (it is not always 0x100000000).

### Settings

| setting | default | meaning |
|---|---|---|
| `gbmp.decouple` | true | fixed simulation clock + render-only frames; false = the title's own pacing |
| `gbmp.render_fps` | 60 | frames drawn per second in a match (0 = no limit; at or below 30 = one frame per tick) |
| `gpu.vsync` (SDK) | true | vsync of the presenter, separate from the above |
| `gbmp.frame_log` | true | `gbmp-frame:` line once per second: drawn fps, render-only frames, sim ticks/s, frame ms, tick lateness, packets sent from render-only frames |
| `gbmp.decouple_check` | 0 | N memory comparisons around render-only frames (diagnostics) |

FPS on screen: the SDK debug overlay (F3). It counts frames the window presents, so it never shows more
than the monitor's refresh rate (60 Hz now: the user saw 60 while the game drew ~100); the frames the
game draws are in the `gbmp-frame` line.

### The engine's fixed step: used as is

The game has its own fixed-step mode: when the byte CGameBase `+0x1D90B` is set,
`computeFrameTime` (`sub_826343E8`) stores dt = 2186 (1/65536 s units) instead of the measured time.
The byte belongs to the game: its virtual setter `sub_82630AC0` writes it, level init (`sub_82633A30`)
clears it. So it is not written permanently: the hook sets it only for the duration of the
`CGame::computeTime` call made by `CGame::loop` and puts the old value back. Everything after it is the
game's own code: the debug fps override and the time scale (slow motion) of `CGame::computeTime`, the
dt clamp, the game time sum. The host clock that decides when a tick runs has the same period,
2186/65536 s = 33.36 ms (29.98 Hz, the console's 59.94 / 2), so game time keeps pace with wall time.
No alternative was needed.

### How the loop runs now

`CGame::loop` (`sub_823AA9D8`) iteration: processKeys -> CGameMP::simulate (vtable +140) -> create
display list (`sub_823A6280`) -> streaming, scorch -> render (`sub_823A63B8`) -> end of frame
(`sub_82609F60`: callbacks, **Flip through the callback `[0x8449E084]` = `sub_826F17E0`** when
`[0x84476760]` != 0, input poll, frame counters) -> render packet reset -> ... -> `CGame::computeTime`
(vtable +180, `sub_823A10D8`, lr `0x823AAE70`).

- `CGame::computeTime` from `CGame::loop` is the clock: it schedules the next tick on the 29.98 Hz
  grid and, until it is due, draws render-only frames at `render_fps` (slots at tick + k / render_fps;
  a frame is started only if it is expected to end before the tick; the estimate is a moving average
  that decays while nothing fits, so one slow frame cannot lock frames out). Then the original runs with
  the fixed-step byte. More than 4 ticks behind (loading, the memory check) restarts the clock instead
  of catching up. At `render_fps` <= 30 there are no render-only frames.
- A render-only frame = create display list + render + the Flip callback, with the iteration's game
  object; the PPC context and the engine RNG `[0x838E3BBC]` are put back afterwards. Not run in it:
  input (processKeys, the poll in the end of frame), simulate, streaming, scorch processing,
  end-of-frame counters, render packet reset, and `COverlay_process` (below).
- Engine Flip `sub_826F17E0`: the two-vblank wait is always skipped (the game's own skip byte
  `0x845DDDA0`, set for the call). Flips of the match loop are paced only by the clock above; all
  other flips (menus, lobby, loading) wait for the next step of a 29.98 Hz host clock - the rate of two
  vblanks, no longer tied to the SDK's vblank rate. **With `gpu.vsync=false` the game no longer speeds
  up**: menu 30.0 fps, frame 33.35 ms (before: 183 fps, dt 5 ms).

### Render side effects (memory comparison)

`--gbmp.decouple_check=3`: all committed guest memory (~660 MB) is copied, a background sample is
taken with the main thread idle, two render-only frames are drawn; words that change in both frames
(and not in the background sample) are listed. Runs in a match (host, render_fps 120):

| what changed in every render-only frame | verdict |
|---|---|
| floats `0x83797FE8` / `0x83798198` going down by ~dt per frame, counters `0x8379F33C/35C` +8 | **`COverlay_process` (`sub_8240C4D0`)**, called with the game's dt while the display list is built: HUD timers / fades advanced once per drawn frame. **Fixed: skipped in render-only frames** (runs once per tick); gone in the next comparisons |
| engine RNG `[0x838E3BBC]` (changed in 2 of 3 comparisons before the fix, 0 of 3 after) | used by the HUD while drawing; **put back after every render-only frame** anyway |
| `0x8326D...0x8328A` (one word per 0x848 bytes), `0x8487A...0x8488B`, `0x7023xxxx` | pointers of objects to their display-list / render-packet nodes and the node pools: drawing data rebuilt every frame |
| `0x83973338` (+20), `0x8434F96C`, `0x8492F040`, `0x82AC8E6C` (float, up and down) | per-frame render statistics (the end of frame zeroes `0x83973338..`), a smoothed timing value |
| `0x845DE0CC..E8`, `0x844B0A24`, `0x844B10AC`, `0x844B3024`, `0x847BEC0C` | Flip's own frame timing and the timer's last value: they describe real presents |
| `0x4004xxxx`, physical memory (120-240 thousand words) | D3D device / ring buffer, dynamic vertex data, command buffers |
| `0x400Fxxxx`, `0x4035xxxx`, `0x709Bxxxx` | kernel wait lists / XAM structures (the waits inside Flip) |

`CDynamicLightProbe_update`, `CScorchManager` (its `...AndProcess` is not part of a render-only frame)
and `CRenderPacket_resetDynamicRenderPackets` (not run in render-only frames; the pools reuse nodes, no
growth) showed nothing beyond the rows above. Flip counters: the 0..100 counter `0x845DE0E4` and the
frame times change per present by design; the game's frame counters `0x84475050` / `0x8434FB7C` are in
the end of frame, which render-only frames skip.

No outbound packet was sent from a render-only frame in any run (`from render-only frames 0`); the
Net-Z sync zone runs once per tick (profiler).

### Measurements (two instances on one PC, loopback, user playing)

| run | host | client | sim interval (profiler, CGame_simulate starts) |
|---|---|---|---|
| fps23 | render 30, vsync on: 30.0 fps | render 30: 30.0 fps | 33.36 ± 0.01 ms / 33.36 ± 0.01, 1 swap per tick |
| fps26 | render 120, vsync on (60 Hz monitor): 60 fps, 30 render-only/s | render 60, vsync off: ~49 fps | 32.99 ± 2.4 / 32.77 ± 9.6: render-only frames (16-20 ms, GPU 99 %) overran the tick; estimate fixed in the next build |
| **fps27** | **render 120, vsync off: 98-102 fps (120 swaps/s in the profile window, 3.9 per tick)** | **render 30: 30.0 fps** | **33.37 ± 0.03 / 33.38 ± 0.04 ms** |

fps27 is the requested network test: host at render_fps 120, client at 30, a match played by the
user: **both in sync, round timers equal**, sim 29.97-30.00 ticks/s on both, 0 packets from
render-only frames. Render-only frame on the host: 8.3-8.5 ms; GPU 86 % (both instances).

Open (user, repeat of fps27 as fps29, 2026-11-25): "ghosts seem to be caught faster" on the host at
120 fps. Not confirmed or refuted yet. Possible cause to check: game logic in the render phase that now runs
per drawn frame - drawing the proton beam (`CProtonBeam_addToDisplayList` `sub_824295A0`) does ray /
collision queries in the render phase; the memory comparisons were taken without the beam on a ghost.
Next: profiler capture on the host while the beam holds a ghost (zones that run in render-only frames), a
memory comparison during the capture, and capture times at render_fps 30 vs 120.

Open: the first run with this code (host 120 + vsync off) did not start the match on the host (the
client started its session and waited). It did not happen in five later runs (fps23-27, fps27 with the
same host settings); cause unknown. Render-only frames run only inside `CGame::loop`, not in the lobby.

GPU load: the SDK emulates the Xbox 360 GPU (EDRAM render targets, resolves, format conversions) in
D3D12, which costs much more GPU time per frame than the original hardware path; two instances share
one laptop GPU, so above ~60 frames per second each the GPU is the limit (99 % in fps26). One instance
per PC (the real case) has the whole GPU. Frames above the monitor's refresh rate are drawn but not
shown, so `render_fps` should match the display.

### Plan for stage 3 (camera)

- **The local player's camera turn from fresh input, without the tick delay** (user requirement): the
  drawn view's orientation gets this machine's latest stick / mouse input that the simulation has not
  applied yet (like Army of Two's `ao2_predict_camera`), only in the drawn view
  (`CBaseView_setupViewSettings`, `sub_8274B520`); the simulation, aiming and Net-Z keep the tick's
  camera. Needs: where the game turns the camera from input (`CGame_processPlayerControls`) and its look
  limits.
- **Positions interpolated separately**: camera position (view `+4`) between the last two ticks by
  `frame::Alpha()`; first frame of a tick = that tick; jumps over a distance threshold (respawn,
  teleport) not interpolated.

## Engine 60 Hz, as the PC version's "Lock to 60Hz" (2026-11-27, experiment)

Setting `gbmp.native_hz` (with `gbmp.decouple=false`). Found by comparing with the PC version of 2009
(`ghost_w32.exe`, same sources: the `.\core\game.cpp` string blocks match byte for byte).

- **PC**: the graphics menu has "Lock to 30Hz / 60Hz" (`CGraphicsAudioMenu_LockTo30Hz/60Hz`, bytes
  `0x99EBAC` / `0x1E10D92`). The main loop (around `0x58CAB9`) passes 30, 60 or 120 (no lock) to the
  game's vtable `+0xAC` call; that function waits for 1/Hz and gives the simulation the real elapsed
  time as dt. No interpolation: the whole game runs at the chosen rate.
- **Xbox**: the same code. `CGame::computeTime` (`sub_823A10D8`) calls `computeFrameTime`
  (`sub_826343E8`, a wait of `1179648 / Hz` timer ticks, dt = elapsed / 18 in 1/65536 s, clamped) with
  the float `CGame+0x26520` only when the byte `CGame+0x26524` is set. In a match the float already
  holds **60** and the byte is **0**: the rate came only from the engine Flip's two-vblank wait.
  The debug options "Render without 30Hz lock" / "Render with 60Hz lock" are the Flip bytes
  `0x845DDDA0` / `0x845DDDA1`.
- **Physics** does not use the game's dt: `CPhysics::startProcessing` (`sub_826A0340`) queues two
  jobs a frame, each stepping by `1 / rate` (`sub_8269FD78`; the rate is the float at
  physics `+2432`, physics = `[0x82AC650C]`, set by `sub_8269CF70`; 60 in a match). Two steps of 1/60
  = the console's 1/30 per frame - the "process60Hz" of the zone names. At 60 frames a second the same
  two steps ran the physics, ghosts and the player's movement twice as fast (the speed-up of the
  rejected variant of 2026-11-25).
- **gbmp.native_hz = N** in the match loop: `CGame+0x26520 = N`, `CGame+0x26524 = 1`, physics rate
  = 2 x N (written to the field directly, without `sub_8269CF70`), and the Flip's two-vblank wait
  skipped. Result (user, solo match): 60.0 frames/s, frame 16.65 ms avg, the game speed correct
  (running, ghosts, slams, match timer).

- **Frame counters** (`reports/fps_framerate_deps.md` A2): `[0x84475050]` (AI "seen in the last
  15 frames" `sub_8232C848`, visibility stamps `actor+604`, script `dante_wasVisible`) and
  `[0x8434FB7C]` (texture streaming) are incremented once per loop iteration in the end of frame
  (`sub_82609F60`). At 60 Hz the user saw some ghosts attack more often and fly faster with the
  physics already right; with `gbmp.native_hz_counters` (default true) the counters keep counting 30
  a second (every other increment is taken back) and the ghosts behave as before (user).
- `dt` measured over a match: 0.01666 average, at most 0.0168.

- **Measured** (`gbmp.measure`, native renderer, solo match, 30 = title pacing with vsync, 60 =
  `native_hz=60`): game clock 1.000 +- 0.002 of real time each second in both. The scripted camera
  move at the match start (same in both runs, no input): 19.46 / 1.95 / 2.57 / 2.89 / 2.91 / 2.63 /
  2.06 units a second at 60 against 19.18 / 2.01 / 2.61 / 2.91 / 2.89 / 2.58 / 1.96 at 30 (within
  2 %). Running straight, the best whole seconds: 16.39, 16.53, 16.54 at 60 against 16.27, 16.50,
  16.81 at 30 units a second.

- **Tried and reverted: one physics step a frame.** The two step jobs of a frame
  (`sub_8269FD78`, logged: both every frame, one after the other, rate 60, mostly the same thread)
  are not interchangeable with one: with the second job sent down the engine's "no step" path (rate
  < 0) and the rate at 60 (one step of 1/60 a frame), running speed halved (8.3 against 16.5 units a
  second). The game evidently gives the physics a per-frame displacement over two steps, so the two
  steps a frame stay, at 1/(2 x native_hz) each.
- **Smoke** (recordings `captures/smoke30b.mp4`, `smoke60.mp4`, not in git): the smoke of an
  exploding prop stayed about 1.5-2 s at 30 and 3-4 s at 60 (different props and views: rough).

Open: smoke lasts longer at 60 (not physics steps per second, see above: source not found yet) (not yet traced: `dt` and the physics are right; an emitter
counting frames or spawning per frame); dynamic light probes step +-1/128 per call (C2: twice as fast);
what `sub_8269CF70` derives from the rate besides storing it; network (both players must run
the same rate; the session check of the rejected variant is not in yet); menus and loading keep the
title's pacing; check effects, physics debris, timers over a long match.

## Rejected variant: 60 Hz simulation (2026-11-25, not committed)

Tried at the user's request: the simulation at 60 Hz (dt = 1093/65536 s) on every player, one frame
per tick, no interpolation; `gbmp.sim_hz` checked when joining a session (the rate in the GBMP part of
the XNADDR); per-iteration counters kept at 30 Hz (light probes, texture streaming counter, the AI
"drawn within 15 frames" window). Pacing was exact (60.0 frames/s, 59.96 ticks/s, no folded
ticks), the engine's dt globals held 1093 and the game time advanced 1:1 with real time - yet the
user saw the whole game run faster. Some part of the simulation steps per call rather than by the
dt; it was not found. The user chose to go back to the original plan (30 Hz simulation,
interpolated frames in between), so the change was reverted.

## Stage 3 - camera interpolation (2026-11-25)

`src/gbmp_camera.cpp`, setting `gbmp.interp_camera` (default true; needs `gbmp.decouple`).

- **What the renderer gets**: `CBaseView_setupViewSettings` (`sub_8274B520`, in the display list
  build) passes view `+4` (position, 3 floats) to `sub_826047F8` and view `+16` to `sub_826103C8`,
  which builds the matrix through `sub_826BD658`: three sin/cos pairs, so `+16` holds **three Euler
  angles in radians**, not a matrix or a quaternion.
- **Interpolation**: per view object the values of the last two ticks are kept (taken at the view's
  first setup in a tick). Every drawn frame, the tick's own and the render-only ones, gets
  `prev + (last - prev) * Alpha()`; each angle goes the shorter way around (the step per tick is at
  most 0.15 rad in play, so this equals a slerp to within what is visible). `Alpha()` is now
  `(now - start of the last tick) / tick`, clamped to 0..1, measured when the view is set up: frames
  are spread evenly in time and the drawn camera lags the simulation by up to one tick (33 ms).
- **The simulation never sees it**: the tick's values are written back after the frame is rendered
  (`sub_823A63B8`; also before the next display list as a fallback), and only where the view still
  holds the written values (a freed or reused view is not touched).
- **Not interpolated**: a view's first tick, a view not set up in the previous tick, a move over
  3 units or a turn over 1 rad between two ticks (respawns, cuts: seen as moves of 140 units and
  turns of pi rad).

### Check (two instances, loopback; host 60 FPS with interpolation, client 60 FPS without)

| | host log (`gbmp-camera`, 5 s windows) |
|---|---|
| view setups in a match | ~300 per 5 s = one per drawn frame, all interpolated; one view object |
| largest step between ticks in play | 1.09 units, 0.145 rad |
| jumps not interpolated | 0-3 per window around respawns / cuts |
| camera changed by drawing between ticks | 0 (the view is only set by the simulation) |
| view changed before it was put back | 0 |

User: the camera is smooth, but **the player's own character judders against it**: the character
still moves once per tick while the camera now moves every frame. Expected until stage 4 (character
and object transforms); the visible result of stage 3 alone is therefore not better than stage 2.
Net-Z is not touched (only drawing, values put back).

### Not done in stage 3: camera turn from fresh input

The game's camera is third-person: its position orbits the player and depends on the turn. Turning
the drawn view from newer input than the tick would need the position to orbit with it (the pivot
and the game's turn rate and look limits from `CGame_processPlayerControls`), or the character would
slide against the camera even more. Proposed after stage 4, when the character is interpolated
and the remaining input lag (up to one tick plus the frame) can be judged.

### Next: stage 4

Character and object transforms (then bones) between the last two ticks, the same scheme: keep the
two ticks' matrices per instance, write the in-between one for the draw, put the tick's back; distance
threshold for teleports / respawns; CDynamicLightProbe_update kept to tick frames before positions
move (see `fps_framerate_deps.md`, C2).

## Match start failures: different match types (found and fixed, 2026-11-25)

Several two-instance runs during stages 2-4 did not start: one side went to loading (black screen)
while the other stayed in the lobby ("game starting 0") and returned to the menu after 60 s.

**Tracing** (`gbmp.start_trace`, `src/gbmp_starttrace.cpp`): Net-Z jobs change step through
`sub_82554880(job, {fn, 0, name})` and wait through `sub_82531298(job, ms)`; both are logged with
the main thread's frame state, plus the pre-match wait loop (`sub_823B5D28`) and `CGame::loop`.
`tools/fps/startab.ps1` launches a pair (or `-Solo`) per configuration, `tools/fps/startrun.py`
prints the start timeline of a run. The match start is `NetZXStartGameJob`
(`NetZXSessionManager::StartGame`, `sub_825D3238`): the host waits for the clients' arbitration
(`StepWaitForClientArbitration`), arbitrates, calls `XSessionStart` (`StepStartXBLSession`); a
client arbitrates and waits for the host. Its first step depends on the session's arbitration flag.

**A/B**: 15 runs (`gbmp.decouple` 0/1, camera / object interpolation on/off). Frame state at the
start was always the menu's 29.98 Hz flips on both sides (no match loop yet); the configuration
made no difference. Failing runs: the client's job started at `StepStartXBLSession` (no
arbitration), the host's job retried `StepWaitForClientArbitration` 600 times and gave up.

**Cause**: `X_CONTEXT_GAME_TYPE` (0x800A: 0 ranked, 1 player match) differed between the two
players in all 6 failures and matched in all 9 successful starts. On LIVE a player-match search
does not find a ranked session; our session directory returned the host's session to any search,
so the client joined a ranked session as a player match and created its session without the
arbitration flag (0x2E instead of 0x3E).

**Fix** (`gbmp_xnet.inc`, `gbmp_transport.cpp`): the client's search passes the game type from the
search contexts of `XSessionSearch(Ex)`; a session of another game type is not returned (log:
"the host's session is a ranked match, this search is for a player match: not offered").
Checked: different types - the session is not found; same type - the match starts.

## Stage 4 - characters, objects and bones (2026-11-25)

`src/gbmp_objects.cpp`, settings `gbmp.interp_objects` (default true), `gbmp.interp_bones`,
`gbmp.interp_rigid` (both default true, for A/B). Scheme as for the camera: per object the values
of the last two ticks; every drawn frame gets `prev + (last - prev) * Alpha()`; the tick's values
are put back after rendering, only where memory still holds what was written; jumps over 3 units
per tick are not interpolated.

What it took to find where the game keeps placement (each step checked in the game):

| step | interpolated | result in the game |
|---|---|---|
| 1 | matrix arrays: skinned bones `[inst+9128]`, rigid nodes `[inst+40]` | animation smooth, characters still jerk: the arrays are model space (root bone at (0, 3.27, 0) for every character) |
| 2 | + actors: position `+120`, rotation `+144` (process list `game+0x167EC`) | character smooth, proton pack jerks |
| 3 | + Euler angles `+132` (the rotation matrix is built from them), attached actors (`+312` / `+316`) | pack still jerks (the pack is not an actor) |
| 4 | + mount matrices in the character (`sub_82278E58` draws the pack parts with `[obj+0x1A6C0]`, further gear with `[obj+0x1A700]`, `[obj+0x1A740]`, all set by the simulation on ticks) | pack and hose smooth, the trap on the belt jerks |
| 5 | actors from the full actor list (`[game+0x1D910]`, next `[actor+596]`) instead of the process list | trap smooth (carried objects are actors outside the process list) |

Also kept: `CDynamicLightProbe_update` is not run in render-only frames (its light moves by a fixed
step per call, `fps_framerate_deps.md` C2).

### Measurements (one PC, `render_fps=60`)

| | value |
|---|---|
| frame rate | 60.0 frames/s, simulation 29.98 ticks/s |
| render-only frame | 3.0-5.5 ms (3.6 ms without interpolation) |
| actors walked per frame / moving | ~1900 / a few (still ones are skipped) |
| bone / node matrices blended | ~25 000 per second |
| values not put back (changed in between) | actors 0, bone arrays 0; rigid draws recomputed inside the draw call: those already hold the recomputed tick value |
| outbound packets from render-only frames | 0 |

User: the own character, the second player, the proton pack, the hose and the trap move smoothly.

### Left for stage 5 (effects)

- **Proton beam**: drawn from points the simulation sets on ticks; it runs at 30 Hz and lags
  behind the smoothly moving gun while running.
- **Meson collider arc** on the pack's antenna (`pack_railgun_spark`) and other particles: the same.
- Camera turn from fresh input (stage 3 note) is still open.

### Found on the way

- An `interp_debug` scan kept pointers to model instances across a map change and read freed
  memory (crash at `DebugScan`); the diagnostics were removed. The interpolation itself only reads
  objects from the live lists of the frame.
- On the client of one `decouple=0` run Venkman's hair was blue (seen once, not reproduced; looks
  like a texture / shader issue of the GPU emulation, unrelated to frame pacing).
