"""List XEX2 imports and classify them against rexglue-sdk sources.
usage: python -I xex_imports.py <xex> <rexglue-sdk dir> <out.md>
Classes: IMPL (REX_XAM_BODY/REX_EXPORT/REX_HOOK), IMPL+STUBLOG (impl whose body logs
"unimplemented"/REX_*_STUB), STUB (REX_EXPORT_STUB*), MISSING (no hook found), NOTAB (ordinal not in table).
"""
import os, re, struct, sys

xex, sdk, out = sys.argv[1:4]
d = open(xex, 'rb').read()
assert d[:4] == b'XEX2'
pe_off = struct.unpack('>I', d[8:12])[0]
nopt = struct.unpack('>I', d[20:24])[0]
opts = {}
for i in range(nopt):
    k, v = struct.unpack('>II', d[24 + i * 8:32 + i * 8])
    opts[k] = v
base = opts.get(0x00010201, 0x82000000)
imp = opts[0x000103FF]
size, strsz, nlib = struct.unpack('>III', d[imp:imp + 12])
st = d[imp + 12:imp + 12 + strsz]
names = []
p = 0
while p < strsz:
    e = st.index(b'\0', p)
    if e > p:
        names.append(st[p:e].decode())
    p = e + 1
    while p < strsz and st[p] == 0:
        p += 1
q = imp + 12 + strsz
libs = []
for _ in range(nlib):
    lsz, = struct.unpack('>I', d[q:q + 4])
    ver, vmin, ni, cnt = struct.unpack('>IIHH', d[q + 28:q + 40])
    recs = struct.unpack('>%dI' % cnt, d[q + 40:q + 40 + 4 * cnt])
    ords = {}
    for r in recs:
        v, = struct.unpack('>I', d[pe_off + r - base:pe_off + r - base + 4])
        typ, ordv = v >> 24, v & 0xFFFF
        ords.setdefault(ordv, set()).add('thunk' if typ == 1 else 'var')
    libs.append((names[ni], ver, vmin, ords))
    q += lsz

def table(mod):
    t = {}
    for ln in open(os.path.join(sdk, 'src/kernel', mod, 'export_table.inc'), encoding='utf-8'):
        m = re.match(r'\s*REX_EXPORT\(\w+,\s*(0x[0-9A-Fa-f]+),\s*(\w+),\s*(\w+)\)', ln)
        if m:
            t[int(m.group(1), 16)] = (m.group(2), m.group(3))
    return t

src = {}
for root, _, files in os.walk(os.path.join(sdk, 'src')):
    for f in files:
        if f.endswith(('.cpp', '.h', '.inc')):
            pth = os.path.join(root, f)
            src[pth] = open(pth, encoding='utf-8', errors='replace').read()

HOOKS = {}  # name -> list of (macro, args, path)
FUNCS = {}  # bare function name -> (path, offset of match end)
hook_re = re.compile(r'\b(REX_\w+)\(\s*__imp__(\w+)\s*(?:,\s*([^)]*))?\)')
func_re = re.compile(r'\b(\w+)\s*\([^;{()]*(?:\([^)]*\)[^;{()]*)*\)\s*(?:const\s*)?\{')
for pth, s in src.items():
    if 'export_table' in pth or 'forward' in pth:
        continue
    for m in hook_re.finditer(s):
        HOOKS.setdefault(m.group(2), []).append((m.group(1), (m.group(3) or '').strip(), pth))
    for m in func_re.finditer(s):
        FUNCS.setdefault(m.group(1), (pth, m.end()))

def classify(name):
    hk = HOOKS.get(name)
    if not hk:
        return 'MISSING', ''
    if all('STUB' in k for k, _, _ in hk):
        ret = ''.join('returns ' + a for k, a, _ in hk if k.endswith('STUB_RETURN'))
        return 'STUB', ret
    entry = None
    for k, a, _ in hk:
        if 'STUB' not in k and a:
            entry = a.split(',')[0].strip().split('::')[-1]
    note = ''
    if entry and entry in FUNCS:
        pth, pos = FUNCS[entry]
        s = src[pth]
        i, depth = pos, 1
        while depth and i < len(s):
            depth += {'{': 1, '}': -1}.get(s[i], 0)
            i += 1
        rel = os.path.relpath(pth, sdk).replace('\\', '/')
        body = s[pos:i]
        if re.search(r'REX_\w*STUB|\bunimplemented\b|not implemented', body, re.I) or re.search(r'\bTODO\b', body):
            return 'IMPL+STUBLOG', rel
        note = rel
    return 'IMPL', note

NET = re.compile(r'NetDll|XNet|XOnline|XSession|XUser|XNotify|XInvite|XFriends|XContent|XLive|XStorage|XMsg|Xam(User|Session|Net)|WSA', re.I)
rows = []
for lname, ver, vmin, ords in libs:
    mod = 'xam' if 'xam' in lname.lower() else 'xboxkrnl'
    tab = table(mod)
    for o in sorted(ords):
        if o in tab:
            n, kind = tab[o]
            c, note = classify(n)
        else:
            n, kind, c, note = '?ord_%d' % o, '?', 'NOTAB', ''
        rows.append((lname, o, n, '/'.join(sorted(ords[o])), c, note))

with open(out, 'w', encoding='utf-8') as f:
    f.write('# XEX imports vs rexglue-sdk\n\n')
    for lname, ver, vmin, ords in libs:
        f.write('- %s ver %08x min %08x: %d imports\n' % (lname, ver, vmin, len(ords)))
    from collections import Counter
    f.write('\nClasses: %s\n\n' % dict(Counter(r[4] for r in rows)))
    for title, flt in (('Network/online/session/user imports', lambda r: NET.search(r[2])),
                       ('All non-IMPL imports', lambda r: r[4] != 'IMPL'),
                       ('All imports', lambda r: True)):
        sel = [r for r in rows if flt(r)]
        f.write('\n## %s (%d)\n\n| lib | ord | name | rec | class | note |\n|---|---|---|---|---|---|\n' % (title, len(sel)))
        for r in sel:
            f.write('| %s | 0x%03X | %s | %s | %s | %s |\n' % r)
print(dict(Counter(r[4] for r in rows)))
for r in rows:
    if NET.search(r[2]) or r[4] != 'IMPL':
        print('%-12s %4d %-45s %-10s %s %s' % r)
