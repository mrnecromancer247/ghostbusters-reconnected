"""Fields of a hunter that change with its aim, owner vs remote copy, both directions at once.
Waits for a match (hunters = vtable 0x820444E0, remote = +4 != 0), pairs each local hunter with
its copy in the other process by position, snapshots all four objects at ~15 Hz for <seconds>
and prints, per pair, fields that change in both with correlation, the number of snapshots the
copy changed in (held samples change less often), and the body heading range (+136).
usage: python -I yawfind.py <pidA> <pidB> <seconds> [size hex]"""
import ctypes as C, struct, sys, time, math
k = C.WinDLL('kernel32'); k.OpenProcess.restype = C.c_void_p
pa, pb, secs = int(sys.argv[1]), int(sys.argv[2]), float(sys.argv[3])
size = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0x1E000
GAME, VT = 0x83748C78, 0x820444E0
hs = {p: k.OpenProcess(0x410, False, p) for p in (pa, pb)}
def raw(p, a, n):
    b = C.create_string_buffer(n); g = C.c_size_t()
    return b.raw if k.ReadProcessMemory(C.c_void_p(hs[p]), C.c_void_p(0x100000000 + a), b, n, C.byref(g)) else None
def r32(p, a):
    b = raw(p, a, 4); return struct.unpack('>I', b)[0] if b else 0
def hunters(p):
    out = []; a = r32(p, GAME + 0x1D910)
    for _ in range(8000):
        if a < 0x40000000: break
        if r32(p, a) == VT: out.append((a, r32(p, a + 4) != 0, struct.unpack('>3f', raw(p, a + 120, 12))))
        a = r32(p, a + 596)
    return out
while True:
    ha, hb = hunters(pa), hunters(pb)
    if len(ha) == 2 and len(hb) == 2: break
    time.sleep(1)
pairs = []  # (owner pid, owner actor, copy pid, copy actor)
for po, hl, pc, hr in ((pa, ha, pb, hb), (pb, hb, pa, ha)):
    for a, rem, pos in hl:
        if rem: continue
        c = min((x for x in hr if x[1]), key=lambda x: sum((u - v) ** 2 for u, v in zip(x[2], pos)))
        pairs.append((po, a, pc, c[0]))
print('pairs:', ' '.join(f'{po}:{a:08X}->{pc}:{c:08X}' for po, a, pc, c in pairs), flush=True)
n = size // 4; fmt = '>%df' % n
snaps = {i: ([], []) for i in range(len(pairs))}; t0 = time.perf_counter()
while time.perf_counter() - t0 < secs:
    for i, (po, a, pc, c) in enumerate(pairs):
        so, sc = raw(po, a, size), raw(pc, c, size)
        if so and sc: snaps[i][0].append(struct.unpack(fmt, so)); snaps[i][1].append(struct.unpack(fmt, sc))
    time.sleep(0.06)
for i, (po, a, pc, c) in enumerate(pairs):
    so, sc = snaps[i]
    hd = [s[34] for s in so]
    print(f'\n== owner {po}:{a:08X} copy {pc}:{c:08X}: {len(so)} snapshots, body heading range {math.degrees(max(hd) - min(hd)):.1f} deg')
    hits = []
    for j in range(n):
        x = [s[j] for s in so]; y = [s[j] for s in sc]
        if not all(math.isfinite(v) and abs(v) < 1e5 for v in x + y): continue
        if max(x) - min(x) < 0.02 or max(y) - min(y) < 0.02: continue
        mx, my = sum(x) / len(x), sum(y) / len(y)
        vx = sum((v - mx) ** 2 for v in x); vy = sum((v - my) ** 2 for v in y)
        r = sum((u - mx) * (v - my) for u, v in zip(x, y)) / math.sqrt(vx * vy)
        ch = sum(1 for u, v in zip(y, y[1:]) if u != v); cho = sum(1 for u, v in zip(x, x[1:]) if u != v)
        hits.append((abs(r), j * 4, min(x), max(x), cho, ch))
    hits.sort(reverse=True)
    for r, o, lo, hi, cho, ch in hits[:30]:
        print(f'  +0x{o:05X} corr {r:.2f} owner [{lo:.3f} .. {hi:.3f}] changed owner {cho} copy {ch}')
