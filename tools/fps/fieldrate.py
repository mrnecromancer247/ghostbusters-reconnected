"""Sample float fields of one actor in two processes at the same time (as fast as possible) and
log changes with the frame counter. usage: python -I fieldrate.py <secs> <csv> <pid:actor> <pid:actor> <off hex> ..."""
import ctypes as C, struct, sys, time
k = C.WinDLL('kernel32'); k.OpenProcess.restype = C.c_void_p
secs, csv = float(sys.argv[1]), sys.argv[2]
objs = [(int(x.split(':')[0]), int(x.split(':')[1], 16)) for x in sys.argv[3:5]]
offs = [int(o, 16) for o in sys.argv[5:]]
hs = {p: k.OpenProcess(0x410, False, p) for p, _ in objs}
def rd(p, a, n):
    b = C.create_string_buffer(n); g = C.c_size_t()
    k.ReadProcessMemory(C.c_void_p(hs[p]), C.c_void_p(0x100000000 + a), b, n, C.byref(g)); return b.raw
rows = ['t,pid,frame,' + ','.join(f'o{o:X}' for o in offs)]; last = {}; t0 = time.perf_counter()
while time.perf_counter() - t0 < secs:
    for p, a in objs:
        v = tuple(struct.unpack('>f', rd(p, a + o, 4))[0] for o in offs)
        if last.get(p) != v:
            last[p] = v; fr = struct.unpack('>I', rd(p, 0x84475050, 4))[0]
            rows.append(f'{time.perf_counter() - t0:.4f},{p},{fr},' + ','.join(f'{x:.5f}' for x in v))
open(csv, 'w').write('\n'.join(rows) + '\n'); print(len(rows) - 1, 'rows ->', csv)
