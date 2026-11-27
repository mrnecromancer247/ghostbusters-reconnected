"""Fields of a remote copy that change in held steps: the copy object is read as fast as possible
for <seconds>; per 4-byte field: number of changes, number of distinct game frames with a change,
float range. Held network samples change ~10-15 times a second while the owner moves.
usage: python -I heldfind.py <pid> <actor hex | auto> <seconds> [size hex]
auto: waits for a match and takes the remote hunter (vtable 0x820444E0, +4 != 0), then waits
until its object starts changing in more than a few fields."""
import ctypes as C, struct, sys, time, math, array
k = C.WinDLL('kernel32'); k.OpenProcess.restype = C.c_void_p
pid, secs = int(sys.argv[1]), float(sys.argv[3])
size = int(sys.argv[4], 16) if len(sys.argv) > 4 else 0x1E000
h = k.OpenProcess(0x410, False, pid); buf = C.create_string_buffer(size); g = C.c_size_t()
def r32(x):
    b = C.create_string_buffer(4); k.ReadProcessMemory(C.c_void_p(h), C.c_void_p(0x100000000 + x), b, 4, C.byref(g))
    return struct.unpack('>I', b.raw)[0]
if sys.argv[2] == 'auto':
    a = 0
    while not a:
        x = r32(0x83748C78 + 0x1D910)
        for _ in range(8000):
            if x < 0x40000000: break
            if r32(x) == 0x820444E0 and r32(x + 4): a = x; break
            x = r32(x + 596)
        time.sleep(1)
    print(f'remote hunter {a:08X}', flush=True)
else:
    a = int(sys.argv[2], 16)
VT = r32(a)
def snap():
    k.ReadProcessMemory(C.c_void_p(h), C.c_void_p(0x100000000 + a), buf, size, C.byref(g)); return buf.raw
n = size // 4
prev = array.array('I', snap()); changes = [0] * n; lo = [math.inf] * n; hi = [-math.inf] * n
t0 = time.perf_counter(); reads = 0
while time.perf_counter() - t0 < secs:
    if r32(a) != VT: print('object gone', flush=True); break
    cur = array.array('I', snap()); reads += 1
    if cur != prev:
        for i in range(n):
            if cur[i] != prev[i]:
                changes[i] += 1
                f = struct.unpack('>f', struct.pack('<I', cur[i]))[0]  # array is native LE of BE bytes
                if math.isfinite(f): lo[i] = min(lo[i], f); hi[i] = max(hi[i], f)
        prev = cur
print(f'{reads} reads in {secs} s ({reads / secs:.0f}/s)')
fl = array.array('I', snap()); fl.byteswap()
rows = []
for i in range(n):
    if 8 <= changes[i] <= secs * 20:
        v = struct.unpack('<f', struct.pack('<I', fl[i]))[0]
        rows.append((changes[i], i * 4, v, lo[i], hi[i]))
print("per-frame fields (>45/s):", sum(1 for c in changes if c > secs * 45))
rows.sort(key=lambda r: r[1])
for c, o, v, l, u in rows: print(f'  +0x{o:05X} changes {c:5d} ({c / secs:.1f}/s) now {v:.4f} range {l:.4f} .. {u:.4f}')
