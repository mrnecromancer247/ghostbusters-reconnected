"""Global (absolute-address) data written by code reachable through direct calls from the given roots.
Marks read-modify-write (the same function reads and writes the address) as RMW: candidates for
per-call accumulation. Virtual calls are not followed.
usage: python -I renderwrites.py <depth> sub_A sub_B ...
"""
import os, sys, pickle, bisect
here = os.path.dirname(os.path.abspath(__file__))
fn, calls, callers = pickle.load(open(os.path.join(here, 'cg.pkl'), 'rb'))
xr, funcs = pickle.load(open(os.path.join(here, 'memxref.pkl'), 'rb'))
WR = {'stw', 'stwu', 'stb', 'stbu', 'sth', 'stmw', 'stfs', 'stfsu', 'stfd', 'stfdu'}
byfn = {}
for a, lst in xr.items():
    for pc, kind in lst:
        f = funcs[bisect.bisect_right(funcs, pc) - 1]
        byfn.setdefault(f, []).append((a, kind))
depth = int(sys.argv[1])
seen = set(); todo = [(r, 0) for r in sys.argv[2:]]
while todo:
    f, d = todo.pop()
    if f in seen: continue
    seen.add(f)
    if d < depth:
        for c in set(calls.get(f, [])):
            if c.startswith('sub_') and c != 'sub_8263AFE8': todo.append((c, d + 1))
rows = {}
for f in seen:
    acc = byfn.get(int(f[4:], 16), [])
    reads = {a for a, k in acc if k not in WR and k != 'addi'}
    for a, k in acc:
        if k in WR:
            rows.setdefault(a, set()).add(f + ('(RMW)' if a in reads else ''))
print(len(seen), 'functions reached;', len(rows), 'global addresses written')
for a in sorted(rows):
    print('%08X  %s' % (a, ' '.join(sorted(rows[a]))[:200]))
