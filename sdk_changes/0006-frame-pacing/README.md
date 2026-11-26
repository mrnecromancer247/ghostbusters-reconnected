# 0006 - Frame pacing: display vblank source, frame latency limit, pacing event log

Approved by the project owner as part of the smooth-30 task (2026-11-25: "even presentation every
33.33 ms, as a setting"). Not network related. Applies on top of 0001-0005 (0005 touches the same
presenter files). Measurements: `reports/smooth30.md`.

## Why

The SDK delivers the guest vertical blank from a host timer at exactly 60.000 Hz, while the monitor
runs on its own clock (measured 59.98-60.01 Hz here). The title swaps every second guest vblank and
the presenter shows each swap at the next display refresh, so the phase of the swaps against the
display drifts (about 1.5 ms per minute measured). When it crosses a display vblank, frames are shown
for 1 or 3 refreshes instead of 2 for a while: visible judder every several minutes (up to 15 % of
the frames of a 27 s window in a match).

## Change

New settings (`gpu.*`, `include/rex/gpu/graphics_system.h`):

| Setting | Default | Meaning |
|---|---|---|
| `vblank_source` | `timer` | `display`: the guest vblank is every Nth vblank of the monitor that shows the window (`IDXGIOutput::WaitForVBlank` on a vblank thread), N = refresh / 60 when the refresh is a multiple of 60 Hz; otherwise, while the window is minimized, or when no DXGI output is found, the timer is used. Live. |
| `vblank_display_offset_ms` | 4.0 | with `display`: delay of the guest vblank after the display's, so the title's swap reaches the presenter in the middle of a refresh, not next to the vblank where DWM latches (with 0 the Present landed 0.6-3 ms after the vblank). Live. |
| `max_frame_latency` | 0 | D3D12: swap chain with `FRAME_LATENCY_WAITABLE_OBJECT`, `SetMaximumFrameLatency(n)`, the paint waits for the object first. 0 = DXGI default. Restart. |
| `pacing_log` | empty | path of a frame pacing event log (one CSV line per event, `rex::pacing` in rexbase): guest vblanks, display vblanks, command processor swaps, paint begin / end with the guest output generation, DXGI frame statistics, latency waits; titles add their own events. A probe thread logs the window monitor's vblanks while it is on. Startup only. |

Files:

- `include/rex/frame_pacing.h`, `src/base/frame_pacing.cpp` (new, rexbase): the event log
  (`rex::pacing::Open/Record/Note/Now`), opened shared so it can be read while the title runs.
- `src/gpu/xenos/display_vblank.h` (new): `DisplayVblankClock` (monitor of the window, DXGI output,
  refresh divider, fallback on failures and minimized windows; probe mode for the log).
- `src/gpu/xenos/xenos_graphics_driver_base.h/.cpp`: window handle kept from `SetSurface`; the vsync
  thread uses the display clock when `vblank_source=display` (and vsync is on); probe thread when the
  log is on; `GetMaxFrameLatency`, `GetDisplayVblankOffsetMs`, `IsDisplayVblankSource`.
- `src/gpu/xenos/host/d3d12/d3d12_presenter.h/.cpp`: waitable swap chain and latency limit,
  `ResizeBuffers` with the creation flags, frame statistics event after each Present.
- `src/gpu/xenos/host/presenter.h/.cpp`: guest output generation counter, paint begin / end events,
  `GetMaxFrameLatency`.
- `src/gpu/xenos/command_processor.cpp`: swap event.
- `src/gpu/graphics_system.cpp`: opens the log at start. `src/base/CMakeLists.txt`: new source.

Not done: frame latency limit for the Vulkan presenter (Vulkan keeps FIFO with its image count);
`display` uses DXGI and therefore exists on Windows only.

## Not changed, but found

- `gpu.vsync=false` also switches the guest vblank to 1 kHz (`xenos_graphics_driver_base.cpp`): the
  title then runs uncapped and its simulation with it (88-104 simulation steps per second measured in
  a match). Do not use it with this title.
- Persistent shader storage is off unless `app.cache_root` is set (empty by default). gbmp now sets a
  default; see `reports/smooth30.md`.
