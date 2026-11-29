# Ray-traced / screen-space reflections — stage 0 (recon)

Branch `rt-reflections`. Goal: find out whether better reflections (SSR first, ray tracing as an
option) can be added to the native renderer, and where they would plug in. No game run in this
stage: static analysis of the game's own shaders only.

## 0.1 Method

- Shader containers extracted as for the shader cache (`tools/nr/podx` + `tools/nr/pod_shaders.py
  --dump`, MP_XB2PKGART, MP_XB2SET, MP_XB2PKG, XB2PKGART + XEX image): 11,982 distinct containers
  (game data, kept outside the repository).
- New tool `tools/rt/shader_names.py`: reads each container's D3DX constant table (big-endian,
  container +16) and reports sampler / float constant names per pixel shader, sampler sets, and the
  files each shader comes from.
- One typical shader translated to HLSL with XenosRecomp's single-file mode
  (`XenosRecomp <container> <out.hlsl> shader_common.h`) to see how the reflection term is built.

## 0.2 How the game does reflections today

- **One mechanism: `probeEnvMap`**, a cube map (64x64 DXT1 per the earlier character shader
  analysis, report native_render_recon 7.x). No planar reflections, no screen-space pass, no
  reflection-specific float constants (no `envStrength`, `fresnel`, ... in any constant table;
  the whole float-constant list is lighting, fog, shadows, texture transforms and a few post passes).
- Pixel shaders: 9,798 distinct containers; **2,986 (30%) sample `probeEnvMap`**.

| lighting kind (by samplers) | no env | env | env + specular map |
|---|---|---|---|
| world (lightmapped: `radLightMap1..3`) | 735 | 242 | 138 |
| probe-lit objects / characters (`lightingProbeCube`) | 1,190 | 326 | 225 |
| other (FX, decals, unlit, post) | 4,887 | 1,262 | 793 |

- Lightmapped world shaders with an env map exist on every MP map. Most per set package:
  Streets 104 of 273, Reading Room 61 of 126, Office 31 of 184, Rotunda 28, Rooftop 24; fewest:
  Lost Island / Altar 8, Basement Stacks 8. Streets and Reading Room are the best test maps.
- Named `.mtb` materials with env: proton pack (incl. gold), PKE screens and lights, goggle lens,
  eyes of all characters, slime (decals, tether, mine, splats). The world materials live inside the
  `.pkg` sets without readable names.

### The reflection term (world shader `9a6b2b2efef243f2`, Streets; diffuse + normal + specular + env + lightmaps)

```
N   = tangent frame (interpolators) * normal2DTex
R   = reflect(-V, N)                       // world space, V from an interpolator
env = probeEnvMap(R).rgb
alb = lerp(diffuse.rgb, env, specular2DTex.a)   // reflectivity = specular map alpha
out = alb * radiosity lighting (radLightMap1..3, shadow) ...
```

So per pixel the shader already has everything a better reflection needs: **world-space reflection
direction, a reflectivity mask (specular alpha) and the fallback (the cube)**. The env colour is
blended into the albedo **before** lighting, so a post pass cannot simply replace it in the final
colour: the substitute has to go in at the cube fetch inside the game's shader, or the shader must
write the parts a post pass needs.

## 0.3 What the native renderer offers

- **plume has DXR / Vulkan ray tracing**: acceleration structures (`createAccelerationStructure`,
  `buildBottomLevelAS`, `buildTopLevelAS`), ray tracing pipelines and `traceRays` with shader
  binding tables, on Vulkan and D3D12. No inline ray query (RayQuery in pixel/compute shaders):
  only the full RT pipeline.
- We translate every shader ourselves (XenosRecomp) → the cube fetch of `probeEnvMap` can be
  recognised at translation time (sampler name from the constant table) and changed.
- Post passes already hook into the frame (GTAO after the scene depth resolve, CAS/FXAA/SMAA after
  the composite) — the same pattern fits an SSR pass.
- GPU headroom: 3070L ~6.8 ms/frame at 60 fps in matches (CPU is the limit), so a 1-2 ms pass is
  affordable. Hardware RT: all players' dGPUs so far (3070L, 4060L, 4080S, 5070 Ti); not Iris Xe.

## 0.4 Hard parts

1. **Where the result goes.** Because env is lerped into the albedo before lighting, the clean
   point is the `tfetchCube(probeEnvMap, R)` itself. A full-screen SSR/RT pass runs after the scene,
   too late for that. Options:
   - a) *MRT + post*: the patched shader writes a second target with R (packed), reflectivity and
     the factor that multiplies env in the final colour (lighting × reflectivity); the post pass
     adds `factor * (ssr - env)`. The factor is not generic: it needs per-shader-family handling.
   - b) *Previous-frame lookup*: the patched cube fetch samples last frame's SSR/RT reflection
     buffer (reprojected) and falls back to the cube. One shader change, no MRT, one frame of lag
     (fine for reflections, standard in many engines). **Recommended first try.**
2. **Geometry for ray tracing.** Vertices reach us as guest vertex buffers + Xenos vertex shaders
   (skinning and projection in the shader). For BLAS we need world-space triangles: static world
   geometry could be captured once per round (stream-out / compute replay of the VS for draws using
   lightmapped shaders, plus the world matrix); characters and props per frame would cost too much
   at 2,000-4,000 draws/frame. RT = static world only.
3. **Shading at the hit point.** The game's pixel shaders cannot run as hit shaders. A simplified
   material: albedo texture + lightmap at the hit (the world is lightmapped — that is actually a
   good fit) — needs the hit's UVs, textures per instance (bindless table).
4. **Camera.** SSR needs view/projection (and inverse) per frame; RT needs world↔view. The game
   provides `cProjectionInverse` to a few post shaders; the full matrices have to be found in the
   VS constants (engine RE work, as for GTAO's depth).

## 0.5 Proposed stages

| stage | work | result |
|---|---|---|
| 1 | XenosRecomp patch: `probeEnvMap` fetch → `envReflect(R, cube)` helper, routed through a renderer-owned buffer; F8 toggle off = original | infrastructure, no visible change |
| 2 | SSR pass (Hi-Z march in the scene depth + colour of the previous frame), result in a reflection buffer; patched fetch reads it (option b), cube on miss / off-screen; F8: Off / SSR | sharper reflections on floors, puddles, glass of Streets / Reading Room |
| 3 (optional) | RT for the static world: BLAS per round from lightmapped draws, `traceRays` only for SSR misses, hit shading = albedo × lightmap; F8: SSR+RT (dGPU with RT only) | off-screen reflections |

Stage 1-2 are the realistic target; stage 3 only if stage 2 looks worth it. Before stage 1 a short
game run (owner's command) to check that `probeEnvMap` surfaces are visible enough in the test
maps (wet streets, polished floors) — if they are small, the effort is not worth it.

## 0.6 Open questions for the owner

- Start stage 1 (translation patch + toggle), or first a run where the env term is forced to a
  bright colour so the reflective surfaces are seen in the game?

## 0.7 Run: reflective surfaces in the game (GBMP_NR_ENV_DEBUG=1)

Debug switch in video.cpp: `GBMP_NR_ENV_DEBUG=1` binds a magenta cube (`DESCRIPTOR_DEBUG_CUBE`)
in every slot named `probeEnvMap` (pixel shader constant table, `SamplerSlots`), so each surface
shows magenta in proportion to its reflectivity. Native primary mode, 60 Hz, scale 2.

Reading Room (owner's match, start of a survival round):
- **the tiled floor is strongly reflective** and covers roughly a third of the picture: the best
  possible SSR case (flat, large, camera looks at it at a grazing angle);
- walls, pillars, balcony and ceiling show a weak tint (low reflectivity): not worth tracing,
  keep the cube there (threshold on reflectivity);
- proton pack tubes / metal parts reflective; carpet runner, wooden furniture, books are not.

Conclusion: worth it — stage 1 (fetch helper + toggle) and stage 2 (SSR on the floor-class surfaces)
have a large, visible target in at least this map.

Second map (underground stacks / sewer level, candles and a floor grate; census: few env world
shaders): **almost no reflective world surfaces** — stone floor, walls, wood all without tint.
Magenta only on slime (drips from the ceiling, the slime trail on the floor, a ghost's stream) and
on the proton pack. Slime is wet and moving: SSR would make it look glossy, but the area is small.

So the gain depends on the map: big on Reading Room (and expected on Streets / Office by the
census), small on the underground maps.

Same map, later in the round: **slime puddles on the floor are large and fully reflective**
(slime decals, `decal_slime*` materials) — a flat floor-level surface like the Reading Room tiles,
and they appear on every map wherever slime lands (dynamic decals). Equipment cases show a medium
violet tint (metal), the stone rim of the grate and the paper on the floor none. So even the
underground maps have a real SSR target during play: the slime puddles.

Streets (proton stream on a ghost): the road, sidewalk and crossings are **not** reflective (dry
asphalt). Reflective: **window glass of every building** (fully), the large **shop window** on the
left, **car bodies** (NYPD car), street lamp heads, pack metal. These are mostly **vertical
surfaces facing the camera**: their reflection rays go sideways / back towards the camera, i.e.
mostly off-screen, where SSR has no data (falls back to the cube). This is the case where ray
tracing (stage 3) would make the difference; SSR alone will mainly improve floors (Reading Room
tiles, slime puddles).

## 1. Stage 1: envReflect + the frame's view (done)

- **XenosRecomp patch 0006-env-reflect** (`deps_changes/xenosrecomp/0006-env-reflect`): a pixel
  shader's `tfetchCube` of the sampler named `probeEnvMap` is emitted as
  `envReflect(..., cubeMapData, iPos)`. `shader_common.h` `envReflect`: mode 0 = the same cube
  fetch (no visible change), debug modes 1 (direction as colour) and 2 (world position, 1-unit grid).
  Shader cache rebuilt from the same 11,982 containers: 6.5 min, 74.1 MB (was 73.1).
- **Renderer** (video.cpp): `SharedConstants` +112 bytes at 1760 (mode, inverse view x projection
  rows, viewport, depth mapping); `CaptureReflectionView` takes the frame's view x projection from
  the first draw whose pixel shader samples `radLightMap1` (lightmapped world: c0..c3 = view x
  projection); `FillReflectionConstants` per draw with an env slot; `GBMP_NR_REFL_DEBUG=1|2`.
  `GuestShader::lightmapped`; `SamplerSlots(container, names)` generalises `NormalMapSlots`.
- **Run (Streets, solo match, 60 Hz, scale 2):**
  - log: 2,101 frames, 546,477 lightmapped draws, **0 with a different matrix**, 0 singular → the
    world's transform is the identity, the view is reliable; viewport 640/640/-360/360 (1280x720),
    depth = 1 - ndc (reversed Z, z scale -1, offset 1);
  - mode 2: the shop windows show a regular world grid in correct perspective (vertical lines x,
    horizontal y: **y is up**); on the NYPD car (a dynamic object, not lightmapped) the lines follow
    the curved body as iso-lines and run straight across the flat side windows → the world position
    is reconstructed correctly from depth for any surface, independent of the object's transform.
- 60 fps held with the debug mode.

Next (stage 2): copy of the previous frame's scene colour + depth, screen-space march of
`P + t R` (world) projected with the previous frame's view x projection, result blended over the
cube by hit confidence; F8 toggle Off / SSR; reflectivity threshold (walls' weak tint skipped).

## 2. Stage 2 (SSR) — built, then set aside by the owner

`deps_changes/xenosrecomp/0007-ssr` + video.cpp (`CaptureReflectionHistory`, `FillReflectionConstants`
mode 3, F8 rows "Reflections (SSR)" / "Strength", `ssr` / `ssr_strength` in gbmp_graphics.toml, off by
default): the scene's colour and depth copied after the opaque pass (2560x1440 of a 2560x1472 tiled
target at scale 2 — first build compared the target with the copy's size and never enabled itself;
fixed), the reflected ray marched through them next frame with the previous view x projection.
Owner's decision after trying it: **wants real reflections, not screen-space** → ray tracing. SSR
stays in the branch (off by default) as a possible fallback for GPUs without RT.
Owner's question: proton streams are missing from reflections — the copy is taken before effects
are drawn, and the streams are additive, write no depth: no SSR hit possible. For RT they are not
geometry either: later, as emissive segments from their draws' vertices.

## 3. RT stage 0: what the scene's draws give an acceleration structure

`GBMP_NR_RT_RECON=1` (video.cpp `RtReconNote`): every draw into the scene target while the frame's
view is known; world = pixel shader samples `radLightMap1`. Run: owner's match, ~7,200 frames.

| | per frame |
|---|---|
| world (lightmapped) draws | 245-425 (visible part; culled by the game) |
| world triangles | 18,500-32,000 |
| other draws into the scene target | 1,550-2,200 (props, characters, effects, depth-only passes) |
| other triangles | 210,000-300,000 |

- **All world draws are indexed triangle lists**, none inline, none without a position element.
- **Position = declaration type 0x2A23B9 (FLOAT3)**, stream stride 24 or 28 bytes: plain big-endian
  floats in the vertex buffer — usable for a BLAS after an endian swap (once per mesh).
- World transform = identity (stage 1: one matrix for all lightmapped draws) → positions are world.
- **99.5-99.9% of a frame's world draws (vertex buffer, index buffer, first index, count) were drawn
  the frame before** → the geometry is static: build one BLAS per mesh once, cache by buffer address.
- The whole lightmapped world seen in the run: **556 vertex buffers, 2.2 MB** — small.
- World VS: 3 shaders cover ~95% (E0306474, 3EE938AC, 7CE54E2C).
- The "other" draws carry most triangles (props like tables, shelves, cars; characters; effects;
  depth prepass). Props are needed for a convincing reflection; they have their own world matrix,
  recoverable per draw as (c0..c3) x (view x projection)^-1 — to be checked.

Plan:
- RT-1: plume patch (VK_KHR_ray_query + acceleration structure descriptor in the scene's pipeline
  layout), BLAS per world mesh (endian-swapped FLOAT3 + 16/32-bit indices), TLAS per frame,
  `envReflect` mode 4 = ray query from the pixel's world position along R; first output the hit
  distance as colour (proves the pipeline end to end).
- RT-2: hit shading = diffuse x lightmap of the hit triangle (per-instance table: UV streams, texture
  descriptors), blended over the cube.
- RT-3: props (static non-lightmapped meshes, world matrix from c0..c3), then characters / proton
  streams.

## 4. RT-1: ray queries from the game's pixel shaders (done)

- **No descriptor sets:** the TLAS is passed by its device address in the shared constants (1984) and
  converted in the shader with `OpConvertUToAccelerationStructureKHR` (DXC `vk::ext_instruction`
  4447 + capability RayQueryKHR 4472; checked with spirv-val). The scene's pipeline layout is unchanged.
- **plume 0001-ray-query:** `VK_KHR_ray_query` + feature, `capabilities.rayQuery`,
  `RenderAccelerationStructure::getDeviceAddress()`.
- **XenosRecomp 0008-ray-query:** the 2,986 pixel shaders with `envReflect` get a ray query variant
  (separate cache entry, hash ^ "RAYQUERY"; ps_6_5, Vulkan 1.2 SPIR-V); cache 11,982 → 14,968
  entries, 74 → 96 MB. GPUs without ray queries keep the plain shaders (`RtActive`).
- **Renderer** (video.cpp, `GBMP_NR_RT=1`): `RtNoteWorldDraw` makes a mesh (positions + indices
  swapped, rebased) from each lightmapped world draw the first time it is drawn; `RtUpdate` at the
  frame's start builds up to 128 BLAS (prefer fast trace), drops meshes unseen for 60 s, rebuilds
  the TLAS (all meshes drawn in the last 30 s, identity transforms) when the set changes; buffer
  barriers COMPUTE → COMPUTE → GRAPHICS; buffers / structures freed with the frame slot
  (`g_rtGarbage`). The draw worker's queued command list forwards the AS builds.
- `envReflect` mode 4: ray from the pixel's world position (TMin = max(0.02, 0.002 x view distance)),
  TMax 200; debug output: colour bands every 20 units of hit distance (`GBMP_NR_RT_DEBUG=2`:
  per-triangle colours).
- **Run (Reading Room, owner's match, scale 2 on the 12700H + 3070L):** 554 meshes, 42,370
  triangles, 0 skipped; TLAS 531 instances (rebuilt 100 times while the level was being seen);
  **60 fps held**. The bands on the pillar and walls show the shapes of the reflected balcony
  railing and arches: rays hit the right geometry (`reports/rt1_debug_bands.png`).

Next RT-2: the hit's colour (per-instance table: UVs + diffuse + lightmap of the hit triangle,
barycentrics from the ray query), blended over the cube; F8 toggle.

## 5. RT-2: the hit's colour (first version)

- Per mesh: TEXCOORD0 (diffuse) and TEXCOORD1 (light maps) read at the mesh's creation (FLOAT2,
  FLOAT16_2, SHORT2(N); others logged — none in the run) and kept with its indices in the BLAS input
  buffer; the textures (`diffuse2DTex`, `radLightMap1..3` slots from the constant table) as last drawn.
- Instance table (48 bytes an instance, uploaded every frame, address at shared 2024): indices and
  coordinates addresses, diffuse + sampler, light maps + sampler.
- Hit: barycentric UVs; diffuse at a level of detail from the hit distance (`GBMP_NR_RT_LOD`),
  light = mean of the three light maps (the world shader's radiosity normal-mapping basis is not
  reproduced yet); colour = diffuse x light x `GBMP_NR_RT_GAIN`. `GBMP_NR_RT_DEBUG`: 1 distance bands,
  2 triangles, 3 diffuse, 4 light maps, 5 coordinates.
- Run (Reading Room, video `reports/run/rt2_video_1.mp4`, not in git): 60 fps, no artefacts; the
  effect is subtle — the floor's reflection shows only walls, pillars and the balcony: the tables,
  chairs and lamps the floor should mirror are props, not in the scene yet (RT-3).
- **F8 "Reflections": Off / SSR / RT** (one row, replaces the SSR check box; `reflections` /
  `reflection_strength` in gbmp_graphics.toml, `ssr` still read). RT work (mesh capture, builds) runs
  only while RT is chosen; the ray query shaders are used wherever the GPU has ray queries
  (`GBMP_NR_RT=0` turns them off). A/B on one spot (video `reports/run/rt2_ab_video.mp4`, not in git):
  RT changes the floor's colour clearly (amplified difference), shaped by the tiles' reflectivity.
- **Reflection-only view** (`GBMP_NR_RT_VIEW=1`; the recompiler adds, at the end of pixel shaders
  with envReflect, `oC0.rgb = traced reflection` under GBMP_RAY_QUERY): every reflective pixel shows
  what its ray sees. Reading Room with diffuse-only hits (`reports/rt2_reflection_view.png`): the
  reflected walls, columns, balconies and brick show **their own textures, sharp and correctly
  mapped**, also on the proton pack; almost no misses. Owner: "textures are there".
- Owner asked about normals: the reflecting surface's normal map already bends the ray (the game's
  own reflection vector); the hit's normal map is not used for its lighting yet (the world's light
  maps are radiosity normal mapping: three directional maps weighted by the normal) → next.

## 6. RT-3: props (works; owner: tables, proton pack and trap reflect, characters don't yet)

- Meshes and instances split: one BLAS per mesh, instances (world: identity, kept 10 min while the
  level is loaded; props: kept 10 s after their last draw) with their own transform and material;
  mesh keys carry a hash of their first index / vertex words (a new level may reuse addresses).
- **Prop transform = cObjectToWorld (c5..c7)** — the game's vertex shaders declare cObjectToView c0..c3
  (object → clip), cObjectToWorld c5..c7, cBoneMatrices c40+ (64 x 3 rows; skinned: p_object =
  sum(w x bone x p), world = cObjectToWorld x p_object). The first version recovered it as
  (view x projection)^-1 x c0..c3: float noise changed the instance key every frame (props churned
  away). Fallback to that only without c5..c7. Instances are matched by proximity (0.5 units, 3 for one
  drawn the frame before: moving things update instead of leaving trails).
- **Opaque = no blending, or blending while writing depth**: the game draws most solid objects with
  src alpha / 1 - src alpha (RB_BLENDCONTROL 0x07060706); `GBMP_NR_RT_WHY=1` logs why draws were left
  out, with the top pixel shaders, blend state and sampler names.
- Props are lit by their `lightingProbeCube` in the direction of the hit triangle's normal.
- Skinned meshes (BLENDWEIGHT / BLENDINDICES declared): characters, not traced yet (first try at
  "rigid on one bone" found none). Shown in T-pose before the filter; excluded now.
- Run (Reading Room): 540 world + ~130-750 prop instances, 60 fps. Open: mesh churn (2,775 BLAS built,
  2,377 dropped in a few minutes; the top level rebuilt ~4,000 times) — some props' buffers change
  (dynamic geometry?); shaders whose only diffuse is `diffuse22DTex` left out.

Next RT-4: characters — skinning on the GPU (compute from the guest's vertices + cBoneMatrices) into
a per-frame BLAS; then proton streams.

## 7. RT-4: characters (skinned on the CPU)

- Character meshes: BLENDINDICES SHORT4 (decl 0x1A235A, format 26) and BLENDWEIGHT FLOAT16_4
  (0x1A2360, format 32), decoded like the shaders' vfetch (x in the high half of each swapped word).
  Per vertex the 4 bone indices / weights are kept with the object-space positions.
- Each skinned draw records cObjectToWorld and cBoneMatrices (c40 + 3 x index, merged with the inline
  bone constants); at the next frame's start every vertex is skinned (sum of weight x bone x position,
  then cObjectToWorld) into a one-frame copy with its own fast-build BLAS, added to the top level.
  The skinning runs on the draw worker thread, not the game's.
- Run: ~40-60 skinned copies a frame (players, ghosts), 60 fps held. Owner: the character reflects
  ("a bit simplified": flat probe lighting, no normal maps — accepted as fine for now).
- Props kept 10 min (static ones out of sight vanished after 10 s: tables left the reflections);
  meshes no instance uses dropped after 20 s.
- Not in the scene: proton streams, ghost glow, particles (blended, no depth). Plan RT-5: per-frame
  emissive instances traversed as non-opaque, their light summed in front of the opaque hit.
- Floor artefact (owner: "strange reflections on the floor"): rays the tiles' normal map bent below
  the floor dived under it. `traceRayReflection` now takes the surface's plane from the screen
  derivatives of the position (oriented to the eye) and lifts the direction to >= 0.05 above it.
- CPU cost (logged every 600 frames): draws noted 0.1-0.8 ms, frame start 3.4-4.6 ms with characters
  (new GPU buffers for every skinned copy and the top level every frame; per-buffer barriers for all
  BLAS). Now pooled per frame slot (copies' data / BLAS, scratch, instance buffer, TLAS reused and
  grown), barriers only for BLAS built this frame: frame start 2.5-2.8 ms (skinning 0.3 ms). Remaining
  cost: the per-frame top level over ~4,000 instances (map walk, build info, table) — next: keep the
  static part's instance list and table, update only the skinned copies.

## 8. RT-5: effects (proton streams, glows, sparks)

- Draws that are additive (RB_BLENDCONTROL destination ONE) and write no depth are copied every
  frame (`RtNoteEffect`): their triangles (lists, strips, fans, quads; indexed, inline or not), position,
  TEXCOORD0 and COLOR0 per vertex (colour packed RGBA8 in the coordinates' z), placed with
  cObjectToWorld or (view x projection)^-1 x c0..c3, as non-opaque BLAS with instance mask 2. Skinned
  draws are left out (a character's additive overlay pass traced in its rest pose made a T-pose copy).
- Shader: the opaque ray uses mask 1; a second ray query over mask 2 up to the opaque hit adds every
  candidate's texture x vertex colour (`gbmpTraceGlow`, at most 48 candidates), x `GBMP_NR_RT_GLOW`
  (default 4: the reflection is lit by the game afterwards, which dimmed the glow), added to the result.
- Owner: "прикольно" — the proton stream and glows show in the reflections.

## 9. State and how to try it

Branch `rt-reflections` (pushed). Needs: plume 0001-ray-query, XenosRecomp 0006/0007/0008 applied
and the shader cache rebuilt (`tools/nr/build_shader_cache.ps1`), a GPU with ray queries. F8
"Reflections": Off / SSR / RT. Debug: `GBMP_NR_RT_VIEW=1` (reflection only), `GBMP_NR_RT_DEBUG`
1-5, `GBMP_NR_RT_WHY=1`, `GBMP_NR_ENV_DEBUG=1` (reflective surfaces magenta).
Cost on the owner's 12700H + 3070L: 60 fps mostly; RT work at a frame's start 2.5-2.8 ms CPU with
characters (the per-frame top level over ~4,000 instances) — the owner finds the PC too weak for this
work and went back to main. Open: per-frame top level cost (keep the static part), hit lighting with
normal maps, `diffuse22DTex`-only shaders, prop mesh churn, glow tuning.
