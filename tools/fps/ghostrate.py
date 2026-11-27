"""How a remote ghost moves on a client: network samples vs per-frame extrapolation.
Walks all actors ([game 0x83748C78 +0x1D910], next [actor +596]), keeps the ones that move (position
+120, 3 floats) and are not Ghostbusters (vtable 0x820444E0), samples their positions at ~1 kHz for
<seconds> and analyses each one's position changes (one change per drawn frame):
  - kinks: the velocity between two changes differs from the one before by more than 25 % of the speed
    (a remote copy is extrapolated at constant velocity between network samples: each new sample is
    a kink; a local actor's AI changes its velocity a little every frame);
  - corrections: how far each change lands from the straight-line prediction of the one before.
Also prints the actor's remote flag (+4 != 0: a network copy).
usage: python -I ghostrate.py <pid> [seconds] [csv]"""
import ctypes as C, math, struct, sys, time, collections

pid = int(sys.argv[1]); secs = float(sys.argv[2]) if len(sys.argv) > 2 else 15.0
csv = sys.argv[3] if len(sys.argv) > 3 else None
k32 = C.WinDLL('kernel32'); k32.OpenProcess.restype = C.c_void_p
h = k32.OpenProcess(0x10 | 0x400, False, pid)
if not h: sys.exit('OpenProcess failed')
GAME, HUNTER_VT = 0x83748C78, 0x820444E0


def raw(a, n):
    b = C.create_string_buffer(n); g = C.c_size_t()
    return b.raw if k32.ReadProcessMemory(C.c_void_p(h), C.c_void_p(a), b, n, C.byref(g)) else None


MB = next((mb for mb in range(0x100000000, 0x1000000000, 0x100000000) if raw(mb + 0x82000000, 2) == b'MZ'), 0x100000000)
def rd(a, n): return raw(MB + a, n)
def r32(a):
    b = rd(a, 4); return None if b is None else struct.unpack('>I', b)[0]
def pos(a):
    b = rd(a + 120, 12); return None if b is None else struct.unpack('>3f', b)


actors = []; a = r32(GAME + 0x1D910)
while a and a >= 0x40000000 and len(actors) < 8000:
    actors.append(a); a = r32(a + 596)
cand = [a for a in actors if r32(a) != HUNTER_VT]
first = {a: pos(a) for a in cand}
time.sleep(0.5)
moving = [a for a in cand if first[a] and pos(a) and first[a] != pos(a)]
if not moving: sys.exit(f'{len(actors)} actors, none moving apart from hunters (no ghost in play?)')

track = collections.defaultdict(list); last = {}
t0 = time.perf_counter()
while time.perf_counter() - t0 < secs:
    t = time.perf_counter() - t0
    for a in moving:
        p = pos(a)
        if p and p != last.get(a):
            last[a] = p; track[a].append((t, p))

rows = ['actor,t,x,y,z']
print(f'pid {pid}: {len(actors)} actors, {len(moving)} moving non-hunters, {secs:.0f} s')
for a in moving:
    s = track[a]
    if len(s) < 20: continue
    for t, p in s: rows.append(f'{a:08X},{t:.4f},{p[0]:.4f},{p[1]:.4f},{p[2]:.4f}')
    dur = s[-1][0] - s[0][0]
    vel = []
    for (t1, p1), (t2, p2) in zip(s, s[1:]):
        dt = max(t2 - t1, 1e-4); vel.append([(y - x) / dt for x, y in zip(p1, p2)])
    speed = [math.sqrt(sum(c * c for c in v)) for v in vel]
    kinks, corr, gaps = 0, [], []
    lastk = None
    for i in range(1, len(vel)):
        dv = math.sqrt(sum((x - y) ** 2 for x, y in zip(vel[i], vel[i - 1])))
        ref = max(speed[i - 1], speed[i], 0.05)
        (t1, p1), (t2, p2) = s[i], s[i + 1]
        pred = [x + v * (t2 - t1) for x, v in zip(p1, vel[i - 1])]
        corr.append(math.sqrt(sum((x - y) ** 2 for x, y in zip(pred, p2))))
        if dv > 0.25 * ref:
            kinks += 1
            if lastk is not None: gaps.append(s[i][0] - lastk)
            lastk = s[i][0]
    corr.sort(); gaps.sort()
    med = lambda v: v[len(v) // 2] if v else 0
    print(f'  {a:08X} remote={r32(a + 4) != 0} vt={r32(a):08X}: {len(s) / dur:.1f} changes/s, '
          f'speed avg {sum(speed) / len(speed):.2f}/s, kinks {kinks / dur:.1f}/s '
          f'(gap median {med(gaps) * 1000:.0f} ms, max {gaps[-1] * 1000 if gaps else 0:.0f} ms), '
          f'correction median {med(corr):.3f} p95 {corr[int(len(corr) * 0.95)] if corr else 0:.3f} max {corr[-1] if corr else 0:.3f}')
if csv: open(csv, 'w').write('\n'.join(rows) + '\n')
