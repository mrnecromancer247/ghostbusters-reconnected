"""Count guest flips (engine Flip stores the vblank count at 0x845DE0D4) and per-thread CPU time.
usage: python -I fpsmon.py <pid> <seconds>"""
import ctypes as C, ctypes.wintypes as W, struct, sys, time, collections
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gmem import *
pid=int(sys.argv[1]); secs=float(sys.argv[2])
k32.OpenThread.restype=C.c_void_p
class TE(C.Structure):
    _fields_=[('dwSize',W.DWORD),('cnt',W.DWORD),('tid',W.DWORD),('pid',W.DWORD),('b',C.c_long),('d',C.c_long),('f',W.DWORD)]
def threads():
    s=k32.CreateToolhelp32Snapshot(4,0); te=TE(); te.dwSize=C.sizeof(te); out=[]
    ok=k32.Thread32First(s,C.byref(te))
    while ok:
        if te.pid==pid: out.append(te.tid)
        ok=k32.Thread32Next(s,C.byref(te))
    return out
k32.GetThreadDescription.argtypes=[C.c_void_p,C.POINTER(C.c_wchar_p)]
def ttimes(h):
    a=C.c_uint64();b=C.c_uint64();c=C.c_uint64();d=C.c_uint64()
    k32.GetThreadTimes(C.c_void_p(h),C.byref(a),C.byref(b),C.byref(c),C.byref(d)); return (c.value+d.value)/1e4
hs={}
for t in threads():
    h=k32.OpenThread(0x0800|0x0040,False,t)
    p=C.c_wchar_p(); k32.GetThreadDescription(C.c_void_p(h),C.byref(p)); hs[t]=(h,p.value or str(t))
t0={t:ttimes(h) for t,(h,n) in hs.items()}
last=r32(0x845DE0D4); flips=0; gaps=[]; tp=time.perf_counter(); start=tp
vb0=r32(0x845DDE9C)
while time.perf_counter()-start<secs:
    v=r32(0x845DE0D4)
    if v!=last:
        now=time.perf_counter(); flips+=1; gaps.append((now-tp)*1000); tp=now; last=v
    time.sleep(0.0005)
el=time.perf_counter()-start; vb=r32(0x845DDE9C)-vb0
print('flips/s %.2f  vblank/s %.2f  gap ms min %.1f avg %.1f max %.1f'%(flips/el, vb/el, min(gaps[1:] or [0]), sum(gaps[1:])/max(1,len(gaps)-1), max(gaps[1:] or [0])))
agg=collections.Counter()
for t,(h,n) in hs.items(): agg[n.split(' (')[0]]+=ttimes(h)-t0[t]
fr=max(flips,1)
for n,ms in agg.most_common(14): print('  %-28s cpu %5.1f%%  %.2f ms/flip'%(n,100*ms/1000/el,ms/fr))
