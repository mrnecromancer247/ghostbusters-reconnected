# annotated call listing: calls, bctrl, loops, zone names (lis+addi), strings
import pickle,sys,os,re,struct
here=os.path.dirname(os.path.abspath(__file__))
fn,calls,callers=pickle.load(open(here+'/cg.pkl','rb'))
zones=pickle.load(open(here+'/zones.pkl','rb'))
zaddr={}
for i,l in zones.items():
    for a,n in l: zaddr[a]=n
img=open('D:/DEV/GB360_MP_recompilation_ReXGlue/data/mp_v2.img','rb').read()
def cs(a):
    o=a-0x82000000
    if not 0<=o<len(img): return None
    e=img.find(b'\0',o); s=img[o:e]
    return s.decode('latin1') if 3<=len(s)<80 and all(32<=c<127 for c in s) else None
G='D:/DEV/GB360_MP_recompilation_ReXGlue/work/gbmp/generated/default/'
for n in sys.argv[1:]:
    f,s,e=fn[n]; L=open(G+f,encoding='utf-8',errors='replace').read().split('\n')[s-1:e]
    print('=====',n,'callers',callers.get(n,[])[:8])
    hi={}
    for l in L:
        t=l.strip()
        if t.startswith('loc_'): print(' ',t); continue
        if not t.startswith('// '): continue
        t=t[3:]
        m=re.match(r'lis r(\d+),(-?\d+)',t)
        if m: hi[m.group(1)]=(int(m.group(2))&0xffff)<<16; continue
        m=re.match(r'addi r(\d+),r(\d+),(-?\d+)',t)
        if m and m.group(2) in hi:
            a=(hi[m.group(2)]+int(m.group(3)))&0xffffffff
            if a in zaddr: print('   ZONE',zaddr[a])
            elif cs(a): print('   STR',repr(cs(a)))
            continue
        m=re.match(r'(lwz|lfs|lbz|stw|stfs|stb) r?f?(\d+),(-?\d+)\(r(\d+)\)',t)
        if m and m.group(4) in hi and m.group(4)!='1':
            a=(hi[m.group(4)]+int(m.group(3)))&0xffffffff
            print('   %s %s [%08X]'%(m.group(1),m.group(2),a)); continue
        if t.startswith(('bl ','bctrl','b ','beq','bne','blt','bgt','ble','bge')): print('  ',t)
