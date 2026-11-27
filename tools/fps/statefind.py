"""Find state fields (small integers that change a few times) in a client's ghost copies.
Records, at <hz> (default 50) for <seconds>, the first <size> bytes of every network copy (actor +4 != 0)
that is not a Ghostbuster and flies (calls of the flying movement: vtables of ghost classes), then
prints the 4-byte and 1-byte fields that took 2-8 distinct small values (0..64) and changed 1-12 times,
with the times of their changes, so they can be matched with the moment a ghost was trapped.
usage: python -I statefind.py <pid> [seconds] [hz] [size hex]"""
import ctypes as C, struct, sys, time, collections

pid = int(sys.argv[1]); secs = float(sys.argv[2]) if len(sys.argv) > 2 else 30
hz = float(sys.argv[3]) if len(sys.argv) > 3 else 50; size = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0x3000
k = C.WinDLL('kernel32'); k.OpenProcess.restype = C.c_void_p
h = k.OpenProcess(0x410, False, pid); g = C.c_size_t()
def rd(a, n):
    b = C.create_string_buffer(n); k.ReadProcessMemory(C.c_void_p(h), C.c_void_p(0x100000000 + a), b, n, C.byref(g)); return b.raw
r32 = lambda a: struct.unpack('>I', rd(a, 4))[0]
HUNTER = 0x820444E0
def ghosts():
    out = []; x = r32(0x83748C78 + 0x1D910)
    for _ in range(8000):
        if x < 0x40000000: break
        vt = r32(x)
        if r32(x + 4) and vt != HUNTER and 0x82020000 <= vt < 0x82030000: out.append(x)
        x = r32(x + 596)
    return out
snaps = collections.defaultdict(list)  # actor -> [(t, bytes)]
t0 = time.perf_counter(); nxt = t0; last_scan = 0; objs = []
while (now := time.perf_counter()) - t0 < secs:
    if now - last_scan > 1.0:
        objs = ghosts(); last_scan = now
    for a in objs:
        snaps[a].append((now - t0, rd(a, size)))
    nxt += 1 / hz
    d = nxt - time.perf_counter()
    if d > 0: time.sleep(d)
print(f'{len(snaps)} ghost copies recorded')
for a, s in snaps.items():
    if len(s) < 10: continue
    print(f'== {a:08X} vt {r32(a):08X} ({len(s)} snapshots, {s[0][0]:.1f}-{s[-1][0]:.1f} s)')
    hits = []
    for width in (4, 1):
        for o in range(0, size - width + 1, width):
            vals = [int.from_bytes(b[o:o + width], 'big') for _, b in s]
            ch = [(s[i][0], vals[i]) for i in range(1, len(vals)) if vals[i] != vals[i - 1]]
            dist = set(vals)
            if 1 <= len(ch) <= 12 and 2 <= len(dist) <= 8 and max(dist) <= 64:
                hits.append((o, width, vals[0], ch))
    for o, w, v0, ch in hits[:60]:
        print(f'  +0x{o:04X}/{w}: {v0} ' + ' '.join(f'{t:.1f}s->{v}' for t, v in ch))
