"""What is a function: strings, profiler zones it uses, and which loop phases reach it through
direct calls (cg.pkl; vtable calls are not followed, so 'unknown' means "via a virtual call").
usage: python -I who.py sub_XXXXXXXX ...   (or hex addresses)
"""
import os, sys, pickle, struct, bisect
here = os.path.dirname(os.path.abspath(__file__))
fn, calls, callers = pickle.load(open(os.path.join(here, 'cg.pkl'), 'rb'))
zones = pickle.load(open(os.path.join(here, 'zones.pkl'), 'rb'))
zaddr = {a: n for i, l in zones.items() for a, n in l}
xr, funcs = pickle.load(open(os.path.join(here, 'memxref.pkl'), 'rb'))
img = open('D:/DEV/GB360_MP_recompilation_ReXGlue/data/mp_v2.img', 'rb').read()
B = 0x82000000
PHASES = {
    'sub_823B64F0': 'simulate(CGameMP)', 'sub_823A7370': 'simulate', 'sub_823A9F50': 'processKeys',
    'sub_823A6280': 'build-display-list', 'sub_823A63B8': 'render', 'sub_82609F60': 'end-of-frame',
    'sub_826F17E0': 'Flip', 'sub_823A10D8': 'computeTime', 'sub_823A7768': 'streaming',
    'sub_82437018': 'scorch', 'sub_826A8E18': 'reset-render-packets', 'sub_8247D9B0': 'menu-frame',
    'sub_826EBEE0': 'vblank-callback', 'sub_823A1FB0': 'loop-top(state/dialogs)',
}

def cstr(a):
    o = a - B
    if not 0 <= o < len(img):
        return None
    e = img.find(b'\0', o)
    s = img[o:e]
    return s.decode('latin1') if 3 <= len(s) < 90 and all(32 <= c < 127 for c in s) else None

def refs_in(f):
    start = int(f[4:], 16)
    i = bisect.bisect_left(funcs, start)
    end = funcs[i + 1] if i + 1 < len(funcs) else start + 0x1000
    out_s, out_z = [], []
    for a, lst in xr.items():
        for pc, kind in lst:
            if start <= pc < end:
                if a in zaddr: out_z.append(zaddr[a])
                elif kind == 'addi' and cstr(a): out_s.append(cstr(a))
    return sorted(set(out_z)), sorted(set(out_s))

def phases(f, maxd=12):
    seen = {f}; todo = [(f, 0)]; hit = set()
    while todo:
        g, d = todo.pop()
        if g in PHASES and g != f: hit.add(PHASES[g]); continue
        if d >= maxd: continue
        for c in callers.get(g, []):
            if c not in seen:
                seen.add(c); todo.append((c, d + 1))
    return sorted(hit) or ['unknown (virtual call / thread)']

if __name__ == '__main__':
    for f in sys.argv[1:]:
        if not f.startswith('sub_'): f = 'sub_%08X' % int(f, 16)
        z, s = refs_in(f)
        print('%s  phases=%s' % (f, ','.join(phases(f))))
        if z: print('    zones:', ', '.join(z)[:300])
        if s: print('    strings:', ' | '.join(s)[:300])
