"""Decode a reflection property table function: calls to sub_825FB900 (r4 type, r5/r6 name strings,
r7 offset, r9 size). usage: python -I props.py sub_XXXXXXXX"""
import pickle, sys, os, re
here = os.path.dirname(os.path.abspath(__file__))
fn, calls, callers = pickle.load(open(here + '/cg.pkl', 'rb'))
img = open('D:/DEV/GB360_MP_recompilation_ReXGlue/data/mp_v2.img', 'rb').read()
G = 'D:/DEV/GB360_MP_recompilation_ReXGlue/work/gbmp/generated/default/'
def cstr(va):
    o = va - 0x82000000
    if not (0 <= o < len(img)): return '?'
    e = img.index(b'\0', o); return img[o:e].decode('latin1')
for n in sys.argv[1:]:
    f, s, e = fn[n]; L = open(G + f, encoding='utf-8', errors='replace').read().split('\n')[s - 1:e]
    print('=====', n); reg = {}
    for l in L:
        t = l.strip()
        if not t.startswith('// '): continue
        t = t[3:]
        m = re.match(r'(lis|li|addi|mr|ori) (r\d+),(.*)', t)
        if m:
            op, d, rest = m.groups(); a = [x.strip() for x in rest.split(',')]
            try:
                if op == 'lis': reg[d] = (int(a[0]) << 16) & 0xFFFFFFFF
                elif op == 'li': reg[d] = int(a[0], 0) & 0xFFFFFFFF
                elif op == 'addi': reg[d] = (reg.get(a[0], 0) + int(a[1], 0)) & 0xFFFFFFFF
                elif op == 'mr': reg[d] = reg.get(a[0])
                elif op == 'ori': reg[d] = ((reg.get(a[0]) or 0) | int(a[1], 0)) & 0xFFFFFFFF
            except Exception: reg[d] = None
        if t.startswith('bl 0x825fb900'):
            g = lambda r: reg.get(r) or 0
            print(f'  off {g("r7"):6d} (0x{g("r7"):X}) size {g("r9"):3d} type {g("r4"):2d}  {cstr(g("r5"))!r:40} {cstr(g("r6"))!r}')
