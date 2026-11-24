import sys,os,pickle,collections
here=os.path.dirname(os.path.abspath(__file__))
ev=pickle.load(open(sys.argv[1],'rb'))
zones=pickle.load(open(here+'/zones.pkl','rb')); zn={i:l[0][1] for i,l in zones.items()}
E=[]
for q,w in ev:
    lo=q>>32; hi=q&0xffffffff; t=(hi<<32)|lo
    E.append((t,w>>24,(w>>16)&0xff,w&0xffff))
E.sort(key=lambda e:e[0])
t0=E[0][0]; span=E[-1][0]-t0
FREQ=float(sys.argv[2]) if len(sys.argv)>2 else 50e6
print('events',len(E),'span',span,'=> s at %.0f Hz:'%FREQ, span/FREQ)
thr=collections.Counter((e[1],e[2]) for e in E); print('threads',thr.most_common(10))
# inclusive time per zone per thread (stack per thread)
stk=collections.defaultdict(list); tot=collections.Counter(); cnt=collections.Counter()
for t,a,b,z in E:
    k=(a,b); zid=z&0x3fff
    if z&0x8000: stk[k].append((zid,t))
    elif z&0x4000:
        # pop matching
        s=stk[k]
        for j in range(len(s)-1,-1,-1):
            if s[j][0]==zid:
                tot[(k,zid)]+=t-s[j][1]; cnt[(k,zid)]+=1; del s[j:]; break
nfl=max(1,cnt.get(next((kk for kk in cnt if zn.get(kk[1])=='rendd3d_swap'),None),1))
print('swaps',nfl)
for (k,z),v in tot.most_common(int(sys.argv[3]) if len(sys.argv)>3 else 60):
    print('%-8s %-55s n=%6d  %8.3f ms/frame'%(k,zn.get(z,hex(z)),cnt[(k,z)],v/FREQ*1000/nfl))
