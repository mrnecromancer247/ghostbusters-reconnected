import sys,os,pickle,collections
here=os.path.dirname(os.path.abspath(__file__))
ev=pickle.load(open(sys.argv[1],'rb')); maxd=int(sys.argv[2]); thr=(0,1)
zones=pickle.load(open(here+'/zones.pkl','rb')); zn={i:l[0][1] for i,l in zones.items()}
E=[]
for q,w in ev:
    t=((q&0xffffffff)<<32)|(q>>32); E.append((t,w>>24,(w>>16)&0xff,w&0xffff))
E.sort(key=lambda e:e[0])
E=[e for e in E if (e[1],e[2])==thr]
# find frame: from 2nd CGame_loop begin to next
loopid=[k for k,v in zn.items() if v=='CGame_loop'][0]
starts=[i for i,e in enumerate(E) if e[3]==(loopid|0x8000)]
a,b=starts[2],starts[3]
t0=E[a][0]; st=[]
for t,_,_,z in E[a:b+1]:
    zid=z&0x3fff
    if z&0x8000:
        st.append((zid,t))
    elif z&0x4000:
        for j in range(len(st)-1,-1,-1):
            if st[j][0]==zid:
                d=len(st[:j])
                if d<maxd: print('%7.2f %6.2f ms %s%s'%((st[j][1]-t0)/5e4,(t-st[j][1])/5e4,'  '*d,zn.get(zid,hex(zid))))
                del st[j:]; break
