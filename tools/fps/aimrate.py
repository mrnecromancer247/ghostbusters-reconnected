"""Aim of the hunters (CGhostbuster aimHeading +0x1C91C, aimPitch +0x1C920, floats) sampled from
outside in one or more processes at the same time, with the frame counter [0x84475050].
Hunters = actors with vtable 0x820444E0 ([game 0x83748C78 +0x1D910], next +596); remote copy =
actor +4 != 0.
usage: python -I aimrate.py <seconds> <csv> <pid> [pid ...]
"""
import ctypes as C, struct, sys, time

secs = float(sys.argv[1]); csv = sys.argv[2]; pids = [int(p) for p in sys.argv[3:]]
k32 = C.WinDLL('kernel32'); k32.OpenProcess.restype = C.c_void_p
GAME, VT, MB, FRAMES = 0x83748C78, 0x820444E0, 0x100000000, 0x84475050
OFFS = {'aimH': 0x1C91C, 'aimP': 0x1C920}

class P:
    def __init__(s, pid):
        s.pid = pid; s.h = k32.OpenProcess(0x10 | 0x400, False, pid)
    def raw(s, a, n):
        b = C.create_string_buffer(n); g = C.c_size_t()
        return b.raw if k32.ReadProcessMemory(C.c_void_p(s.h), C.c_void_p(MB + a), b, n, C.byref(g)) else None
    def r32(s, a):
        b = s.raw(a, 4); return None if b is None else struct.unpack('>I', b)[0]
    def hunters(s):
        out = []; a = s.r32(GAME + 0x1D910)
        for _ in range(8000):
            if not a or a < 0x40000000: break
            if s.r32(a) == VT: out.append(a)
            a = s.r32(a + 596)
        return out

procs = [P(p) for p in pids]
hs = {p.pid: [(a, p.r32(a + 4)) for a in p.hunters()] for p in procs}
for pid, l in hs.items(): print(pid, ' '.join(f'{a:08X}{" remote" if r else " local"}' for a, r in l))
rows = ['t,pid,frame,actor,remote,x,z,heading,aimH,aimP']
last = {}; t0 = time.perf_counter()
while time.perf_counter() - t0 < secs:
    for p in procs:
        fr = p.r32(FRAMES)
        for a, rem in hs[p.pid]:
            pos = p.raw(a + 120, 24); aim = p.raw(a + 0x1C91C, 8)
            if not pos or not aim: continue
            x, y, z, h0, h1, h2 = struct.unpack('>6f', pos); ah, ap = struct.unpack('>2f', aim)
            key = (p.pid, a); val = (round(ah, 6), round(ap, 6), round(h1, 6))
            if last.get(key) != val:
                last[key] = val
                rows.append(f'{time.perf_counter() - t0:.4f},{p.pid},{fr},{a:08X},{1 if rem else 0},{x:.3f},{z:.3f},{h1:.5f},{ah:.5f},{ap:.5f}')
open(csv, 'w').write('\n'.join(rows) + '\n')
print(len(rows) - 1, 'changes ->', csv)
