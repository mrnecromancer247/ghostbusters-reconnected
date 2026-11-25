# High FPS: state and plan (work on hold)

All the work is on branch `fps-wip`. Detailed log: `reports/fps.md`; frame-rate dependencies:
`reports/fps_framerate_deps.md`.

## Found (stage 1)

- The match loop is `CGame::loop` (`sub_823AA9D8`). Its rate comes only from the engine Flip
  (`sub_826F17E0`), which waits for two vblanks since the previous flip (counter `[0x845DDE9C]`).
  With `gpu.vsync=false` the SDK raises a vblank every 1 ms and the whole game, simulation included,
  runs uncapped.
- The engine has a native fixed step: byte `CGameBase+0x1D90B` -> dt = 2186/65536 s (29.98 Hz).
- The title's built-in profiler can be switched on from outside (`tools/fps/prof.py`), 655 zones.
- Net-Z and network timers do not depend on frames; replication runs in the simulation.

## Done (stage 2 onwards, all on `fps-wip`)

- **Stage 2 - decoupling.** Simulation strictly at 29.98 Hz on a host clock with the native fixed
  step; render-only frames in between at `gbmp.render_fps` (no input, simulation, streaming, end of
  frame; `COverlay_process` and the RNG protected). Checked: `CGame_simulate` every 33.37 ms at any
  `render_fps`; host at 120 and client at 30 stay in sync; 0 packets from render-only frames.
- **Stage 3 - camera**: view position and angles between the last two ticks.
- **Stage 4 - characters, objects, bones**: actors (`+120`, `+132`, `+144`, full list
  `[game+0x1D910]`), bone and node matrix arrays, gear mount matrices (`[obj+0x1A6C0/0x1A700/0x1A740]`).
  Character, proton pack, hose and trap move smoothly.
- **Stage 5 (WIP) - effects**: proton beam and Trifecta emitters (meson collider arc, slime) smooth
  per the owner. Free particles (along their velocity): a fix after a crash is built, **not tested in
  the game**.
- **SDK patch 0004** `gpu.guest_vblank_hz`: presentation vsync without the guest waiting for the
  display (approved).

## Open problem: match start

The start failures ("game starting 0" on the host, black screen on the client) turned out **not to
be FPS related**: in all 6 failures host and client chose different match types (ranked / player),
in all 9 good starts the type matched (`X_CONTEXT_GAME_TYPE`). Our session directory returned the
host's session to any search; the client created its session without arbitration and the host waited
60 s for its arbitration. The fix (the search honours the match type) is in commit `5708345`
(`gbmp_xnet.inc`, `gbmp_transport.*`), currently only on `fps-wip`; it can be moved to `main` alone.

## Options

| option | idea | state |
|---|---|---|
| remove the lock | drop the two-vblank wait, variable dt | what the game does with `gpu.vsync=false`: the simulation speeds up, network and physics leave 30 Hz - not usable |
| fixed 60 Hz | simulation at 1093/65536 s, one frame per tick | tried: dt correct but the whole game ran faster (some logic counts calls); cause not found, reverted |
| 30 + interpolation | 30 Hz simulation, frames in between | current path, stages 2-5 |

## References

- **Army of Two** (`refs/ArmyOfTwoRecompilation`, OpenPortroid): `decouple.cpp`, `interp_camera.cpp`,
  `interp_objects.cpp` - the same scheme (simulation clock, render-only frames, in-between matrices
  written for the frame and put back).
- **Crackdown**: not in this project's `refs/`, not used in this work.

## Where to continue

1. `git checkout fps-wip`; apply `sdk_changes/0004-guest-vblank-rate` in `rexglue-sdk` (`git apply`),
   build the SDK (`step4_sdk.bat`) and gbmp.
2. Test free particles (the last fix was never run).
3. Frame drops with vsync (45-50 in heavy scenes with `guest_vblank_hz=1000`).
4. Beam record matching (40-70 % matched).
5. Camera turn from fresh input (deferred since stage 3).
6. Remove diagnostics (`gbmp.effects_debug`), two-instance network test, stage 5 report.
