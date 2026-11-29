# Changes to rexglue-sdk (base: commit ebac1cf, v0.11.0)

Each patch has its own folder: `NNNN.diff` (apply from the `rexglue-sdk` root: `git apply sdk_changes\NNNN-...\NNNN.diff`) and a `README.md`.
Rule agreed with the project owner (2026-11-24): minimal network-related SDK fixes may be made without separate approval, each as its own patch; any other SDK change needs approval.

| Patch | Files | Summary |
|---|---|---|
| 0001-wsawaitformultipleevents-waitall | src/xam/xam_net.cpp | `fWaitAll` was passed as an NT WAIT_TYPE (WaitAll/WaitAny inverted) |
| 0002-socket-address-hooks | include/rex/xam/socket_hooks.h (new), src/xam/socket_object.cpp | address/port hooks for bind/send/receive/getsockname (VDP port and peer address translation) |
| 0003-socket-traffic-hook | include/rex/xam/socket_hooks.h, src/xam/socket_object.cpp | traffic counter hook (size of every datagram sent/received) for statistics; on top of 0002 |
| 0004-guest-vblank-rate | include/rex/gpu/graphics_system.h, src/gpu/xenos/xenos_graphics_driver_base.h/.cpp, src/gpu/xenos/command_processor.cpp | `gpu.guest_vblank_hz`: the title's vblank rate independent of presentation vsync (approved, not network) |
| 0005-cas-present-effect | src/gpu/xenos/xenos_settings.h, src/gpu/xenos/host/presenter.h/.cpp, src/gpu/xenos/host/d3d12/d3d12_presenter.h/.cpp, shaders (new) | `gpu.xenos.present_effect = cas`: AMD FidelityFX CAS resampling of the guest output, D3D12 (approved, not network) |
| 0006-frame-pacing | include/rex/frame_pacing.h, src/base/frame_pacing.cpp (new), src/gpu/xenos/display_vblank.h (new), xenos_graphics_driver_base.h/.cpp, host/presenter.h/.cpp, host/d3d12/d3d12_presenter.h/.cpp, command_processor.cpp, graphics_system.h/.cpp | `gpu.vblank_source=display` (guest vblank from the monitor's vblank), `gpu.vblank_display_offset_ms`, `gpu.max_frame_latency` (D3D12), `gpu.pacing_log` event log; on top of 0005 (approved, smooth-30 task) |
| 0007-separate-shader-storage | src/gpu/xenos/d3d12/pipeline_cache.cpp, src/gpu/xenos/vulkan/pipeline_cache.cpp | shader storage `<title>.d3d12.xsh` / `<title>.vk.xsh`: switching `gpu.driver` no longer erases the other backend's shader cache (approved) |
| 0008-cas-live-controls | src/gpu/xenos/xenos_settings.h, src/gpu/xenos/host/presenter.cpp, src/ui/overlay/settings_overlay.cpp | `gpu.xenos.present_cas` checkbox (replaces `present_effect`), sharpness slider, present settings apply without restart (approved) |
| 0009-achievement-sound | include/rex/ui/ui_system.h, src/ui/overlay/achievement_sound.h (new), achievement_toast.h/.cpp | achievement toast that rises at the bottom centre (`ui.achievement_toast_style`), unlock sound: built-in synthesized two-note octave chime or a WAV file (`ui.achievement_sound*`) (approved) |
| 0010-achievement-icon-path | src/xam/achievement_manager.cpp | achievement icon paths resolved against the directory of achievements.toml (icons were never shown) (approved) |
| 0011-achievement-icon-texref | src/ui/overlay/achievement_overlay.cpp, achievement_toast.cpp | icons passed to ImGui via GetTexRef(); the void* constructor crashed D3D12 on the first drawn icon (approved; after 0009) |
| 0012-achievement-only-listed | src/xam/achievement_manager.cpp | top-level only_listed = true in achievements.toml drops XDBF achievements missing from the file (F7 shows the 10 MP ones) (approved; after 0010) |
| 0013-hid-user-device | include/rex/hid/input_system.h, src/hid/assignment.cpp, input_internal.h, input_system.cpp | `hid.user_device`: the pad that plays as user 0 (`xinput:N`, `pad:VVVV:PPPP:SERIAL`, `name:NAME[#K]`); other pads become users 1-3 (approved; launcher controller choice) |
| 0014-present-every | include/rex/gpu/graphics_system.h, src/gpu/xenos/xenos_graphics_driver_base.h/.cpp, src/gpu/xenos/d3d12/command_processor.cpp | `gpu.present_every`: D3D12 presents only every Nth guest frame (emulated 30 fps beside the native 60 from one game) (requested by the owner) |
| 0015-command-stream-gate | include/rex/gpu/graphics_system.h, src/gpu/graphics_system.cpp, src/gpu/xenos/command_processor.h/.cpp | `rex::gpu::SetCommandStreamGate`: the command processor runs a kick's commands (fences) once the host renderer's draw worker has drawn the calls recorded before it (approved, performance task) |
| 0016-register-sharing-locals | src/codegen/builder/context.cpp, builder_context.h, src/codegen/function_graph.cpp | codegen: with `non_argument_as_local`, register sharing functions (SEH funclets) keep r0/r11/r12 in ctx and the parent syncs them before the call (gbmp crashed at boot with the register-locals flags) (approved, performance task) |
Build/install after changes: `step4_sdk.bat` (Release, `cmake --install` into `rexglue-sdk\out\install\win-amd64`), then `step4_gbmp.bat build`.
