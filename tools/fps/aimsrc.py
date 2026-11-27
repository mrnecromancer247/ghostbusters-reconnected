"""Find where a remote copy keeps the received aim: snapshots of the copy object (and of the
owner's +0x68C pitch) at ~20 Hz; prints copy fields whose series follow the owner's pitch
(degrees or radians, any sign / offset), with how many snapshots they changed in.
usage: python -I aimsrc.py <pid_owner> <owner hex> <pid_copy> <copy hex> <seconds> [size hex]"""
import ctypes as C, struct, sys, time, math
k = C.WinDLL('kernel32'); k.OpenProcess.restype = C.c_void_p
po, ao, pc, ac, secs = int(sys.argv[1]), int(sys.argv[2], 16), int(sys.argv[3]), int(sys.argv[4], 16), float(sys.argv[5])
size = int(sys.argv[6], 16) if len(sys.argv) > 6 else 0x1E000
ho, hc = k.OpenProcess(0x410, False, po), k.OpenProcess(0x410, False, pc)
def raw(h, a, n):
    b = C.create_string_buffer(n); g = C.c_size_t()
    k.ReadProcessMemory(C.c_void_p(h), C.c_void_p(0x100000000 + a), b, n, C.byref(g)); return b.raw
n = size // 4; fmt = '>%df' % n; own = []; cp = []; t0 = time.perf_counter()
while time.perf_counter() - t0 < secs:
    own.append(struct.unpack('>f', raw(ho, ao + 0x68C, 4))[0]); cp.append(struct.unpack(fmt, raw(hc, ac, size)))
    time.sleep(0.05)
mx = sum(own) / len(own); vx = sum((x - mx) ** 2 for x in own)
print(len(own), 'snapshots, owner pitch range', round(min(own), 2), round(max(own), 2))
hits = []
for i in range(n):
    y = [s[i] for s in cp]
    if not all(math.isfinite(v) and abs(v) < 1e5 for v in y): continue
    my = sum(y) / len(y); vy = sum((v - my) ** 2 for v in y)
    if vy <= 0 or vx <= 0: continue
    r = sum((a - mx) * (b - my) for a, b in zip(own, y)) / math.sqrt(vx * vy)
    if abs(r) > 0.8: hits.append((abs(r), i * 4, min(y), max(y), sum(1 for a, b in zip(y, y[1:]) if a != b)))
hits.sort(reverse=True)
for r, o, lo, hi, ch in hits[:40]: print(f'  +0x{o:05X} corr {r:.2f} [{lo:.3f} .. {hi:.3f}] changed {ch}')
