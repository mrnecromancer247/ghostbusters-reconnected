"""Classify indirect bctr tail calls in ReXGlue generated code.
usage: python -I bctr_scan.py <generated/default dir> <out.txt>
Looks at the PPC comments of the 12 instructions before each `// bctr` that became
REX_TAIL_INDIRECT_FUNC and flags table-indexed patterns (possible missed jump tables).
"""
import glob, os, re, sys
from collections import Counter

gen, out = sys.argv[1:3]
cmt = re.compile(r'^\s*// (\S+)\s*(.*)$')
func = re.compile(r'^PPC_FUNC_IMPL\(__imp__(\w+)\)|^REX_FUNC\w*\((\w+)\)|^\w.*\bsub_([0-9A-F]{8})\b')
res = []
for fn in sorted(glob.glob(os.path.join(gen, 'gbmp_recomp.*.cpp'))):
    lines = open(fn, encoding='utf-8', errors='replace').read().split('\n')
    cur = '?'
    hist = []
    for i, ln in enumerate(lines):
        mf = re.search(r'\b(?:sub|fn)_([0-9A-F]{8})\b', ln) if not ln.startswith(('\t', ' ')) else None
        if mf:
            cur, hist = mf.group(1), []
        m = cmt.match(ln)
        if not m:
            continue
        op, args = m.group(1), m.group(2).strip()
        if op == 'bctr' and any('REX_TAIL_INDIRECT_FUNC' in x for x in lines[i + 1:i + 3]):
            ops = [o for o, _ in hist[-12:]]
            idx = [f'{o} {a}' for o, a in hist[-12:] if o in ('lwzx', 'lhzx', 'lbzx', 'lhax')]
            bound = any(o.startswith(('cmplwi', 'cmpwi')) for o in ops)
            if idx and bound:
                kind = 'SUSPECT_JT(indexed+bound)'
            elif idx:
                kind = 'indexed_load'
            elif any(o == 'lwz' for o in ops[-4:]):
                kind = 'ptr_load (vtable/fnptr)'
            else:
                kind = 'other'
            res.append((kind, cur, os.path.basename(fn), ' ; '.join(f'{o} {a}' for o, a in hist[-8:])))
        hist.append((op, args))

c = Counter(r[0] for r in res)
with open(out, 'w', encoding='utf-8') as f:
    f.write(f'indirect tail bctr: {len(res)}  {dict(c)}\n\n')
    for r in sorted(res):
        f.write('%-28s %s %-20s %s\n' % r)
print(len(res), dict(c))
