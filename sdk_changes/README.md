# Changes to rexglue-sdk (base: commit ebac1cf, v0.11.0)

Each patch has its own folder: `NNNN.diff` (apply from the `rexglue-sdk` root: `git apply sdk_changes\NNNN-...\NNNN.diff`) and a `README.md`.
Rule agreed with the project owner (2026-11-24): minimal network-related SDK fixes may be made without separate approval, each as its own patch; any other SDK change needs approval.

| Patch | Files | Summary |
|---|---|---|
| 0001-wsawaitformultipleevents-waitall | src/xam/xam_net.cpp | `fWaitAll` was passed as an NT WAIT_TYPE (WaitAll/WaitAny inverted) |
| 0002-socket-address-hooks | include/rex/xam/socket_hooks.h (new), src/xam/socket_object.cpp | address/port hooks for bind/send/receive/getsockname (VDP port and peer address translation) |
| 0003-socket-traffic-hook | include/rex/xam/socket_hooks.h, src/xam/socket_object.cpp | traffic counter hook (size of every datagram sent/received) for statistics; on top of 0002 |
| 0004-guest-vblank-rate | include/rex/gpu/graphics_system.h, src/gpu/xenos/xenos_graphics_driver_base.h/.cpp, src/gpu/xenos/command_processor.cpp | `gpu.guest_vblank_hz`: the title's vblank rate independent of presentation vsync (approved, not network) |

Build/install after changes: `step4_sdk.bat` (Release, `cmake --install` into `rexglue-sdk\out\install\win-amd64`), then `step4_gbmp.bat build`.
