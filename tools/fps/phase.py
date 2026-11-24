import sys,os,pickle,collections
here=os.path.dirname(os.path.abspath(__file__))
zones=pickle.load(open(here+'/zones.pkl','rb')); zn={i:l[0][1] for i,l in zones.items()}
inv={v:k for k,v in zn.items()}
SIM=inv['CGame_simulate']; LOOP=inv['CGame_loop']
res=collections.defaultdict(collections.Counter)
for f in sys.argv[1:]:
    ev=pickle.load(open(f,'rb'))
    E=sorted(((((q&0xffffffff)<<32)|(q>>32)),(w>>24,(w>>16)&0xff),w&0xffff) for q,w in ev)
    st=collections.defaultdict(list)
    for t,th,z in E:
        zid=z&0x3fff; s=st[th]
        if z&0x8000:
            ids=[x for x in s]
            if th!=(0,1): ph='worker'
            elif SIM in ids: ph='sim'
            elif LOOP in ids: ph='render/flip'
            else: ph='outside-loop'
            res[zid][ph]+=1; s.append(zid)
        elif z&0x4000:
            if zid in s:
                j=len(s)-1-s[::-1].index(zid); del s[j:]
for zid in sorted(res,key=lambda z:zn.get(z,'')):
    c=res[zid]
    print('%-60s %s'%(zn.get(zid,hex(zid)),' '.join('%s=%d'%kv for kv in c.items())))
