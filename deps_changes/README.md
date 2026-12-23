# Changes to third-party dependencies other than the SDK

Each patch has its own folder with `NNNN.diff`, applied from the dependency's root
(`git -C deps\<name> apply ..\..\deps_changes\<name>\NNNN-...\NNNN.diff`). Pins are in README.md, step 2a.

| Dependency | Patch | Summary |
|---|---|---|
| XenosRecomp (gamboozino `ng2` @ a940b38) | 0001-binary-cache | an output path ending in `.bin` writes a binary shader cache ("GBSC" v1: entries + zstd SPIR-V) instead of C++, so the cache is built on the player's machine and loaded at run time (`work/gbmp/src/nr/nr_window.cpp`) |
| XenosRecomp | 0002-float16-vertex-halves | `16_16_FLOAT` / `16_16_16_16_FLOAT` vertex elements: x from the high half of the endian-swapped word (our FLOAT16_2 texture coordinates came out with u and v exchanged: every texture drawn transposed). Rebuild the shader cache after applying |
| XenosRecomp | 0003-relative-constant-mask | a relatively addressed constant array marks only its own registers (its constant table entry) in the shader's float constant mask, not the whole file: median 5 registers a shader instead of 256 for most; frame interpolation's matching 29 -> 5 ms a frame, smaller constant uploads. Rebuild the shader cache after applying |
| XenosRecomp | 0004-cube-operand-swizzle | the `cube` instruction takes its first operand with the operand's swizzle and the direction as (z, w, x) of it (the compiler writes `cube rD, rS.zzxy, rS.yxzz`), as Xenia does; the bare register gave the wrong direction where rS did not hold it in .xyz (light probe cube maps: objects lit from the wrong side). Rebuild the shader cache after applying |
| XenosRecomp | 0005-parallel-zstd | the binary cache's zstd (level 19) runs on one worker thread per core: the single-threaded compression was the last ~80 s of a 438 s build on a 12700H (now ~15 s, 362 s in all); same format, the cache need not be rebuilt |
| plume (gamboozino `ng2` @ e1fdf55) | 0001-ffx-device-features | VK_KHR_compute_shader_derivatives, VK_EXT_subgroup_size_control, VK_KHR_shader_float16_int8 and VK_KHR_16bit_storage with their features enabled when offered: AMD FidelityFX (FSR 3.1) picks shader variants from the physical device and assumes them enabled |
| plume | 0003-per-present-mode | VK_EXT / VK_KHR_swapchain_maintenance1 (with the surface extension of the same name) enabled when offered: a FIFO swapchain whose presents may each be Immediate (`setPresentModeSwitch`, `setPresentImmediate`), used by V-Sync Adaptive; exclusive full screen disallowed for swapchains with Immediate (the NVIDIA driver took the display from the compositor, and the picture could stay on an old frame after Alt+Tab) |
