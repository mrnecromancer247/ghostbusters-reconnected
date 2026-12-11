# Third-party notices

**License of this project:** GNU General Public License v3.0 or later (`GPL-3.0-or-later`, text in
[`LICENSE`](LICENSE)), chosen by the owner on 2026-11-26 so that code of the GPL-3 native renderer
references (ng2recomp, and also UnleashedRecomp / Xerenge) can be ported with its authorship kept.
Every file ported from another project keeps a header naming its source, its authors and its
license, and is listed in the table "Ported or derived code" below.

Third-party source files in the repository are listed under "Ported or derived code". The programs built from it
(`GBReconnected.exe`, `GBReconnected_Launcher.exe`) are linked with the components below; their sources are taken
from the ReXGlue SDK checkout (`rexglue-sdk/`, `rexglue-sdk/thirdparty/`), which is not part of this
repository.

| Component | Used in | License |
|---|---|---|
| [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) (runtime DLLs `rex*.dll`, headers; `rexglue.exe` CLI) | `GBReconnected.exe`; `GBReconnected_Setup.exe` runs `rexglue.exe init achievements` | BSD 3-Clause |
| [SDL3](https://github.com/libsdl-org/SDL) (`SDL3.dll`) | `GBReconnected.exe`, `GBReconnected_Launcher.exe` | zlib |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.5 (core, SDL3 and Direct3D 11 backends) | `GBReconnected_Launcher.exe` (and the SDK's overlay) | MIT |
| [toml++](https://github.com/marzer/tomlplusplus) | `GBReconnected_Launcher.exe` (and the SDK) | MIT |
| [stb_image](https://github.com/nothings/stb) | `GBReconnected_Launcher.exe` (achievement icons) | MIT / public domain |
| [Oswald](https://github.com/googlefonts/OswaldFont) (c) 2016 The Oswald Project Authors: static instances (Oswald Medium, Oswald Bold) made with fontTools from the variable font of [google/fonts](https://github.com/google/fonts); [IBM Plex Sans](https://github.com/IBM/plex) Regular (c) 2017 IBM Corp., Reserved Font Name "Plex", IBM's own file, unchanged. In `work/gbmp/launcher/fonts/`, embedded; `fonts/OFL-*.txt` in the package | `GBReconnected_Launcher.exe` (Oswald: the header title; Plex: all text), `GBReconnected_Setup.exe` (Plex) | SIL Open Font License 1.1 |
| Vulkan headers ([Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers), from the Vulkan SDK) | `GBReconnected_Launcher.exe` (adapter list; the loader is opened at run time) | Apache 2.0 / MIT |
| [plume](https://github.com/renderbag/plume) by renderbag (ng2recomp's fork, `deps/plume` at e1fdf55) | `GBReconnected.exe` (native renderer: Vulkan layer) | MIT |
| [XenosRecomp](https://github.com/hedge-dev/XenosRecomp) (ng2recomp's fork + `deps_changes/xenosrecomp` patches; `shadercompiler/XenosRecomp.exe`, `LICENSE.md` beside it) | the launcher's "Build shader cache" step | MIT |
| [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) (`shadercompiler/dxcompiler.dll`) | XenosRecomp | University of Illinois/NCSA |
| [{fmt}](https://github.com/fmtlib/fmt) (`shadercompiler/fmt.dll`) | XenosRecomp | MIT |
| [SMAA](https://github.com/iryoku/smaa) (c) Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro, Diego Gutierrez (`SMAA.hlsl`, `Textures/AreaTex.h`, `SearchTex.h`, from `deps/smaa` at 71c806a, unchanged) | `GBReconnected.exe` (native renderer: SMAA 1x on the final picture) | MIT |
| [AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) 2.4.0 (ffx-api headers, `amd_fidelityfx_loader_vk.dll`, `amd_fidelityfx_upscaler_vk.dll`, AMD's signed binaries, unchanged) | `GBReconnected.exe` (native renderer: Neural AA FSR 3.1.6 / FSR 4) | MIT |
| [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS) 310.9.16 (NGX headers, `nvsdk_ngx_d.lib`; `nvngx_dlss.dll`) | only `gbmp_dlss.dll`, the DLSS plugin (`work/gbmp/src/nr/dlss_plugin`, MIT), released as its own file and downloaded by the launcher with NVIDIA's `nvngx_dlss.dll`; not in `GBReconnected.exe` nor in the package | NVIDIA RTX SDKs license |

The full license texts are in the corresponding `LICENSE` files of those projects
(`rexglue-sdk/LICENSE`, `rexglue-sdk/thirdparty/*/LICENSE*`).

## Ported or derived code

| Source | License | What | Where |
|---|---|---|---|
| [ng2recomp](https://github.com/gamboozino/ng2recomp) (c) gamboozino and contributors | GPL-3.0-or-later | the native renderer (its Vulkan renderer `gpu/video.cpp` and helpers, adapted; each file keeps a header naming its source), the XDK D3D function map method and names (`docs/d3d-map-*.md`), device layout; its forks of plume and XenosRecomp (`deps/`, README step 2a) | `work/gbmp/src/nr/ng2/`, `work/gbmp/src/gbmp_d3dtrace.cpp`, `tools/nr/match_ng2.py`, `reports/d3d_map.md` |
| [pgr4-native](https://github.com/shaunsingh/pgr4-native) | MIT | the D3D register-shadow table and entry-point scan method (`scripts/analysis/scan_d3d_surface.py`), re-implemented | `tools/nr/gen_index.py`, `reports/d3d_map.md` |
| [libmspack](https://www.cabextract.org.uk/libmspack/) (c) Stuart Caie | LGPL-2.1 | `lzxd.c` copied with one switch (no pad byte after odd-length uncompressed blocks, as some XMemCompress streams); `system.c` built from the SDK checkout | `tools/nr/podx/lzxd_xmem.c`, built into `tools/nr/podx`, `GBReconnected_Launcher.exe` (shader cache step) and `GBReconnected_Setup.exe` (Title Update delta patch: `lzxd_xmem_set_reference`) |

## References consulted, nothing copied

- [crackdown-xbox360-recompiled](https://github.com/saulob/crackdown-xbox360-recompiled)
  (`src/launcher.cpp`): **GPL-2.0-only**, which cannot be combined with GPL-3.0 code either. It was
  read as an example of a launcher for a ReXGlue title (which settings such a launcher exposes);
  no code, text or assets were taken from it. `gbmp_launcher` is written independently and differs
  in structure (separate exe, SDL3 + Direct3D 11, own settings file).
- Other read-only references in `refs/` are listed in the reports that used them.
