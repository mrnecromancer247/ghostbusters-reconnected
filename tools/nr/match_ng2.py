#!/usr/bin/env python3
"""Matches our XDK 2.0.7978 D3D entry points with NG2's XDK 2.0.6683 ones.

usage: match_ng2.py <idx.pkl> <ng2 docs dir>

NG2's docs/d3d-public.txt lists each public D3D function with its size and the
device offsets it touches; d3d-map-a/b/c.md name them. Our functions are found
in the index (gen_index.py) as the functions of the D3D block called from
outside it. A pair scores by size and by the device offsets, NG2's mapped
through the layout shift (offsets at or above SHIFT_FROM are 12 or 16 bytes
further in our device).
"""
import pickle
import re
import sys

LIB = (0x828E9000, 0x82930000)   # our D3D (with the XG helpers below it excluded)
SHIFT_FROM = 11000


def devoffs(lines):
    return set(int(o) for o in re.findall(r',(\d{4,5})\(r(?:3|31|30|29|28)\)$', '\n'.join(lines), re.M))


def main():
    idx = pickle.load(open(sys.argv[1], 'rb'))
    asm, callers, calls = idx['asm'], idx['callers'], idx['calls']
    docs = sys.argv[2]
    names = {}
    for part in 'abc':
        for m in re.finditer(r'^\| (83[0-9A-F]{6}) \| ([^|]+)\|', open(f'{docs}/d3d-map-{part}.md', encoding='utf-8').read(), re.M):
            names[int(m.group(1), 16)] = m.group(2).strip()
    ng2 = []
    for line in open(f'{docs}/d3d-public.txt', encoding='utf-8'):
        m = re.match(r'([0-9A-F]{8}) n=\s*(\d+) callers=\s*(\d+) dev=\[([^\]]*)\]\s*(.*)', line)
        if m:
            dev = set(int(x) for x in m.group(4).split(',') if x.strip())
            ng2.append((int(m.group(1), 16), int(m.group(2)), int(m.group(3)), dev, m.group(5).split()))
    inl = lambda x: LIB[0] <= x < LIB[1]
    ours = [a for a in sorted(asm) if inl(a) and any(not inl(c) for c in callers.get(a, ()))]
    ext = {a: sum(1 for c in callers.get(a, ()) if not inl(c)) for a in ours}
    od = {a: devoffs(asm[a]) for a in ours}
    oimp = {a: {c[7:] for c in calls[a] if c.startswith('__imp__')} for a in ours}

    def score(n, a):
        addr, size, ncall, dev, imps = n
        mine = len(asm[a])
        s = -abs(size - mine) / max(size, 1) * 4
        if dev or od[a]:
            best = 0
            for shift in (0, 12, 16):
                mapped = {x + (shift if x >= SHIFT_FROM else 0) for x in dev}
                inter = len(mapped & od[a])
                best = max(best, inter / max(len(mapped | od[a]), 1))
            s += best * 3
        s += len(set(imps) & oimp[a]) * 0.5
        return s

    used = set()
    pairs = []
    for n in ng2:
        cands = sorted(((score(n, a), a) for a in ours), reverse=True)
        pairs.append((n, cands[:2]))
    print('| NG2 (6683) | name | n | ours (7978) | n | ext calls | score | runner-up |')
    print('|---|---|---|---|---|---|---|---|')
    for n, c in pairs:
        (s, a) = c[0]
        r = f'{c[1][1]:08X} ({c[1][0]:.2f})' if len(c) > 1 else ''
        conf = 'high' if s > 2.5 and (len(c) < 2 or s - c[1][0] > 0.8) else ('medium' if s > 1.5 else 'low')
        print(f'| {n[0]:08X} | {names.get(n[0], "?")} | {n[1]} | {a:08X} | {len(asm[a])} | {ext[a]} | {s:.2f} {conf} | {r} |')


if __name__ == '__main__':
    main()
