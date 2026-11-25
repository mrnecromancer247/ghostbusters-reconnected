# 0004 - guest vblank rate independent of presentation vsync

Approved by the project owner (2026-11-25; not network related).

## Problem

`gpu.vsync` controlled two things at once:

- presentation: the presenter waits for the display's vertical blank (no tearing);
- the guest: the `GPU VSync` thread raises the title's vblank interrupt at the title's refresh rate
  (60 Hz) with vsync and every 1 ms without, and the command processor sleeps instead of spinning
  in wait-for-register commands when vsync is on.

With the decoupled renderer of gbmp (FPS stages 2-5) the title presents up to twice per 33 ms tick.
With `gpu.vsync=true` the guest's swaps are released on its 60 Hz vblanks and every present waits
for one: as soon as a tick (simulation + draw) takes longer than one refresh, frames slip to the
next vblank and the frame rate falls to ~40. With `gpu.vsync=false` the guest is free but the
display tears.

## Change

New setting `gpu.guest_vblank_hz` (default 0):

- 0: as before, the guest follows `gpu.vsync` (refresh rate with vsync, 1000 Hz without);
- N: the guest's vblank interrupts come at N Hz whatever `gpu.vsync` is. With N above the title's
  refresh rate the command processor spins (backs off) as without vsync.

`gpu.vsync` keeps controlling presentation only when `guest_vblank_hz` is set. Recommended for gbmp:
`--gpu.vsync=true --gpu.guest_vblank_hz=1000` (no tearing, the title does not wait for the display).

Files: `include/rex/gpu/graphics_system.h` (setting), `src/gpu/xenos/xenos_graphics_driver_base.h/.cpp`
(`GetGuestVblankHz`, `IsGuestVblankPaced`, vblank thread interval), `src/gpu/xenos/command_processor.cpp`
(wait back-off decision).
