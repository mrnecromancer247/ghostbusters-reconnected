#!/usr/bin/env python3
"""Lists the D3D block's entry points (functions called from outside it) with
their size, outside callers and the names established in reports/d3d_map.md.

usage: d3d_entries.py <idx.pkl> > reports/d3d_entries.txt
"""
import pickle
import sys

LIB = (0x828E0000, 0x82930000)
NAMES = {
    0x828E9ED0: 'Release (device)?', 0x828E9FA8: 'AcquireThreadOwnership', 0x828E9FE8: 'ReleaseThreadOwnership',
    0x828F1420: 'SetStreamSource', 0x828F15C8: 'SetIndices', 0x828F1698: 'GetRenderTarget',
    0x828F16E0: 'GetDepthStencilSurface', 0x828F1970: 'SetClipPlane', 0x828F1F58: 'SetViewport',
    0x828F23D8: 'SetDepthStencilSurface', 0x828F2CC0: 'SetRenderTarget (b 828F2088)',
    0x828F8BC8: 'XG: split a shader container (header / microcode)', 0x828F8C58: 'XG: pixel shader object init',
    0x828F8C90: 'SetPixelShader', 0x828F8E98: 'SetVertexShader', 0x828F90B8: 'SetVertexDeclaration',
    0x828F95E8: 'SetShaderGPRAllocation', 0x828FBA88: 'XG: set pixel shader header',
    0x828FBBF8: 'XG: set vertex shader header', 0x828FBC38: 'XG: register vertex shader microcode',
    0x82901280: 'Clear', 0x82901C50: 'Swap', 0x82902820: 'BeginTiling', 0x82902EB0: 'EndTiling',
    0x82903C98: 'D3DResource_AddRef', 0x829045B0: 'BeginExport', 0x829046B8: 'EndExport',
    0x82905178: 'D3DResource_Release', 0x829058F0: 'BeginVertices', 0x82905D88: 'EndVertices?',
    0x82905DE0: 'BeginIndexedVertices', 0x829062F8: 'EndIndexedVertices?', 0x82906798: 'DrawIndexedVertices',
    0x82908058: 'Resolve', 0x8290ACB0: 'BlockOnFence?', 0x8290B508: 'PersistDisplay (VdPersistDisplay)',
}

idx = pickle.load(open(sys.argv[1], 'rb'))
asm, callers = idx['asm'], idx['callers']
inl = lambda x: LIB[0] <= x < LIB[1]  # noqa: E731
print('# D3D block entry points (XDK 2.0.7978): address, instructions, outside call sites, first callers, name')
for a in sorted(x for x in asm if inl(x) and any(not inl(c) for c in callers.get(x, ()))):
    ext = sorted(c for c in callers.get(a, ()) if not inl(c))
    print(f'{a:08X} n={len(asm[a]):4d} ext={len(ext):3d} {" ".join(f"{c:08X}" for c in ext[:3]):27s} {NAMES.get(a, "")}')
