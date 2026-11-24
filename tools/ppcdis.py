import sys,struct,re,bisect,pickle
sys.path.insert(0,'/home/claude/xex2')
from capstone import *
img=open('/home/claude/xex2/mp_v2.img','rb').read()
B=0x82000000
xr,funcs=pickle.load(open('/home/claude/xex2/idx.pkl','rb'))
fa=[f[0] for f in funcs]
md=Cs(CS_ARCH_PPC,CS_MODE_32|CS_MODE_BIG_ENDIAN); md.detail=False
def cstr(a):
    o=a-B
    if not(0<=o<len(img)): return None
    e=o
    while e<len(img) and 32<=img[e]<127 and e-o<90: e+=1
    return img[o:e].decode() if e-o>=4 and img[e:e+1]==b'\0' else None
def funcend(a):
    i=bisect.bisect_left(fa,a)
    if i<len(fa) and fa[i]==a: return a+funcs[i][1]
    return a+0x200
def dis(a,n=None):
    end=a+n if n else funcend(a)
    lis={}
    out=[]
    for ins in md.disasm(img[a-B:end-B],a):
        t=f'{ins.address:08x}  {ins.mnemonic:8s} {ins.op_str}'
        w=struct.unpack('>I',img[ins.address-B:ins.address-B+4])[0]
        op=w>>26; rd=(w>>21)&31; ra=(w>>16)&31; imm=w&0xffff
        if op==15 and ra==0: lis[rd]=imm<<16
        elif op==14 and ra in lis:
            si=imm-0x10000 if imm&0x8000 else imm
            v=(lis[ra]+si)&0xffffffff; s=cstr(v)
            t+=f'   ; {v:08x}'+(f' "{s}"' if s else '')
        elif ins.mnemonic=='bl':
            tgt=int(ins.op_str.replace('0x',''),16) if ins.op_str.startswith('0x') else None
            if tgt: t+=f'   ; fn'
        out.append(t)
    return out
if __name__=='__main__':
    a=int(sys.argv[1],16); n=int(sys.argv[2],16) if len(sys.argv)>2 else None
    print('\n'.join(dis(a,n)))
