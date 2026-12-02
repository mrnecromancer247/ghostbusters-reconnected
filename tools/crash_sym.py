"""Symbolize GBReconnected.exe+0xOFFSET frames of a rexglue crash report using an lld-link /MAP file.
usage: python -I crash_sym.py <gbmp.map> <log>
"""
import bisect, re, sys

mp, log = sys.argv[1:3]
base = None
syms = []
for ln in open(mp, encoding='utf-8', errors='replace'):
    m = re.search(r'Preferred load address is ([0-9a-fA-F]+)', ln)
    if m:
        base = int(m.group(1), 16)
    m = re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s', ln)
    if m:
        syms.append((int(m.group(2), 16), m.group(1)))
syms.sort()
addrs = [a for a, _ in syms]

def name(off):
    va = base + off
    i = bisect.bisect_right(addrs, va) - 1
    if i < 0:
        return '?'
    # prefer the non-__imp__ alias at the same address
    a = addrs[i]
    names = [n for x, n in syms[bisect.bisect_left(addrs, a):i + 1]]
    n = next((n for n in names if not n.startswith('__imp__')), names[-1])
    return '%s+0x%x' % (n, va - a)

seen = False
for ln in open(log, encoding='utf-8', errors='replace'):
    if 'crash report' in ln:
        seen = True
    if not seen:
        continue
    m = re.search(r'(?:GBReconnected|gbmp)\.exe\+0x([0-9a-fA-F]+)', ln)
    if m:
        print(ln.rstrip()[ln.find('t0') + 7:] + '   ' + name(int(m.group(1), 16)))
