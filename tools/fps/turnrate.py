"""How often actors' Euler angles change (remote player turn smoothness).
Walks all actors ([game +0x1D910], next [actor +596]), finds the ones whose angles (+132, 3 floats,
radians) change, then samples them at ~1 kHz and logs every change with the game frame counter.
usage: python -I turnrate.py <pid> <game hex | log file with 'native_hz: game XXXXXXXX'> [seconds] [csv]
"""
import ctypes as C, math, re, struct, sys, time, collections

pid = int(sys.argv[1]); src = sys.argv[2]
secs = float(sys.argv[3]) if len(sys.argv) > 3 else 20.0
csv = sys.argv[4] if len(sys.argv) > 4 else None
k32 = C.WinDLL('kernel32'); k32.OpenProcess.restype = C.c_void_p
h = k32.OpenProcess(0x10 | 0x400, False, pid)
if not h: sys.exit('OpenProcess failed')

def rawread(addr, n):
    b = C.create_string_buffer(n); got = C.c_size_t()
    if not k32.ReadProcessMemory(C.c_void_p(h), C.c_void_p(addr), b, n, C.byref(got)): return None
    return b.raw

MB = next((mb for mb in range(0x100000000, 0x1000000000, 0x100000000) if rawread(mb + 0x82000000, 2) == b'MZ'), 0x100000000)
def rd(a, n): return rawread(MB + a, n)
def r32(a):
    b = rd(a, 4); return None if b is None else struct.unpack('>I', b)[0]

if re.fullmatch(r'(0x)?[0-9a-fA-F]+', src):
    game = int(src, 16)
else:
    m = None
    for ln in open(src, encoding='utf-8', errors='replace'):
        mm = re.search(r'native_hz: game ([0-9A-F]{8})', ln)
        if mm: m = mm
    if not m: sys.exit('no "native_hz: game" line in ' + src)
    game = int(m.group(1), 16)
FRAMES = 0x84475050  # per-frame counter (fps.md)

def actors():
    out = []; a = r32(game + 0x1D910)
    while a and a >= 0x40000000 and len(out) < 8000:
        out.append(a); a = r32(a + 596)
    return out

def place(a):
    b = rd(a + 120, 24)
    return None if b is None else struct.unpack('>6f', b)  # pos xyz, ang xyz

def wrap(d):
    while d > math.pi: d -= 2 * math.pi
    while d < -math.pi: d += 2 * math.pi
    return d

print(f'pid {pid} base {MB:#x} game {game:08X}')
# all actors are sampled for the whole run (an actor read is cheap enough for > 200 Hz loops)
al = actors(); print(f'{len(al)} actors')
cand = al
# phase 2: sample candidates
last = {a: place(a) for a in cand}
ev = collections.defaultdict(list)  # a -> (t, frame, dyaw-ish max angle delta, dpos)
rows = []; t0 = time.perf_counter(); t_end = t0 + secs; n = 0
fr_prev = r32(FRAMES); frame_t = collections.deque(maxlen=4096)
while time.perf_counter() < t_end:
    t = time.perf_counter() - t0; fr = r32(FRAMES); n += 1
    if fr != fr_prev: frame_t.append((t, fr)); fr_prev = fr
    for a in cand:
        p = place(a)
        if not p or not last[a]: continue
        if p[3:] != last[a][3:] or p[:3] != last[a][:3]:
            da = max(abs(wrap(p[3 + i] - last[a][3 + i])) for i in range(3))
            dp = math.dist(p[:3], last[a][:3])
            ev[a].append((t, fr, da, dp))
            if csv: rows.append(f'{t:.4f},{fr},{a:08X},' + ','.join(f'{v:.5f}' for v in p))
            last[a] = p
print(f'{n} samples in {secs:.0f} s ({n / secs:.0f} Hz); frames {len(frame_t)} ({len(frame_t) / secs:.1f}/s)')

def score(a): return sum(x[2] for x in ev[a] if x[2] > 1e-5)
for a in sorted(cand, key=score, reverse=True)[:12]:
    e = [x for x in ev[a] if x[2] > 1e-5]  # angle changes only
    if len(e) < 3: continue
    dts = [(e[i][0] - e[i - 1][0]) * 1000 for i in range(1, len(e))]
    dfr = collections.Counter(min(e[i][1] - e[i - 1][1], 30) for i in range(1, len(e)) if e[i][1] is not None and e[i - 1][1] is not None)
    turn = sum(x[2] for x in e)
    span = e[-1][0] - e[0][0] or 1
    big = sorted(x[2] for x in e)
    print(f'\nactor {a:08X}: {len(e)} angle changes in {span:.1f} s ({len(e) / span:.1f}/s), '
          f'turned {math.degrees(turn):.0f} deg ({math.degrees(turn) / span:.0f} deg/s)')
    srt = sorted(dts)
    print(f'  interval ms: median {srt[len(srt) // 2]:.1f}, p10 {srt[len(srt) // 10]:.1f}, p90 {srt[len(srt) * 9 // 10]:.1f}')
    print('  frames between changes: ' + ', '.join(f'{k}:{v}' for k, v in sorted(dfr.items())))
    print(f'  step deg: median {math.degrees(big[len(big) // 2]):.2f}, p90 {math.degrees(big[len(big) * 9 // 10]):.2f}, max {math.degrees(big[-1]):.2f}')
if csv:
    open(csv, 'w').write('t,frame,actor,x,y,z,a0,a1,a2\n' + '\n'.join(rows) + '\n'); print('csv:', csv)
