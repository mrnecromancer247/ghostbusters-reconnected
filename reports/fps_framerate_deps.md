# What depends on the frame rate, Flip or vblank instead of the simulation tick

Static analysis only (2026-11-25): generated code, the image, profiler zones and the match captures
of stages 1-2 (`reports/fps.md`). Nothing was run and no code was changed. Context: with
`gbmp.decouple` the simulation ticks at 2186/65536 s (29.98 Hz); between ticks "render-only frames" run
create display list (`sub_823A6280`) + render (`sub_823A63B8`) + the Flip callback, and skip input,
simulate, streaming, scorch, end of frame (`sub_82609F60`), render packet reset and `COverlay_process`.

New tools (tools/fps): `memxref.py` (readers / writers of absolute data addresses: lis + D-form
load / store), `who.py` (strings, zones and the loop phases that reach a function through direct
calls; "virtual" = only reached through vtables), `renderwrites.py` (global data written by code
reachable from the render-only frame, read-modify-write marked).

Phases: **sim** = inside CGameMP/CGame::simulate; **DL** = create display list; **render**; **Flip**;
**EOF** = end of frame `sub_82609F60` (callbacks, input poll, frame counters, the Flip callback);
**IRQ** = graphics interrupt; **thread** = own thread.

## Summary table

### A. Safe with decoupling (no change needed)

| # | what | function / address | time source | phase | at render_fps != 30 |
|---|---|---|---|---|---|
| 1 | game vblank callback | `sub_826EBEE0`: `[0x845DDE9C]++` (reset in `sub_826EBD08`) | vblank count | IRQ | read only by the Flip wait, which is skipped. Not used for time, timers, sound or video |
| 1 | D3D vblank handler | `sub_829093E8` -> `sub_829014B0`: device `+16548` vblank count, releases queued swaps whose target vblank passed (`+16700..`), timestamp `+21676`, calls the game callback | vblank count | IRQ | 1 kHz vblanks (`gpu.vsync=false`) only release swaps at once; nothing else counts them (see C1 for vsync on) |
| 2 | frame counter `[0x84475050]` | incremented only in EOF `sub_82609F60`; 25 readers: `actor+604` "last drawn" stamps in addToDisplayList (`sub_821FE0A8`, `sub_8227C7E8`, `sub_822B7C30`, `sub_822EE040`, `sub_82315048`, `sub_82695B88`, `sub_82723B98`, `sub_82782BA8`, `sub_82789D78`, ...), "not drawn" init = counter - 999 (`sub_8262BB70`, `sub_8262BD98`), "drawn in the last 15 frames" (`sub_8232C848`), "already this frame" (`sub_8269F0B8`), visibility loops (`sub_822AF738`, `sub_822FE350`, `sub_8230C738`), script `dante_wasVisible` (`sub_82627EA0`) | own counter | EOF (++) / DL (stamp) / sim (compare) | EOF is skipped in render-only frames, so the counter now counts **ticks**: "15 frames" stays 0.5 s as on the console. No `% N`, no RNG seed from it found. Render-only frames stamp the same tick number (see B5 for stage 3) |
| 2 | second counter `[0x8434FB7C]` | ++ in EOF, set `sub_82647500`, read by streaming (`sub_82646330`, `sub_82646750`, `sub_82647408`, `sub_8264A4A0`, `sub_8264A8E0`) | own counter | EOF / streaming | ticks, like the streaming that reads it (streaming `sub_823A7768` runs only in the tick iteration) |
| 2 | Flip counters | `[0x845DE0E4]` (0..100), frame times `[0x845DE0CC..D4]`, `0x844B0A24`, `0x844B10AC` | per present | Flip | read only by Flip itself (`frame time > 33 ms` skips `sub_82901C48`) |
| 3 | real time in the render path | `xb2int_getTime` `sub_82757DA8` (QPC x 1179648 / QPF) | real time | Flip only | the ~5 calls per frame are Flip's timing; materials, particles and the HUD do not read real time |
| 4 | bone matrices | `CDeformableModelInstance_cacheAllMatrices` `sub_82657AF8`: computes the pose (`sub_82655EA8` -> `CSkeleton_computeMatricesForPose` `sub_8267C2A8`) only while the instance flag `+9132` <= 0, then sets it | animation time of the instance (sim) | DL / render | repeated draws reuse the cache; animation time is not advanced by drawing |
| 5 | particles, beam, slime, physics in general | `CParticleFx_process`, `CProtonBeam_process` / `_createSegments` / `_generateControlPoints` / `_processNoiseOctaves`, `CGooBall_process`, `CTether_process`, `CSoftBody*`, `SBoneSim_process`, `CClothSim_process`, `CEmitter_process`, `CWindActor_process`, `CWaterActorBase_process`, `Skybox_process`, `CTrifecta_process` | game dt | sim | 30 Hz as on the console (drawing them: B) |
| 5 | scorch / splats | `CScorchManager_renderSpecialTexturesAndProcess` `sub_82437018(mgr, dt)` | game dt | loop (tick iteration) | not part of render-only frames |
| 6 | post FX values, exposure | `CPostProcessFx_process` (sim); exposure / bloom / DOF set by CRPCs and script (`net_setExposure`, `net_setBloom*`) | script | sim | no frame-accumulating adaptation found: no luminance read-back, no "adapt" / "luminance" / motion blur strings |
| 7 | HUD timers / fades | `COverlay_process` `sub_8240C4D0(dt)` from `CGameView_addToDisplayList` `sub_823CF570` | game dt per call | DL | **fixed in stage 2** (skipped in render-only frames). The only use of the game dt (`this+416`) in the DL / render functions |
| 7 | menus, lobby, loading screens | menu frame loop `sub_8247D9B0`; key repeat `controls_processMenuControls` `sub_82757528` (dt `[0x84476730]`) | dt / frames | EOF | not decoupled: 29.98 Hz host clock in the Flip hook, as two vblanks |
| 7 | videos (home / options .ogv, cinematics) | `CTheoraVideo_*` (`sub_82769018` opens with real time, decode threads `TheoraFileThread%d`), `CStreamingCinemat_cue` `sub_82761A38` | real time + threads | thread | independent of frames |
| 8 | input poll, edge detection | `CGame_processKeys` `sub_823A9F50` (tick), poll `sub_82743E90` and ports `sub_82792E78` (uses dt) in EOF | ticks | loop / EOF | input sampled at 30 Hz as on the console |
| 8 | vibration | `XamInputSetState` wrappers `sub_829AA0B0` / `sub_829AA178` <- `sub_82793318` (EOF / loop top) | ticks | EOF | unchanged |
| 9 | sound | `CSoundEngine_process`, `CSoundCueInstance_*`, `CTimedSoundEffect_process` (sim); `XAudioSubmitRenderDriverFrame` `sub_828987A8` on the audio thread | game dt / audio clock | sim / thread | listener and 3D positions at 30 Hz as on the console; music streaming on its own thread |
| 11 | streaming, LOD | `CPortalSet_processStreamingGeometry` in `sub_823A7768`, async loading `CAsyncLoadManager_process` (sim) | ticks | loop / sim | tick iteration only. LOD and shadow maps are chosen and drawn every frame from the camera; no "every other frame" scheme found (no `& 1` / `% N` of the counters) |
| 12 | fixed step, overload | `gbmp_frame.cpp` Pace; game dt clamp 4096 (62.5 ms) in `computeFrameTime` | host clock | computeTime | dt is always 2186; a late tick runs at once without render-only frames; > 4 ticks behind restarts the clock (game slows down, like a slow console frame). `CGame::slamDT` (`sub_823A3668`, `sub_8262F168`) writes ticks `[0x844735A4]` and is overridden by the fixed step on the next tick |
| 13 | Net-Z | sync in sim (`CGameMP_processNetworkSynchronization`); Quazal timing through QPC wrappers (`sub_829A8528` / `sub_829A8548`, callers in `0x8255....`, `0x8263....`); sockets `sub_829B7010` / `sub_829B7030` / `sub_829B6EC8` | ticks / real time | sim / threads | none of the frame counter readers is network code; send rates, timeouts and keepalive do not depend on frames. Stage 2: 0 packets from render-only frames |
| 14 | game time, stats | game time `[0x844777E4]` (+= dt in `computeFrameTime`, also `sub_823A7370`, `sub_82239D90`, `sub_82446C18`); round timer and stats from game rules / script (sim) | game dt | computeTime / sim | ticks with dt 2186 = wall time; no time-based achievements found |

### B. Steps at 30 Hz - needs interpolation (stages 3-5)

| # | what | where | time source | what to do |
|---|---|---|---|---|
| B1 | camera | `CBaseView_setupViewSettings` `sub_8274B520` (view `+4` position, `+16` orientation) | tick state | stage 3: position lerp by `frame::Alpha()`, orientation slerp; local player's turn from fresh input (user requirement) |
| B2 | characters, objects | model / deformable instance matrices copied in `CModel_setupDisplayListData*`, `CDeformableModelInstance_setupDisplayListData`, `CPhysicsObjectBase_addToDisplayList` | tick state | stage 4: matrices of the last two ticks per instance, jump threshold |
| B3 | bones | the cached palette of `cacheAllMatrices` (`+9136`, flag `+9132`) | tick state | stage 4: blend the two ticks' palettes (cheaper than posing at an in-between time) |
| B4 | **material / shader time** | `[0x844777E4]` game time read by `sub_826C0628` (material.cpp, selecting materials for drawing), `CQuadBuilder` `sub_821DE8B8` (billboards / particles), `sub_822C2E80` (mirror), `sub_82298230` | game time (ticks) | UV scrolling, slime, water, animated textures move in 33 ms steps. One global fix: during a render-only frame write game time + alpha x 2186/65536 to `[0x844777E4]` and put it back afterwards (stage 5, or with stage 3) |
| B5 | visibility stamps | `actor+604` written in render-only frames with the tick number | tick counter | with the stage 3 camera (interpolated + fresh input turn) an actor seen only in a render-only frame counts as "drawn this tick" (`dante_wasVisible`, 15-frame windows). Effect is local and small; option: keep stamping, or save / restore `+604` of actors stamped in render-only frames |
| B6 | proton beam | segments / control points / noise in sim (`sub_82423A18`, ...), drawn by `CProtonBeam_addToDisplayList` `sub_824295A0` | tick state | stage 5: endpoints and control points between two ticks; noise per tick. Open user item: "ghosts caught faster at 120 fps" - the drawing does ray / collision queries in the render phase; not explained statically (no use of the game dt or of global counters in it); runtime check pending |
| B7 | particles, splats, slime, tethers, cloth, skybox, water, light bulbs, emitters | positions / phases from sim (A5) | tick state | stage 5: per-system decision; what is not interpolated stays at 30 Hz |
| B8 | HUD | `COverlay_process` now once per tick | game dt | fades / timers update at 30 Hz like the console (no fix needed; optional) |

### C. Breaks / limits - fix before stage 3

| # | what | where | why | what to do |
|---|---|---|---|---|
| C1 | **more than 60 drawn frames with vsync on** | SDK `GPU VSync` thread raises vblanks at the **title's** refresh rate (60 Hz, `xenos_graphics_driver_base.cpp`), not the monitor's; D3D swaps are queued for a target vblank and released by the vblank handler (`sub_829014B0`, queue `+16700..+16704`, D3D Swap `sub_82901C50` also checks a queue of at most 6 entries at device `+21624/+21628`) | with `gpu.vsync=true` the guest can present at most one swap per vblank -> 60 per second on any monitor (stage 2 run fps26: exactly 60.0 with vsync on); 144 / 165 only with `gpu.vsync=false`, which also turns off the presenter's vsync (tearing) | SDK change (separate patch in `sdk_changes`, like the network ones): vblank interrupts independent of the presenter's vsync - at the monitor's rate or 1 kHz while the presenter keeps vsync; or release the queued swaps on Swap. Check on a 144 Hz display first (whether the 60 cap is the D3D queue or the presenter) |
| C2 | dynamic light probes after stage 4 | `CDynamicLightProbe_update` `sub_826C1FD8` (DL, from `sub_82278E58`, `sub_821C0BB8`, `sub_82305E28`): when the object moved > 0.05 since the last update, moves the lighting towards the target by a **fixed step +-1/128 per call** | calls (frames) | today safe (positions only change on ticks, so render-only frames do not step). With interpolated object positions (stage 4) every drawn frame would step: lighting adapts 4x faster at 120 fps. Gate it: run only on the tick frame / save + restore the probe in render-only frames - decide in stage 4, before interpolating positions |

### Not found / open

- Occlusion queries (item 10): no D3D occlusion query use found by name; visibility for the
  simulation is the CPU stamp of B5 (portal visibility, bounding boxes). The D3D query functions of the
  XDK library were not identified, so GPU queries are not ruled out completely.
- The first stage 2 run (host 120 fps, `gpu.vsync=false`) did not start the match on the host. No
  frame / vblank dependency of the lobby was found statically (the lobby runs the menu loop, paced by
  the host clock); cause unknown.
- Direct-call reachability over-approximates: `renderwrites.py` reaches EOF (`sub_82609F60`) from the
  render roots through menu paths, but at runtime render-only frames in a match did not reach it (no
  presents before the Flip callback was added, stage 2 run fps24).

## Details per item

1. **Graphics interrupt / vblank.** Registration: `VdSetGraphicsInterruptCallback(sub_829093E8, device)`
   in `sub_8290D980` (cleared in `sub_8290DD70`). Source 1 (command processor interrupt): fence /
   callback slot of the device. Source 0 (vblank): `sub_829014B0` - spin lock, `+16548`++ (vblank
   count), `+16552` = timebase, releases queued swaps (front buffer register write), calls the game
   callback `[+16544]` = `sub_826EBEE0` with (vblank count, swap count), stores QPC/1024 in `+21676`.
   KeSetEvent users are D3D (`sub_8290D580`, `sub_8290EF18`, `sub_8290EFC0`, `sub_8290F1B0`,
   `sub_8291DC08`, `sub_8291F9F8`, `sub_82922078`) and audio / XMA (`0x8287....`-`0x8289....`), not
   vblank time keeping of the game. 1 kHz vblanks: harmless after stage 2 (only Flip used them).
2. **Frame counters**: see table A2; the only increments are in EOF and Flip.
3. **Time in rendering**: the render path reads game time (B4), never the real clock (A3).
4. **Animation**: pose computed once per instance until invalidated by the simulation (A4).
5. **Physics in rendering**: none in the stage 1 captures except CDynamicLightProbe (C2) and the
   beam's ray queries (B6, open). No `CBendableActor` in this build (no string / zone).
6. **Post processing with accumulation**: none found (A6). Camera shake: `CGameView::shakeCameraAt`
   is started by CRPC / script (`shakeCamera`, `dante_shakeCamera`); where the shake decays was not traced -
   no use of the game dt or counters in the DL / render functions other than COverlay, so most likely in sim
   (to confirm in stage 3, where the camera is hooked).
7. **HUD / UI / video**: A7, B8.
8. **Input**: A8.
9. **Sound**: A9.
10. **Occlusion / visibility**: open item above, B5.
11. **Streaming / LOD / shadows**: A11.
12. **Fixed step**: A12.
13. **Net-Z**: A13.
14. **Stats / time**: A14.
