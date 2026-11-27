"""Find the field telling a local character from a remote one.
In each process: hunters = actors with the given vtable; local = the one given (or the one listed by
--local), the other = remote. Dumps <size> bytes of each and prints 4-byte words and bytes where
local(A) == local(B) and remote(A) == remote(B) and local != remote.
usage: python -I proxyflag.py <pidA> <pidB> [size hex]   (game obj 0x83748C78)
The vtable is taken from the first actor that has 'hunter-like' layout: give it with --vt XXXXXXXX.
Local hunter in each process = the one nearest to the camera is unknown, so all pairs are printed."""
import ctypes as C, struct, sys
k32 = C.WinDLL('kernel32'); k32.OpenProcess.restype = C.c_void_p
args = [a for a in sys.argv[1:] if not a.startswith('--')]
opts = dict(a[2:].split('=') for a in sys.argv[1:] if a.startswith('--'))
pids = [int(args[0]), int(args[1])]; size = int(args[2], 16) if len(args) > 2 else 0x1C000
GAME = 0x83748C78; MB = 0x100000000
class P:
    def __init__(s, pid): s.h = k32.OpenProcess(0x10 | 0x400, False, pid)
    def raw(s, a, n):
        b = C.create_string_buffer(n); g = C.c_size_t()
        return b.raw if k32.ReadProcessMemory(C.c_void_p(s.h), C.c_void_p(MB + a), b, n, C.byref(g)) else None
    def r32(s, a): return struct.unpack('>I', s.raw(a, 4))[0]
    def actors(s):
        out = []; a = s.r32(GAME + 0x1D910)
        while a >= 0x40000000 and len(out) < 8000: out.append(a); a = s.r32(a + 596)
        return out
procs = [P(p) for p in pids]
vt = int(opts['vt'], 16)
hunters = []
for p in procs:
    hs = [a for a in p.actors() if p.r32(a) == vt]
    print(f'hunters: ' + ' '.join(f'{a:08X} pos {[round(v, 2) for v in struct.unpack(">3f", p.raw(a + 120, 12))]}' for a in hs))
    hunters.append(hs)
if any(len(h) != 2 for h in hunters): sys.exit('need exactly 2 hunters in each process')
# match by position: same hunter has the same position in both
pa = [struct.unpack('>3f', procs[0].raw(a + 120, 12)) for a in hunters[0]]
pb = [struct.unpack('>3f', procs[1].raw(a + 120, 12)) for a in hunters[1]]
d = lambda u, v: sum((x - y) ** 2 for x, y in zip(u, v))
if d(pa[0], pb[0]) + d(pa[1], pb[1]) > d(pa[0], pb[1]) + d(pa[1], pb[0]): hunters[1].reverse()
# hunter X = hunters[0][0] (in A) == hunters[1][0] (in B). In A: is X local? unknown -> try both
dump = [[procs[i].raw(a, size) for a in hunters[i]] for i in range(2)]
for xa_local in (True, False):
    # if X is local in A then X is remote in B
    la, ra = (dump[0][0], dump[0][1]) if xa_local else (dump[0][1], dump[0][0])
    lb, rb = (dump[1][1], dump[1][0]) if xa_local else (dump[1][0], dump[1][1])
    hits = []
    for o in range(0, size, 4):
        w = [struct.unpack('>I', x[o:o + 4])[0] for x in (la, lb, ra, rb)]
        if w[0] == w[1] and w[2] == w[3] and w[0] != w[2]: hits.append((o, w[0], w[2]))
    print(f'\nassuming {"first" if xa_local else "second"} listed hunter of A is local: {len(hits)} words')
    for o, l, r in hits[:80]: print(f'  +0x{o:05X} ({o}) local {l:08X} remote {r:08X}')
