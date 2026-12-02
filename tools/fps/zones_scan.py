"""Scan a running GBReconnected.exe for the title's profiler zone objects {name*, id, next*} in guest
.data/.bss (0x83000000..0x84800000) and write zones.pkl (id -> [(addr, name)]) + zones_all.txt.
usage: python -I zones_scan.py <pid>"""
import sys,os,struct,pickle
here=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,here)
from gmem import *
def rd(a,n):
    b=C.create_string_buffer(n); m=C.c_size_t(); ok=k32.ReadProcessMemory(C.c_void_p(h),C.c_void_p(MB+a),b,n,C.byref(m)); return b.raw[:m.value] if ok else None
img=open('D:/DEV/GB360_MP_recompilation_ReXGlue/data/mp_v2.img','rb').read()
def cs(a):
    o=a-0x82000000
    if not 0<=o<len(img): return None
    e=img.find(b'\0',o); s=img[o:e]
    return s.decode('latin1') if 3<=len(s)<100 and all(32<=c<127 for c in s) else None
zones={}
for seg in range(0x83000000,0x84800000,0x100000):
    d=rd(seg,0x100000)
    if not d: continue
    for off in range(0,len(d)-12,4):
        n,i,nx=struct.unpack_from('>III',d,off)
        if 0x82000000<=n<0x82B00000 and i<0x1000 and (nx==0 or 0x83000000<=nx<0x84800000):
            s=cs(n)
            if s and '_' in s: zones.setdefault(i,[]).append((seg+off,s))
pickle.dump(zones,open(here+'/zones.pkl','wb'))
with open(here+'/zones_all.txt','w') as f:
    for i in sorted(zones): f.write('%x %s\n'%(i,' | '.join('%x:%s'%z for z in zones[i])))
print(len(zones),'zones')
