#!/usr/bin/env python3
"""Summary of a D3D trace written by gbmp.d3d_trace_frames (src/gbmp_d3dtrace.cpp).

usage: trace_summary.py <trace_N.txt> [<zones.pkl>] > summary.md

Per frame and per pass (the innermost CBaseView / render zone open at each call):
draws, inline draws, clears, resolves, tiling passes, exports; the unique vertex
and pixel shaders and pairs, vertex declarations, render target formats and MSAA,
resolve destination formats, and which zones the exports and resolves happen in.
Zone names come from tools/fps/zones.pkl (zone id -> name).
"""
import collections
import os
import pickle
import re
import sys

# Xenos ColorRenderTargetFormat / DepthRenderTargetFormat / TextureFormat names (xenos.h).
COLOR = {0: '8_8_8_8', 1: '8_8_8_8_GAMMA', 2: '2_10_10_10', 3: '2_10_10_10_FLOAT', 4: '16_16', 5: '16_16_16_16',
         6: '16_16_FLOAT', 7: '16_16_16_16_FLOAT', 10: '2_10_10_10_AS_10_10_10_10',
         12: '2_10_10_10_FLOAT_AS_16_16_16_16', 14: '32_FLOAT', 15: '32_32_FLOAT'}
DEPTH = {0: 'D24S8', 1: 'D24FS8'}
TEX = {2: '8', 3: '1_5_5_5', 4: '5_6_5', 6: '8_8_8_8', 7: '2_10_10_10', 18: 'DXT1', 19: 'DXT2_3', 20: 'DXT4_5',
       22: '24_8', 23: '24_8_FLOAT', 24: '16', 25: '16_16', 26: '16_16_16_16', 27: '16_EXPAND', 28: '16_16_EXPAND', 29: '16_16_16_16_EXPAND', 31: '16_16_FLOAT',
       32: '16_16_16_16_FLOAT', 33: '32', 34: '32_32', 35: '32_32_32_32', 36: '32_FLOAT', 37: '32_32_FLOAT',
       38: '32_32_32_32_FLOAT', 50: '8_8_8_8_AS_16_16_16_16', 54: '2_10_10_10_AS_16_16_16_16',
       57: '2_10_10_10_FLOAT_AS_16_16_16_16', 62: '7_7_7_8...'}
PRIM = {1: 'points', 2: 'lines', 3: 'line strip', 4: 'triangles', 5: 'tri fan', 6: 'tri strip', 8: 'rect list',
        13: 'quad list'}


def kv(line):
    return dict(re.findall(r'(\w+)=([^\s]+)', line))


def main():
    path = sys.argv[1]
    zpath = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..',
                                                              'fps', 'zones.pkl')
    zones = {}
    if os.path.exists(zpath):
        zones = {i: l[0][1] for i, l in pickle.load(open(zpath, 'rb')).items()}
    stack = []
    frames = 0
    per_zone = collections.defaultdict(collections.Counter)
    shaders = {}  # hash -> kind
    vs_used, ps_used, pairs, decls = collections.Counter(), collections.Counter(), collections.Counter(), set()
    rt_formats, depth_formats, resolve_formats = collections.Counter(), collections.Counter(), collections.Counter()
    prims = collections.Counter()
    exports, tiling = [], []
    totals = collections.Counter()
    cur_tiling = None

    def zone():
        for z in reversed(stack):
            n = zones.get(z, str(z))
            if n.startswith(('CBaseView_render', 'CBaseView_opaque', 'CBaseView_transparent', 'CBaseView_create',
                             'CPostProcess', 'COverlay', 'CMenuUI', 'CHUDPoly', 'CBitFont', 'Skybox', 'CSPHFluid',
                             'CBeamEffect', 'CGore', 'scorch', 'CWater', 'CPortalSet_renderFog', 'CMirror',
                             'CGameBase_renderBrightness', 'rendd3d', 'Export_', 'CDeformableModel',
                             'CGameView_render', 'CVolFog', 'CQuadStrip')):
                return n
        return zones.get(stack[-1], str(stack[-1])) if stack else '(no zone)'

    for line in open(path, encoding='utf-8', errors='replace'):
        p = line.split()
        if not p or p[0].startswith('#'):
            continue
        t = p[0]
        if t == 'F':
            frames += 1
            stack.clear()
        elif t == 'Z+':
            stack.append(int(p[1]))
        elif t == 'Z-':
            z = int(p[1])
            if z in stack:
                while stack and stack.pop() != z:
                    pass
        elif t == 'S':
            shaders[p[3]] = p[1]
        elif t in ('DI', 'DB', 'DBI'):
            a = kv(line)
            zn = zone()
            per_zone[zn]['draws'] += 1
            totals['draws'] += 1
            if t != 'DI':
                per_zone[zn]['inline'] += 1
                totals['inline'] += 1
            prims[PRIM.get(int(p[1]), p[1])] += 1
            vs_used[a['vs']] += 1
            ps_used[a['ps']] += 1
            pairs[(a['vs'], a['ps'])] += 1
            decls.add(a['decl'])
            col = int(a['col'].split(',')[0], 16)
            surf = int(a['surf'], 16)
            msaa = (surf >> 16) & 3
            rt_formats[(COLOR.get((col >> 16) & 0xF, (col >> 16) & 0xF), ('1x', '2x', '4x', '?')[msaa])] += 1
            if a['ds'] != '00000000':
                dep = int(a['dep'], 16)
                depth_formats[DEPTH.get((dep >> 16) & 1, '?')] += 1
            if 'export' in line:
                per_zone[zn]['export draws'] += 1
            if 'tiling' in line:
                per_zone[zn]['tiled draws'] += 1
        elif t == 'C':
            per_zone[zone()]['clears'] += 1
            totals['clears'] += 1
        elif t == 'R':
            a = kv(line)
            per_zone[zone()]['resolves'] += 1
            totals['resolves'] += 1
            w = [int(x, 16) for x in a['fetch'].split(',')]
            fmt = w[1] & 0x3F
            size = w[2]
            resolve_formats[(TEX.get(fmt, fmt), (size & 0x1FFF) + 1, ((size >> 13) & 0x1FFF) + 1)] += 1
        elif t == 'T+':
            cur_tiling = (zone(), kv(line).get('tiles'))
            totals['tiling passes'] += 1
        elif t == 'T-' and cur_tiling:
            tiling.append(cur_tiling)
            cur_tiling = None
        elif t == 'X+':
            exports.append((zone(), kv(line)))
            totals['exports'] += 1

    f = max(frames, 1)
    print(f'# D3D trace summary: {os.path.basename(path)}\n')
    print(f'{frames} frames. Per frame: ' + ', '.join(f'{k} {v / f:.1f}' for k, v in totals.items()) + '\n')
    print('## By pass (innermost render zone), per frame\n')
    print('| zone | draws | inline | clears | resolves | export draws | tiled draws |')
    print('|---|---|---|---|---|---|---|')
    for z, c in sorted(per_zone.items(), key=lambda x: -x[1]['draws']):
        print(f"| {z} | {c['draws'] / f:.1f} | {c['inline'] / f:.1f} | {c['clears'] / f:.1f} | {c['resolves'] / f:.1f} | "
              f"{c['export draws'] / f:.1f} | {c['tiled draws'] / f:.1f} |")
    print(f'\n## Shaders\n\nunique VS used {len(vs_used)}, PS used {len(ps_used)}, pairs {len(pairs)}, '
          f'vertex declarations {len(decls)}; shaders created during the trace or known before it: {len(shaders)}; '
          f"draws with an unknown shader (created before the run's hooks saw it): "
          f"{vs_used.get('0000000000000000', 0) + ps_used.get('0000000000000000', 0)}\n")
    print('## Primitive types\n')
    for k, v in prims.most_common():
        print(f'- {k}: {v / f:.1f} a frame')
    print('\n## Render target formats (draws, per frame)\n')
    for (fmt, ms), v in rt_formats.most_common():
        print(f'- {fmt} {ms}: {v / f:.1f}')
    print('\n## Depth formats (draws with a depth buffer, per frame)\n')
    for k, v in depth_formats.most_common():
        print(f'- {k}: {v / f:.1f}')
    print('\n## Resolve destinations (format, width, height: per frame)\n')
    for (fmt, w, h), v in resolve_formats.most_common():
        print(f'- {fmt} {w}x{h}: {v / f:.1f}')
    print('\n## Tiling passes\n')
    for (z, n), v in collections.Counter(tiling).most_common():
        print(f'- {z}: {n} tiles, {v / f:.1f} a frame')
    print('\n## Memory exports\n')
    for (z, a), v in collections.Counter((z, a.get('resource')) for z, a in exports).most_common():
        print(f'- {z}: resource {a}, {v / f:.1f} a frame')


if __name__ == '__main__':
    main()
