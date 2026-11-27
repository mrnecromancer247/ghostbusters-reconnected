"""Who writes a guest address: attaches to gbmp.exe as a debugger for a moment, sets a hardware
write watchpoint (DR0, 4 bytes) on every thread, counts the host RIPs of the hits for <seconds>,
symbolizes them with gbmp.map, clears the watchpoint and detaches (the process keeps running).
usage: python -I watch.py <pid> <guest addr hex>[,addr2,...up to 4] [seconds] [map]
"""
import bisect, collections, ctypes as C, ctypes.wintypes as W, re, struct, sys, time

pid = int(sys.argv[1]); guests = [int(x, 16) for x in sys.argv[2].split(',')][:4]
secs = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
mp = sys.argv[4] if len(sys.argv) > 4 and not sys.argv[4].startswith('--') else r'D:\DEV\GB360_MP_recompilation_ReXGlue\work\gbmp\out\build\win-amd64-sdk\gbmp.map'
k = C.WinDLL('kernel32', use_last_error=True)
k.OpenThread.restype = C.c_void_p; k.OpenProcess.restype = C.c_void_p
k.CreateToolhelp32Snapshot.restype = C.c_void_p

base = None; syms = []
for ln in open(mp, encoding='utf-8', errors='replace'):
    m = re.search(r'Preferred load address is ([0-9a-fA-F]+)', ln)
    if m: base = int(m.group(1), 16)
    m = re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s', ln)
    if m: syms.append((int(m.group(2), 16), m.group(1)))
syms.sort(); addrs = [a for a, _ in syms]
def sym(va):
    i = bisect.bisect_right(addrs, va) - 1
    return f'{syms[i][1]}+0x{va - syms[i][0]:X}' if i >= 0 else hex(va)

hp = k.OpenProcess(0x1F0FFF, False, pid)
psapi = C.WinDLL('psapi'); mods = (C.c_void_p * 1024)(); need = W.DWORD()
psapi.EnumProcessModules(C.c_void_p(hp), mods, C.sizeof(mods), C.byref(need))
delta = mods[0] - base

class THREADENTRY32(C.Structure):
    _fields_ = [('dwSize', W.DWORD), ('cntUsage', W.DWORD), ('th32ThreadID', W.DWORD),
                ('th32OwnerProcessID', W.DWORD), ('tpBasePri', C.c_long), ('tpDeltaPri', C.c_long), ('dwFlags', W.DWORD)]
def threads():
    snap = k.CreateToolhelp32Snapshot(4, 0); te = THREADENTRY32(); te.dwSize = C.sizeof(te); out = []
    ok = k.Thread32First(C.c_void_p(snap), C.byref(te))
    while ok:
        if te.th32OwnerProcessID == pid: out.append(te.th32ThreadID)
        ok = k.Thread32Next(C.c_void_p(snap), C.byref(te))
    k.CloseHandle(C.c_void_p(snap)); return out

ctx_buf = (C.c_byte * (1232 + 16))()
ctx_addr = (C.addressof(ctx_buf) + 15) & ~15
def set_dr(tid, addrs, on):
    th = k.OpenThread(0x1FFFFF, False, tid)
    if not th: return False
    C.memset(ctx_addr, 0, 1232); struct.pack_into('<I', (C.c_byte * 1232).from_address(ctx_addr), 0x30, 0x100010)
    if not k.GetThreadContext(C.c_void_p(th), C.c_void_p(ctx_addr)): k.CloseHandle(C.c_void_p(th)); return False
    b = (C.c_byte * 1232).from_address(ctx_addr)
    dr7 = struct.unpack_from('<Q', b, 0x70)[0] & ~0xFFFF00FF
    for i in range(4):
        a = addrs[i] if on and i < len(addrs) else 0
        struct.pack_into('<Q', b, 0x48 + 8 * i, a)
        if a: dr7 |= (1 << (2 * i)) | (0b01 << (16 + 4 * i)) | (0b11 << (18 + 4 * i))  # write, 4 bytes
    struct.pack_into('<Q', b, 0x70, dr7); struct.pack_into('<Q', b, 0x68, 0)
    ok = k.SetThreadContext(C.c_void_p(th), C.c_void_p(ctx_addr)); k.CloseHandle(C.c_void_p(th)); return bool(ok)

def rip_of(tid):
    th = k.OpenThread(0x1FFFFF, False, tid)
    C.memset(ctx_addr, 0, 1232); struct.pack_into('<I', (C.c_byte * 1232).from_address(ctx_addr), 0x30, 0x100001)
    k.GetThreadContext(C.c_void_p(th), C.c_void_p(ctx_addr)); k.CloseHandle(C.c_void_p(th))
    return struct.unpack_from('<Q', (C.c_byte * 1232).from_address(ctx_addr), 0xF8)[0]

hosts = [0x100000000 + g for g in guests]
if '--wait' in sys.argv:  # arm only once the value at the first address starts changing (up to 120 s)
    def rv():
        b = C.create_string_buffer(4); g = C.c_size_t()
        k.ReadProcessMemory(C.c_void_p(hp), C.c_void_p(hosts[0]), b, 4, C.byref(g)); return b.raw
    v0 = rv(); t_wait = time.perf_counter() + 120
    while rv() == v0 and time.perf_counter() < t_wait: time.sleep(0.005)
    print('value changed, arming', flush=True)
if not k.DebugActiveProcess(pid): sys.exit(f'DebugActiveProcess failed {C.get_last_error()}')
k.DebugSetProcessKillOnExit(False)
ev = (C.c_byte * 256)()
hits = collections.Counter(); armed = False; t_end = None; n_threads = 0
DBG_CONTINUE, NOT_HANDLED = 0x00010002, 0x80010001
try:
    while True:
        if not k.WaitForDebugEvent(ev, 200):
            if armed and time.perf_counter() > t_end: break
            continue
        code, epid, tid = struct.unpack_from('<III', ev, 0)
        cont = DBG_CONTINUE
        if code == 1:  # exception
            exc = struct.unpack_from('<I', ev, 16)[0]
            if exc == 0x80000003 and not armed:  # attach breakpoint: arm every thread
                n_threads = sum(set_dr(t, hosts, True) for t in threads())
                armed = True; t_end = time.perf_counter() + secs
            elif exc == 0x80000004:  # single step = our watchpoint
                hits[rip_of(tid)] += 1
            else:
                cont = NOT_HANDLED
        k.ContinueDebugEvent(epid, tid, cont)
        if armed and time.perf_counter() > t_end: break
finally:
    for t in threads(): set_dr(t, [], False)
    k.DebugActiveProcessStop(pid)
print(f'watch {" ".join(f"{g:08X}" for g in guests)} on {n_threads} threads for {secs} s: {sum(hits.values())} writes')
for rip, n in hits.most_common(20): print(f'  {n:6d}  {sym(rip - delta)}')
