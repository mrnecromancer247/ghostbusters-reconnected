import struct,sys,os
from Cryptodome.Cipher import AES
from Cryptodome.Util import Counter
P=sys.argv[1]; out=sys.argv[2]
f=open(P,'rb'); h=f.read(0x200)
off=struct.unpack('>Q',h[0x20:0x28])[0]; esz=struct.unpack('>Q',h[0x28:0x30])[0]; iv=h[0x70:0x80]
n=struct.unpack('>I',h[0x14:0x18])[0]
key=bytes.fromhex('2E7B71D7C9C9A14EA3221F188828B8F8')
def mk(): return AES.new(key,AES.MODE_CTR,counter=Counter.new(128,initial_value=int.from_bytes(iv,'big')))
f.seek(off); c=mk(); d=c.decrypt(f.read(esz))
ents=[]
for i in range(n):
    no,ns,fo,fs,fl=struct.unpack('>IIQQI',d[i*0x20:i*0x20+0x1c]); ents.append((d[no:no+ns].decode('latin1'),fo,fs,fl))
for e in ents: print(e[0],hex(e[1]),e[2],hex(e[3]))
if len(sys.argv)>3:
    for nme,fo,fs,fl in ents:
        t=fl&0xff
        p=os.path.join(out,nme)
        if t in (4,0x12) : os.makedirs(p,exist_ok=True)
        else:
            os.makedirs(os.path.dirname(p),exist_ok=True); open(p,'wb').write(d[fo:fo+fs])
