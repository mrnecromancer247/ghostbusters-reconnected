"""Capture the title's own profiler (zone begin/end events) for N seconds and summarize.
usage: python -I prof.py <pid> <seconds> <out_prefix>"""
import sys,os,struct,time,pickle,collections
here=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,here)
from gmem import *
k32.WriteProcessMemory.argtypes=[C.c_void_p,C.c_void_p,C.c_void_p,C.c_size_t,C.c_void_p]
h2=k32.OpenProcess(0x1F0FFF,False,int(sys.argv[1]))
def w32(a,v):
    b=struct.pack('>I',v); k32.WriteProcessMemory(C.c_void_p(h2),C.c_void_p(MB+a),b,4,None)
def rd(a,n):
    b=C.create_string_buffer(n); m=C.c_size_t(); k32.ReadProcessMemory(C.c_void_p(h2),C.c_void_p(MB+a),b,n,C.byref(m)); return b.raw[:m.value]
FLAG=0x843494D4; CNT=0x83A218C8; BUF=0x83A218D0
secs=float(sys.argv[2]); out=sys.argv[3]
zones=pickle.load(open(here+'/zones.pkl','rb'))
zn={i:l[0][1] for i,l in zones.items()}
w32(FLAG,0); time.sleep(0.05); w32(CNT,0); w32(FLAG,1)
t0=time.perf_counter(); time.sleep(secs); w32(FLAG,0); el=time.perf_counter()-t0
time.sleep(0.05)
n=min(r32(CNT),800000)
raw=rd(BUF,n*12)
ev=[struct.unpack_from('>QI',raw,12*i) for i in range(n)]
pickle.dump(ev,open(out+'.pkl','wb'))
ts=[e[0] for e in ev]
print('events',n,'span ticks',ts[-1]-ts[0] if n else 0,'wall s',el)
