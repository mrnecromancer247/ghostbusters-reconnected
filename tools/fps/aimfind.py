"""Find float fields of a hunter that change in both the local object (owner's process) and the
remote copy (other process): snapshots of <size> bytes at ~20 Hz for <seconds>.
usage: python -I aimfind.py <pid_owner> <actor_owner hex> <pid_other> <actor_copy hex> <seconds> [size hex]"""
import ctypes as C, struct, sys, time, math
k32 = C.WinDLL('kernel32'); k32.OpenProcess.restype = C.c_void_p
MB = 0x100000000
po, ao, pc, ac, secs = int(sys.argv[1]), int(sys.argv[2], 16), int(sys.argv[3]), int(sys.argv[4], 16), float(sys.argv[5])
size = int(sys.argv[6], 16) if len(sys.argv) > 6 else 0x1E000
def opn(p): return k32.OpenProcess(0x10 | 0x400, False, p)
ho, hc = opn(po), opn(pc)
def raw(h, a, n):
    b = C.create_string_buffer(n); g = C.c_size_t()
    k32.ReadProcessMemory(C.c_void_p(h), C.c_void_p(MB + a), b, n, C.byref(g)); return b.raw
n = size // 4; fmt = '>%df' % n
so, sc = [], []
t0 = time.perf_counter()
while time.perf_counter() - t0 < secs:
    so.append(struct.unpack(fmt, raw(ho, ao, size))); sc.append(struct.unpack(fmt, raw(hc, ac, size)))
    time.sleep(0.05)
def stats(series, i):
    v = [s[i] for s in series]
    if not all(math.isfinite(x) and abs(x) < 1e4 for x in v): return None
    return max(v) - min(v), len(set(v))
hits = []
for i in range(n):
    a = stats(so, i); b = stats(sc, i)
    if a and b and a[0] > 0.02 and b[0] > 0.02 and a[1] > 5 and b[1] > 5:
        # correlation of the two series
        x = [s[i] for s in so]; y = [s[i] for s in sc]
        mx, my = sum(x) / len(x), sum(y) / len(y)
        cov = sum((p - mx) * (q - my) for p, q in zip(x, y)); vx = sum((p - mx) ** 2 for p in x); vy = sum((q - my) ** 2 for q in y)
        r = cov / math.sqrt(vx * vy) if vx > 0 and vy > 0 else 0
        hits.append((abs(r), i * 4, a[0], b[0], min(x), max(x)))
hits.sort(reverse=True)
print(len(so), 'snapshots;', len(hits), 'fields change in both')
for r, o, ra, rb, lo, hi in hits[:40]: print(f'  +0x{o:05X} corr {r:.2f} range owner {ra:.3f} copy {rb:.3f}  [{lo:.3f} .. {hi:.3f}]')
