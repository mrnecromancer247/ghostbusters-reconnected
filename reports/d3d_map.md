# D3D map: Ghostbusters MP, XDK 2.0.7978

Native renderer stage 0 (2026-11-26). Static reading of the generated code (`tools/nr/gen_index.py`
index of `work/gbmp/generated/default`), matched against ng2recomp's map of XDK 2.0.6683
(`refs/ng2recomp/docs/d3d-map-*.md`, GPL-3.0-or-later, (c) gamboozino and contributors) with
`tools/nr/match_ng2.py`, then confirmed by reading the functions (`tools/nr/dump.py`). Not yet
confirmed at run time: the trace of stage 0 (`gbmp.d3d_trace_frames`) is the check. Guest
arguments r3, r4, ...; a float takes a GPR slot (Clear's z in f1 skips r8). "dev" = D3DDevice*.

## Library bounds

- `0x828E0000-0x828E9000`: XG / D3DX-style texture helpers called from 0x828Cxxxx (not D3D device
  code).
- **`0x828E9000-0x8290C000`: the D3D device code.** Called by the engine's `rendd3d` module
  (0x826E7100-0x826F6400) and by a table of 110 PC-style thunks at 0x826E60F8-0x826E7200 (no direct
  callers: a function table).
- `0x8290C000-0x82930000`: device creation, display, ring buffer, `Vd*` kernel calls; its tail
  (0x82924000+) is called from 0x8293xxxx (another library).
- 139 functions of 0x828E0000-0x82930000 are called from outside it: `reports/d3d_entries.txt`.

## Device layout

Below about 11000 bytes the device is laid out as in NG2 (XDK 6683) and PGR4; above it our device is
**12 or 16 bytes further on** (found by matching NG2's functions of the same size: SetPixelShader
n=111, SetVertexShader n=115, SetIndices n=36, SetVertexDeclaration n=5, the draw and tiling
functions). The spot check in `native_render_recon.md` 4.2 (VS/PS at 12688/12684 as in NG2) was
wrong: those stores are to other device fields (`sub_828F1FF8` is a helper of SetRenderTarget and
BeginTiling); corrected here.

| Offset | Contents | NG2 (6683) | Evidence |
|---|---|---|---|
| 0-40 | dirty masks (64-bit) | same | `std r,0..40(r3)` in setters; draw reads 0/8/16/24/32/40 |
| 48 / 56 | command buffer write pointer / limit | same | BeginExport `lwz 48(r3)`, `56(r3)` |
| 1152 | fetch constants, 32 x 24 bytes | same | PGR4 table; draw flush |
| 1920 | VS float constants (reg 0x4000) | same | draw: `addi r6,r3,1920; li r5,16384` |
| 6016 | PS float constants (reg 0x4400) | same | draw: `addi r6,r31,6016; li r5,17408` |
| 10112 | bool / loop constants | same | PGR4 table |
| 10272 | user clip planes, 16 bytes each | same | SetClipPlane `addi r4,642; <<4` |
| 10368 | register block 0x2000: RB_SURFACE_INFO, RB_COLOR_INFO, RB_DEPTH_INFO, RB_COLOR1-3_INFO | same | SetDepthStencilSurface touches 10368/10376 |
| 10548 | register block 0x2200: RB_DEPTHCONTROL, RB_BLENDCONTROL0, RB_COLORCONTROL, ..., PA_SU_SC_MODE_CNTL (+20), RB_MODECONTROL (+32), RB_BLENDCONTROL1-3 (+36..) | same | render-state setters 828EEF08 etc. touch 10552, 10584-10592 |
| 10896-10943 | ring / fence / flags (10940 tiling flag) | same | Swap, tiling, fences |
| 11824 | vertex declaration | 11812 (+12) | SetVertexDeclaration (5 instructions) |
| 12195 | flag byte read by draws | 12179 (+16) | draw functions |
| 12444 | index buffer | 12428 (+16) | SetIndices; DrawIndexedVertices |
| 12448 + 4i | render targets 0-3 | 12432 (+16) | GetRenderTarget `addi r4,3112; <<2` |
| 12464 | depth/stencil surface | 12448 (+16) | GetDepthStencilSurface |
| 12700 | pixel shader | 12684 (+16) | SetPixelShader |
| 12704 | vertex shader | 12688 (+16) | SetVertexShader |
| 13256 | draw state | 13240 (+16) | Begin/Draw functions |
| 13504-13512 | export state | 13488-? | BeginExport |
| 13524 / 13528 | resource fence tags | 13508/13512 (+16) | SetStreamSource, SetIndices, Set*Shader |

## Functions

Confidence: **high** = same size and same device fields as NG2's function, or the behaviour read
in full; **medium** = role read, argument order taken from the XDK prototype and NG2.

| Address | Name | Signature | Conf. | Evidence |
|---|---|---|---|---|
| 82906798 | DrawIndexedVertices | (dev, prim, base vertex, start index, index count) | high | flushes VS/PS constants (1920/6016), reads index buffer 12444; engine `renderDynamicMeshBasis` (826F4B98), `renderPacketList` (826F5ED8, 826F61A0) |
| 829058F0 | BeginVertices | (dev, prim, vertex count, stride) -> vertex memory | high | NG2 8373BD50 (n 296/293); engine `renderQuadListXbox2` (826F56E0) |
| 82905D88 / 82905D98 | EndVertices (two entries) | (dev) | medium | 3/18 instructions on dev+13444, after Begin |
| 82905DE0 | BeginIndexedVertices | (dev, prim, base vertex, vertex count, index count, index format, stride, &indices, [sp] &vertices) | high | NG2 8373C1F0 (n 332/326) |
| 829062F8 | EndIndexedVertices | (dev) | medium | 3 instructions on dev+13444 |
| 82901280 | Clear | (dev, count, rects, flags, color, f1 z, r9 stencil) | high | n=47 as NG2 837390C8; loops over rects |
| 82908058 | Resolve | (dev, flags, src rect, dest texture, dest point, level, slice, clear color, f1 z, ...) | high | n=961 (NG2 914); called by EndTiling per tile, by the engine Flip, render-texture resolves |
| 82901C50 | Swap | (dev, front buffer texture, flags) | high | calls VdSwap, VdGetSystemCommandBuffer; called by the engine Flip 826F17E0 |
| 828F2CC0 -> 828F2088 | SetRenderTarget | (dev, index, surface) | high | the entry is `b 0x828f2088`; 12 outside callers |
| 828F23D8 | SetDepthStencilSurface | (dev, surface) | high | n=182 as NG2 837374E8, touches RB_SURFACE_INFO / RB_DEPTH_INFO |
| 828F1698 / 828F16E0 | GetRenderTarget / GetDepthStencilSurface | (dev, index) / (dev) | high | read 12448+4i / 12464, AddRef |
| 82902820 | BeginTiling | (dev, flags, count, rects, clear color, f1 z, stencil) | high | n=219 (NG2 220); saves RT0-3/DS; engine caller 826ED780 |
| 82902EB0 | EndTiling | (dev, resolve flags, resolve rects, dest texture, ...) | high | n=302 (NG2 301); calls Resolve per tile; engine caller 826ED930 |
| 829045B0 | BeginExport | (dev, index, resource, flags) | high | engine `Export_beginXb2ExportFromPixelShader` (826F24E0): (0, render texture, 1) |
| 829046B8 | EndExport | (dev, index, resource, flags) | high | engine `Export_end...` (826F2620): (0, same, 0) |
| 828F8C90 | SetPixelShader | (dev, shader) | high | n=111, dev+12700 |
| 828F8E98 | SetVertexShader | (dev, shader) | high | n=115, dev+12704 |
| 828F90B8 | SetVertexDeclaration | (dev, decl) | high | n=5, dev+11824 |
| 828F95E8 | SetShaderGPRAllocation | (dev, flags, vs, ps) | high | n=58 as NG2 |
| 828F15C8 | SetIndices | (dev, index buffer) | high | n=36, dev+12444 |
| 828F1420 | SetStreamSource | (dev, stream, buffer, offset, stride) | medium | n=72, fence tags; engine `renderPacketList` |
| 828F1F58 | SetViewport | (dev, D3DVIEWPORT9*) | high | converts to floats, calls the inner setter 828F1CF0 |
| 828F1970 | SetClipPlane | (dev, index, float[4]) | high | dev+10272+16i, dirty bit |
| 828E9FA8 / 828E9FE8 | Acquire / ReleaseThreadOwnership | (dev) | high | same size and dev+10888 as NG2 |
| 82903C98 / 82905178 | D3DResource_AddRef / Release | (resource) | high | same sizes as NG2 (29 / 32) |
| 8290ACB0 | BlockOnFence (probably) | (dev, fence) | medium | called by the Flip, KeGetCurrentProcessType |
| 8290B508 | PersistDisplay | | medium | VdPersistDisplay |
| 828F8BC8 | XG: split a shader container | (container, out[4]) | high | out = container, header size (+40, or +872 for VS objects), microcode pointer (+word 1), microcode size (word 2) |
| 828FBBF8 / 828FBC38 | XG: vertex shader object header / register microcode | | high | engine create-VS 826F2698 |
| 828FBA88 / 828F8C58 | XG: pixel shader object header / init | | high | engine create-PS 826F27C0 |

Not found yet (stage 0 trace or later reading): DrawVertices (non-indexed: no outside caller, the
engine may not use it), SetTexture / sampler state setters (likely inlined in `setRenderStates`
826F4388, as NG2 saw for streams and constants), SetPredication and the Z pass functions (the engine
calls BeginTiling/EndTiling only), occlusion queries, the D3D gamma ramp.

## Engine layer used by the instrumentation

| Address | What |
|---|---|
| 826F2698 / 826F27C0 | create a vertex / pixel shader from a container: r3 the engine's shader record, container at record+68, D3D object stored at record+84 (r4 is the record's name, used only in error messages) |
| 826F24E0 / 826F2620 | `Export_begin/endXb2ExportFromPixelShader(index, w, h)`: BeginExport on the render texture `[0x84665578 + 20*index]`, PS constant c66 = memexport stream descriptor (`0x4B..`, base address of the texture), c67 = (w, h, 1/w, 1/h) |
| 826E8A70 / 826E74C8 | registration of the 41 hand-written engine pixel shaders and 42 vertex shaders (name at record+164, container copied from .rdata) |
| 0x82173800 | the rendd3d function table (8-byte entries; the export, shader-creation and Flip functions are in it) |
| 8263AFE8 | profiler zone event (id \| 0x8000 enter, \| 0x4000 leave), called while `[0x843494D4]` == 1 |
| 826F17E0 | engine Flip (already hooked by `gbmp_framelog.cpp`) |
