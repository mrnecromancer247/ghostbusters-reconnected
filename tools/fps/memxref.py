"""Static xrefs to absolute data addresses: lis rX,hi followed (within 32 instructions, rX not
overwritten) by a D-form load/store/addi using rX + displacement. Builds memxref.pkl once
(addr -> [(pc, kind)]) and prints readers / writers of the given addresses grouped by function.
usage: python -I memxref.py build
       python -I memxref.py <hex addr>[:<len>] ...
"""
import os, sys, struct, pickle, bisect
here = os.path.dirname(os.path.abspath(__file__))
IMG = 'D:/DEV/GB360_MP_recompilation_ReXGlue/data/mp_v2.img'
B = 0x82000000
OPS = {32: 'lwz', 33: 'lwzu', 34: 'lbz', 35: 'lbzu', 36: 'stw', 37: 'stwu', 38: 'stb', 39: 'stbu',
       40: 'lhz', 41: 'lhzu', 42: 'lha', 44: 'sth', 46: 'lmw', 47: 'stmw', 48: 'lfs', 49: 'lfsu',
       50: 'lfd', 51: 'lfdu', 52: 'stfs', 53: 'stfsu', 54: 'stfd', 55: 'stfdu', 14: 'addi'}
WRITES = {'stw', 'stwu', 'stb', 'stbu', 'sth', 'stmw', 'stfs', 'stfsu', 'stfd', 'stfdu'}

def build():
    sys.path.insert(0, here)
    import pe
    img = open(IMG, 'rb').read()
    base, secs = pe.parse(img)
    text = [s for s in secs if s[0] == '.text'][0]
    tva, tsz = text[1], text[2]
    words = struct.unpack('>%dI' % (tsz // 4), img[tva:tva + tsz // 4 * 4])
    xr = {}
    hi = {}  # reg -> (value, index)
    for i, w in enumerate(words):
        op = w >> 26
        rd = (w >> 21) & 31
        ra = (w >> 16) & 31
        imm = w & 0xFFFF
        simm = imm - 0x10000 if imm & 0x8000 else imm
        if op == 15 and ra == 0:  # lis
            hi[rd] = ((imm << 16) & 0xFFFFFFFF, i)
            continue
        if op in OPS and ra in hi and i - hi[ra][1] <= 32:
            a = (hi[ra][0] + simm) & 0xFFFFFFFF
            xr.setdefault(a, []).append((B + tva + 4 * i, OPS[op]))
            if op == 14 and rd == ra:
                hi.pop(ra, None)
        # any write to a tracked register (rough: D-form loads/arith with rd) kills it
        if op in (32, 33, 34, 35, 40, 41, 42, 46, 14, 15, 24, 25, 31, 21, 20) and rd in hi and not (op == 15):
            if not (op == 14 and ra == rd):
                hi.pop(rd, None)
        if op == 18 or (op == 16) or w == 0x4E800020:  # branch: keep (straight-line approx)
            pass
    pdata = [s for s in secs if s[0] == '.pdata'][0]
    funcs = []
    for off in range(pdata[1], pdata[1] + pdata[2], 8):
        a, f = struct.unpack('>II', img[off:off + 8])
        if a:
            funcs.append(a)
    funcs.sort()
    pickle.dump((xr, funcs), open(os.path.join(here, 'memxref.pkl'), 'wb'))
    print(len(xr), 'targets', len(funcs), 'functions')

def query(args):
    xr, funcs = pickle.load(open(os.path.join(here, 'memxref.pkl'), 'rb'))
    fn = lambda pc: funcs[bisect.bisect_right(funcs, pc) - 1]
    for arg in args:
        a, _, n = arg.partition(':')
        a = int(a, 16); n = int(n, 16) if n else 4
        rows = {}
        for t in range(a, a + n):
            for pc, kind in xr.get(t, []):
                rows.setdefault(fn(pc), set()).add(('W' if kind in WRITES else 'R' if kind != 'addi' else 'A') + ('+%X' % (t - a) if t != a else ''))
        print('%08X: %d functions' % (a, len(rows)))
        for f in sorted(rows):
            print('   sub_%08X %s' % (f, ' '.join(sorted(rows[f]))))

if __name__ == '__main__':
    build() if sys.argv[1] == 'build' else query(sys.argv[1:])
