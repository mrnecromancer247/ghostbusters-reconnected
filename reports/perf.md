# Performance: where the frame goes, x86-64-v3, the draw worker (2026-11-28)

## 1. Network test logs (4 players, 13 min match)

Frame time grows linearly with draws per frame on every PC; up to ~1500 draws a frame all hold 60.
At 3500-4000 draws a frame: 7800X3D + 4080 SUPER 21.9 ms, 9950X + 5070 Ti 22.7 ms, 12700H + 3070
Laptop 26.3 ms, 7735HS + 4060 Laptop 32.1 ms. The two desktops are equal with different GPUs and the
laptops' gap follows single-thread CPU speed, not the GPU: one thread limits the frame.
Tool: `tools/nr/drawcost.py <log>` (frame time by draws per frame, cost per draw).

## 2. Where the main thread's time goes (12700H, solo Player Match)

`NG2_PROFILE=1` plus the title's own profiler (`tools/fps/prof.py`, every 15 s by
`tools/nr/bench_capture.ps1`; `tools/nr/phases.py`, `tools/nr/zoneself.py`):

- the game's main thread was busy 900-980 ms of each second; the GPU took 6.8 ms a frame (median);
- our renderer on that thread: ~6.3 ms a frame (draw 4.7, textures 0.9, sync 0.5), up to 9 ms;
- the game's own code: ~10 ms (render pass, `CRenderPacket_renderPacketList` self time 8.4 ms in
  frames over 17 ms with our draw hooks inside it; simulation 3.4-3.9 ms).

`NG2_PROFILE`'s thread scan every 5 s makes a ~50 ms frame: compare frame times only between runs
that both profile or both don't.

## 3. x86-64-v3 (AVX2 / BMI2 / MOVBE)

`GBMP_CPU_ARCH=x86-64-v3` (work/gbmp/CMakeLists.txt, `step4_gbmp_v3.bat`, `-ffp-contract=off` so
float results stay identical to the SSE build). 99,647 MOVBE in the exe instead of 621. Measured: main
thread 926 -> 904 ms/s, render packet self time 8.38 -> 7.97 ms: 2-5%, within the noise of two matches.
Not shipped (the option stays, empty by default).

## 4. The draw worker (`gbmp.nr_draw_worker`, on by default)

ng2recomp's worker (video.cpp): the game's thread only records each Direct3D call (the device's
changed 64-byte blocks, the arguments, copies of what the game reuses at once); a thread of its own
replays the records against a mirror of the device in guest memory and reads vertex/index buffers,
textures and shaders later. What gbmp needed:

- guest memory for the mirror (system heap) and the immediate-mode staging (physical, 4 MB):
  `src/nr/guest_alloc.cpp` (`GuestMemory::Allocate`);
- the fences: with `gpu.driver=null` the SDK's command processor writes them as it runs the stream,
  so SDK patch 0015 (`sdk_changes/0015-command-stream-gate`) holds a kick's commands until the worker
  has drawn every call recorded before it; memory the game reuses after a fence was drawn first;
- gbmp's own calls in order with the draws: inline shader constants (bone palettes; their values are
  copied at the next draw's call, the command buffer they are in may be reused) and the predicated
  tiling extent, as records `kConstants` / `kTiling`.

Clean runs (no profiling), 12700H, solo match:

| | SSE build | x86-64-v3 | draw worker |
|---|---|---|---|
| average fps | 59.06 | 58.58 | 59.76 |
| seconds under 59 / 57 fps | 43 / 27 of 242 | 71 / 50 of 331 | 5 / 2 of 190 |
| 3000-3500 draws a frame | 19-21 ms | 19-20 ms | 16.9 ms |

Profiled: render packet self time 8.4 -> 3.2 ms, frames over 17 ms 127 of 279 -> 14 of 210. The
dips left are the heaviest moments of the game's own code (one second at 53 fps: ~3300 draws a frame
while sound archives loaded). `NG2_DRAW_WORKER=0` turns it off for a comparison.

Not checked yet: a network match with the worker (fences now pass later; watch for hangs), other GPUs.
Note: a new gbmp.exe makes the 2020 seed pipelines again for about a minute (4 busy threads; the
driver's cache is per executable); the main thread is not affected.

## 5. Profile-guided optimization (`step4_gbmp_pgo.bat gen|merge|use`)

`gen` builds an instrumented game (`out/build/win-amd64-pgogen`, copied to `dist\gbmp\gbmp_pgogen.exe`);
`tools\nr\bench_ab.ps1 -Build pgogen -Pgo` runs it with `LLVM_PROFILE_FILE` set; the profile is written
when `dist\gbmp\pgo.dump` appears (`src/gbmp_pgo.cpp`: the game is usually killed, which skips the
profile runtime's exit handler). `merge` makes `work/gbmp/pgo/gbmp.profdata`; with it present every build
of the game's code uses it (CMakeLists.txt), `use` rebuilds from scratch. The instrumented build ran a
solo match at 54.7 fps (324 s played). The profile is in the repository (work/gbmp/pgo/gbmp.profdata, ~1.8 MB packed): a clean clone builds with it.

Clean runs (draw worker on, no profiling), 12700H, solo match:

| | without PGO | with PGO |
|---|---|---|
| average fps | 59.82 | 59.86 |
| seconds under 59 fps | 10 of 331 (3.0%) | 3 of 317 (0.9%) |
| 3000-3500 draws a frame | 17.4 ms | 16.7 ms |

Also: `NG2_PROFILE`'s stages now include `record` (the worker's recording on the game's thread):
1.67 ms a frame on average, up to 3 ms (one profiled match).

Profile update (same day): a network Player Match of two instrumented instances on this PC
(`tools\nr\pgo_net.ps1 -Pgo`, host + client) merged with the solo one
(`llvm-profdata merge -weighted-input=...`: solo 3, each instance 3), so the network code (Net-Z sync,
remote players) is not compiled as cold. The match ran with the draw worker on both sides without an
error. `src/gbmp_pgo.cpp` now writes on each change of `pgo.dump` (left in place, so every instance sees
it) and resets the counters after a write (later writes append only what ran since).

## 6. Shader cache build (launcher, one-time)

12700H (20 threads), `gbmp_launcher --build-shaders`: reading the archives takes seconds; translation
(XenosRecomp + DXC, `std::execution::par_unseq`) keeps 18-19 threads busy for ~350 s; the zstd level 19
compression of the 273 MB SPIR-V blob ran on one thread for ~80 s. With zstd's worker threads
(`deps_changes/xenosrecomp/0005-parallel-zstd`): 438 -> 362 s, the cache 73.08 -> 73.09 MB, loaded as before.
AVX would not help here: the time is DXC's compiler passes (a prebuilt dxcompiler.dll) and the GPU driver's
pipeline compilation, neither built by us.

## 7. Cheaper recording on the game's thread (draw worker)

`BeginRecord` compared the whole device window (174 blocks of 64 bytes, ~11 KB) at every call. Draw
calls now compare only the float constant blocks their shaders read (`DrawConstantGroups`: the shaders'
constant masks, published by the drawing thread per shader object and its microcode address; a shader
not published yet, or an object holding other microcode, compares everything), plus the registers of
inline loads since the last draw. Clears, resolves and Swap compare everything; so does frame
interpolation. `GBMP_NR_FULLDELTA=1` turns it off. 12700H solo match: record 1.64 -> 1.44 ms a frame
(-12%): the compare was not the main cost (~0.5 us a call spread over the remaining steps). Waking the
worker in batches instead of at every call was tried: 1.41 ms, no gain, not kept.

## 8. Frame limit 30 with the draw worker

The limit 30 presents each picture twice so FIFO holds the game to two refreshes a frame. With the draw
worker the presents moved to the worker, and the game waited at Swap only for the previous Swap: a frame
ahead, its frame times jumped (~20 to ~60 ms) and 30 fps moved unevenly. Now, while pictures are presented
twice, Swap waits for its own replay. Found by building older commits (`tools/nr/bisect_build.bat`, a
worktree per commit) and playing each at 30 on the Intel Xe of this laptop (engine dt over 45 ms, seconds):
27.11 `4db53eb` 5 of 89, `1cf226d` 10 of 88, today with the worker 295 of 295, today without it 20 of 87,
fixed 28 of 207. On the laptop's RTX 3070 (hybrid: the panel is on the Intel GPU) the limit 30 was never
even (`4db53eb`: 62 of 113): not fixed yet.

## 9. The PC engine's "Render in parallel with simulation" (not on the Xbox 360)

The 2009 PC `ghost_w32.exe` (refs/pc2009) and the Remastered `ghost.exe` carry a debug option "Render in
parallel with simulation" (category "Rendering", above "Render set shadows" / "Render without 30Hz lock" /
"Render with 60Hz lock"). The Xbox 360 MP image has the list without it. The Remastered exe registers it
(rva 0x1ED3F4) with the flag (rva 0xDCF34F) set to 1 in .data, the same as the 2009 exe (0x9964F3 = 1), so both
PC versions render as a job by default; the PS3 build has it off (flag in BSS). In the 2009 exe it is registered at 0x586F70 (flag 0x9964F3) and read
in the loop function 0x58C600 (single player, class CGame, vtable 0x90CAC4): after the update (vcall +0x84) and
0x58C510 / 0x5887D0 / 0x600DC0, the render (0x588650) is submitted to the engine's CJobQueue (0x19028AC)
instead of running inline (0x586C50); the main thread goes on with the rest of the iteration (sound, debug
commands, misc) and waits for the job (0x729B40) before the flip (vcalls +0xA0 / +0xA4). So the render
overlaps only the rest of the same frame, not the next frame's simulation. On the 360 little work follows the
render phase, so the same scheme would gain little; a real render(N) || simulate(N+1) pipeline is not in the
engine. Tools: tools/pc/pcx.py (Remastered, x64), tools/pc/pc32.py (2009, x86).

## 10. The engine's frame wait sleeps instead of spinning (`gbmp.frame_wait_sleep`, on by default)

Solo Player Match on the 12700H, frame limit 60, PGO + draw worker build, sampled with
`tools/fps/tsampler.py` (timestamped main-thread samples): every second at 60 fps except the round loads.
The main thread in play: game code 43% (~7 ms), our renderer 8% (1.3 ms), and 46% waiting: 24% in
`CGameBase::computeFrameTime` (`sub_826343E8`), which holds 1/Hz by polling `xb2int_getTime` (`sub_82757DA8`,
QPC through `sub_829A8528` / `sub_829A8548`) in a busy loop, and 23% in `Sleep(1)` of the Flip's fence wait.
The game-code profile is flat (the hottest function 2% self).

The hook (gbmp_frame.cpp) sleeps on a high-resolution waitable timer until 0.8 ms before the end of the wait
(the same ticks: `float [0x820D5E54] / Hz` since `[game+412]`), then the title's own loop waits out the rest,
so dt and the frame rate are the title's. Second match with it (`bench_sleep_90.log`): the busy loop
21.5% -> 2.7% of the main thread in play; dt avg 0.01667, frames held at 60; in 411 seconds at 60 fps 9 had
a present gap over 20 ms (the dips that remain coincide with sound streaming / round changes). The owner
saw no difference in smoothness. Gain: one core no longer at full load for ~4 ms of each frame (power and
heat on laptops), not a shorter frame. In the menu the wait hardly runs (0-2%).

Startup (low priority, not changed): 5.7 s of the boot is the Intel Vulkan driver (`igvk64.dll`) loading
in our process even when the game uses the NVIDIA GPU; `VK_LOADER_DRIVERS_DISABLE=*igvk*` makes it 0.15 s.

## 11. Guest registers in C++ locals (manifest flags, `sdk_changes/0016`)

The generated code kept every PPC register in `PPCContext` (`ctx.r31`, `ctx.cr6`, ...): nearly every
translated instruction loaded and stored memory, and the save/restore millicode (`__savegprlr_14`...) ran
as calls. The SDK's codegen can keep them in locals, which Clang puts in host registers; gbmp's manifest
had all those flags off. Now on (`[entrypoint]` of `work/gbmp/gbmp_manifest.toml`): `ctr_as_local`,
`xer_as_local`, `reserved_as_local`, `cr_as_local`, `non_argument_as_local`, `non_volatile_as_local`,
`forward_stack_stores`.

- `skip_lr` stays off: `gbmp_frame.cpp` tells the caller of `computeFrameTime` by `ctx.lr`. `skip_msr`
  stays off (the global lock at `mtmsrd`). Our hooks read no other register that became a local.
- First build crashed at boot: an SEH funclet (`sub_824C59F8`, called by `sub_824C5190`) takes its parent's
  frame in r12, which was a local on both sides. Codegen fix `sdk_changes/0016-register-sharing-locals`.
- Code size: gbmp.exe 44.7 MB -> 34.3 MB (no PGO).

A/B on the 12700H, solo Player Match each, `-Profile`, both 60 fps (`bench_base_1.log` = the PGO build of
980e779, `bench_locals_3.log` = the flags, no PGO): main thread CPU in play median 497 -> 388 ms per
second (-22%), mean 490 -> 395. No crash or visible difference. The gain shows as idle time at the 60 limit
here; on CPU-bound machines it should become frame time. The PGO profile must be taken again for the new
code (`step4_gbmp_pgo.bat gen|merge|use`).

PGO profile retaken (e30d3e2, two solo matches with the instrumented build). Control match with the PGO
build (`bench_pgo2_1.log`): main thread median 372 ms per second in play (-25% against 497), seconds under
57 fps 1 of 242; the ~50 ms frames every 5 s in these runs are `NG2_PROFILE`'s thread scan.

## 12. Hitches when ghosts attack on an RTX 4060 Laptop (open)

2-PC matches of 8b8ef52 (client: Ryzen 7735HS + RTX 4060 Laptop, render scale 1.5): single frames missing
vsync (33 ms) 2-4 times a second while effects fill the screen; host (RTX 3070 Laptop, scale 2) smooth.
`tools/gbmp_profile.bat` (NG2_PROFILE=2: GPU time by pass and shader pair; NG2_PRESENT_GAPS; nvidia-smi clocks
twice a second into `user_data\logs\gpu_clocks.csv`) on both PCs:

- Client: seconds with GPU >= 16 ms a frame had missed vsyncs in 72%; the scene's main pass (1920x1104) grew
  from ~6 to 12-16 ms. The costliest shader pair (vs 335E58E9B6B5C0C2 / ps DA2AC9E97895E5D9, ~300 draws a frame)
  draws the light shafts, glows and ghost effects (NG2_DEBUG_HIGHLIGHT); its pixel shader is small (1.1 KB,
  16 registers, NG2_PIPELINE_STATS): the cost is blended pixels.
- The scene target is guest 2_10_10_10_FLOAT (7e3) as R16G16B16A16_FLOAT, as in Xenia; the 2009 PC version's
  master back buffer is A16B16G16R16F too (refs/pc2009, "Can't create master back buffer"). Tried and reverted:
  R11G11B10 alone (black picture: the game reads the scene's alpha later), and R11G11B10 color + an R8 alpha
  target (XenosRecomp writing oC0.a to SV_Target1): correct picture but no gain, measured by alternating the
  two each second in one match (NG2_SCENE_SPLIT=blink): 3070L +0.2 ms, 4060L +0.3 ms a frame.
- The cause on the client: its GPU clock stayed at 780 MHz for the whole match (max 3105) at 93-96 % load,
  55 C, 20-28 W; NVIDIA "prefer maximum performance" was already set, G-Helper Balanced / Standard, clocks
  default, on AC. The 3070L in our game: 555-1980 MHz following the load (median 1365, up to 83 W). So the
  limit is on the laptop's side (ASUS A16 with G-Helper), not in the game.
- Resolved (2026-11-30): a broken NVIDIA driver install. `nvidia-smi` confirmed 780 MHz in our game, and at
  render scale 3 (96 % load) it rose only to 1250 MHz, while Outlast Trials on the same PC ran at 3000+ MHz.
  A code review found nothing in the game or launcher that touches clocks or power (plume's
  `SetStablePowerState` sits behind a disabled `#define`; no power, priority or GPU preference calls), and
  the 780 MHz session was partly in full screen. After a clean driver removal (DDU) and reinstall the game
  runs at 2250 MHz. For a report of a GPU stuck at a low clock only in our game: a clean driver reinstall
  first.

## 13. Where else the main thread could go faster (2026-12-05: nothing cheap left)

Questions checked one by one, all on the owner's 12700H unless noted.

- **Other versions of the engine.** The render-as-a-job mode of section 9 is on by default in the 2009 PC exe
  and in Remastered (same loop: 0x1F0070, job submitted at 0x1F03CC, waited before the flip at 0x1F070D), and
  off in the PS3 build. The PS3 EBOOT (EU BCES00642 / US BLUS30307 1.03, decrypted with `rpcs3 --decrypt`
  into the git-ignored `refs/ps3`) registers the option at 0x3EFE4, its flag 0x1178BB8 is in BSS (0) and
  only the debug menu could set it. Live thread list of the PS3 game (RPCS3 debugger): simulation and render
  on `main_thread`, one PPU `jobQueueWorker`, physics, animation and audio jobs on 5 SPURS SPUs. No version
  pipelines the next frame's simulation with this frame's render. On the 360 the Flip follows the render
  directly, so a render job would have nothing to overlap.
- **The guest D3D library.** Our hooks call the original D3D 360 functions (they still write the PM4
  stream; the SDK's command processor turns it into fences). Its share of the main thread's work: 8 %
  (tsampler capture of 2026-12-04, waits removed: game code 74 %, our native code 17 %, D3D 360 8 %).
  Skipping its command writes would save under 1 ms and endanger the fences.
- **Fat functions.** None: the game code is flat. The top one, `sub_82413B60` (~3 %), is a spin wait on a job
  word (the main thread waiting for the job workers); its generated code is three instructions per loop.
- **Argument registers r3-r10 in C++ locals** (loaded at entry, stored to ctx before every call, tail call,
  trap and return, reloaded after every call; applied by a script to the generated code). Inner loops lose
  their ctx traffic, but most functions are small and called often: the exe grew from 34.6 to 41.2 MB and
  the main thread got slower. A/B, both without PGO, solo Player Match, `NG2_PROFILE`: median 324 ms of CPU
  a second (baseline) against 347 (locals), higher in every draws-per-frame band. Dropped. Syncing fewer
  registers (only r3 after a call) is not safe: the Xbox compiler's whole-program optimization may count on
  a callee keeping some volatile registers.

Tool fix: `tools/pc/pcx.py` missed every RIP-relative reference (capstone prints them as `[rip + disp]`),
which is why section 9 first said that Remastered no longer references the option.
