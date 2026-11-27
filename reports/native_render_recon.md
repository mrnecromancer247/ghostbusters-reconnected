# Native renderer (hybrid with emulation): reconnaissance

Date: 2026-11-25. Branch `native-render`. Recon only: nothing is implemented, no game or reference
project was run. All reference repositories are shallow clones in `refs/` (git-ignored, read only).

Note on languages: the brief asked for an English copy in `reports/en/`. Since commit d8c45ac the
documents themselves are in English and `reports/en/` no longer exists, so this file is the only
copy.

## 0. Summary

**Update 2026-11-26:** `gamboozino/ng2recomp` (Ninja Gaiden II, GPL-3, ReXGlue, Vulkan renderer on
top of the game's D3D calls, no GPU emulation in release) is now the main reference, and the owner
accepted GPL-3 for the project. Section 4 analyses it; the stage plan in 4.7 replaces 3.4
(estimate 10-15 weeks for stages 0-3). The rest of this summary is the original recon of 2026-11-25.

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
| ng2recomp (added 2026-11-26) | gamboozino | GPL-3 (accepted) | the new base: renderer, hooks, GPU-without-emulation, AOT shaders; section 4 |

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

*Updated 2026-11-26: the owner chose GPL-3.0-or-later for the project (see section 4).*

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

*Superseded by 4.7 (NG2-based plan, 2026-11-26); kept for the record.*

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

## 4. ng2recomp: the new main reference (2026-11-26)

`gamboozino/ng2recomp` (Ninja Gaiden II, Xbox 360, 2008), cloned to `refs/ng2recomp` at `bf4d990`
(2026-11-25, 338 commits; not built, not run). ReXGlue SDK fork (`gamboozino/rexglue-sdk`, branch
`ng2`), XenosRecomp fork and plume fork as submodules (branch `ng2` each). **GPL-3.0-or-later.**
It is the most complete and best measured ReXGlue native renderer we have seen: the game plays
start to finish on it, at 60 fps on a Steam Deck, and release builds do not even load the GPU
emulation.

**License decision (owner, 2026-11-26):** GPL-3 accepted. NG2 code may be ported into our project
with its authorship kept. Consequences: the distributed program becomes GPL-3.0-or-later as a whole
(add `LICENSE` and a `THIRD_PARTY.md` like NG2's; each ported file keeps a header naming its source,
e.g. "ported from ng2recomp src/gpu/video.cpp, (c) gamboozino and contributors,
GPL-3.0-or-later"). UnleashedRecomp and Xerenge (GPL-3) become usable too; skate3recomp (no
license) still does not. The game's shaders stay out of the repository (translated from the owner's
files at build time, as NG2 does).

Sizes: `src/gpu/video.cpp` 9.6k lines, `interp.cpp` 3.1k, `d3d_hooks.cpp` 0.6k, `native_gpu.cpp`
0.6k, `prompts.cpp` 0.5k (+25.6k lines of masked button art), `menu_label.cpp` 0.6k,
`win_display.cpp` 0.2k, `src/frame_wait.cpp` 0.25k, `src/aspect.cpp` 0.7k; 11 host HLSL shaders.
The docs (`renderer-plan.md`, `shaders.md`, `shadows.md`, three D3D maps) record what was measured
and why. Addresses in the code are Title Update 3 (0x8375xxxx-0x8377xxxx); the maps are for the
base XEX (0x83737000-0x8374D8F0).

### 4.1 Architecture

**The game's D3D library keeps running unmodified.** NG2 inlines much D3D work in game code
(vertex declarations, streams, constants written straight into the device), so replacing setters
(Unleashed's way) would miss state. The hooks (`REX_HOOK_RAW`, `d3d_hooks.cpp`) call the original
first, then read the device. Hooked: DrawVertices, DrawIndexedVertices, BeginVertices,
BeginIndexedVertices (immediate mode: the data is written after the call, so the draw is recorded
at the next hooked call), Clear (rects copied first: the game builds them below its stack pointer),
Resolve, CreateVertexShader / CreatePixelShader (container -> cache entry), Swap.

**State comes from the device's own shadows** in Xenos register form, so the translation does not
depend on D3D enums (`guest.h`, `docs/renderer-plan.md`): register shadow at dev+0x2880 + 4*(reg -
0x2000) (RB_COLOR_INFO, RB_DEPTHCONTROL, RB_BLENDCONTROL, PA_SU_SC_MODE_CNTL, viewport, scissor),
fetch constants dev+0x480 (32 x 24 bytes), VS dev+0x3190, PS dev+0x318C, float constants
dev+0x780 / dev+0x1780, bool constants dev+0x2780, render targets dev+0x3090, depth dev+0x30A0,
gamma ramp dev+0x3A8C. `guest.h` has inline big-endian loads with the 0xE0000000 heap offset
folded in (no `TranslateVirtual` call per read).

**No GPU emulation at all (`native_gpu.cpp`, since 2026-11-03).** It implements the SDK's
`IGraphicsSystem` itself. The ring buffer is reported consumed at once and never parsed; what the
game can observe of a GPU is done at the D3D calls that need it, on a guest thread of its own:
InsertFence (status word, fence counter), the callback handshake (scratch registers + the game's
interrupt), the flip (scratch 1, swap callback, the vsync wait), and vblank interrupts at the video
mode's rate (or locked to the display, 4.5). D3D's four state-packet writers are skipped outright,
since nobody reads the stream. A census of all packet types over boot and the first fight found no
other memory writes and no occlusion queries. The GPU fence wait loop is hooked to back off (pause,
then 200 us sleeps; yields on Windows): one core freed.

**Fallback / switching.** Chosen at start only: `NG2_RENDERER=xenos --gpu_plugin=xenos` loads the
SDK's Xenia plugin (dev builds; release packages leave it out). No live switch, no debug window, no
automatic fall-back: once the renderer matured, the plugin was kept only as a reference picture (and
it draws NG2's in-game 3D black anyway). Before 11-03 the native renderer ran beside the plugin's
null backend (SDK patch 0001), which parsed the ring for fences: ~5% CPU in a fight.

**Threads.** Hooks read guest memory on the game's render thread; all Vulkan work is queued as a
`RenderCommandList` (arguments copied into a chunked arena) and replayed on a "Render Commands"
thread. An optional draw worker (`NG2_DRAW_WORKER=1`) moves even the reading off the game thread.
Pipelines are made on worker threads (a draw whose pipeline isn't ready is skipped for a frame or
two); every key is appended to `ng2-pipelines.bin` and prewarmed on the next run; a seed list ships.

**Render targets / EDRAM.** No EDRAM emulation. Host render targets are keyed by (EDRAM base,
host format, width, height, MSAA): guest formats that share a host format (2_10_10_10_FLOAT and its
AS_16_16_16_16 view, the two depth formats) alias naturally; overlapping surfaces of different size
or host format are not handled (NG2 doesn't need it). MRT 0-3 while they match target 0's shape.
**Resolves** copy into host textures keyed by destination guest address + shape (two shadow-map
sizes share an address), with "latest resolve per address" as a fallback for other views. Depth
resolves are a draw into R32_FLOAT (sample 0 when multisampled); MSAA resolves go through a
single-sample temp; 7e3 targets through a rounding shader. Resolves don't write guest memory: the
destination's memory is hashed by sample, and a later CPU write there marks the resolved texture
stale. Exception: read-back resolves (`ApplyResolveReadbacks`) are written to guest memory in the
texture's layout for the CPU. Resolved textures are never freed.

**Predicated tiling.** No code for it: draws are hooked once as the game records them; EndTiling's
per-tile Resolves come through the Resolve hook with their tile rects; the replay of the captured
command buffer only reaches the ignored ring. (Inferred from the code: there is no tiling or
predication handling in `video.cpp`; the D3D map names BeginTiling/EndTiling/BeginZPass and
suggests treating them as one untiled pass plus a resolve.) This is exactly pgr4-native's argument
for working at the D3D level.

**MSAA.** `antialiasing` 0/2/4/8 applies to the targets the game multisamples (at least the game's
own count, stepped down to what the device supports for the format); `cutout_msaa` runs
alpha-tested pixel shaders per sample (sample-rate pipelines, or a barycentric variant on NVIDIA).
Render scale 1-4 multiplies targets and their resolves; guest pixel values are scaled where they
reach the host, while shaders still see guest pixels (XenosRecomp patch 0007). The final 1280x720
composite stays at 1x unless asked; the presenter box-filters / scales.

**Shadows (`docs/shadows.md`).** Nothing special in the renderer: one orthographic sun map per room
(depth -> two blur passes into VSM moments R16G16_SNORM), drawn by ordinary hooked draws and
resolves. The doc is a model for reverse-engineering a game's shadow system from constant tables
(names such as `ViewProj` c29-c32 or `ShadowMat_LPB` c8-c11 come from the D3DX constant table in
each shader container). The "Hi-Res" option is a game-side hook forcing the 1024 map.

**Other pitfalls solved, all relevant to us:** reversed viewport Z (do not sort min/max); plume's
front face is clockwise; packed mip tails hold small textures' base level; tiled levels reach past
pitch x rows (Xenia's `GetTiledAddressUpperBound2D`); the display gamma ramp must be applied at
present (picture too bright otherwise); bone palettes and dynamic buffers written by jobs **after**
the draw that reads them (such ranges are "late": copied just before submit); vertex fetches with
garbage indices must wrap at 512 MB; vertex ranges and textures re-hashed on a decreasing schedule;
upload memory placement chosen by measured PCIe BAR speed.

**Guest memory on the GPU.** One 512 MB buffer laid out like guest physical memory; shaders read
vertices from it by address (bufferDeviceAddress) and memexport writes into it. Only the ranges a
shader's fetch mask uses are synced.

**Graphics API.** Vulkan only, through plume (also on Windows; exclusive full screen through
VK_EXT_full_screen_exclusive, plume patches). Our earlier plan chose raw D3D12 + the SDK's runtime
DXBC translator; adopting NG2 means Vulkan + ahead-of-time SPIR-V instead (4.3). The volk clash
Xerenge hit does not arise while the SDK's GPU plugin is not loaded; for side-by-side comparison
our Xenos plugin can stay on its D3D12 backend.

### 4.2 The D3D map and porting it to XDK 2.0.7978

How NG2 built it (`docs/d3d-map-a/b/c.md`, `docs/d3d-public.txt`): purely static. `tools/callgraph.py`
over the generated C++ (its `// <ppc asm>` comments) lists every D3D-range function called from
game code (74 public + 39 in the XG/D3DX block below it) with instruction count, caller count, device
offsets touched and kernel imports. Each was then read by hand and named against XDK prototypes
and Unleashed's names, with a confidence column and the evidence (which device fields, which PM4
opcode, which callers). Image dumps (`NG2_DUMP_IMAGE`) gave the static tables (state tables, shader
containers in .rdata). Signatures note the PPC64 quirks (a float takes a GPR slot; 9th+ arguments
at caller sp+84...). Corrections and open questions are kept in the docs.

Porting to ours (XDK 2.0.7978, D3D block ~0x828E0000-0x8292FFFF, 139 entry points):

- **Addresses: nothing carries over**; every function must be found again. The evidence columns
  make it fast: the same device offsets, PM4 opcodes and call shapes identify the same functions.
  With pgr4-native's `scan_d3d_surface.py` (automatic) and an NG2-style `callgraph.py` report, stage
  0 can produce `docs/d3d-map.md` for our build in days rather than weeks.
- **Device layout: probably close.** Spot check in our generated code: `sub_828F1FF8` stores the
  vertex shader at dev+12688 (0x3190), and `sub_828F1298` / `sub_828F1FF8` the pixel shader at
  dev+12684 (0x318C): the same offsets as NG2's 6683 device. *Corrected in stage 0
  (`reports/d3d_map.md`): those are other fields; our VS/PS are at 12704/12700, everything from
  about 11000 on is 12-16 bytes further than in NG2.* Render targets (dev+0x3090 in NG2)
  were not found with a simple pattern (computed index), so the rest must be verified field by
  field; the register shadow (dev+0x2880) and fetch constants (dev+0x480) follow the hardware
  layout and are the most likely to match.
- **Draw entry points:** NG2 calls the native 360 draws (DrawVertices etc.), not the D3D9-compat
  wrappers. Our engine's zones say `DrawIndexedPrimitive`; if those are compat wrappers they end in
  the same native functions, which are the ones to hook (one draw = one hook call).
- **What NG2 does not exercise and we do:** BeginTiling/EndTiling/Z pass (present in NG2's D3D, but
  our engine certainly uses them: "End Tiling", `CBaseView_setPredication`); stencil shadow volumes
  (two-sided stencil, RB_STENCILREFMASK_BF: "not done" in NG2), cube render targets, volume
  textures, possibly occlusion queries (NG2's census found none; pgr4-native needed them).

### 4.3 Shaders

NG2 translates ahead of time, as Unleashed does. At build, `ng2_dump_image` writes the decrypted
XEX image, XenosRecomp (fork) scans it for containers (all 663 are in .rdata), writes HLSL, DXC
compiles to SPIR-V, and the result is linked into the exe as a zstd cache keyed by XXH3 of the
container. Any shader that fails to compile fails the build; the CreateShader hooks log a hash
missing from the cache. Pipelines: async creation, a list of keys saved per user and prewarmed, a
seed list shipped.

Fork changes (`shaders.md`), each one a gap we would hit too: **vertex memexport** (eA/eM, ported
from Xenia's SPIR-V translator: 64 NG2 VS skinning passes); raw vertex fetches without declared
elements (330 VS) and mini-fetch index latching; vertex index in r0.x; `cexec` on bool constants
(upstream ran them unconditionally); 256 bool constants; 32 texture slots, vertex textures, 1D
textures; all vertex input from guest memory (declared elements patched at draw time); SM3
multiply-by-zero (`mulz`/`dotz`); VS rounding toward zero (RoundingModeRTZ, no FMA); `setp_inv` /
predicate push fixes; structured control flow instead of the `while/switch` state machine (the AMD
Windows driver spilled at 256 VGPRs: 55-125 ms a frame -> 2-4 ms); per-shader masks of the
constants and fetch slots read (draw cost 162 -> 51 ms a second).

Ours, compared:

| | NG2 | Ghostbusters MP |
|---|---|---|
| unique shaders | 625 (426 VS / 237 PS containers) | 627 VS / 902 PS microcode (≈2.4x; stage 0 count, the recon had VS and PS swapped) |
| where | all in the XEX .rdata | 37 VS + 42 PS in the XEX, the rest (3,501 containers) in 210 `.mtb` files inside the POD archives |
| compiler | XDK 2.0.6683 era | 2.0.6274 (materials) |
| memexport | vertex shaders (skinning) | **pixel shader** export (`Export_*Xb2ExportFromPixelShader`, `pexport_constant_value`) |
| constant tables | yes | yes (`cObjectToView`, ...) |

- The build step must also extract containers from the POD/.mtb files (we already scanned them for
  the recon). 66 containers did not parse with the layout assumed then: they must be resolved
  before "every shader compiles" can be a build rule.
- **Pixel-shader memexport** is not in the fork (vertex only): XenosRecomp needs the PS path
  (Xenia's translator has it). The slime (`CSPHFluid`, metaballs in three passes) is the likely
  user; what reads the exported data (GPU only, or the CPU) is still the open question of 3.5.
- 2.4x the shader count means ~2.4x the build-time DXC work (minutes; acceptable) and a bigger
  pipeline set: async creation + the saved list are mandatory, a shipped seed list desirable.
- Runtime shaders: our engine "auto-generates material shader sets". If it only picks containers
  from `.mtb` files, AOT covers it; if it assembles microcode, a runtime path is needed (Xerenge's
  recipe approach, or XenosRecomp + DXC at runtime). The missing-hash log answers this in stage 1.

### 4.4 Frame interpolation (`interp.*`) and our 30 Hz simulation

How it works: with interpolation on, each frame's renderer commands are kept (an op log per frame
slot). Captured per draw: the vertex constants its shader reads (registers + values), the pixel
shader's (lights in camera space), its bone palette (fetch slot 94, NG2-specific), a mesh id
(vertex/index buffer + range), and whether it is in the 2D pass. At the present, on a worker pool,
the frame's draws are **matched to the last frame's**: first by mesh with the same shaders and
target, then by the nearest constants (the game re-sorts draws every frame). Registers most draws
share (camera, view) are left out of the distance; copies of one mesh are told apart by the
camera's change (a matrix found each frame from things drawn once that stand still). For each
picture between, matched draws get constants (and bones) part of the way; a register that moved
more than its size in a frame "jumped" (a re-sorted light list, a teleport) and takes the new value;
unmatched draws (particles, new things) take the shared camera registers from before and their own
as now. Then the **whole frame's command log runs again** with those push constants, once per
picture, and the pictures are presented in time with the display's refreshes. Extra rules:
memexport draws are not run again (their results are the frame's); textures carried from frame to
frame (eye adaptation, afterimages) are saved before the pictures and restored after each; HUD and
menus are drawn as they are now; cuts (most draws new) and cutscenes get no pictures; partial
frames (passes over the last picture) are not interpolated; it pauses itself when it costs the game
frames. Cost: about one more frame of latency (+2-20 ms at NG2's 60), N times the GPU work.

Applied to our engine (30 Hz simulation and rendering, picture at 60+):

| Content | What NG2-style interpolation would do | Verdict |
|---|---|---|
| Draw sorting (transparent back to front, per-light passes) | matching by mesh, then constants, handles re-sorting | works |
| Camera | WVP-type matrices lerped element-wise: right for translation, shrinks/skews on fast turns; at 30 Hz a frame's turn is twice NG2's | visible on fast mouse/stick turns; NG2's camera-change matrix helps matching, not the blend |
| Skinned characters | our bones are **shader constants** (`rendd3d_setMatrixPalette`), lerped like any constants (better than NG2's memory palettes); CPU morph/vertex copies (`renderBoneMesh*`, `SRenderContext`) are new data each frame | mostly works; CPU-deformed meshes step at 30 |
| Lights (forward multi-pass, one pass per light) | light constants in camera space lerped; re-sorted lists "jump" | works, with occasional pops as a light enters/leaves a mesh's list |
| Shadow maps / cube shadows | the shadow pass re-runs with lerped light and caster matrices: consistent | works |
| Stencil shadow volumes | extruded in the VS (`vstencil`): lerped with the mesh; built on the CPU: volume at the new position under a mesh part way | check how `vstencil` volumes are built |
| Particles, proton beams, quad strips (`CParticleFx`, `CBeamEffect`, `CQuadStrip`) | vertices written by the CPU each frame in world space: unmatched, only the camera part moves | step at 30 Hz relative to the world; the beams (the game's main effect) would visibly stutter |
| Slime (SPH fluid, metaballs, memexport) | memexport draws not re-run, fluid simulated at 30 Hz | steps at 30 Hz |
| HUD, crosshair, overlay | drawn as now (needs a 2D-pass marker: `renderDisplayList2D` / `COverlay_render`) | works |
| Post FX with history (luminance adaptation, bloom feedback) | carried textures saved/restored | works (port that mechanism) |
| Network | renderer only | no effect |
| Latency | the frame is shown about one game frame later: **+33 ms at 30 Hz** plus build time | significant for a shooter |
| GPU cost | every picture re-runs the whole frame (shadows, all light passes, post FX) | 2x GPU at 60; our laptop at render scale 3 is already GPU bound |

For comparison, our engine-level interpolation (`fps-wip`, stages 2-5) makes render-only frames
between 30 Hz ticks with interpolated camera, actors, bones, gear, beams and emitters.

**Owner's decision (2026-11-26):** the choice is deferred until the native renderer exists. Then a
**hybrid** is prototyped: draw level as in NG2 (shader constants, matrices decomposed and rotations
blended with slerp instead of element-wise lerp, camera-change detection, HUD drawn as is) plus
engine hooks for what the CPU builds (particles, proton beams, slime). See stage 5 in 4.7.

### 4.5 Frame pacing, low latency, button prompts, ultrawide

**Frame pacing (`native_gpu.cpp`, `win_display.*`, `video.cpp`).** Frame Pacing Auto puts the
guest's vblank interrupts on the display's own refreshes (one every N refreshes, 5% into the
refresh) when N refreshes are within 2% of the video mode's rate; Timer otherwise. The display clock
comes from VK_KHR_present_wait or, on Windows, from a DXGI `IDXGIOutput::WaitForVBlank` thread
(`win_display.cpp`), plus a high-resolution waitable timer for precise sleeps. This is the same cure
as our SDK patch 0006 (`gpu.vblank_source=display` + offset, `reports/smooth30.md`), reached
independently; NG2's version also handles 59.94 Hz drift, gamescope and "even presents".

**Input Latency Low** waits, before drawing a frame, until the last one is on screen (present_wait),
so no finished frame queues in FIFO: one or two refreshes less. Ours: `gbmp.late_frame_start`
(~14 ms) covers the pad-to-simulate gap; the present queue is the other part, and it needs our own
presenter (the native renderer) or an SDK patch.

**`frame_wait.cpp`**: the game's busy-waits (main loop -> render thread hand-off, the render
thread's wait for the next frame, its vblank limiter) back off (pause, yield, sleep), and the
limiter counts from the last wait's end, so a late present does not cost a whole extra vblank (27
fps instead of 30 on NG2's 2-vblank screens). Our Flip also waits for two vblanks (`[0x845DDE9C]`):
the same treatment applies with or without the native renderer. The pose-snapshot fix there is
NG2-specific (the render thread reading an array the update tasks reset), but its pattern (state
read by the renderer while the next tick changes it) is what to look for if objects flicker.

**Button prompts (`prompts.*`).** All NG2 buttons (HUD and text tags) come from one 512x256 8-bit
atlas + 256x1 palette. The renderer recognises them by content when it loads textures and paints
the button cells over with PlayStation/Nintendo/keyboard pictures, writing the colours into unused
palette entries; the set follows the last device used. The pictures are made from the game's own
buttons (`tools/prompt_art.py`, `make_prompts.py`) and shipped XOR-masked with ChaCha20 keyed by
hashes of the game's atlas and palette, so the repository holds no usable game art. For us: find how
our HUD and fonts draw buttons (an atlas texture or font glyphs; stage 0 texture dump). The
technique needs only a texture-load hook, so it also works with the emulator (rewrite the texture in
guest memory after load) and does not depend on the native renderer.

**Ultrawide / aspect (`aspect.*`).** 3D: the game's single 16:9 constant used by the camera's
projection is set to the chosen aspect (Hor+; 16:10 and 4:3 get Vert+ around the camera update).
The picture is still drawn into the game's 16:9 targets and the presenter stretches it; 2D is drawn
squeezed by the inverse around the screen centre at the game's quad, text and movie paths, so it
looks right after the stretch, and the HUD keeps 16:9 proportions. Needs: the aspect constant (ours:
search the camera projection for 1.7778), hooks on our 2D paths (`CHUDPoly_draw`,
`CBitFont_drawText`, `COverlay_render`, `CMenuUI_render`, the video quad) and a presenter that
stretches (the native one, or an SDK presenter patch). Menu mouse support and `menu_label.cpp`
(our own entries drawn into the game's menus) are further NG2 extras of the same kind.

### 4.6 What changes in the plan

- **Base:** NG2 instead of pgr4-native. Same hook level (the original D3D runs, state comes from the
  device shadow), but complete, measured, and with fixes for the Xenos pitfalls we would meet.
  pgr4-native remains the reference for predicated-tiling details, occlusion queries and the
  side-by-side debug mode; ArmyOfTwo for EDRAM corner cases.
- **API and shaders:** Vulkan through plume + ahead-of-time SPIR-V from the XenosRecomp fork (NG2's
  submodules), instead of raw D3D12 + the SDK's runtime DXBC translator. Reason: the NG2 code is
  written for it; the fork already has VS memexport, raw fetches, bool/cexec, SM3 multiply and RTZ
  rounding; the shader cache + pipeline list remove runtime translation stutter. To add: PS
  memexport, container extraction from `.mtb`, our container variants.
- **Hybrid:** NG2 ended with no emulation (`native_gpu.cpp`). Our path: stages 1-2 with the Xenos
  plugin still drawing (D3D12) and the native picture in a second window or on a key for comparison
  (pgr4-native's debug mode; NG2's hooks work alongside the plugin because the originals run); then
  the primary mode = NG2's `native_gpu` (no plugin), with the plugin selectable at start as in NG2.
  No live F9 switch unless it proves cheap (it would need pgr4-native's `gpu_skip_draws`).
- **Interpolation:** decision deferred; hybrid prototype after the native renderer (4.4, stage 5 in 4.7).
- **License (owner's choice, confirmed 2026-11-26): GPL-3.0-or-later.** NG2 code is ported
  directly, with its authorship kept. Section 3.3 is superseded on this point.

### 4.7 Updated stage plan (replaces 3.4)

Each stage still ends with a report section, a commit and a stop.

| Stage | Content (NG2 source to port in brackets) | Done when | Estimate |
|---|---|---|---|
| 0. Map and instrumentation | GPL-3 `LICENSE` + `THIRD_PARTY.md`; NG2-style D3D map of our XDK 7978 block (`callgraph.py`-like report + pgr4-native's scanner; device offsets verified field by field against NG2's `guest.h`); D3D call counter / frame trace with pass markers from the engine zones (`NG2_D3D_STATS`, `NG2_TRACE_FRAME` ideas); container extraction from XEX + POD/`.mtb` (a tool run on the player's files, nothing extracted committed); answer 3.5 (tiling use, readbacks, occlusion queries, vertex declarations, RT formats) | `docs/d3d-map.md` for our build, a frame map with counts, a full shader list | 1-1.5 weeks |
| 0a. **PS memexport (slime)** | separate item: which pixel shaders export (`pexport_constant_value`, metaball passes), to what addresses and formats, who reads the result (GPU draws or the CPU) and when; what the XenosRecomp fork needs for it (Xenia's PS export path) | a written description of the slime's export chain and the translator work it implies | in stage 0 |
| 0b. **The 66 unparsed `.mtb` containers** | separate item: why they did not parse (container version, layout, compression, not shaders at all), a parser that handles them or a reasoned exclusion | every container of every `.mtb` accounted for | in stage 0 |
| 1. Skeleton and first picture | XenosRecomp + plume forks as submodules, build-time shader cache (CMake step from NG2), plume Vulkan device + window/second window; hooks (`d3d_hooks.cpp`), state reading (`guest.h`, `video.cpp` draw path), guest-memory buffer and range sync, render targets, Clear, Resolve, Swap, async pipelines + pipeline list; the Xenos plugin keeps drawing on D3D12 beside it | menus, lobby and HUD natively in the comparison window; missing-hash log clean | 2-3 weeks |
| 2. World and primary mode | textures (untile, mips, packed tails, formats), samplers, MRT, depth resolves, MSAA, tiling passes; opaque Z / ambient / per-light passes, transparent passes, sky, fog, decals; then `native_gpu.cpp` (fences, callback handshake, flip, vblanks) as the primary mode, plugin selectable at start | a match playable natively without the plugin, lighting right, no shadows / post FX checks yet | 3-5 weeks |
| 3. Effects | shadow maps, cube shadows, **stencil shadow volumes** (two-sided stencil, not in NG2); post FX chain (HDR, bloom, luminance + any CPU readback via read-back resolves), particles, beams, quad strips (rect/quad list GS from NG2); **PS memexport** in the XenosRecomp fork and the slime; mirrors / water / glass; videos (`ycrcb_to_rgb`); gamma ramp at present | visual parity with the plugin across the MP maps (captures side by side) | 4-6 weeks |
| 4. Enhancements (each optional, separate) | render scale, MSAA + `cutout_msaa`, anisotropy, LOD bias; frame pacing Auto / Input Latency Low on our presenter; busy-wait back-off (`frame_wait.cpp` pattern on our Flip and fence waits: possible earlier, it does not need the renderer); ultrawide (`aspect.*`); button prompts (`prompts.*`) | | separate tasks |
| 5. High FPS (after the native renderer) | prototype of the **hybrid** interpolation (owner's decision): draw level as in NG2 `interp.*` (captured shader constants, matrices decomposed with rotations slerped, camera-change detection, HUD as is, carried textures saved/restored) + engine hooks for what the CPU builds (particles, proton beams, slime) from `fps-wip` | a prototype to judge in matches | separate task |

**Shaders on the player's machine (owner's decision, 2026-11-26: the player compiles the shaders
before starting the game).** Our shaders live in the POD archives (`.mtb` materials, and, as the
stage 0 run showed, also `.pkg` character/object packages and `.bst` map sets: see 5.8), so unlike
NG2 (shaders in the XEX, translated at our build) the translation runs **on the player's machine,
from their own game files, before the game starts**: container extraction from XEX + POD archives
-> XenosRecomp fork -> DXC -> SPIR-V (and DXIL if a D3D12 path is ever added) -> a local shader
cache (+ pipeline list) next to the user's data. Nothing translated is distributed or committed
(no seed list derived from game shaders either, unless it holds only pipeline keys).
Consequences:
- the release ships the XenosRecomp fork and DXC (`dxcompiler.dll`, ~20 MB) as tools, and a
  reliable POD/LZX reader in C++ (the SDK's XMemCompress/LZX decoder; our Python `tools/lzx.py`
  fails on some blocks of `MP_XB2PKG` and `XB2PKG02`);
- **the launcher (`gbmp_launcher.exe`)** gets a "Compile shaders" step that runs before Play:
  it checks that the cache matches the game files (hash of the XEX and of the archives' shader
  containers) and the tool versions; if not, Play is held while it translates with progress
  (parallel DXC; a few thousand shaders, minutes), a log of failures and a cancel button; it can
  also be started by hand ("Rebuild shader cache");
- the game itself never translates: without a valid cache it refuses the native renderer and
  falls back to the Xenos plugin, and it logs any shader hash missing from the cache at runtime
  (the stage 0 trace tooling does that check today);
- developer builds run the same tool from CMake against the local game files.
This belongs to stage 1 (the tool) and stage 2 (the launcher step).

**Volume.** From NG2: about 11-13k lines ported and adapted (`video.cpp` 9.6k most of it,
`d3d_hooks` 0.6k, `native_gpu` 0.6k, `guest.h`, `win_display`, host shaders, CMake shader step,
tools), plus its three forks' patches (XenosRecomp, plume, SDK) taken as submodules or re-applied
to our SDK. Our own code: 3-6k lines (our hook addresses and device map, tiling, stencil shadows,
PS memexport, `.mtb` extraction, the comparison window, game-specific fixes). Total estimate
**10-15 weeks** for stages 0-3, against 13-23 weeks in the pgr4-native-based plan of 3.4: the main
savings are the shader path (AOT already working for a ReXGlue title), the GPU-without-emulation
layer and the measured performance work. Main risks: PS memexport and the slime, the 2.4x shader
count (unparsed containers, runtime-built shaders), stencil shadow volumes, a device layout that
differs more than the spot check suggests, and Vulkan on the owner's GPUs (NG2's Windows users run
Vulkan too, but our earlier stutter measurements favoured the SDK's D3D12 backend; NG2's pipeline
list and async creation address that).

## 5. Stage 0: map and instrumentation (2026-11-26)

Branch `native-render` (main merged in first, so the instrumentation builds on the current code).
The static part is done; the run-time part (traces in the menu and in a match) is built and waits
for a run by the owner.

### 5.1 License

`LICENSE` (GPL-3.0, the same text ng2recomp and Xerenge ship) added at the repository root;
`THIRD-PARTY-NOTICES.md` states the project license (GPL-3.0-or-later, owner's choice 2026-11-26)
and has a "Ported or derived code" table (so far only facts and methods from ng2recomp and
pgr4-native; no code copied yet).

### 5.2 D3D map of our XDK 2.0.7978

`reports/d3d_map.md` (functions, signatures, evidence, device layout) and `reports/d3d_entries.txt`
(all 139 entry points, the named ones marked). Same method as NG2, with tooling:
`tools/nr/gen_index.py` (index of the generated code: assembly, callees, callers; 62,078 functions
in 5 s), `tools/nr/match_ng2.py` (pairs our entry points with NG2's by size and device offsets),
`tools/nr/dump.py` (reading), `tools/nr/d3d_entries.py`.

Findings:
- The device code is 0x828E9000-0x8290C000; 0x828E0000-0x828E9000 are XG texture helpers and
  0x8290C000-0x82930000 device creation / display / ring buffer.
- **Device layout:** identical to NG2 and PGR4 below about 11000 bytes (register shadow blocks,
  constants, fetch constants), **12-16 bytes further on above** (vertex declaration 11824, index
  buffer 12444, render targets 12448, depth 12464, PS 12700, VS 12704). The spot check in 4.2 was
  wrong and is corrected there. NG2's `guest.h` constants must be shifted accordingly when ported.
- About 35 functions named with high confidence, among them everything a renderer hooks:
  DrawIndexedVertices, Begin/EndVertices, Begin/EndIndexedVertices, Clear, Resolve, Swap,
  SetRenderTarget, SetDepthStencilSurface, **BeginTiling/EndTiling** (the engine does use predicated
  tiling: EndTiling resolves per tile), **BeginExport/EndExport**, Set*Shader,
  SetVertexDeclaration, SetIndices, SetStreamSource, SetViewport, SetClipPlane.
- Shaders are not created through D3D's CreateVertexShader/CreatePixelShader: the engine builds the
  objects itself with XG calls (`826F2698` VS / `826F27C0` PS: container at record+68, object at
  record+84). Those engine functions are the hook points for the shader cache (NG2 hooks D3D's
  creators instead).
- Not found yet: DrawVertices (no outside caller), SetTexture/sampler setters (probably inlined in
  `setRenderStates`), the Z pass, occlusion queries, the gamma ramp setter.

### 5.3 Stage 0a: pixel-shader memexport (the slime)

- Exactly **4 pixel shaders export to memory**, all hand-written engine shaders in the XEX:
  `pmetaball` (0x820EEF68), `pmetaball_2ndpass` (0x820EF688), `pmetaball_3rdpass` (0x820EF8E8) and
  `pexport_constant_value` (0x820EFC08) (names from the registration function `826E8A70`). Their
  container flag is `0x102A1110` (bit 4 set), and their control flow has `alloc` of the memory kind
  (four of them in `pexport_constant_value`). No vertex shader and no material (`.mtb`) shader
  exports.
- Mechanism (`Export_beginXb2ExportFromPixelShader`, `826F24E0`): D3D BeginExport(0, render texture
  `[0x84665578 + 20*index]`, 1), then PS constant **c66 = the memexport stream descriptor** (base
  address of that texture's memory, `0x4B...` format words) and **c67 = (w, h, 1/w, 1/h)**; draw;
  `Export_end...` calls EndExport. The target is an engine render texture, which the engine later
  binds as a texture (`826EE010` reads the same table): **a GPU-to-GPU path**, as far as static
  reading shows. A CPU read of the exported memory is not ruled out; the trace records every export
  with its resource and zone, and the draws after it that sample the same address.
- What the translator needs: PS memexport in the XenosRecomp fork (NG2 has VS only): `eA`/`eM`
  exports from a pixel shader, the stream constant in c66, the guest-memory buffer as the target,
  and the 4 shaders in the build's cache like any other. Xenia's translator handles PS memexport and
  is the reference.

### 5.4 Stage 0b: the "66 unparsed containers" (counts here: `.mtb` + XEX only; the full census is in 5.8)

`tools/nr/mtb_extract.py` takes the 210 `.mtb` files out of `MP_XB2PKGART` / `XB2PKGART` (4.3 MB,
to a folder outside the repository); `tools/nr/mtb_shaders.py` checks every container the way
XenosRecomp reads it (header sizes, constant/definition/shader offsets, microcode bounds and
alignment, control flow):

| | count |
|---|---|
| containers found (`.mtb` 3,505 + XEX 79) | 3,584 |
| containers that fail the checks | **0** |
| unique vertex shaders (microcode) | **627** |
| unique pixel shaders (microcode) | **902** (898 + the 4 exporting ones) |
| only in the XEX | 38 VS + 38 PS |

The "66 that did not parse" in the recon came from reading the vertex-element list with Sonic's
`VertexShader` layout; with the container's own sizes every container is consistent. The recon also
had VS and PS swapped (the flag's bit 0 = vertex). Open for stage 1: whether XenosRecomp's
vertex-element/interpolator parsing fits our containers (the reason the recon's reading failed);
NG2's fork reads vertices from guest memory without declared inputs, which avoids it.

### 5.5 Instrumentation (`work/gbmp/src/gbmp_d3dtrace.cpp`)

Measures only: every hook calls the original first. Settings (scope `gbmp`):

| Setting | What |
|---|---|
| `d3d_stats` | once a second: fps; per frame draws (inline), clears, resolves, tiling passes and tiles, exports and export draws, render target changes; shaders created |
| `d3d_trace_frames` = N | F7 (or `d3d_trace_after_s`) writes N frames to `<exe dir>/d3dtrace/trace_<n>.txt`: zone enter/leave (pass markers), every draw with VS/PS hash, declaration, index buffer, RT0-3, depth, RB_SURFACE/COLOR/DEPTH_INFO, depth/blend/color control, mode control, export and tiling flags; clears; resolves with the destination's format and size; RT changes; tiling begin/end; exports; shader creation |
| `d3d_trace_after_s` | start a trace automatically that many seconds after the first frame |
| `d3d_dump_shaders` | every created container to `d3dtrace/shaders/<hash>.vs/.ps` (game data, not committed) |

Pass markers come from the title's own profiler: all 655 zones go through `sub_8263AFE8` while the
flag `[0x843494D4]` is 1; the trace sets it and takes the events instead of the title's buffer.
`tools/nr/trace_summary.py trace_N.txt` turns a trace into the frame map: per pass draws, inline
draws, clears, resolves, export and tiled draws; unique VS/PS/pairs/declarations, primitive types,
render target formats with MSAA, depth formats, resolve destination formats and sizes, tiling
passes, exports by zone. Built (`step4_gbmp.bat build`, no errors); **not run yet**.

### 5.6 What the run should answer (owner's run)

1. Title menu: `gbmp.d3d_stats=true`, `gbmp.d3d_trace_frames=30`, `gbmp.d3d_dump_shaders=true`;
   F7 in the menu.
2. A match (a solo Player Match is enough): F7 in a quiet moment, then while firing the proton
   beam, and with slime on screen (Slime Blower / slimed ghosts) for the export path.
3. `python -I tools/nr/trace_summary.py <exe dir>/d3dtrace/trace_N.txt` for each; the summaries go
   into this report (frame map with counts per pass), together with: number of vertex declarations
   and RT formats, how many tiles and which passes are tiled, the exports' zones and whether a CPU
   read follows, and whether any shader is created that the static census does not have.

### 5.7 State of the plan

(Superseded by 5.8: the run is done.) Stage 0 items left: the run above and its frame map (the 3.5 questions: pass order, draws per pass,
declarations, RT formats, the export reader at run time). Everything else in stage 0 (license, map,
layout, 0a, 0b, instrumentation and tools) is done. Next after the run: stage 1 (4.7).

### 5.8 Stage 0 run (2026-11-26, owner's play: menu, solo match, Slime Blower, proton beam)

Two runs of `gbmp.exe` with `gbmp.d3d_stats`, `d3d_trace_frames=30`, `d3d_dump_shaders`. The
first run showed two instrumentation bugs, fixed before the second: textures in the 0xE0000000 heap
were not read (resolve destinations looked like "format 0, 1x1"), and the engine's create-shader
functions (`826F2698` / `826F27C0`) were never called in this run, so shaders are now identified
when SetVertexShader / SetPixelShader first sees an object (the XG object keeps the container's
header, VS at +872 / PS at +40, and the microcode address, VS +32 / PS +24; header + microcode =
the container). Traces and dumps stay in `<exe dir>/d3dtrace*` (game data, not committed).

**Frame map** (all frames 30 fps; `tools/nr/trace_summary.py`):

| Pass (zone) | Menu | Match, quiet | Match, slime / beam |
|---|---|---|---|
| `opaqueAmbientOneNode` (opaque world, tiled) | | 1,560-1,960 | 1,947 |
| `transparentOneNode` (60-110 inline) | | 128-210 | 133-320 |
| `CDeformableModel_renderDisplayListData` | | 88-137 | 88-172 |
| `opaqueAccumulateOneLight_realLight` | | 0-110 | 107 |
| `renderOneScene_shadow` (shadow map) | | 80 | 80 |
| `opaqueAccumulateOneLight_cheapShadow` | | 6-16 | 11-16 |
| HUD (`CHUDPoly_drawSlow`), text (`CBitFont_flush`) | 14 + 8 (+19 other 2D) | 17-20 + 2 | 17 + 2 |
| `CBeamEffect_render`, `Skybox_render` | | 2, 1 | 2, 1 |
| clears / resolves per frame | 15 / 20 | 2 / 12 | 2 / 12 |
| **draws per frame** | **41** (all inline) | **2,000-2,475** | **2,290-2,660** |

- **Predicated tiling, every match frame:** one tiling pass in `renderOneScene_main`, 2 tiles
  (640x720 each, EndTiling resolves each), 2x MSAA. The opaque, transparent, light and deformable
  passes are all inside it. The menu does not tile.
- **Render targets** (draws): `2_10_10_10_FLOAT_AS_16_16_16_16` 2x MSAA (the scene, ~2,500),
  `32_FLOAT` 1x (shadow map, 107), the same 7e3 format 1x (14), `8_8_8_8` 1x (4),
  `16_16_16_16_FLOAT` 1x (2). Depth: `D24FS8` (float depth) throughout. Menu: 7e3 and 8_8_8_8, 1x.
- **Resolves** per match frame: `16_16_16_16_EXPAND` 1280x720 (3) and 320x180 (2),
  `8_8_8_8` 160x90 (3) / 320x180 / 1280x720, `32_FLOAT` 256x256 (shadow map), `24_8_FLOAT`
  1280x720 (a depth resolve); 7 of the 12 in `CPostProcessFx_render` (bloom / luminance chain).
- **Primitives:** triangles (~2,400), quad lists (60-110, particles and beams: need the NG2-style
  geometry shader), rect lists (14-20, HUD and post FX).
- **Shaders in use:** 51-83 VS and 113-159 PS per traced frame, 118-167 pairs; 9-10 vertex
  declarations.
- **Memory export: none.** Over the whole session (menu, match, Slime Blower, beam) BeginExport was
  never called, the `CSPHFluid` and `Export_*` zones never opened, and no draw used the 4 exporting
  pixel shaders (the engine sets each of them once, early, and never draws with them). In
  multiplayer the slime (Slime Blower, slimed surfaces) is drawn as ordinary transparent geometry
  (the transparent pass grows to ~320 draws). PS memexport stays on the translator's list (the
  shaders exist and must translate), but it is not on the critical path of the MP renderer.
- **Not seen:** occlusion queries, Z pass, DrawVertices (non-indexed).

**Shaders: the 0b result was incomplete.** The match used shaders that are not in the `.mtb`
files: the containers are also embedded in the `.pkg` packages (characters, objects, modes) and
the `.bst` map sets. `tools/nr/pod_shaders.py` scans the archives directly:

| Archive (MP) | containers | unique microcode (cumulative) |
|---|---|---|
| `MP_XB2PKGART` (`.mtb`) | 2,552 | 1,256 |
| `MP_XB2SET` (`.bst` map sets) | 7,267 | 1,448 |
| `MP_XB2PKG` (`.pkg` packages) | 123,805 | 10,284 |
| `XB2PKGART` (`.mtb`) + XEX | 124,837 | **10,464: 2,044 VS / 8,496 PS** |

- **Every one of the 4,469 distinct shaders the game set during the run is in this census** (0
  missing): the archives are the complete source; no shader is generated at run time.
- 1 "failure" is a false match (random bytes looking like a header). 8 `.pkg` files of
  `MP_XB2PKG` (mayan, egypt, altar, lost island modes) could not be read by our Python LZX decoder
  (`tools/lzx.py`), so the true total is somewhat higher. The shader tool for players must read
  the archives with a reliable decoder (the SDK's), see the "Shaders on the player's machine"
  paragraph in 4.7.
- Consequences: ~10.5k shaders (17x NG2's 625) to translate before the first start, minutes with
  parallel DXC but noticeably longer than estimated; a bigger cache (likely tens of MB) and a much
  bigger pipeline space, so async pipeline creation, the saved list and per-map prewarming matter
  more than in NG2.

**Stage 0 is complete.** Answers to 3.5: pass order and draws per pass (above); 9-10 vertex
declarations; RT formats as listed; the export path is unused in MP; the CPU readback question
is moot for exports (luminance: the 1x1/160x90 resolves are GPU textures; whether the CPU reads
one is still to watch in stage 3). Next: stage 1 (4.7), with the larger shader count.

## 6. Stage 1: skeleton and first picture

### 6.1 Part 1a (2026-11-26): dependencies, shader cache, comparison window

Commit f961aac. Our SDK (v0.11.0) has a different API from NG2's SDK fork (settings
`REX_SETTING` instead of `REXCVAR`, graphics drivers, `rex/xenos` headers), so NG2's `video.cpp`
is ported by adaptation, not copied; stage 1 is therefore split: 1a (this), 1b the draw path.

**Dependencies** (README step 2a, cloned into the ignored `deps/`, pinned): gamboozino's `ng2`
forks of plume (e1fdf55) and XenosRecomp (a940b38), Vulkan-Headers e3b1eec (plume needs
VK_EXT_present_timing, newer than its bundled headers; the same pin as ng2recomp). Our changes to
them live in `deps_changes/` like `sdk_changes/`: `xenosrecomp/0001-binary-cache` (an output path
ending in `.bin` gives a binary cache file, "GBSC" v1: 84-byte entries as `ShaderCacheEntry` plus
the zstd-compressed smol-v SPIR-V). XenosRecomp is built SPIR-V only
(`tools/nr/build_xenosrecomp.bat`): its DXIL side fails to compile (NG2 does not maintain it) and
we do not need it.

**Translation of our shaders: no failure.**

| Input | Containers | Result | Time | Cache |
|---|---|---|---|---|
| shaders set during the stage 0 run (dumps) | 4,740 | all translated | 3 min | 29.7 MB |
| every distinct container in the MP archives + XEX | 11,697 (10,464 distinct microcode) | **all translated** | 8 min 20 s | **64 MB** (251 MB of SPIR-V unpacked) |

The dump keeps every distinct container: one microcode comes with different headers (constant
tables) in 263 of the run's shaders, and XenosRecomp keys its cache by the whole container.
`tools/nr/build_shader_cache.ps1` does extraction + translation (developer version; extraction
by Python takes ~75 minutes because of the pure-Python LZX decoder).

**Comparison window** (`work/gbmp/src/nr/`, `gbmp.nr_window`): a Win32 window beside the game's,
a plume Vulkan device (RTX 3070 Laptop in the test), one direct queue, per-frame command list /
fence / semaphores, swapchain without vsync (it must never hold up the game). Each guest Swap
(hooked in `gbmp_d3dtrace.cpp`) clears and presents it: verified in the owner's run (the window
follows the game's frames). The emulated window is unaffected (the Xenos plugin keeps drawing
on D3D12).

**Shader cache lookup** (`gbmp.nr_shader_cache`, default `<exe dir>\cache\gbmp_shaders.bin`):
loaded at start; each shader the game sets is rebuilt as a container (from the engine's create
call, or from the XG object at Set*Shader) and looked up by XXH3. Owner's run with the full cache,
several maps: **4,865 shaders set, 4,779 in the cache (98.2%), 86 missing**, all in one map load.
The likely cause is the 8 `.pkg` files of `MP_XB2PKG` our Python LZX decoder cannot read (mayan,
egypt, altar and lost island modes: 5.8); a quick fix of its uncompressed-block framing did not
help and was reverted. The player's tool needs a correct XMemCompress LZX reader in C++ (libmspack
from the SDK checkout, with the format's 32 KB frame headers), which will also cut extraction from
~75 minutes to seconds; then the cache should cover 100%, and the missing-shader log checks it.

**Next, 1b:** the draw path from NG2's `video.cpp` adapted to our SDK and device layout (shifted
offsets, `reports/d3d_map.md`): guest-memory buffer and range sync, render targets keyed by EDRAM
placement, Clear, Resolve, textures (untile), the shader cache's SPIR-V into pipelines (async +
pipeline list), draws, rect/quad lists, and the front buffer presented in the comparison window;
first target the menu and HUD (41 inline draws a frame), then the match.

### 6.2 Part 1b (2026-11-26, in progress): ng2recomp's renderer in the comparison window

Commits 368c4e8 and the one with this section. ng2recomp's `video.cpp` / `interp.cpp` /
`win_display.cpp` and host shaders are in `work/gbmp/src/nr/ng2/` (GPL-3.0-or-later, authorship in
the headers), adapted to our SDK (`ng2_compat.h`) and device; NG2's game modules are stubbed.
With `gbmp.nr_window=true` it draws the game's frames from the hooked D3D calls in a second
window beside the emulated one (Vulkan, RTX 3070 Laptop in the tests).

What the owner's runs showed, and what was fixed on the way (each found by comparing the two
windows and NG2's own F7 trace, `~/ng2-trace-N`):

| Symptom | Cause | Fix |
|---|---|---|
| main menu | - | drawn correctly at the first try |
| match: only the left half | predicated tiling: the game's surfaces are one tile wide (640x736, 2x MSAA) | targets bound between BeginTiling and EndTiling get the tiles' extent; draws are seen once and land in place |
| match: right half the clear colour | EndTiling's resolves clear after copying (flags 0x300); our target holds the whole frame | the clear keeps to the tile's rect |
| scissor garbage | NG2's scissor fields (11848 / 12668) | ours: 11860 / 12684 |
| props, characters, the pack black | cube textures not supported by NG2 ("texture skipped (3D or cube)"): dynamic objects are lit from cube maps | cube textures (6 faces, 4 KB-aligned, base level) |
| characters missing (drawn, invisible) | the engine's bone palettes go straight into the command buffer (`sub_8290BB48`, SET_CONSTANT packet filled by `rendd3d_setMatrixPalette`), never into the device's constants the renderer reads | hook: noted, read at the next draw and laid over the device's constants until the game sets those registers the usual way |
| shaders the hooks never reported | objects set by code that writes the device directly | identified at draw time from the XG object |

Diagnostics added: `video: draws (2 s)` (drawn / left out by reason); `GBMP_NR_NOSTENCIL`,
`GBMP_NR_NODEPTHEQ` test switches (both ruled out as causes).

Open (next): the character's textures look wrong (dark patches over the uniform and hair: the UV,
texture or lighting inputs of the skinned shaders still to be checked); cube maps without mips;
3D textures; decals and some lighting differences to compare; the `$` HUD glyph is the game's own
(the same in the emulator).

### 6.3 Stage 1 result (2026-11-26)

Further runs after 6.2:

| Symptom | Cause | Fix |
|---|---|---|
| every texture transposed (crate planks, bricks, book spines, fluted columns turned 90 degrees; square floor tiles hid it; the HUD, with 32-bit float UVs, was right) | `16_16_FLOAT` vertex elements (FLOAT16_2 texture coordinates, 1,700 of ~1,950 draws a frame) decoded with x from the low half of the swapped word | `deps_changes/xenosrecomp/0002`: x from the high half; shader cache rebuilt (6.5 min) |
| (test) mip levels suspected | ruled out with `GBMP_NR_NOMIPS=1` (base levels only: still transposed) | switch kept for later checks |

**State:** the comparison window shows the main menu and match frames close to the emulated ones
(owner: "the pictures look alike"): world, lighting, cube-lit props, characters with their bones,
HUD, post effects. Visible remaining differences: the character's uniform and the pack somewhat
darker. Every shader the game sets is in the cache built from the player's files (missing-shader
log clean in the archives' MP content; 8 `.pkg` files unread by the Python extractor).

**Stage 1 is done** (target was menus and HUD in the comparison window: reached, and the match
too). Open items carried to stage 2: character shading differences; cube maps without mips; 3D
textures; the 8 unreadable `.pkg` (C++ LZX reader); `native_gpu` (no emulation) as the primary
mode; the launcher's "Compile shaders" step; performance not measured yet.

## 7. Stage 2 (started 2026-11-26)

### 7.1 Primary mode

`gbmp.nr_primary=true` with `--gpu.driver=null`: the SDK's null Xenos driver still runs the
title's PM4 (fences, interrupts, register and memory writes) but draws, copies and presents
nothing; the native renderer presents in the game's own window (ng2recomp's SDL window lookup)
and writes the resolves the CPU reads back to guest memory (off in comparison mode). A cheaper
route than porting ng2recomp's `native_gpu.cpp` (which replaces the graphics system and would need
our SDK's graphics driver interface); the PM4 parsing it avoids cost NG2 ~5% CPU. Not shown in
this mode yet: the SDK's ImGui overlays (F4 settings, achievement toasts), which its presenter drew.

The owner played matches in it: menu, matches, proton beam, characters.

### 7.2 16-bit vertex components (patch 0002 extended)

Spiky skinned meshes while running and on the face when holding a ghost: the bone indices
(`16_16_16_16`, SHORT4) still read with the halves of each dword the old way while the weights
(`16_16_16_16_FLOAT`) and texture coordinates were already exchanged. Patch 0002 now reads every
16-bit component format (`16_16`, `16_16_16_16`, `16_16_FLOAT`, `16_16_16_16_FLOAT`) through
`vfetchLoad16`: under 8in32 the dword's halves are exchanged, so x is the first halfword in memory.
Owner: no artefacts left.

### 7.3 Performance, first comparison

Same place (library, solo match, standing), 30 s each, RTX 3070 Laptop, 30 fps (the game's own
pace) in both; `tools/nr/perf_sample.ps1`:

| | GPU utilisation | GPU board power | CPU (cores) | draws / frame |
|---|---|---|---|---|
| Emulation, D3D12 (SDK Xenos) | 39% avg | 38.6 W | 0.79 | - |
| Native renderer, primary | 36% avg | **19.6 W** | 0.83 | ~2,540 |

Utilisation reads about the same because the GPU clocks down under light load; the board power
says the native renderer does the same frame with about half the GPU energy (ng2recomp measured
the same trend against the SDK's emulation). CPU is equal for now (the renderer's work moves to
the game's render thread and the "Render Commands" thread; the null driver still parses PM4).
Not measured yet: render scale above 1, frame-time distribution, the Steam-Deck-like low end.

### 7.4 Integrated GPU, pipelines

- `gbmp.nr_gpu=<part of the name>` picks the Vulkan device (the log lists them: here
  "NVIDIA GeForce RTX 3070 Laptop GPU" and "Intel(R) Iris(R) Xe Graphics"). On the Iris Xe the
  native renderer runs the menu and matches; the owner found the performance fine.
- Effects appeared late on the Iris Xe (only after firing each weapon for a while): ng2recomp makes
  pipelines on worker threads and leaves a draw out until its pipeline exists; the Iris Xe compiles
  slowly, and new weapons brought pipelines not yet in `cache/gbmp_pipelines.bin` (14,556 draws left
  out over the session, all "no pipeline yet"). `gbmp.nr_sync_pipelines=true` makes a pipeline at
  the draw that needs it (a short hitch the first time instead of a missing effect); owner: fine.
- For players (stage 2, launcher): after "Compile shaders", build the listed pipelines for the
  chosen GPU too (driver cache warm before Play), so neither hitches nor missing effects.

### 7.5 Stage 2: remaining items

1. Launcher: renderer choice (emulation / native), GPU choice, "Compile shaders" step (C++
   POD/LZX reader + XenosRecomp + DXC shipped as tools), pipeline prebuild.
2. The SDK's overlays (F4 settings, achievement toasts) in primary mode.
3. Cube map mips, 3D textures. The character's shading differs from the emulated picture the other
   way round: in the side-by-side recording of 2026-11-27 (one game, `gbmp.nr_window`,
   `captures/side_30_60.mp4`) the character is nearly a black silhouette in the **emulated** window and
   lit (grey jacket, the pack's details, light from the beam) in the native one; the scenery is the
   same in both (owner noticed it first). Which matches the console is open: compare with a recording
   of the real Xbox 360 on the same map.
4. Measurements: render scale, frame-time distribution, the iGPU in numbers.

### 7.6 Complete shader cache, cube mips (2026-11-27)

- **`tools/nr/podx`** (C++, libmspack's LZX decoder): `podx unpack <in.PODLZX> <out.pod>` unpacks a
  whole archive in about 10 s (the Python decoder took ~75 min for the four). A chunk (128 KB of the
  file) is an XMemCompress stream: frames of a u16 compressed size (or 0xFF, u16 output size, u16
  compressed size) and their bytes; the frames' bytes together are one LZX bitstream. 4 chunks of
  ~14,000 decode only without the pad byte after an odd-length uncompressed block
  (`tools/nr/podx/lzxd_xmem.c`, libmspack's `lzxd.c` with that switch; retried per chunk). All
  chunks of the four shader archives decode. `tools/pzx.py` `PodRaw` reads an unpacked `.pod`;
  `build_shader_cache.ps1` unpacks first.
- **Census**: 11,982 containers (was 11,697), 10,652 distinct microcode (was 10,464), 0 unreadable
  files; translated without failure (9 min 50 s), cache 73 MB. In the museum the old cache missed
  20-23 thousand pixel-shader draws per 2 s (the floor and walls gone, the sky seen through);
  with the new one, a session over several maps logged **no draw without a shader**.
- **Cube maps with mips**: each level holds the six faces a slice stride apart (rows aligned to 32
  blocks, slices to 4 KB), levels from the mip address, the packed tail as one more level with six
  slices; uploaded per level and face, the view with all levels.
- Seen side by side, still open: a barrel in the cemetery is lit on its side in the emulated
  picture and on its end in the native one (not mips: the same with `GBMP_NR_NOMIPS=1`); with the
  dark character, likely the lighting inputs (normal maps). The SDK's D3D12 texture cache does not
  support signed DXN / DXT5A ("Signed compressed textures ... are not supported"). **Checked, not the
  cause**: a log of every format / sign combination bound (Lost Island, a match) shows signs only on
  a 1280x720 `16_16_16_16_EXPAND` texture (the HDR picture, float either way) and a 256x256
  `32_FLOAT` one; the game binds its DXN normal maps unsigned. (The native renderer ignores the fetch
  constant's signs; nothing it draws needed them so far.) Next: the barrel's draw constants (light
  directions and colours, set by the CPU per object) in the native trace against the command
  buffer.
- **Per-object lighting differs both ways** (side-by-side screenshots, owner's session): darker in
  the native picture - the barrel's wood (cemetery), the props on a shelf, a statue and its white
  pedestal (Mayan map), sometimes the character's hair; lighter - a large stone platform. Walls,
  floors and static scenery match. Ruled out: 2D and cube mips (`GBMP_NR_NOMIPS=1`), signed normal
  maps (above), constants written into the command buffer (logged: VS 40.. bone palettes only),
  the constant mask (`GBMP_NR_ALLCONSTANTS=1`: every register, no change), the vertex formats of
  normals / colours (the 17 declarations in the image: normals `10_11_11` signed, colours
  `D3DCOLOR`, swizzles in the declaration type bits 10-21 all identity apart from D3DCOLOR's BGRA,
  which `ElementFlags` handles). Hypothesis for next time: lighting baked into vertex colours (many
  declarations carry `COLOR0..3`; one skinned declaration reads `COLOR1` from stream 1) read from
  the wrong place or stale memory; check the white pedestal's draw in the native trace.
  `GBMP_NR_NOCOLORSWAP=1` (no BGRA swap of `D3DCOLOR` vertex colours): the torch light baked into
  the walls' vertex colours turned blue (red in the emulated picture), so the swap is right and
  ordinary vertex colours are read correctly; the objects that differ are lit another way (per
  object, e.g. light probes set by the CPU), next to trace.
- **Found and fixed: the light probe cube maps were sampled in the wrong direction.**
  `CDynamicLightProbe::setup` (`sub_826C1E28`) gives each object a 16x16 texture the CPU keeps
  updating (`CDynamicLightProbe_update`); bound, it is a **cube** (`8_8_8_8`, tiled, 8in32, swizzle
  BGRA, PS slot 1; a log of every 16x16 binding, Lost Island). Objects and characters take their
  light from it, walls and floors from vertex colours. XenosRecomp translated `cube rD, rS.zzxy,
  rS.yxzz` as `cube(rS)` and sampled with `rS.xyz`, ignoring the operand's swizzle: wherever the
  shader did not keep the direction in `.xyz` the cube was read in another direction (the barrel lit
  on its end instead of its side). `deps_changes/xenosrecomp/0004-cube-operand-swizzle`: the first
  operand with its swizzle, direction `(z, w, x)` of it, as Xenia reads it. Cache rebuilt (11,982
  shaders, 7.5 min). Owner, side by side: "fixed". Which
  renderer matches the console is still open (a console screenshot of the same spot settles it).
- Pipelines on a map never played before are made in the background: thousands of draws a second
  left out for the first few seconds (Iris Xe); they are kept in `cache/gbmp_pipelines.bin` for the
  next start. A complete pipeline list over all maps would remove it.

### 7.7 Character lighting checked against the PS3; mixed 30/60 match (2026-11-27)

- **Characters in shade are dark, and that is right.** Side by side the native renderer drew the
  characters near-black at the Lost Island brick parapet where the Xenos emulation (D3D12 and
  Vulkan alike) drew them bright white. The PS3 version (RPCS3, BLUS30307) at the same spot: dark
  reddish-brown, as in the native picture (its colours a little washed out, its behaviour the
  same); in a dark corridor too it darkens. So the open question of 7.6 is settled for the light
  probes: the native renderer follows the game.
- **The bright characters come from running the emulation above 30 fps.** At the console's own
  pacing (`--gbmp.decouple=false`) the emulation draws them dark as well. They turn bright with
  `decouple` (60 fps with render-only frames) and with `--gbmp.native_hz=60` (60 full frames), and
  stay bright with the probe update run every frame and with `--gbmp.interp_objects=false`. The
  emulation is meant for 30 fps only (the `xbox-gpu-emulated-legacy` branch), so it is not fixed.
  **Compare the two renderers with the emulation at 30 fps**; in one process that means the game at
  30 (the native window's interpolation, `nr_interpolation`, cannot keep up on Iris Xe and pauses
  itself), so 30 against 60 is two processes.
- Ruled out on the way: cube mips, XenosRecomp patches 0003 and 0004 (four instances with variant
  shader caches made from `d3dtrace/shaders`), the probes' contents (normal in guest memory and as
  uploaded: 50-145 per channel; a white probe lights the character, so the shader works), packed
  mips (`packed 0`), a stale texture cache in the emulation (probe object: `+244` the pixels in the
  `0xE0000000` view, `+248` = `0x6000`, six 4 KB faces; `+240` is a small handle, not a pointer).
- **Mixed match works:** an emulated instance at 30 fps and a native instance at 60
  (`native_hz=60`) on one PC joined the same Lost Island match and played together, lighting alike.
  Still to check: a whole match, which side hosts, two PCs, host migration between them.
- Code (commit 4cfaa97): `gbmp.nr_render_scale` (1, 1.5, 2-8: NG2's `render_scale` had no command
  line option); light probe cubes rewritten in place instead of a new texture per change
  (`GBMP_NR_CUBE_RECREATE=1` restores the old way).

### 7.8 Ambient occlusion, stage 1: insertion point, projection, debug views (2026-11-27)

Goal (owner): screen-space ambient occlusion in the native renderer. Plan: (1) where it goes and
the camera's projection, debug views; (2) GTAO (after XeGTAO, MIT) at half resolution with a
denoiser, multiplied into the scene, a setting, cost on NVIDIA and Iris Xe; (3) optionally AO on
the ambient term only (probe cubes / lightmaps) through the material shaders.

- **Where (draw trace `~/ng2-trace-11`, Lost Island):** the match draws its 3D scene into one
  colour + depth pair (1280x720 in the 1280x736 tiled area, 2x MSAA). Reversed Z: depth cleared to
  0, tested `GEQUAL`, viewport `z -1 1` (depth = 1 - ndc). Order: sky, ~950 opaque draws, ~1,400
  alpha-blended draws that write depth (alpha tested / blended world), 10 more, then the game
  **resolves the depth** (`resolve flags 0x14 ... fmt 33 -> 0xf027a000`) and draws effects,
  particles, slime (additive) and post processing (copy, bloom chain at 320x180/160x90, composite).
  The AO pass runs right after that depth resolve, from the resolved R32 depth (single sample, host
  pixels), on the colour target bound with it, so everything transparent and the post effects
  still draw over it.
- **Projection from the draws:** every scene draw's VS `c0..c3` is world x view x projection (rows).
  With a rigid world, row 3 is the view direction (w = distance), row 2 = k * row 3 + m, rows 0/1 =
  xs (ys) x the right (up) axis + cx (cy) x row 3; solved per draw, checked for a perspective
  matrix. All 2,380 scene draws of the trace frame agree: **xs 0.9583, ys 1.7037 (16:9), k
  1.000122, m -0.25** (near 0.25, far ~2,500), cx = cy = 0. The game's camera in memory is not
  needed.
- **Code:** `video.cpp` `CaptureAoProjection` (in `Draw`, only while AO is on) and
  `RunAmbientOcclusion` (in `RunResolve` after a whole-target depth resolve of the frame's scene
  depth, at least 1024 guest pixels wide); shader `shaders/ao_debug_ps.hlsl` (view-space position
  from depth, normals from the nearer neighbour each way). Test switch `GBMP_NR_AO_DEBUG=1`: distance
  (near white, far dark, sky blue), `=2`: normals. Unset: nothing changes (no capture, no pass).
- **Run (owner's, Containment map, primary mode on NVIDIA):** log `video: AO projection xs 0.9583
  ys 1.7037 k 1.000122 m -0.2500 z -1.00 1.00 vp 640 640 -360 360 (2018 draws), depth 1280x720,
  colour 1280x736 x2`, the same as the trace, stable over the match (400-2,018 draws give it).
  Distance view: smooth, near column bright, hall darker with distance, fine detail (chandelier,
  chairs, railings, plant leaves) sharp; the game's lights, fog and post effects drawn over it.
  Normal view: floors one colour (up), walls facing left/right their own colours, the column
  facing the camera, clean silhouettes. Depth, linearisation and normals are right: stage 2 can
  build on them.

### 7.9 Ambient occlusion (GTAO), CAS, MSAA and the F8 graphics menu (2026-11-27)

- **GTAO** (ground-truth ambient occlusion, Jimenez et al. 2016; the horizon search and slice
  integral after Intel's XeGTAO, MIT, rewritten for this renderer): `shaders/ao_ps.hlsl` writes
  visibility and view z into an R16G16_FLOAT texture, `ao_apply_ps.hlsl` filters it over 4x4 texels
  weighted by view-z closeness (the size of the 4x4 Bayer jitter of slices and steps), upscales it and
  the pipeline multiplies the scene's colour by it (alpha kept). Shared code in `ao_common.hlsli`.
  Runs at the 7.8 insertion point (after the scene's depth resolve, before effects and post), from
  the projection solved from the draws. Quality: Low (half resolution, 2 slices x 3 steps), Medium
  (half, 3 x 4), High (full, 4 x 6). Strength 0-1 = the AO raised to that power. Radius 1 view unit
  (`GBMP_NR_AO_RADIUS`), falloff over its outer 61.5%, power 1.5 (`GBMP_NR_AO_POWER`).
  `GBMP_NR_AO_DEBUG=3` shows the AO alone.
- **Cost** (RTX 3070 Laptop, `NG2_PROFILE=1`): Medium at 1x 0.18 ms (AO) + 0.24 ms (apply); at
  render scale 2 (AO texture 1280x720) about 0.5 + 0.4 ms. Characters, props and the player are in
  it; translucent ghosts are not (they don't write depth), as it should be.
- **Bug found: reading upload memory back.** The first version read each draw's c0..c3 from the
  upload buffer, which is write-combined GPU memory: ~40 us a draw, ~65 ms a frame, the match at
  14 fps with AO on (the stage 1 debug runs had the same drops). Now read from the guest's register
  block (big-endian). With it AO costs nothing on the CPU (60 fps, 3-4 ms a frame in draws).
- **CAS** (contrast adaptive sharpening, after AMD FidelityFX CAS, MIT; `shaders/cas_ps.hlsl`) on the
  final picture right after the game's composite (pixel shader `2F82069F5DBC7C5C`, once a frame in
  every match trace, followed by the HUD's ~13 draws), so the HUD is left as drawn. The final target
  is HDR (`R16G16B16A16_FLOAT`, the game's 7e3, glow above 1 until the present): the shader must not
  clamp to 1 (a `saturate` there cut the lamps' glow off).
- **Bug found: the composite is an inline draw.** It is drawn with BeginVertices (the game writes its
  vertices after the call; the renderer records it at the next hooked call). Flushing it at once to
  run the post pass drew it with the last frame's vertices: the whole picture's colours shifted
  whenever CAS or FXAA was on (found with a split-screen switch, `GBMP_NR_POST_SPLIT=1`, a 20 s
  recording with the box toggled every second, R/G/B of the untouched half 164/97/74 on vs
  181/119/104 off, and a bisection of the pass by the sharpness slider: even "do nothing but flush"
  shifted it). Now the pass runs inside FlushPendingDraw right after the composite is submitted.
  An FXAA pass was written as well and removed at the owner's request.
- **MSAA** 2x / 4x / 8x / off through ng2recomp's `antialiasing` cvar: RunSwap's ApplyRenderScale
  makes the targets again at the next frame (checked: off, 2, 4, 8, 2, 4 in a match).
- **F8 menu** (`gbmp_hotkeys.cpp` polls F8 while this instance's window is in front): a panel in the
  top-right corner drawn with GDI into a bitmap when something changes, uploaded and alpha-blended at
  present. Mouse (polled, no window procedure) and keys (Up / Down / Left / Right / Enter / Space).
  Rows: Ambient occlusion (on, strength 0-1 with a mark at 0.3, quality), Sharpening (CAS) (on,
  sharpness 0-1, mark 0.5), MSAA (on, 2x / 4x / 8x), FPS counter (on). Changes are not saved.
- **FPS counter** in the top-right corner (frames a second and ms a frame over half a second; green
  from 55, yellow from 30, red below); the menu opens under it.
- **Defaults (owner):** AO on, Medium, strength 0.3; CAS on, 0.5; MSAA off (the menu offers 4x);
  FPS counter on. Settings: `gbmp.nr_ao` (0-3), `nr_ao_strength`, `nr_cas`, `nr_cas_sharpness`,
  `nr_msaa` (0/2/4/8), `nr_fps`.
- **Frame drops** seen in a match at render scale 2 (14% of seconds at 50-58 fps, frames at 18-20 ms
  for a while, few spikes over 25 ms) were there before this work too (earlier native 60 runs:
  13-44% of seconds below 59, many more spikes); a separate task.
- Run with `--gbmp.decouple=false --gbmp.native_hz=60` (else the old decouple mode renders 60 with
  the simulation at 30 and the ghosts' translucent effect moves at 30).

### 7.10 Saved options, FXAA, frame limit 30 / 60 with a double present, pipelines per MSAA (2026-11-27)

- **Saved between starts:** the F8 menu writes `<exe dir>\gbmp_graphics.toml` (plain `key = value`: ao,
  ao_quality, ao_strength, cas, cas_sharpness, fxaa, fxaa_quality, msaa, msaa_samples, frame_limit, fps)
  at each change (a slider when let go); read at the start over the defaults, not over a group given on
  the command line or in the environment (`GetLayer() >= kEnvironment`). Not the SDK's `Save` into
  `gbmp.toml`: that writes every non-default setting, the test flags included.
- **FXAA back** (owner: "for old / integrated GPUs", shown as a note after On / Off), quality Low /
  Medium / High, sub-pixel blend 0.25 (FXAA 3.11's 0.75 blurred the textures), before CAS. **FXAA and
  MSAA are one or the other:** turning one on turns the other off and locks it (grey, no input); both on
  at the start keeps MSAA.
- **Frame limit 30 / 60** (default 60): without decouple the engine's own lock `gbmp.native_hz` (read
  each frame, the PC version's "Lock to 30/60Hz": dt real time, physics 2 x rate), with decouple
  `gbmp.render_fps`. A V-Sync check box was tried and removed (the swapchain is FIFO already).
- **Even 30 fps: each frame presented twice** (`gbmp.native_hz_vblank`, on): the second present of the
  same picture makes FIFO show every frame exactly two refreshes and holds the game to the monitor; the
  engine's wait is shortened (1.25 x the rate) so the presents decide. Measured with a 12 s 60 fps
  ddagrab capture while turning the camera, counting how many refreshes each picture stays
  (scratch `runs.py`): NVIDIA 60 fps 98.5% one refresh (the capture is accurate); 30 fps on the timer 70%
  two refreshes (1 / 3 pairs every ~6 frames), waiting for the display clock's vblank 66-76% (DXGI's
  vblank times in a window are too rough), **double present on NVIDIA 89%** (the rest at the game's own
  hitches). On Intel Iris Xe nothing helps: at 60 fps only ~80% of the game's frames reach the screen
  (Windows copies the iGPU's picture to the panel the other GPU drives, unsynchronised); with a single
  GPU or the panel on the iGPU (MUX) this does not happen.
- **Pipelines per MSAA:** the player's pipeline list now records a game-multisampled target's pipeline
  with the game's own sample count (2, or 4 for its 4x ones) and is moved to the setting in use when
  read, like the seed; an MSAA change in the menu asks for all listed pipelines again in the background.
  At the start on Iris Xe 1,897 pipelines are made instead of 5,495 (every sample count seen before);
  after an MSAA change the scene no longer waits for its pipelines one draw at a time.
- **Network match checked (owner, one PC, NVIDIA):** native at 30 (double present) and native at 60
  played one match: 30.0 and 59.9 fps without drops for a minute, dt 0.0334 and 0.0168 s (each its own
  rate, the same game speed), peers found each other, no errors. A third instance with the Xenos D3D12
  emulation at the console's 30 joined the same match without errors; with three instances on one
  laptop the frame rates dropped (each 1-1.6 cores busy, native 60 down to 52-57 fps, the GPU at 39%):
  the CPU shared, not the network.

### 7.11 SMAA 1x as a third anti-aliasing choice (2026-11-27)

Owner's request: SMAA between FXAA and MSAA, one of the three at a time.

- Reference implementation `deps/smaa` (iryoku/smaa 71c806a, MIT, unchanged): `SMAA.hlsl` through its
  `SMAA_CUSTOM_SL` hooks (`shaders/smaa_common.hlsli`: bindless textures and the linear clamp sampler from
  the 24-byte push constants; "point" fetches with the same sampler, all at pixel centres; the vertex-shader
  parts called per pixel). `AreaTex.h` (RG8 160x560) and `SearchTex.h` (R8 64x16) uploaded once.
- Passes (video.cpp `RunSmaa`, in `RunPostEffects` where FXAA runs: after the final composite, before the
  HUD, then CAS): luma edges into RG8 (cleared first: the pass discards pixels without edges; luma taken
  clamped to 0-1, the picture is HDR), blending weights into RGBA8, neighbourhood blending into the target
  (nothing clamped). Quality Low / Medium / High = SMAA presets MEDIUM / HIGH / ULTRA (threshold as a push
  constant, the weight pass compiled per preset: `smaa_weight_{low,medium,high}_ps.hlsl`).
- F8 menu: rows FXAA, SMAA, MSAA with a quality each; a row's `excludedBy` is now a bit mask, so the one
  turned on turns the other two off and greys them. `gbmp_graphics.toml`: `smaa`, `smaa_quality` (MSAA kept
  over SMAA over FXAA when a file has several on). Setting `gbmp.nr_smaa` 0-3. Launcher: Off / FXAA / SMAA /
  MSAA (reports/launcher.md).
- Run `ui2d_native_x2` (x2, 60): SMAA Medium + AO + CAS at 60.0 fps, 16.67 ms average, no warnings. Picture
  judged by the owner in play; no per-pass GPU timing taken yet.
- Open: once, in an earlier run from the player package (MSAA 4x on, build before SMAA), the owner saw
  distorted characters on the match results screen; not reproduced in this run (SMAA). Next step if it comes
  back: the same screen with MSAA 4x, then nr_window comparison with the emulation at 30 fps.
- Likely cause of that report (2026-11-27, later): pipelines, not shaders. The package's first run logged
  `making 0 listed pipelines`: a new install has no pipeline list, and with async_pipelines a draw whose
  pipeline is still being made is left out. The first results screen could miss text layers for some
  frames; the dev build (1998-4849 listed pipelines) draws it at once, which is why it did not come back.
  Fix: `tools/make_package.ps1` ships the Release build's `cache\gbmp_pipelines.bin` (shader hashes and draw
  states, ~4,800 records, no game data) as `ng2-pipelines-seed.bin` next to gbmp.exe: NG2's seed, made in
  the background at every start. Checked: a clean package installed from the ISO logged `making 0 listed
  pipelines and 2020 from the seed` (the records for MSAA off), and its draw reports over the first 25 s
  had no draws left out.
