# Third-party notices

The repository's own code does not include third-party source files. The programs built from it
(`gbmp.exe`, `gbmp_launcher.exe`) are linked with the components below; their sources are taken
from the ReXGlue SDK checkout (`rexglue-sdk/`, `rexglue-sdk/thirdparty/`), which is not part of this
repository.

| Component | Used in | License |
|---|---|---|
| [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) (runtime DLLs `rex*.dll`, headers) | `gbmp.exe` | BSD 3-Clause |
| [SDL3](https://github.com/libsdl-org/SDL) (`SDL3.dll`) | `gbmp.exe`, `gbmp_launcher.exe` | zlib |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.5 (core, SDL3 and Direct3D 11 backends) | `gbmp_launcher.exe` (and the SDK's overlay) | MIT |
| [toml++](https://github.com/marzer/tomlplusplus) | `gbmp_launcher.exe` (and the SDK) | MIT |
| [stb_image](https://github.com/nothings/stb) | `gbmp_launcher.exe` (achievement icons) | MIT / public domain |
| Vulkan headers ([Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers), from the Vulkan SDK) | `gbmp_launcher.exe` (adapter list; the loader is opened at run time) | Apache 2.0 / MIT |

The full license texts are in the corresponding `LICENSE` files of those projects
(`rexglue-sdk/LICENSE`, `rexglue-sdk/thirdparty/*/LICENSE*`).

## References consulted, nothing copied

- [crackdown-xbox360-recompiled](https://github.com/saulob/crackdown-xbox360-recompiled)
  (`src/launcher.cpp`): **GPL-2.0**, not compatible with this project's permissive licensing. It was
  read as an example of a launcher for a ReXGlue title (which settings such a launcher exposes);
  no code, text or assets were taken from it. `gbmp_launcher` is written independently and differs
  in structure (separate exe, SDL3 + Direct3D 11, own settings file).
- Other read-only references in `refs/` are listed in the reports that used them.
