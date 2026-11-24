"""Minimal LZX decoder (libmspack-style), for probing Xbox 360 XMemCompress streams."""
import struct


class Bits:
    def __init__(self, data, pos=0):
        self.d = data
        self.p = pos
        self.buf = 0
        self.n = 0

    def ensure(self, k):
        while self.n < k:
            if self.p + 2 <= len(self.d):
                w = self.d[self.p] | (self.d[self.p + 1] << 8)
            else:
                w = 0
            self.p += 2
            self.buf = (self.buf << 16) | w
            self.n += 16

    def peek(self, k):
        self.ensure(k)
        return (self.buf >> (self.n - k)) & ((1 << k) - 1)

    def skip(self, k):
        self.n -= k
        self.buf &= (1 << self.n) - 1

    def read(self, k):
        if k == 0:
            return 0
        v = self.peek(k)
        self.skip(k)
        return v

    def align16(self):
        # drop bits to next 16-bit boundary
        self.n -= self.n % 16
        self.buf &= (1 << self.n) - 1


def build_table(lens):
    """canonical huffman: returns dict (len,code)->sym, and maxlen"""
    maxl = max(lens) if lens else 0
    table = {}
    code = 0
    for l in range(1, maxl + 1):
        for s, sl in enumerate(lens):
            if sl == l:
                table[(l, code)] = s
                code += 1
        code <<= 1
    return table, maxl


def hsym(b, tbl):
    t, maxl = tbl
    code = 0
    for l in range(1, maxl + 1):
        code = (code << 1) | b.read(1)
        s = t.get((l, code))
        if s is not None:
            return s
    raise ValueError('bad huffman code')


def read_lens(b, lens, first, last):
    pre = [b.read(4) for _ in range(20)]
    pt = build_table(pre)
    x = first
    while x < last:
        z = hsym(b, pt)
        if z == 17:
            y = b.read(4) + 4
            for _ in range(y):
                lens[x] = 0
                x += 1
        elif z == 18:
            y = b.read(5) + 20
            for _ in range(y):
                lens[x] = 0
                x += 1
        elif z == 19:
            y = b.read(1) + 4
            z = hsym(b, pt)
            v = (lens[x] - z) % 17
            for _ in range(y):
                lens[x] = v
                x += 1
        else:
            lens[x] = (lens[x] - z) % 17
            x += 1


EXTRA = []
BASE = []


def init_slots(nslots):
    EXTRA.clear()
    BASE.clear()
    i = 0
    j = 0
    while i < nslots:
        e = 0 if i < 4 else min((i - 2) // 2, 17)
        EXTRA.append(e)
        BASE.append(j)
        j += 1 << e
        i += 1


def window_slots(wbits):
    return {15: 30, 16: 32, 17: 34, 18: 36, 19: 38, 20: 42, 21: 50}[wbits]


def decode(data, start, wbits, out_size, intel=True, limit_blocks=10 ** 9, verbose=False, skip=2, ret_pos=False):
    nslots = window_slots(wbits)
    init_slots(nslots)
    b = Bits(data, start)
    out = bytearray()
    R0 = R1 = R2 = 1
    main_lens = [0] * (256 + 8 * nslots)
    len_lens = [0] * 249
    if intel:
        if b.read(1):
            b.read(32)
    nb = 0
    nextframe = 32768
    def fa(bb):
        bb.align16(); bb.p -= bb.n // 8; bb.n = 0; bb.buf = 0; bb.p += skip
    while len(out) < out_size and nb < limit_blocks:
        btype = b.read(3)
        bsize = b.read(24)
        nb += 1
        if verbose:
            print('block', btype, bsize, 'out', len(out))
        if btype == 2:
            aligned_lens = [b.read(3) for _ in range(8)]
            at = build_table(aligned_lens)
        if btype in (1, 2):
            read_lens(b, main_lens, 0, 256)
            read_lens(b, main_lens, 256, 256 + 8 * nslots)
            read_lens(b, len_lens, 0, 249)
            mt = build_table(main_lens)
            lt = build_table(len_lens)
            remaining = bsize
            while remaining > 0 and len(out) < out_size:
                s = hsym(b, mt)
                if s < 256:
                    out.append(s)
                    remaining -= 1
                    if len(out) >= nextframe:
                        fa(b); nextframe += 32768
                    continue
                s -= 256
                ml = s & 7
                slot = s >> 3
                if ml == 7:
                    ml += hsym(b, lt)
                ml += 2
                if slot == 0:
                    off = R0
                elif slot == 1:
                    off = R1
                    R1 = R0
                    R0 = off
                elif slot == 2:
                    off = R2
                    R2 = R0
                    R0 = off
                else:
                    e = EXTRA[slot]
                    if btype == 2 and e >= 3:
                        v = (b.read(e - 3) << 3) | hsym(b, at)
                    else:
                        v = b.read(e)
                    off = BASE[slot] + v - 2
                    R2 = R1
                    R1 = R0
                    R0 = off
                for _ in range(ml):
                    out.append(out[-off])
                remaining -= ml
                if len(out) >= nextframe:
                    fa(b); nextframe += 32768
        elif btype == 3:
            b.align16()
            b.p -= b.n // 8; b.n = 0; b.buf = 0
            R0, R1, R2 = struct.unpack_from('<3I', data, b.p); b.p += 12
            out += data[b.p:b.p + bsize]; b.p += bsize + (bsize & 1)
            while len(out) >= nextframe: nextframe += 32768
        else:
            raise ValueError('bad block type %d' % btype)
        # frame alignment handled by caller if needed
    if len(out) > out_size: del out[out_size:]
    if ret_pos:
        b.align16(); b.p -= b.n // 8
        return bytes(out), b.p
    return bytes(out)
