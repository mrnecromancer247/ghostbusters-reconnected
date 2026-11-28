# 0015 - command stream gate

`rex::gpu::SetCommandStreamGate(tag, wait)` (rexgpu.dll): at each kick (the title writes the ring
buffer's write pointer, `CommandProcessor::UpdateWritePointer`, on the title's thread) the tag
function's value is stored; the command processor thread calls `wait(tag)` before it executes the
commands up to that kick. Without a gate (the default) nothing changes.

Why: gbmp's native renderer can draw on a thread of its own (the draw worker, `gbmp.nr_draw_worker`):
the title's thread only records each Direct3D call, and the worker reads the vertex/index buffers,
textures and constants later. With `gpu.driver=null` the fences the title waits on before it reuses
that memory are written by the command processor as it runs the stream; the gate holds a kick's
commands (and the read pointer write-back) until the worker has drawn every call recorded before the
kick, so memory is reused only after it was drawn. gbmp sets the gate with the worker's record count
(`RecordedCalls`) and wait (`WaitForRecordedCalls`).

rexgpu.dll is a module the runtime loads (the SDK install has no import library for it): gbmp looks
the export up by its decorated name (`src/nr/guest_alloc.cpp`).

Files: include/rex/gpu/graphics_system.h, src/gpu/graphics_system.cpp,
src/gpu/xenos/command_processor.h/.cpp. Approved by the project owner (2026-11-28, performance task).
