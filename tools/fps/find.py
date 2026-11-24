import pickle,re,sys,bisect,os
img=open('D:/DEV/GB360_MP_recompilation_ReXGlue/data/mp_v2.img','rb').read()
xr,funcs=pickle.load(open(''+os.path.dirname(os.path.abspath(__file__))+'/idx.pkl','rb'))
fa=[f[0] for f in funcs]
B=0x82000000
def func_of(pc):
    i=bisect.bisect_right(fa,pc)-1
    return fa[i] if i>=0 and pc<fa[i]+funcs[i][1]+4 else None
def strs(pat,flags=0,maxn=200):
    out=[]
    for m in re.finditer(pat.encode() if isinstance(pat,str) else pat,img,flags):
        s=m.start()
        # extend to full C-string
        a=s
        while a>0 and 32<=img[a-1]<127: a-=1
        e=s
        while e<len(img) and 32<=img[e]<127: e+=1
        out.append((a,img[a:e].decode()))
    seen=set();res=[]
    for a,t in out:
        if a in seen: continue
        seen.add(a); res.append((a,t))
    return res[:maxn]
def refs(addr):
    return xr.get(B+addr,[])
if __name__=='__main__':
    pat=sys.argv[1]
    for a,t in strs(pat,re.I if len(sys.argv)>2 else 0):
        r=refs(a)
        print(hex(B+a),len(r),[hex(func_of(x) or 0) for x in r[:3]],t[:90])
