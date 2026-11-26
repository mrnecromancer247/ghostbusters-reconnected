# 0014 - gpu.present_every

`gpu.present_every = N` (1..8, default 1): the D3D12 command processor draws every guest frame but
presents only every Nth (`IssueSwap` returns before the presenter for the others). A comparison aid:
with gbmp's native renderer in its own window (`gbmp.nr_window`) and the engine at 60 Hz
(`gbmp.native_hz=60`), `gpu.present_every=2` shows the emulated picture at the console's 30 fps beside
the native one at 60, from one game.

Files: include/rex/gpu/graphics_system.h, src/gpu/xenos/xenos_graphics_driver_base.h/.cpp,
src/gpu/xenos/d3d12/command_processor.cpp. On top of 0006. Requested by the project owner (2026-11-27).
