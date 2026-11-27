"""How often a client's network copies move (low-rate sampling, safe during a match).
Walks the actors ([game 0x83748C78 +0x1D910], next [actor +596]), keeps the network copies
(actor +4 != 0) that are not Ghostbusters (vtable 0x820444E0) and that move, then samples their
positions (+120) at <hz> (default 250) for <seconds> and prints, per actor: position changes per
second, the intervals between changes (median / p90 / max) and how far each change jumps compared
with the average step. A copy updated every drawn frame at 60 fps changes ~60 times a second; one
that holds its position between network samples changes at the sample rate.
usage: python -I remoterate.py <pid> [seconds] [hz] [csv]"""
import ctypes as C, math, struct, sys, time, collections

pid = int(sys.argv[1]); secs = float(sys.argv[2]) if len(sys.argv) > 2 else 10.0
hz = float(sys.argv[3]) if len(sys.argv) > 3 else 250.0
csv = sys.argv[4] if len(sys.argv) > 4 else None
k32 = C.WinDLL('kernel32'); k32.OpenProcess.restype = C.c_void_p
h = k32.OpenProcess(0x10 | 0x400, False, pid)
if not h: sys.exit('OpenProcess failed')
GAME, HUNTER_VT, MB = 0x83748C78, 0x820444E0, 0x100000000


def rd(a, n):
    b = C.create_string_buffer(n); g = C.c_size_t()
    return b.raw if k32.ReadProcessMemory(C.c_void_p(h), C.c_void_p(MB + a), b, n, C.byref(g)) else None
def r32(a):
    b = rd(a, 4); return None if b is None else struct.unpack('>I', b)[0]
def pos(a):
    b = rd(a + 120, 12); return None if b is None else struct.unpack('>3f', b)


actors = []; a = r32(GAME + 0x1D910)
while a and a >= 0x40000000 and len(actors) < 8000:
    actors.append(a); a = r32(a + 596)
remote = [a for a in actors if r32(a + 4) and r32(a) != HUNTER_VT]
first = {a: pos(a) for a in remote}
time.sleep(0.3)
moving = [a for a in remote if first[a] and pos(a) and pos(a) != first[a]]
print(f'pid {pid}: {len(actors)} actors, {len(remote)} network copies (not hunters), {len(moving)} moving')
if not moving: sys.exit(0)

track = collections.defaultdict(list); last = {}
t0 = time.perf_counter(); period = 1.0 / hz; nxt = t0
while (now := time.perf_counter()) - t0 < secs:
    for a in moving:
        p = pos(a)
        if p and p != last.get(a):
            last[a] = p; track[a].append((now - t0, p))
    nxt += period
    d = nxt - time.perf_counter()
    if d > 0: time.sleep(d)

rows = ['actor,t,x,y,z']
for a in moving:
    s = track[a]
    if len(s) < 5: continue
    for t, p in s: rows.append(f'{a:08X},{t:.4f},{p[0]:.4f},{p[1]:.4f},{p[2]:.4f}')
    gaps = sorted(t2 - t1 for (t1, _), (t2, _) in zip(s, s[1:]))
    steps = [math.dist(p1, p2) for (_, p1), (_, p2) in zip(s, s[1:])]
    dur = s[-1][0] - s[0][0]
    avg = sum(steps) / len(steps)
    q = lambda v, f: v[min(len(v) - 1, int(len(v) * f))]
    print(f'  {a:08X} vt={r32(a):08X}: {len(s) / dur:5.1f} changes/s, interval median {q(gaps, .5) * 1000:4.0f} ms '
          f'p90 {q(gaps, .9) * 1000:4.0f} ms max {gaps[-1] * 1000:5.0f} ms, step avg {avg:.3f} max {max(steps):.3f}')
if csv: open(csv, 'w').write('\n'.join(rows) + '\n')
