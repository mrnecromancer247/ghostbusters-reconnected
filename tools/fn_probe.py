"""Probe function boundaries in an uncompressed XEX2 image.
usage: python -I fn_probe.py <xex> <lo_hex> <hi_hex> <target_hex> [<target_hex> ...]
Prints: PE sections, .pdata entries overlapping [lo,hi), code xrefs (b/bl/bc) and
32-bit data words pointing to each target, and a disassembly of [lo,hi).
"""
import struct, sys
from capstone import Cs, CS_ARCH_PPC, CS_MODE_32, CS_MODE_BIG_ENDIAN

xex = sys.argv[1]
lo, hi = int(sys.argv[2], 16), int(sys.argv[3], 16)
targets = [int(x, 16) for x in sys.argv[4:]]
d = open(xex, 'rb').read()
pe_off = struct.unpack('>I', d[8:12])[0]
img = d[pe_off:]
B = 0x82000000

e = struct.unpack('<I', img[0x3c:0x40])[0]
nsec = struct.unpack('<H', img[e + 6:e + 8])[0]
opt = struct.unpack('<H', img[e + 20:e + 22])[0]
so = e + 24 + opt
secs = []
for i in range(nsec):
    n, vs, va = struct.unpack('<8sII', img[so + 40 * i:so + 40 * i + 16])
    ch = struct.unpack('<I', img[so + 40 * i + 36:so + 40 * i + 40])[0]
    secs.append((n.rstrip(b'\0').decode(), B + va, vs, ch))
print('sections:')
for s in secs:
    print('  %-8s %08X..%08X ch=%08X' % (s[0], s[1], s[1] + s[2], s[3]))

def u32(a):
    o = a - B
    if o + 4 > len(img):
        return 0  # beyond file data (bss)
    return struct.unpack('>I', img[o:o + 4])[0]

# .pdata: {u32 begin; u32 PrologLen:8 | FuncLen:22 | 32bit:1 | ExcFlag:1}
pd = [s for s in secs if s[0] == '.pdata']
print('\n.pdata entries overlapping range:')
if pd:
    _, pa, ps, _ = pd[0]
    for a in range(pa, pa + ps, 8):
        beg, w = u32(a), u32(a + 4)
        if beg == 0:
            continue
        plen, flen = w & 0xFF, (w >> 8) & 0x3FFFFF
        end = beg + flen * 4
        if beg < hi and end > lo:
            print('  begin %08X end %08X (len %d insn, prolog %d, 32bit %d, exc %d)'
                  % (beg, end, flen, plen, (w >> 30) & 1, w >> 31))

text = [s for s in secs if s[3] & 0x20000000]  # executable
data = [s for s in secs if not s[3] & 0x20000000]
print('\ncode xrefs to targets:')
for s in text:
    for a in range(s[1], s[1] + s[2], 4):
        w = u32(a)
        op = w >> 26
        if op == 18:
            li = w & 0x03FFFFFC
            li = li - 0x04000000 if li & 0x02000000 else li
            t = (li if w & 2 else a + li) & 0xFFFFFFFF
        elif op == 16:
            bd = w & 0xFFFC
            bd = bd - 0x10000 if bd & 0x8000 else bd
            t = (bd if w & 2 else a + bd) & 0xFFFFFFFF
        else:
            continue
        if t in targets:
            print('  %08X -> %08X %s' % (a, t, ('bl' if w & 1 else 'b') + ('' if op == 18 else '(cond)')))
print('\ndata words equal to targets:')
for s in data:
    for a in range(s[1], s[1] + s[2] - 3, 4):
        if u32(a) in targets:
            print('  %s %08X = %08X' % (s[0], a, u32(a)))

print('\ndisasm %08X..%08X:' % (lo, hi))
md = Cs(CS_ARCH_PPC, CS_MODE_32 | CS_MODE_BIG_ENDIAN)
md.skipdata = True  # do not stop at padding / undecodable words
for ins in md.disasm(img[lo - B:hi - B], lo):
    print('%08x  %-8s %s' % (ins.address, ins.mnemonic, ins.op_str))
