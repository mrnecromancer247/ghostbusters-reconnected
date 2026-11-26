# Smooth 30 FPS: frame pacing, latency, D3D12 vs Vulkan

Date: 2026-11-25, branch `main`. Goal: the smoothest possible 30 FPS without changing the
simulation rate. Machine: laptop, RTX 3070 Laptop + Iris Xe (Optimus), the game window on a 60 Hz
monitor (measured 59.98-60.02 Hz), RivaTuner Statistics Server running (its Vulkan layer is loaded
into the process). All match runs were solo Player Matches (host only) played by the project owner,
~4-5 min each, windowed 1280x720 unless noted (m7 was partly fullscreen).

## 1. How it was measured

New instrumentation (all settings, off by default):

- SDK patch **0006** (`sdk_changes/0006-frame-pacing`): `gpu.pacing_log=<file>` writes one CSV
  line per event with the QPC time: guest vblanks (and their source), command processor swaps,
  presenter paint begin / end (with the guest output generation), DXGI frame statistics, frame
  latency waits, and the vblanks of the window's monitor from a probe thread
  (`IDXGIOutput::WaitForVBlank`).
- gbmp: the engine Flip (`sub_826F17E0`, begin / end + guest vblank counter), `CGame::simulate`
  (`sub_823A7370`, begin / end) and every pad read (`XamInputGetState`) go into the same log.
  `gbmp.pacing_ab` switches settings in turn every 30 s inside one run and marks the log, so each
  match compares several modes under the same load.
- `tools/pacing.py <csv>` prints per mode: interval mean / sd / p99 / p99.9 / max, 1 % and 0.1 % low
  (mean fps of the slowest 1 % / 0.1 % intervals), intervals over 40 ms, guest vblanks per Flip,
  **refreshes per frame** (how many display refreshes each new guest frame stayed on screen; 2 is
  perfect at 60 Hz), the phase of each Present inside the display frame, and latencies.
  `tools/smooth30.ps1` starts a measured run (pacing log, A/B cycle, screenshot every 10 s).

How "refreshes per frame" is derived: in windowed mode DWM composes the window, and DXGI frame
statistics are updated only every 10-20 presents (they confirm the average: 2.000-2.02 refreshes
per present in every vsync-on mode), so each frame is placed on the first display vblank after its
Present returned (probe thread timestamps). It is a model (DWM latches at the vblank, plus a constant
one refresh); it agrees with the DXGI averages and with the judder the owner saw.

Raw data: `reports/run/s30_m1..m7_report.txt` (pacing.py output per run) and
`s30_m1..m7_hitches.txt` (every Flip interval over 45 ms with where the time went). The CSV logs and
screenshot folders stay local (26 MB / ~250 MB, git-ignored).

## 2. Findings

### 2.1 What the title does (unchanged by any setting except vsync=false)

| | Measured in a match (vsync on) |
|---|---|
| Flip and `CGame::simulate` | 33.33 ms mean, sd 0.5-0.8 ms when nothing hitches; always 2 guest vblanks per Flip |
| Work per frame (pad read -> sim -> render -> Flip call) | ~7 ms; then ~26 ms waiting inside the Flip for the 2nd vblank |
| Pad read | 0.14 ms before `CGame::simulate` begins, once per step: input is already polled at the start of the simulation |
| Flip end -> GPU swap (command processor) | 17.0 ms: the D3D swap waits for the next guest vblank, as on the console |
| GPU swap -> on screen (estimate) | 28 ms with `display`+4 ms (one refresh to the next vblank, one for DWM) |
| Present queue | at most 1 frame: the presenter presents once per guest swap at 30 Hz on a 60 Hz display; `gpu.max_frame_latency=1` measured waits of 0.00-0.37 ms mean, i.e. the queue was never deeper |

Input -> screen ≈ 33 + 17 + 28 ≈ **78 ms** (`display`, default); ≈ **64 ms** with
`gbmp.late_frame_start` (see 2.4).

### 2.2 The judder: timer vblank vs the real display

The SDK makes the guest vblank from a host timer at exactly 60.000 Hz. The monitor is not exactly
60.000 Hz, so the phase of the title's swaps against the display vblank drifts: in m1 the Present
phase moved from 10.1 ms to 4.0 ms within 4 minutes (~1.5 ms/min, one full cycle in ~11 minutes).
While it is away from the vblank every frame is shown for 2 refreshes; when it reaches the vblank
(±1.5 ms jitter) frames alternate between 1 and 3 refreshes: in m5, one 27 s window of the timer mode
had **15.4 % of the frames not at 2 refreshes** (1:61, 3:59), the visible "every few minutes it
stutters" pattern. The emulated vblank itself is precise (high-resolution waitable timer plus a
spin; guest vblank sd 0.2-0.3 ms), so the problem is the second clock, not timer jitter.

Fix (patch 0006, gbmp default): `gpu.vblank_source=display` takes the guest vblank from the
monitor's own vblank (every Nth for N x 60 Hz), with `gpu.vblank_display_offset_ms=4` so the swap
reaches the presenter mid-refresh (with offset 0 the Present landed 0.6-3 ms after the vblank, next
to the DWM latch: 0 errors measured, but no margin).

| Run, mode | Frames not shown for 2 refreshes | Present phase (mean ± sd) |
|---|---|---|
| m1 D3D12 s1, timer | 40 / 2385 (1.68 %) | drifting 10.1 -> 4.0 ms |
| m1 D3D12 s1, display +0 | 0 / 1617 | 1.5 ± 0.4 ms (edge) |
| m1 D3D12 s1, display +4 | 0 / 1617 | 5.8 ± 0.5 ms |
| m5 D3D12 s2 warm, timer | 122 / 1604 (7.6 %) | one window at the edge: 14.0 ± 4.8 ms |
| m5 D3D12 s2 warm, display +4 | 10 / 1614 (0.62 %) | 5.7 ± 0.6 ms; the 10 are next to GPU-thread stalls |
| m7 Vulkan s2 warm, display +4 | 8 / 2417 (0.33 %) | 6.1 ± 0.6 ms |

With `display`, the remaining frames that are not at 2 refreshes are all around hitches (2.3); the
phase itself stays put.

`gpu.vsync=false` is not an option: the SDK then delivers the guest vblank at 1 kHz, the title is
uncapped and **its simulation speeds up** (`CGame::simulate` at 88-104 Hz in m1, Flips at 100-180
per second), and presents tear across the display (99 % of the frames not at 2 refreshes).

### 2.3 The "rare stutters": hitches, not pacing

The owner still saw rare stutters after the pacing fix (m2). They are frames where the title itself
misses vblanks, of two kinds (`*_hitches.txt` splits each long Flip interval):

1. **GPU Commands thread stalls** (the title waits in its Flip for the fence of the previous frame
   for 40-1100 ms while the command processor thread is busy): shader / pipeline compilation.
   **Cause: the SDK has persistent shader storage, but only when `app.cache_root` is set, and it is
   empty by default** (`XenosGraphicsDriverBase::AttachTitle`). So every session translated and
   compiled every shader again, one stall per new effect. gbmp now defaults
   `app.cache_root = <exe dir>\cache` (title layer; config / command line still win). Storage after
   the runs: `494707F4.xsh` 255-272 KB, `.rtv.d3d12.xpso` 39 KB, `.fbo.vk.xpso` 29 KB.
2. **Title thread busy** (the work before the Flip takes 0.15-0.9 s): content loading at wave changes
   ("Wave Complete!", `XGIUserSetContextEx`, then `MP_XB2SET.PODLZX` / `MP_XB2SOUND.POD` opened),
   5-12 per match at both scales and both drivers. Not presentation; not changed here.

| Run | Config | GPU-thread stalls (total) | Title-thread hitches |
|---|---|---|---|
| m1 | D3D12 scale 1, no storage | 1 (39 ms) | 7 |
| m2 | D3D12 scale 2, no storage | 17 (1504 ms) | 11 |
| m4 | D3D12 scale 2, storage, first run | 17 (1122 ms) | 5 |
| m5 | D3D12 scale 2, storage warm | **6 (316 ms)** | 12 |
| m3 | Vulkan scale 1, no storage | 107 (13011 ms) | 6 |
| m6 | Vulkan scale 2, storage, first run | 103 (9617 ms) | 8 |
| m7 | Vulkan scale 2, storage warm | **18 (2036 ms)** | 5 |

The owner's impression matched: m5 "noticeably smoother", m7 "worse than D3D12". D3D12 at scale 1
had almost no stalls even without storage (the driver's own DXIL cache from earlier sessions); scale
2 needs other shader variants, which is why m2 stuttered more than m1. A new GPU driver or a fresh
install will show one stuttery first match per driver until the storage is filled.

### 2.4 Latency

- Frames queued for the GPU / display: at most one (2.1); `gpu.max_frame_latency` (D3D12 waitable
  swap chain, patch 0006) is available but changes nothing in this title's normal flow. It would
  matter only with presents faster than the display.
- Input polling: already at the start of the simulation (0.14 ms before it). The real slack is the
  ~26 ms the title idles inside the Flip after its ~7 ms of work.
- `gbmp.late_frame_start` (new, off by default): after each Flip, wait so the next frame starts as
  late as the slowest of its last 60 frames plus `gbmp.late_frame_margin_ms` (6 ms) allows. The Flip
  still waits for 2 guest vblanks, so the simulation rate is unchanged (`CGame::simulate` 30.00 Hz,
  809 steps per 27 s, as without it). Measured delay 15.5-18.7 ms mean; sim begin -> Flip end
  19.1 ms instead of 33.3 ms: **input -> screen ≈ 64 ms instead of ≈ 78 ms**. Cost: less headroom when
  a GPU-thread stall hits (m3/m6 had more missed frames in this mode while shaders compiled; with
  warm storage m5 showed 0.25 % vs 0.62 % frames not at 2, m7 0.88 % vs 0.33 %, i.e. noise level).
  Recommendation: leave it off by default, offer it as the low-latency option.

### 2.5 D3D12 vs Vulkan, scale 1 and 2

| | D3D12 | Vulkan |
|---|---|---|
| Pacing with `display`+4 (calm segments) | 0 frames not at 2 refreshes | 0 frames not at 2 refreshes |
| GPU-thread stalls, warm storage, scale 2 | 6 per match (0.3 s) | 18 per match (2.0 s) |
| First run (no / cold storage) | 17 per match | 103-107 per match, mostly in the first 2-3 minutes |
| 1 % / 0.1 % low of `CGame::simulate`, calm 27 s `display`+4 window | 28.4 / 27.8 fps (m1) | 28.5 / 28.3 fps (m7) |
| Pictures (proton beam, slime, bloom, shadows, HUD) | correct | same as D3D12 (owner's check, screenshots `reports/run/s30_d3d12_s2_beam.png`, `s30_vulkan_s2.png`) |
| Frame latency limit (0006) | yes | no (FIFO) |
| Frame statistics in the log | DXGI (sparse in windowed mode) | none (probe vblanks only) |

Scale 2 renders correctly on both; its cost here is only the extra shader variants (first run).
Recommendation: `gpu.driver=d3d12` (the default).

## 3. What changed

- SDK patch `sdk_changes/0006-frame-pacing` (approved for this task; on top of 0005): settings
  `gpu.vblank_source`, `gpu.vblank_display_offset_ms`, `gpu.max_frame_latency`, `gpu.pacing_log`;
  `rex::pacing` event log in rexbase; display vblank clock and probe. Defaults unchanged in the SDK.
- gbmp (`work/gbmp/src`):
  - `main.cpp`: title-layer defaults `app.cache_root = <exe dir>\cache` and
    `gpu.vblank_source = display`.
  - `gbmp_framelog.cpp/.h`: pacing events for Flip and `CGame::simulate`, `gbmp.late_frame_start`
    (+ `late_frame_margin_ms`), `gbmp.pacing_ab` (+ `pacing_ab_seconds`); the Flip hook also keeps
    the earlier `gbmp.frame_log`.
  - `gbmp_focus_input.inc`: pad read event.
  - Also committed with this step because the files above build on them (they were uncommitted work
    of the previous session): `gbmp_hotkeys.*` (F11 / Alt+Enter fullscreen), `gbmp.frame_log`,
    SDK patch 0005 (CAS present effect) and its README.
- Tools: `tools/pacing.py`, `tools/smooth30.ps1`.
- README: section "Display, frame rate and frame pacing" (monitor recommendations), new settings.

## 4. Monitor recommendations (also in README)

- 60 Hz: `vsync=true`, `vblank_source=display` (default now): each frame exactly 2 refreshes. Tested.
- 120 / 240 Hz: same settings, 4 / 8 refreshes per frame. Not tested (no such monitor here).
- 144 / 165 Hz: 30 FPS cannot be even (4.8 / 5.5 refreshes per frame); `display` falls back to the
  timer. Set the monitor to 120 Hz (or 60 Hz) for the game, or use VRR. Not tested.
- VRR (G-Sync / FreeSync): fullscreen, `vblank_source=timer` so presents follow the steady 33.33 ms
  host clock and the display refreshes on each one (low framerate compensation doubles it). Not
  tested.
- Never `vsync=false` (speeds up the simulation).

## 5. Recon: camera motion blur (not implemented)

Idea: a post effect that blurs along the screen-space motion of the static scene caused by the camera
between the previous and the current frame, from depth and the two view-projection matrices
(per-object motion is not needed for the camera part).

What is available:

- Camera: `CBaseView_setupViewSettings` (`sub_8274B520`) consumes the view's position (+4), Euler
  angles (+16, radians) and projection parameters (+48); the FPS work (branch `fps-wip`, stage 3)
  already hooks this function and reads / replaces these fields every frame. gbmp can compute the
  current and previous view-projection per frame and detect camera cuts (large jumps, cutscenes,
  respawn).
- Depth: the scene depth exists (the title's own `pdepth` / `pdepth_of_field` passes and
  `CPostProcessFx_renderDOF` sample it), but where it lives at the right moment (EDRAM surface or a
  resolved texture, format, reversed or not) has not been traced.
- Ordering problem: the HUD (`COverlay_render`, `CHUDPoly`, fonts) is drawn into the same target after
  `CPostProcessFx_render`, so blurring the final front buffer in the presenter would smear the HUD.
  The pass has to run in the guest frame between the post effects and the overlay.

Options and estimate:

| Option | How | Estimate | Risks |
|---|---|---|---|
| A. In the SDK command processor (emulated renderer) | gbmp marks the point before `COverlay_render` with a write the command processor recognises (e.g. a scratch register through the guest D3D, so it stays in ring order); the SDK then runs a compute pass on the host render targets bound at that point (colour + depth from the render target cache, at the resolution scale), with both matrices passed from gbmp per frame | recon 3-4 days (trace targets, formats, depth validity at that point), D3D12 pass 1-2 weeks, Vulkan + tuning (blur length for 30 FPS, cuts, menus, split-screen views) 1 week: **3-5 weeks** | the render target cache's EDRAM ownership (the pass must see the current content), the ring marker, reversed/float depth, an SDK patch in a complex area |
| B. In the native renderer (branch `native-render`) | the renderer owns the scene targets and the pass order; pgr4-native already reconstructs motion | **2-4 days** once its world and post-effect stages exist | depends on the native renderer plan |
| C. Presenter-level on the final image | not viable without a HUD mask (HUD smeared) | - | - |

Recommendation: do camera motion blur as part of the native renderer's effects stage if that plan
goes ahead; otherwise option A, 3-5 weeks, after confirming in the recon days that the depth is
still valid when the overlay starts.

## 6. Open points

- 120 Hz, 144 Hz and VRR not tested (only a 60 Hz monitor available).
- Remaining stalls with warm storage (6 per match on D3D12): not analysed further (candidates:
  depth-only pipelines are compiled synchronously because the SDK's async compilation requires a
  pixel shader, `pipeline_cache.cpp`; texture uploads).
- Title-thread hitches at wave changes (content loading) are unchanged.
- The ~17 ms between the title's Flip and the GPU swap (the D3D swap waits for the next vblank, as on
  the console) is the largest fixed latency left; removing it would change console semantics and was
  not attempted.
- Measured with RivaTuner Statistics Server running; it was not isolated as a factor.
