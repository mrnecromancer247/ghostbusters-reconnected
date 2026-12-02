"""Heuristic stack sampler for GBReconnected.exe (x64, recompiled guest code).
Suspends each thread, reads RIP/RSP and scans the stack for return addresses inside GBReconnected.exe,
symbolized with gbmp.map. Reports per thread: self (RIP) and inclusive (on stack) counts.
usage: python -I sampler.py <pid> <map> <seconds> <hz> [thread_name_filter]
"""
import ctypes as C, ctypes.wintypes as W, bisect, re, sys, time, collections

pid = int(sys.argv[1]); mp = sys.argv[2]; secs = float(sys.argv[3]); hz = float(sys.argv[4])
tfilter = sys.argv[5] if len(sys.argv) > 5 else None
k32 = C.WinDLL('kernel32', use_last_error=True)

base = None; syms = []
for ln in open(mp, encoding='utf-8', errors='replace'):
    m = re.search(r'Preferred load address is ([0-9a-fA-F]+)', ln)
    if m: base = int(m.group(1), 16)
    m = re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s', ln)
    if m: syms.append((int(m.group(2), 16), m.group(1)))
syms.sort(); addrs = [a for a, _ in syms]
lo, hi = addrs[0], addrs[-1] + 0x100000

def sym(va):
    i = bisect.bisect_right(addrs, va) - 1
    if i < 0: return None
    a = addrs[i]; j = i
    while j > 0 and addrs[j - 1] == a: j -= 1
    names = [n for _, n in syms[j:i + 1]]
    return next((n for n in names if not n.startswith('__imp__')), names[-1])

class CONTEXT(C.Structure):
    _fields_ = [('buf', C.c_byte * 1232)]
CONTEXT_CONTROL = 0x100001
PROCESS_ALL = 0x1F0FFF; THREAD_ALL = 0x1F03FF

class THREADENTRY32(C.Structure):
    _fields_ = [('dwSize', W.DWORD), ('cntUsage', W.DWORD), ('th32ThreadID', W.DWORD),
                ('th32OwnerProcessID', W.DWORD), ('tpBasePri', C.c_long), ('tpDeltaPri', C.c_long),
                ('dwFlags', W.DWORD)]

hp = k32.OpenProcess(PROCESS_ALL, False, pid)
# module base (ASLR): find GBReconnected.exe via EnumProcessModules
psapi = C.WinDLL('psapi')
mods = (C.c_void_p * 1024)(); need = W.DWORD()
psapi.EnumProcessModules(hp, mods, C.sizeof(mods), C.byref(need))
mbase = mods[0]
delta = mbase - base

def threads():
    snap = k32.CreateToolhelp32Snapshot(4, 0)
    te = THREADENTRY32(); te.dwSize = C.sizeof(te); out = []
    ok = k32.Thread32First(snap, C.byref(te))
    while ok:
        if te.th32OwnerProcessID == pid: out.append(te.th32ThreadID)
        ok = k32.Thread32Next(snap, C.byref(te))
    k32.CloseHandle(snap); return out

def tname(h):
    p = C.c_wchar_p()
    k32.GetThreadDescription.argtypes = [W.HANDLE, C.POINTER(C.c_wchar_p)]
    if k32.GetThreadDescription(h, C.byref(p)) >= 0 and p.value: return p.value
    return ''

k32.OpenThread.restype = W.HANDLE
k32.OpenProcess.restype = W.HANDLE
hs = {}
for tid in threads():
    h = k32.OpenThread(THREAD_ALL, False, tid)
    if h: hs[tid] = (h, tname(h) or str(tid))
if tfilter:
    hs = {t: v for t, v in hs.items() if any(f in v[1].lower() for f in tfilter.lower().split(","))}

selfc = collections.defaultdict(collections.Counter)
incl = collections.defaultdict(collections.Counter)
nsamp = collections.Counter()
class MBI(C.Structure):
    _fields_ = [('BaseAddress', C.c_uint64), ('AllocationBase', C.c_uint64), ('AllocationProtect', W.DWORD),
                ('a', W.DWORD), ('RegionSize', C.c_uint64), ('State', W.DWORD), ('Protect', W.DWORD), ('Type', W.DWORD), ('b', W.DWORD)]
mbi = MBI(); chains = collections.defaultdict(collections.Counter); rfail = collections.Counter()
ctx = (C.c_byte * (1232 + 16))()
caddr = (C.addressof(ctx) + 15) & ~15
STACK = 0x100000
buf = (C.c_ubyte * STACK)()
out=open(sys.argv[6],'w')
t0=time.time()
t_end = time.time() + secs
while time.time() < t_end:
    for tid, (h, nm) in hs.items():
        if k32.SuspendThread(h) == 0xFFFFFFFF: continue
        C.memset(caddr, 0, 1232); C.c_uint32.from_address(caddr + 0x30).value = CONTEXT_CONTROL
        ok = k32.GetThreadContext(h, C.c_void_p(caddr))
        rip = C.c_uint64.from_address(caddr + 0xF8).value; rsp = C.c_uint64.from_address(caddr + 0x98).value
        got = C.c_size_t(0)
        if ok:
            n = STACK
            if k32.VirtualQueryEx(hp, C.c_void_p(rsp), C.byref(mbi), C.sizeof(mbi)):
                n = min(n, mbi.BaseAddress + mbi.RegionSize - rsp)
            k32.ReadProcessMemory(hp, C.c_void_p(rsp), buf, n, C.byref(got))
            rfail[nm] += (got.value == 0)
        k32.ResumeThread(h)
        if not ok: continue
        nsamp[nm] += 1
        s = sym(rip - delta) if lo <= rip - delta < hi else '<ext>'
        selfc[nm][s] += 1
        seen = {s}; chain = [s]
        q = C.cast(buf, C.POINTER(C.c_uint64))
        for i in range(got.value // 8):
            v = q[i] - delta
            if lo <= v < hi:
                n = sym(v)
                if n and n not in seen: seen.add(n); chain.append(n)
        out.write('%.3f|%s|%s' % (time.time()-t0, nm, ' < '.join(chain[:12])) + chr(10))
        for n in seen: incl[nm][n] += 1
        chains[nm][' < '.join(chain[:40])] += 1
    time.sleep(1.0 / hz)

for nm in sorted(nsamp, key=lambda n: -nsamp[n]):
    N = nsamp[nm]
    print('=== thread %s samples=%d readfail=%d' % (nm, N, rfail[nm]))
    print('  self:', ', '.join('%s %.0f%%' % (n, 100 * c / N) for n, c in selfc[nm].most_common(8)))
    print('  incl:', ', '.join('%s %.0f%%' % (n, 100 * c / N) for n, c in incl[nm].most_common(40)))

for nm in chains:
    print('--- chains', nm)
    for c, k in chains[nm].most_common(12): print('%5d  %s' % (k, c))
