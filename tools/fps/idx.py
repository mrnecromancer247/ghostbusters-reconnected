import struct,pickle,sys,re,os
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import pe
img=open('D:/DEV/GB360_MP_recompilation_ReXGlue/data/mp_v2.img','rb').read()
base,secs=pe.parse(img)
B=base
def S(n): return [s for s in secs if s[0]==n][0]
text=S('.text'); tva=text[1]; tsz=text[2]
code=img[tva:tva+tsz]
words=struct.unpack('>%dI'%(len(code)//4),code[:len(code)//4*4])
# xrefs via lis+addi/ori
xr={}
last={}  # reg -> (hi, idx)
for i,w in enumerate(words):
    op=w>>26
    rd=(w>>21)&31; ra=(w>>16)&31; imm=w&0xffff
    if op==15 and ra==0:   # lis
        last[rd]=(imm<<16,i)
    elif op==14 and ra in last and i-last[ra][1]<24:   # addi
        si=imm-0x10000 if imm&0x8000 else imm
        a=(last[ra][0]+si)&0xffffffff
        xr.setdefault(a,[]).append(B+tva+4*i)
        if rd!=ra: pass
    elif op==24 and ra in last and i-last[ra][1]<24:   # ori (rs=rd field, ra target)
        pass
    if op==14 and ra==0: pass
# note: ori form: rS=bits21-25, rA=bits16-20 dest
for i,w in enumerate(words):
    op=w>>26
    if op==24:
        rs=(w>>21)&31; ra=(w>>16)&31; imm=w&0xffff
        if rs in last and i-last[rs][1]<24:
            xr.setdefault((last[rs][0]|imm)&0xffffffff,[]).append(B+tva+4*i)
# functions from pdata
pd=S('.pdata'); p0=pd[1]; psz=pd[2]
funcs=[]
for off in range(p0,p0+psz,8):
    a,f=struct.unpack('>II',img[off:off+8])
    if a==0: continue
    ln=((f>>8)&0x3fffff)*4
    funcs.append((a,ln))
funcs.sort()
pickle.dump((xr,funcs),open(''+os.path.dirname(os.path.abspath(__file__))+'/idx.pkl','wb'))
print(len(xr),len(funcs),hex(funcs[0][0]),hex(funcs[-1][0]))
