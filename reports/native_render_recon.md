# Native renderer (hybrid with emulation): reconnaissance

Date: 2026-11-25. Branch `native-render`. Recon only: nothing is implemented, no game or reference
project was run. All reference repositories are shallow clones in `refs/` (git-ignored, read only).

Note on languages: the brief asked for an English copy in `reports/en/`. Since commit d8c45ac the
documents themselves are in English and `reports/en/` no longer exists, so this file is the only
copy.

## 0. Summary

- Our game draws through a thin, single-threaded engine layer (`rendd3d.cpp`, an "APIDLL"
  abstraction of PC heritage) that calls **70 distinct functions** of the statically linked
  **XDK 2.0.7978 D3D9** library. The library is one contiguous block (~0x828E0000-0x8292FFFF,
  ~2,090 functions, 139 entry points called from game code). This is the same shape as
  PGR4 and Army of Two, both of which now render natively on ReXGlue.
- The closest reference by far is **pgr4-native** (MIT, ReXGlue, hooks the guest D3D library
  functions, keeps the Xenos plugin in the same binary, a debug window for side-by-side, F9 live
  switch, fall-back to the plugin on failure). Its tooling (`scan_d3d_surface.py`) and most of its
  modules are generic Xenos-to-D3D12 code that can be taken almost directly.
- **plume** and **XenosRecomp** are both MIT and usable, but neither is needed for the first
  stages: we are Windows/D3D12 only, and ReXGlue's own DXBC shader translator (used by
  pgr4-native at runtime) covers features our game needs and XenosRecomp lacks (memexport,
  integer constants, full control flow). XenosRecomp is a later option for ahead-of-time shaders.
- Content to cover: ~1,500 unique shaders (≈900 VS / ≈630 PS microcode, plus 42 + 41 hand-written
  engine shaders in the XEX), predicated tiling with MSAA, shadow maps / cube shadows / stencil
  shadows, an HDR chain with a CPU-read luminance (likely), memexport from a pixel shader,
  Ogg Theora videos converted with a YCrCb shader, mirrors, metaballs.
- Rough size: 15-25k lines of our own code (references: pgr4-native 21k + 53 SDK patches,
  Army of Two 18k, Xerenge 35k). Rough time: first pass in the debug window in 3-4 weeks
  (after a ~1 week instrumentation stage), the world in a further 1-2 months, effects 2-3 months.

## 1. Reference projects

Clones (HEAD at the time of the recon):

| Repo | Commit | Date |
|---|---|---|
| hedge-dev/UnleashedRecomp | 700bbd2 | 2026-11-18 |
| hedge-dev/XenosRecomp | 70a084c | 2026-11-14 |
| renderbag/plume | 230c502 | 2026-11-18 |
| shipa-2/Xerenge | f0337f4 | 2026-11-23 (v0.4.19) |
| shaunsingh/pgr4-native | 4886000 | 2026-10-29 |
| mchughalex/skate3recomp | f6e0ae8 | 2026-07-24 |
| OpenPortroid/ArmyOfTwoRecompilation | 91277af | 2026-11-21 (already present) |

**Which plume.** `renderbag/plume` is the upstream (not a fork, active, MIT, "Low-level rendering
hardware interface", originally written for RT64). `zolaware/plume` is a fork of it (used by
re:Blue, mentioned in Xerenge's notes); Xerenge and UnleashedRecomp use their own forks
(`shipa-2/plume-xerenge`, submodule in UnleashedRecomp). We cloned the upstream.

### 1.1 Overview table

| | UnleashedRecomp | Xerenge (Burnout Revenge) | pgr4-native (PGR4) | skate3recomp (Skate 3) | ArmyOfTwo (AO2) |
|---|---|---|---|---|---|
| SDK | XenonRecomp + own runtime | ReXGlue, fork `rexglue-xerenge` (v0.10.0 + upstream dev) | ReXGlue upstream `bd833a2` (2026-10-02) + 53 patches | ReXGlue, fork `rexglue-skate3` | ReXGlue + `sdk_changes` |
| License | GPL-3.0 | GPL-3.0 | MIT (ported Xenia/ReXGlue parts BSD-3) | **none** (all rights reserved) | MIT |
| Graphics API | plume (D3D12 / Vulkan / Metal) | plume (Vulkan, D3D12, Metal, Android) | raw D3D12 (Windows / Proton) | D3D12 and Vulkan (own) | raw D3D12 |
| Interception level | guest D3D functions **replaced** (42 `GUEST_FUNCTION_HOOK`) | own `IGraphicsSystem` plugin: 32 guest D3D hooks + its own walk of the PM4 ring | guest D3D functions hooked (originals still run), state read from the D3D device's register shadow | **engine scene level**: game render functions (mesh contexts, sort lists) hooked, scene rebuilt from game structures | **PM4 level**: own `NativeGraphicsSystem` consumes the ring buffer instead of the Xenos plugin |
| Hybrid | none (no emulation at all) | two plugins, chosen at start (`--xenos`) | yes: debug window beside the plugin, primary mode with `gpu_skip_draws`, F9 live switch, fall-back on failure and for XAM dialogs | yes: native output replaces the emulated frame, F5 live switch, falls back to emulation on error | chosen at start (`ao2_native_gpu=on/off`) |
| Shaders | XenosRecomp offline -> DXIL + SPIR-V embedded | XenosRecomp fork offline -> SPIR-V/DXIL; runtime-assembled shaders rebuilt from a recipe | ReXGlue DXBC translator at runtime, bool-specialised, async pipelines + pipeline cache | **hand-written HLSL ports** of the game's materials | own ucode -> HLSL translator, `D3DCompile` at runtime, async pipelines |
| EDRAM / resolve | none: real render targets, `StretchRect` and MSAA resolves through copy shaders | resolves queued and executed where the image exists; resolved images served by guest address | host RTs for EDRAM surfaces, compute resolves specialised per kind, deferred merged clears; predicated tiling avoided because draws are seen once at the API | n/a (own frame) | full EDRAM ownership / transfer emulation (tiles, colour<->depth aliases), resolves with exp bias and number-format conversion, CPU write-back of small resolves |
| Render code size | ~10k lines (`gpu/`) | ~33k (`plume_renderer/`) + 1.7k hooks | ~21k (`src/native`) + ~11k of SDK patches | ~78k (incl. 36k of embedded SPIR-V) | ~18k (`src/gpu`) |

### 1.2 Per project

**UnleashedRecomp** (Sonic Unleashed). The whole guest D3D API (CreateDevice, textures,
buffers, SetRenderTarget, Clear, Draw*, StretchRect, shaders, vertex declarations, Present) is
replaced by host implementations in one file (`gpu/video.cpp`, 7.9k lines) on plume; there is no
GPU emulation to fall back to. Shaders are translated offline by XenosRecomp and embedded.
Game-specific: CSD UI shaders, movie (SFD) via `MakePictureData` hook into its own movie shader,
MSAA resolve shaders, enhanced motion blur, gamma correction, ImGui overlay. Lesson: the cleanest
design when every D3D call is known; not a hybrid; GPL-3 code.

**XenosRecomp** (MIT, ~3.3k lines). Xenos ucode -> HLSL, then DXC -> DXIL/SPIR-V; cache keyed by
XXH3 of the ucode. Its README states the limits plainly: shader container reverse-engineered only
as far as Sonic needed, dynamic register indexing and integer constants unimplemented, **memory
export unimplemented**, mini-fetch and fetch bindings unimplemented, vertex locations hardcoded
for Sonic, bool constants limited to 16 per stage, texture fetch LOD/filter overrides mostly
missing, R11G11B10 / uint semantics handled with Sonic-specific assumptions. "Do not expect the
recompiler to work out of the box." Needs the constant tables in the containers (our shaders have
them, see 3.4).

**plume** (MIT, ~17k lines). RHI over D3D12, Vulkan and Metal; "bring your own compiler" for
shaders; not declared production-ready (barrier/transition management still being refined).
Xerenge's notes record a real integration trap: plume statically links volk, whose Vulkan
function-pointer globals shadowed the loader's inside the ReXGlue process and broke the title
until plume was moved into its own plugin library.

**Xerenge** (Burnout Revenge). The most complete plume renderer on ReXGlue. It implements the
SDK's `IGraphicsSystem` as its own plugin (`rexgpu-plume`), maps the GPU MMIO range itself,
consumes the ring instantly (PM4/EDRAM bypassed) while guest D3D hooks (`plume_d3d_hooks.cpp`)
report shader creation, draws, clears, resolves and frame end through extra methods its SDK fork
added to `IGraphicsSystem`. Shaders are translated offline (XenosRecomp fork); shaders the title
assembles at runtime are rebuilt from the disc with a hash/patch recipe. Plume and the Xenia-
derived `xenos` plugin are both kept; the choice is made at start. Extras: FXAA/SMAA/CAS, frame
generation, ETC2 re-encode on phones, a 1-step "probe" for shader registers. GPL-3.

**pgr4-native** (PGR4). Hooks the outermost guest D3D draw/clear/resolve/Swap with `REX_HOOK_RAW`
at addresses generated by `scripts/analysis/scan_d3d_surface.py`; every hook calls the original,
so the guest device and its register shadow stay as the game expects, then reads the Xenos
register state from the device (0x5000-register file, dirty masks) and records D3D12 work on a
render thread (+ list thread, untile workers, pipeline workers, pacer). Reasons it gives for the
D3D level over PM4: complete state per draw without parsing packets; with **predicated tiling**
each draw arrives once (PM4 would show one replay per EDRAM tile); the Xenos plugin stays in the
binary. Modes: `--pgr4_native` (debug window beside the plugin, PSNR comparison of captures),
`--pgr4_native_primary` (game window, SDK patch 0031 `gpu_skip_draws`: the command processor
still runs fences and interrupts but skips draws/copies/clears/shader loads/swaps), F9 hands the
game to the plugin at the next Swap and back (marks the guest D3D state dirty, resyncs the state
tracker), automatic hand-over while a XAM dialog is up and on failure. Shaders: ReXGlue's DXBC
translator, specialised per draw for bool constants and texture signs, async pipeline compile,
pipeline library + stored list prewarmed per session. Resolves: compute shaders specialised per
kind. Also occlusion queries counted natively (light flares), FSR upscaling / frame generation,
HDR10, frame pacer. The best documented of all (`docs/architecture.md`). Built on an SDK commit
334 commits older than ours (v0.11.0), so its 53 SDK patches would need rebasing; the ones that
matter to a renderer are 0031 (`gpu_skip_draws`), 0049 (external occlusion queries), 0050
(motion vectors), 0021/0022 (translator fixes), 0030 (gamma ramp accessor).

**skate3recomp** (Skate 3). A different approach: a "data-driven scene renderer". It hooks the
game's own render functions (mesh render, scene-view sort lists) to capture mesh contexts, walks
the game's structures into its own scene description and renders it with **hand-written ports
of the game's materials** (world, characters, vehicles, water), plus its own shadows (contact-
hardening sun shadows), SSAO, SSR, bloom, volumetrics. The result replaces the emulated frame via
an SDK-fork hook (`NativeGuestOutput`); F5 switches live, errors fall back to emulation. Highest
quality ceiling, highest cost, completely game specific. **No license file and no license on the
SDK fork: nothing can be copied**, only ideas.

**ArmyOfTwoRecompilation** (UE3). Replaces the Xenos plugin with its own `NativeGraphicsSystem`
that consumes PM4 from the ring on a dedicated XHostThread (interrupts must run synchronously,
WAIT_REG_MEM must block), with its own ucode -> HLSL translator compiled by FXC. Because it works
at PM4 level it re-implements EDRAM: ownership, colour/depth alias transfers, uniform-tile clears,
resolve exp bias and number-format conversion, CPU write-back of small resolves (the 1x1
luminance), resolution scale with fractional scales, occlusion queries on the GPU, polygon offset
fix for reversed Z. `docs/native_renderer.md` is a valuable list of Xenos pitfalls that apply to
any native renderer (most of which pgr4-native also hit). MIT; the same author as the reference
we already used for FPS work.

### 1.3 What we can reuse directly

| Component | From | License | Use |
|---|---|---|---|
| D3D surface scanner (`scan_d3d_surface.py`) | pgr4-native | MIT | change `LIB_LO/HI` and device offsets, generate our `d3d_surface.inc` |
| Guest state tracker, register file, `ReadDrawState` | pgr4-native `d3d_state` | MIT | almost as is (same XDK generation; device offsets to verify) |
| Draw path, pipelines, bindless textures, constants | pgr4-native `draw`, `pipeline_store` | MIT / BSD-3 | adapt |
| Render targets, resolves, geometry shaders (rect/quad lists), texture cache + untile | pgr4-native, ported from ReXGlue/Xenia | BSD-3 | adapt |
| SDK patches: `gpu_skip_draws`, external occlusion queries, gamma accessor | pgr4-native `patches/` | MIT (on BSD-3 SDK) | rebase onto v0.11.0, add to `sdk_changes/` as separate patches |
| ReXGlue DXBC shader translator | our SDK | BSD-3 | runtime translation, as pgr4-native |
| Xenos pitfalls list, EDRAM / resolve notes, resolution scale design | ArmyOfTwo docs | MIT | reference while debugging |
| XenosRecomp | hedge-dev | MIT | later, optional AOT shaders (needs fixes for our containers, memexport) |
| plume | renderbag | MIT | later, only if Vulkan / Linux / macOS become a goal |
| UnleashedRecomp `video.cpp`, Xerenge `plume_renderer/` | | GPL-3 | read only, unless we accept GPL-3 for the whole program |
| skate3recomp | | none | read only, no copying |

## 2. Our engine's graphics layer

Sources: profiler zone names of the title (`reports/fps_zones.txt` on `fps-wip`), the call graph
of the generated C++ (`tools/fps/cg.pkl`), memory cross-references (`memxref.pkl`), strings
referenced by each function, the XEX static library list and the POD archives. No run was made
for this recon; every number below is static unless marked "measured" (those come from the
FPS stage-1 profile in `reports/fps.md` on `fps-wip`).

### 2.1 Libraries and layers

- XEX static libraries: `D3D9`, `D3DX9`, `XGRAPHC` and the rest at **2.0.7978.3** (XDK of early
  2009). Shaders inside the materials were compiled by the XDK shader compiler 2.0.6274.
- Engine: Terminal Reality's engine, source paths `d:\ghost_mp\engine\directx\rendd3d.cpp` and
  `d:\ghost_mp\engine\graphics\rendgen3.h`. Error strings keep the names of its PC-style API
  abstraction: `APIDLLinitCard`, `APIDLLlockFrame`, `APIDLLsetShaderConstant`,
  `APIDLLtoggle` (the Flip).
- XDK D3D library: one block at about **0x828E0000-0x8292FFFF** (2,087 functions in the
  generated code; `VdInitializeRingBuffer` / `VdSwap` / `VdRetrainEDRAM` users at 0x8290B0C8,
  0x82901C50, 0x82920DF8). **139** of its functions are called from outside it.
- Callers of the D3D library by address band (call edges / distinct D3D functions):
  `826E-826F` 211 / up to 105 (rendd3d module plus 110 one-instruction wrappers at
  0x826E6000-0x826E7200 that nothing references directly); `8293` 47 / 30 and `8298` 36 / 20 (other libraries
  linked after D3D, probably D3DX / XGraphics / font or movie code: not identified yet);
  `828C-828D` 32 / 21; engine elsewhere (`8260`, `8274`, `827B`) 9 / 5.
- **rendd3d module** 0x826E7100-0x826F6400: 276 functions, of which only 29 are called directly
  from outside (75 call sites); the rest are reached through virtual calls (render packets,
  views). It calls **70 distinct D3D library functions**.
- Rendering is single-threaded on the guest main thread, in its own phase after the simulation
  (no render thread, no command queue): `CBaseView_createDisplayList` -> `renderDisplayList`
  -> post FX -> overlay -> Flip, then `CRenderPacket_resetDynamicRenderPackets`.

### 2.2 rendd3d API (zone name -> function)

| Zone | Function | Role (from strings / callees) |
|---|---|---|
| `rendd3d_setRenderStates` | `sub_826F4388` | per-draw: world->clip transform (`rendgen3_xformWorld2Clip` 826EF3B0), shader choice (`rendGen3_determineShaderProgramsToUse` 826F0CD8), set VS / PS / vertex declaration, constants (`rendgen3_setShaderConstants` 826F34C0) |
| `CRenderPacket_renderPacketList` | `sub_826F5ED8`, `sub_826F61A0` | draws a list of render packets (vertex buffers required, packet types) |
| `rendd3d_renderDynamicMeshBasis` | `sub_826F4B98` | `DrawIndexedPrimitive` |
| `rendd3d_renderQuadListXbox2` | `sub_826F56E0` (+826F57E0) | `BeginVertices` / `EndVertices` immediate quads |
| `rendd3d_createDynamicMeshBasis` | `sub_826F21F8` | dynamic VB/IB |
| `rendd3d_setMatrixPalette` | `sub_826F23A8` | bone palette constants |
| `rendd3d_transferDataToVolume` | `sub_826F22B0` | lock/unlock volume texture |
| `Export_begin/endXb2ExportFromPixelShader` | `sub_826F24E0` / `sub_826F2620` | **memory export from a pixel shader** (with PS `pexport_constant_value`) |
| `rendd3d_APIDLLtoggle`, `rendd3d_swap`, `rendd3d_waitForFence` | `sub_826F17E0` | engine Flip: resolve back buffer to the front buffer texture, `PersistDisplay`, Swap, wait for the previous frame's fence, 30 FPS pacing |
| `rendgen3_findAutoGenMaterialShaderSet` | `sub_826F2F90` etc. | material shader sets loaded from `.mtb` |
| (no zone) | `sub_826F3CE0` | device / back buffer / depth-stencil creation, MSAA types ("Unhandled MSAA type") |
| (no zone) | `sub_826F35C0` | render textures, cube render textures, shadow map / cube shadow depth buffers ("Unsupported shadow map size") |
| (no zone) | `sub_826F0FB8`, `826F11C8`, `826F1418`, `826F1CD0` | render texture, render cube, volume texture, generic texture creation |
| (no zone) | `sub_826F2698`, `sub_826F27C0` | create vertex / pixel shader from ucode |
| (no zone) | `sub_826ED518`...`sub_826EDEE8`, `826EEE58`, `826EEFD0`, `826F5308` | set render target / depth-stencil, `Resolve`, `End Tiling` (predicated tiling) |
| (no zone) | `sub_826EC188` | `APIDLLlockFrame` (scene begin) |

Other zones of the render phase: `rendd3d_polyList*`, `rendd3d_renderVertexBuffer*`,
`rendd3d_drawIndexedVerticesD3DL`, `rendd3d_present`, `rendd3d_waitForGPU`,
`rendd3d_updateBackBuffer`, `rendd3d_toggleHackLock`, `SRenderContext_renderMesh` /
`renderBoneMesh*` (826A9790, 826A9E00: CPU morph blending and vertex copies).

### 2.3 Passes of a frame (from zone names; order inside `renderScenes` still to be traced)

1. `CBaseView_createDisplayList` (1.63 ms measured): visibility, light lists, portal sets,
   `addToDisplayList` of every actor, particle (`CParticleFx_addToDisplayList`), cull and sort
   into the main scene, shadow scene and 2D lists. Shadow map scenes are set up here
   (`setupShadowMapScenes`).
2. `CBaseView_renderDisplayList` (5.42 ms measured on the guest CPU) -> `renderScenes` ->
   `renderOneScene` for: **shadow** (`createOneShadowMap`, `renderSpotShadowMap`,
   `renderCubeShadowMap` / `Face`, `renderOneScene_shadowGen2`), **mirror**
   (`renderOneScene_mirror`, `CMirrorGizmoManager_renderReflectionMaps`), **main**.
3. Main scene, forward multi-pass lighting: `opaqueZPrepare` (Z pre-pass), `opaqueAmbient`,
   `opaqueAccumulate` -> `opaqueAccumulateOneLight` (`_realLight` with shadow maps or
   `_cheapShadow`), `opaqueGen2OneNode`, `renderLitScene` / `renderLitSceneGen3`; then
   `transparentZPass` and `transparent`. `CBaseView_setPredication` and "End Tiling":
   **predicated tiling** (the scene is replayed per EDRAM tile) with MSAA.
4. Game-specific geometry in the same passes: `CGameView_renderSimple` /
   `renderShadowMapped` / **`renderStencilShadowed`** (stencil shadow volumes, `vstencil` /
   `pstencil`), `CGore_render(Splats)`, scorch decals (`scorch_renderAmbient` /
   `renderLight`), `CDeformableModel_renderDecals`, `Skybox_render`, `CPortalSet_renderFog`,
   `CWaterActorBase_renderCallbackGen2`, `CSPHFluid_render` and metaballs (slime: `pmetaball`
   in three passes), proton beams (`CBeamEffect_render` / `renderFlare`, `CQuadStrip_*`).
5. `CPostProcessFx_render` / `renderDOF` (0.08 ms CPU): bright pass, bloom, Gaussian blur,
   luminance downsample (`paverage_2x2/4x4`), `phdr_composite`, depth of field, radial blur,
   heat shimmer / distortion, black-and-white, quincunx.
6. `renderDisplayList2D`, `COverlay_render` (HUD, 0.11 ms), `CHUDPoly_draw`,
   `CBitFont_drawText`, `CMenuUI_render`, `CUIPolyNode_render`, `CGameBase_renderBrightness`.
7. Flip (`rendd3d_APIDLLtoggle`): resolve to the front buffer, Swap, then waiting for the
   previous frame's GPU work (`rendd3d_waitForFence`, 5.35 ms measured: the emulated GPU time).

### 2.4 Shaders and vertex formats

- **Hand-written engine shaders in the XEX:** 42 vertex shader names and 41 pixel shader names
  (`dirlight[_bone]`, `vlmap`, `vshadowmap[_bone]`, `vshadowcube[_bone]`, `vstencil`,
  `vparticle`, `vwater`, `vglass[_reflect]`, `vdistortion`, `vmetaball`, `tlvertex`, ...;
  `pbloom`, `pbright_pass_filter`, `phdr_composite`, `pdepth_of_field`, `pgaussian_blur`,
  `pradial_blur`, `pshadowmap`, `pshadowcube`, `pmetaball[_2nd/3rdpass]`,
  `pexport_constant_value`, `ycrcb_to_rgb`, ...). A scan of the image finds 37 VS + 42 PS
  shader containers (magic `0x102A1100/01`).
- **Material shaders:** 210 `.mtb` files (`MP_XB2PKGART` 137, `XB2PKGART` 73) hold **3,501
  shader containers**: by hash of the microcode **864 unique VS and 589 unique PS**. With the
  XEX shaders: **≈898 VS and ≈627 PS** unique microcode (66 containers did not parse with the
  layout assumed and are not counted). The containers carry D3DX constant tables (`cObjectToView`,
  `cFogParams`, `diffuse2DTex`, ...), which XenosRecomp needs. The engine also builds
  "auto-gen material shader sets" (`rendgen3`) from these files and picks a set per vertex type
  ("Can't find appropriate shader for vertex type '%s', MTB %d").
- **Vertex formats: not counted yet.** The vertex-shader input list did not parse with
  XenosRecomp's `VertexShader` layout (the words where Sonic's containers keep vertex elements
  hold interpolators here), so formats must come either from the `vfetch` instructions of the
  microcode or, more simply, from counting the vertex declarations the engine creates
  (`sub_826EBCA8`, `sub_826F3CE0`) in an instrumented run (stage 0). Engine vertex types are
  named by the shader names (`_bone` = skinned; `tlvertex`, `prelit`, `texgen`, `vlmap`,
  `cubic`, ...).
- Models: `.smb` (1,581 + 478 files), animated `.bfm`; textures `.tex` (8,229 + 2,928).
- **Videos:** 51 `.ogv` (Ogg Theora) in `video/`, decoded on the CPU; the YCrCb -> RGB
  conversion is a pixel shader (`ycrcb_to_rgb`), so a native renderer sees ordinary textured
  draws.

### 2.5 Features a native renderer must handle

| Feature | Evidence | Note |
|---|---|---|
| Predicated tiling + MSAA | `CBaseView_setPredication`, "End Tiling", "Unhandled MSAA type" | the reason to hook the D3D API and not PM4 (pgr4-native's argument) |
| Resolves into textures sampled later | many `Resolve` sites, render / cube / volume textures | exp bias and format conversion (AO2 notes) |
| CPU readback of GPU results | `paverage_*` chain; memexport | to verify: does the CPU read the luminance or exported values? AO2 needed CPU write-back |
| Memory export from PS | `Export_*Xb2ExportFromPixelShader`, `pexport_constant_value` | not supported by XenosRecomp; ReXGlue's translator supports memexport |
| Shadow maps, cube shadow maps, stencil shadow volumes | zones, shaders | stencil + two-sided stencil states |
| HDR chain, bloom, DOF, distortion | post shaders | float / `k_2_10_10_10_FLOAT`-style formats likely |
| Mirrors, water, glass reflections | zones, shaders | extra views |
| Particles, beams, quad lists | `CParticleFx`, `CQuadStrip`, `BeginVertices` | rect / quad lists need geometry shaders |
| UI and fonts | `COverlay`, `CBitFont`, `CMenuUI` | plain 2D draws |
| Videos | `.ogv`, `ycrcb_to_rgb` | plain textured draws |
| Gamma / brightness | `CGameBase_renderBrightness`, display gamma ramp | pgr4-native applies the gamma ramp at present |

## 3. Recommendation

### 3.1 Architecture

Base the design on **pgr4-native**:

- Same SDK, same kind of title (XDK D3D statically linked, predicated tiling, single render
  thread), MIT, and it already has exactly the hybrid we want (debug window -> primary with
  `gpu_skip_draws` -> live switch and fall-back).
- Hook the **XDK D3D library** functions (generic, every draw seen once, state read from the
  device register shadow), not PM4 (Army of Two: needs EDRAM emulation and tile replays) and
  not the scene (skate3: hand-ported materials, unlicensed).
- Use the **engine layer** (`rendd3d_*`, `CBaseView_*` zones and functions) only for pass
  markers, debugging (which pass a draw belongs to) and later enhancements (resolution scale,
  shadows, high FPS together with `fps-wip`), where engine meaning matters.
- Army of Two's docs serve as the checklist of Xenos pitfalls; Unleashed / Xerenge as reading.

### 3.2 Components

- **Shader translation:** ReXGlue's DXBC translator at runtime (as pgr4-native), with a pipeline
  cache and async compilation. It handles memexport, integer and bool constants and full control
  flow. XenosRecomp only later, if ahead-of-time translation is needed (it would need container
  fixes for our compiler version and memexport).
- **Graphics API:** D3D12 directly (Windows target; the SDK's D3D12 backend already in the
  process; pgr4-native and AO2 code is D3D12). plume is not needed now; it becomes interesting
  only for Vulkan / Linux / macOS, and must then live in its own library (volk symbol clash noted
  by Xerenge).
- **SDK patches** (separate patches in `sdk_changes/`, as for the network): `gpu_skip_draws`,
  external occlusion queries, gamma ramp accessor, rebased from pgr4-native onto v0.11.0.

### 3.3 License consequences

- MIT (pgr4-native, ArmyOfTwo, plume, XenosRecomp) and BSD-3 (ReXGlue / Xenia): code can be
  taken into our repository; keep copyright notices (a `THIRD_PARTY_NOTICES.md`, per-file headers
  naming the ported source, as pgr4-native does).
- GPL-3 (UnleashedRecomp, Xerenge): copying code makes the distributed program GPL-3 as a whole.
  Read for ideas only, unless we decide to license the project under GPL-3.
- skate3recomp: no license, so no rights to copy; ideas only.
- Our repository has no license file yet; choosing one (MIT / BSD-compatible) before taking
  third-party code would make the notices straightforward.
- Shaders are the game's code: like Xerenge and pgr4-native, never commit translated shaders,
  only translate from the user's own files at build or run time.

### 3.4 Plan by stages

Each stage ends with a report section, a commit and a stop, as for the network and FPS work.

| Stage | Content | Done when | Estimate |
|---|---|---|---|
| 0. Instrumentation | adapt `scan_d3d_surface.py` to our D3D block (0x828E0000-0x8292FFFF), name the 139 entry points and the device layout (register shadow offsets, dirty masks); per-frame trace of D3D calls with pass markers from the zones; count draws, vertex declarations, shader pairs, render target formats, resolves, tiling passes, memexport use, CPU readbacks | a frame map with counts per pass, in menu and in a match | ~1 week |
| 1. First pass (trial) | renderer skeleton (D3D12 device, debug window, capture of hooked calls, state tracker, shader translation via the SDK translator, vertex/index upload); draw **the Z pre-pass of the main scene** (`opaqueZPrepare`) as a depth view in the debug window beside the emulated frame | geometry and camera match the emulated frame | 2-3 weeks |
| 2. World | textures (untile, format conversion, page watches), samplers, render targets, clears, resolves, MSAA; `opaqueAmbient`, light accumulation, transparent passes, sky, fog, decals; then primary mode (`gpu_skip_draws`), live switch key, fall-back on failure and for XAM dialogs | a match playable in primary mode with lighting, no shadows / post FX | 4-8 weeks |
| 3. Effects | shadow maps, cube shadows, stencil shadows; post FX chain (HDR, bloom, luminance, DOF, distortion) with any CPU readback; particles, beams, metaballs, mirrors / water; memexport; occlusion queries; videos and UI checks | visual parity with the plugin in all MP maps (PSNR captures as pgr4-native) | 6-10 weeks |
| 4. Enhancements (optional) | resolution scale, MSAA / FXAA, anisotropy, aspect ratio, high FPS with the `fps-wip` interpolation | | separate tasks |

**Volume:** 15-25k lines of our own and adapted code plus 3-5 SDK patches. The estimates assume
the same pace as the earlier steps and that pgr4-native's modules port with moderate changes;
the largest unknowns are the device layout of our XDK build (stage 0 answers it), memexport and
the CPU readbacks.

### 3.5 Open questions for stage 0

- The exact order of passes in `renderScenes` and how many draws per pass (needs a trace).
- Which libraries are at 0x8293xxxx / 0x8298xxxx and what they draw.
- Number of distinct vertex declarations and render target formats.
- What the CPU reads back (luminance, memexport target) and when.
- Whether the device register-shadow layout of XDK 2.0.7978 matches the one pgr4-native's
  scanner expects.
