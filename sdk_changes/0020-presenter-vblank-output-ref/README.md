# 0020-presenter-vblank-output-ref

Upstream backport: ReXGlue commit 0e2b759a (v0.15.0), "fix(gpu): use local dxgi_output reference in Presenter::DXGIUITickThread".

`Presenter::DXGIUITickThread` took a local reference to the DXGI output, released the lock, and then called `WaitForVBlank()` on the shared member `dxgi_ui_tick_output_` anyway. Another thread can reset or replace that member while the lock is released, for example when the window moves to another monitor or a display is unplugged. The wait then uses a released output. The thread runs with `gpu.vblank_source=display` (patch 0006), which gbmp uses.

Fix: wait on the local reference.

File: src/gpu/xenos/host/presenter.cpp (1 line). Approved by the owner 2026-12-14.
