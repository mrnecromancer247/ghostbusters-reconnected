"""Print ASCII strings referenced (lis+addi/ori) from each function given by start address.
Function extents come from .pdata when present, else start+0x400.
usage: python -I fn_strings.py <xex> <fn_hex> [<fn_hex> ...]
"""
import struct, sys

xex = sys.argv[1]
fns = [int(x, 16) for x in sys.argv[2:]]
d = open(xex, 'rb').read()
img = d[struct.unpack('>I', d[8:12])[0]:]
B = 0x82000000
e = struct.unpack('<I', img[0x3c:0x40])[0]
nsec = struct.unpack('<H', img[e + 6:e + 8])[0]
opt = struct.unpack('<H', img[e + 20:e + 22])[0]
so = e + 24 + opt
pdata = {}
for i in range(nsec):
    n, vs, va = struct.unpack('<8sII', img[so + 40 * i:so + 40 * i + 16])
    if n.rstrip(b'\0') == b'.pdata':
        for a in range(B + va, B + va + vs, 8):
            beg, w = struct.unpack('>II', img[a - B:a - B + 8])
            if beg:
                pdata[beg] = beg + ((w >> 8) & 0x3FFFFF) * 4

def cstr(a):
    o = a - B
    if not 0 <= o < len(img):
        return None
    s = o
    while s < len(img) and 32 <= img[s] < 127 and s - o < 120:
        s += 1
    return img[o:s].decode() if s - o >= 4 and img[s] == 0 else None

for f in fns:
    end = pdata.get(f, f + 0x400)
    w = struct.unpack('>%dI' % ((end - f) // 4), img[f - B:end - B])
    out = []
    for i, a in enumerate(w):
        if a >> 26 == 15 and ((a >> 16) & 31) == 0:
            rd, h = (a >> 21) & 31, (a & 0xFFFF) << 16
            for b in w[i + 1:i + 12]:
                if b >> 26 in (14, 24) and ((b >> 16) & 31) == rd:
                    s = b & 0xFFFF
                    if b >> 26 == 14 and s & 0x8000:
                        s -= 0x10000
                    v = (h + s) & 0xFFFFFFFF if b >> 26 == 14 else h | s
                    t = cstr(v)
                    if t and t not in out:
                        out.append(t)
    print('%08X..%08X: %s' % (f, end, ' | '.join(out[:12])))
