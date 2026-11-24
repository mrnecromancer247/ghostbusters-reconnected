import struct,sys,zlib
from Cryptodome.Cipher import AES
from Cryptodome.Util import Counter
src,dst=sys.argv[1],sys.argv[2]
d=open(src,'rb').read()
import json
erk=riv=None
KLIC_FREE=bytes.fromhex('72F990788F9CFF745725F08E4C128387'); NP_KLIC_KEY=bytes.fromhex('F2FBCA7A75B04EDC1390638CCDFDD1EE')
magic,hver,flags,stype,meta,hsize,esize=struct.unpack('>IIHHIQQ',d[:0x20])
assert magic==0x53434500
(exv,pid,eh,ph,sh,seg,ver,sup,supsz,_)=struct.unpack('>10Q',d[0x20:0x70])
ptype=struct.unpack('>I',d[pid+12:pid+16])[0]; print('flags',flags,'ptype',ptype,'hsize',hex(hsize))
# supplemental: find NPD
o=sup; npd=None
while o<sup+supsz:
    t,sz,nxt=struct.unpack('>IIQ',d[o:o+16])
    if t==3: npd=d[o+16:o+16+0x80]
    o+=sz
if npd: print('NPD',npd[:4],'license',struct.unpack('>I',npd[8:12])[0],npd[16:16+0x30].rstrip(b'\0'))
mi=bytearray(d[meta+0x20:meta+0x20+0x40])
if npd:
    lic=struct.unpack('>I',npd[8:12])[0]; assert lic==3,lic
    k=AES.new(NP_KLIC_KEY,AES.MODE_ECB).decrypt(KLIC_FREE)
    mi=bytearray(AES.new(k,AES.MODE_CBC,iv=b'\0'*16).decrypt(bytes(mi)))
cands=[r for r in json.load(open('/home/claude/ps3/appkeys.json')) if int(r[2],16)==flags] if ptype==4 else [r for r in json.load(open('/home/claude/ps3/npdrmall.json')) if int(r[2],16)==flags]
sel=None
for r in cands:
    y=bytearray(AES.new(bytes.fromhex(r[4]),AES.MODE_CBC,iv=bytes.fromhex(r[5])).decrypt(bytes(mi)))
    if y[0x10]==0 and y[0x30]==0: sel=y; print('key',r[0],r[2]); break
assert sel is not None,'no key'
mi=sel
key,kp,iv,ip=mi[:16],mi[16:32],mi[32:48],mi[48:64]
print('pad ok',kp[0]==0 and ip[0]==0)
mh_off=meta+0x20+0x40
mh=d[mh_off:hsize]
ctr=Counter.new(128,initial_value=int.from_bytes(iv,'big'))
mh=AES.new(bytes(key),AES.MODE_CTR,counter=ctr).decrypt(mh)
siglen,u1,scount,kcount,optsz,u2,u3=struct.unpack('>QIIIIII',mh[:0x20])
print('sections',scount,'keys',kcount)
secs=[struct.unpack('>QQIIIIIIII',mh[0x20+i*0x30:0x20+i*0x30+0x30]) for i in range(scount)]
ko=0x20+scount*0x30; keys=[mh[ko+i*16:ko+i*16+16] for i in range(kcount)]
# elf
ehdr=d[eh:eh+0x40]
e_phoff=struct.unpack('>Q',ehdr[0x20:0x28])[0]; e_shoff=struct.unpack('>Q',ehdr[0x28:0x30])[0]
e_phnum=struct.unpack('>H',ehdr[0x38:0x3a])[0]; e_shnum=struct.unpack('>H',ehdr[0x3c:0x3e])[0]
phs=[struct.unpack('>IIQQQQQQ',d[ph+i*0x38:ph+i*0x38+0x38]) for i in range(e_phnum)]
end=max(p[2]+p[5] for p in phs)
out=bytearray(max(end,e_shoff+e_shnum*0x40))
out[:0x40]=ehdr; out[e_phoff:e_phoff+e_phnum*0x38]=d[ph:ph+e_phnum*0x38]
if e_shnum: out[e_shoff:e_shoff+e_shnum*0x40]=d[sh:sh+e_shnum*0x40]
for (doff,dsz,typ,pidx,hashed,sidx,enc,kidx,iidx,comp) in secs:
    if typ!=2: continue
    buf=d[doff:doff+dsz]
    if enc==3:
        c=Counter.new(128,initial_value=int.from_bytes(keys[iidx],'big'))
        buf=AES.new(bytes(keys[kidx]),AES.MODE_CTR,counter=c).decrypt(buf)
    if comp==2: buf=zlib.decompress(buf)
    p=phs[pidx]; out[p[2]:p[2]+len(buf)]=buf
open(dst,'wb').write(out); print('wrote',len(out),out[:4])
