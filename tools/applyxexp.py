import struct,sys,hashlib
from cryptography.hazmat.primitives.ciphers import Cipher,algorithms,modes
RETAIL=bytes([0x20,0xB1,0x85,0xA5,0x9D,0x28,0xFD,0xC3,0x40,0x58,0x3F,0xBB,0x08,0x96,0xBF,0x91])
def aes_dec(key,data):
    return Cipher(algorithms.AES(key),modes.CBC(b'\0'*16)).decryptor().update(data)
sys.path.insert(0,'/home/claude/work')
# ---- LZX with prefilled window (mspack semantics, is_delta=0)
class Bits:
    def __init__(s,d,p): s.d=d;s.p=p;s.buf=0;s.n=0
    def ensure(s,k):
        while s.n<k:
            w=(s.d[s.p]|(s.d[s.p+1]<<8)) if s.p+2<=len(s.d) else 0
            s.p+=2; s.buf=(s.buf<<16)|w; s.n+=16
    def read(s,k):
        if k==0: return 0
        s.ensure(k); v=(s.buf>>(s.n-k))&((1<<k)-1); s.n-=k; s.buf&=(1<<s.n)-1; return v
    def peek(s,k):
        s.ensure(k); return (s.buf>>(s.n-k))&((1<<k)-1)
    def align16(s): s.n-=s.n%16; s.buf&=(1<<s.n)-1
import lzx as L
def lzx_decode_ref(data,wbits,out_size,ref):
    nslots=L.window_slots(wbits); L.init_slots(nslots)
    wsz=1<<wbits
    out=bytearray(wsz-len(ref))+bytearray(ref); pl=len(out)
    b=Bits(data,0); R0=R1=R2=1
    main=[0]*(256+8*nslots); lenl=[0]*249
    if b.read(1): b.read(32)
    nextframe=32768
    def fa():
        b.align16(); b.p-=b.n//8; b.n=0; b.buf=0
    while len(out)-pl<out_size:
        bt=b.read(3); bs=b.read(24)
        if bt==2: at=L.build_table([b.read(3) for _ in range(8)])
        if bt in (1,2):
            L.read_lens(b,main,0,256); L.read_lens(b,main,256,256+8*nslots); L.read_lens(b,lenl,0,249)
            mt=L.build_table(main); lt=L.build_table(lenl); rem=bs
            while rem>0 and len(out)-pl<out_size:
                s=L.hsym(b,mt)
                if s<256:
                    out.append(s); rem-=1
                else:
                    s-=256; ml=s&7; slot=s>>3
                    if ml==7: ml+=L.hsym(b,lt)
                    ml+=2
                    if slot==0: off=R0
                    elif slot==1: off=R1; R1=R0; R0=off
                    elif slot==2: off=R2; R2=R0; R0=off
                    else:
                        e=L.EXTRA[slot]
                        v=((b.read(e-3)<<3)|L.hsym(b,at)) if (bt==2 and e>=3) else b.read(e)
                        off=L.BASE[slot]+v-2; R2=R1; R1=R0; R0=off
                    for _ in range(ml): out.append(out[-off])
                    rem-=ml
                while len(out)-pl>=nextframe:
                    fa(); nextframe+=32768
        elif bt==3:
            b.align16(); b.p-=b.n//8; b.n=0; b.buf=0
            R0,R1,R2=struct.unpack_from('<3I',data,b.p); b.p+=12
            out+=data[b.p:b.p+bs]; b.p+=bs+(bs&1)
            while len(out)-pl>=nextframe: nextframe+=32768
        else: raise ValueError('bad block %d'%bt)
    return bytes(out[pl:pl+out_size])
def apply_delta(buf,patch,off,plen,window):
    wbits=window.bit_length()-1
    end=off+plen; p=off
    while p<end:
        old,new,ul,cl=struct.unpack('>IIHH',patch[p:p+12])
        if cl==0 and ul==0 and new==0 and old==0: break
        sz=0
        if cl==0: buf[new:new+ul]=bytes(ul)
        elif cl==1: buf[new:new+ul]=bytes(buf[old:old+ul])
        else:
            sz=cl
            ref=bytes(buf[old:old+ul])
            buf[new:new+ul]=lzx_decode_ref(patch[p+12:p+12+cl],wbits,ul,ref)
        p+=12+sz
    return 0
def load_base(path):
    d=open(path,'rb').read()
    flags,pe,_,sec,n=struct.unpack('>5I',d[4:24])
    o={struct.unpack('>II',d[24+8*i:32+8*i])[0]:struct.unpack('>II',d[24+8*i:32+8*i])[1] for i in range(n)}
    ffi=o[0x3FF]; size,enc,comp=struct.unpack('>IHH',d[ffi:ffi+8])
    hdr=bytearray(d[:pe]); data=d[pe:]
    if enc==1:
        key=aes_dec(RETAIL,d[sec+0x150:sec+0x160]); data=aes_dec(key,data[:len(data)//16*16])
    if comp==1:
        nb=(size-8)//8; out=bytearray(); pos=0
        for i in range(nb):
            ds,zs=struct.unpack('>II',d[ffi+8+8*i:ffi+16+8*i]); out+=data[pos:pos+ds]; pos+=ds; out+=bytes(zs)
        img=bytearray(out)
    elif comp==0: img=bytearray(data)
    else: raise SystemExit('base comp %d'%comp)
    return hdr,img,dict(enc=enc,comp=comp,sec=sec,pe=pe,opts=o)
def apply(base_path,xexp_path):
    hdr,img,bi=load_base(base_path)
    x=open(xexp_path,'rb').read()
    flags,xpe,_,xsec,xn=struct.unpack('>5I',x[4:24])
    xo={struct.unpack('>II',x[24+8*i:32+8*i])[0]:struct.unpack('>II',x[24+8*i:32+8*i])[1] for i in range(xn)}
    pd=xo[0x5FF]
    size,tv,sv=struct.unpack('>III',x[pd:pd+12]); digest_src=x[pd+12:pd+32]; key_src=x[pd+0x20:pd+0x30]
    (tgt_hdr_size,h_src_off,h_src_sz,h_tgt_off,i_src_off,i_src_sz,i_tgt_off)=struct.unpack('>7I',x[pd+0x30:pd+0x4C])
    info_off=pd+0x4C
    ffi=xo[0x3FF]; fsz,enc,comp=struct.unpack('>IHH',x[ffi:ffi+8]); window,first_size=struct.unpack('>II',x[ffi+8:ffi+16]); first_hash=x[ffi+16:ffi+36]
    print('patch: tgt hdr',hex(tgt_hdr_size),'win',hex(window),'enc',enc,'comp',comp,'img src/tgt',hex(i_src_off),hex(i_src_sz),hex(i_tgt_off))
    sec=bi['sec']
    dig=hashlib.sha1(bytes(hdr[sec+8:sec+8+0x100])).digest()
    print('source digest match:',dig==digest_src)
    orig_key=aes_dec(RETAIL,bytes(hdr[sec+0x150:sec+0x160]))
    # header patch
    tgt=tgt_hdr_size or (h_tgt_off+h_src_sz)
    if tgt>len(hdr): hdr+=bytearray(tgt-len(hdr))
    if h_src_off: hdr[h_tgt_off:h_tgt_off+h_src_sz]=bytes(hdr[h_src_off:h_src_off+h_src_sz])
    if tgt<len(hdr): hdr[tgt:]=bytes(len(hdr)-tgt)
    ccl=struct.unpack('>H',x[info_off+10:info_off+12])[0]
    apply_delta(hdr,x,info_off,ccl+0xC,window)
    del hdr[tgt:]
    # new security info
    nsec=struct.unpack('>I',bytes(hdr[16:20]))[0]
    new_isz=struct.unpack('>I',bytes(hdr[nsec+4:nsec+8]))[0]
    new_key=aes_dec(RETAIL,bytes(hdr[nsec+0x150:nsec+0x160]))
    xsec_key=x[xsec+0x150:xsec+0x160]
    pkey=aes_dec(new_key,xsec_key)
    test=aes_dec(new_key,key_src)
    print('image key check:',test==orig_key,'new image size',hex(new_isz),'old',hex(len(img)))
    pdata=x[xpe:]
    if enc==1: pdata=aes_dec(pkey,pdata[:len(pdata)//16*16])
    # image buffer
    old_sz=len(img)
    if new_isz>len(img): img+=bytearray(new_isz-len(img))
    if i_src_off: img[i_tgt_off:i_tgt_off+i_src_sz]=bytes(img[i_src_off:i_src_off+i_src_sz])
    tsz=i_tgt_off+i_src_sz
    if tsz<old_sz: img[tsz:old_sz]=bytes(old_sz-tsz)
    cur_size,cur_hash=first_size,first_hash; p=0
    nblk=0
    while cur_size:
        h=hashlib.sha1(pdata[p:p+cur_size]).digest()
        if h!=cur_hash:
            print('BLOCK HASH MISMATCH at block',nblk,'size',cur_size,'p',hex(p),'prev dsz',hex(dsz) if nblk else '-')
            for q in range(max(0,p-0x40),min(len(pdata)-cur_size,p+0x100),4):
                if hashlib.sha1(pdata[q:q+cur_size]).digest()==cur_hash: print('  hash matches at',hex(q),'delta',q-p)
            return None
        print('block',nblk,'size',hex(cur_size),'at',hex(p))
        nsize=struct.unpack('>I',pdata[p:p+4])[0]; nhash=pdata[p+4:p+24]
        dsz=cur_size-24
        apply_delta(img,pdata,p+24,dsz,window)
        p+=24+dsz; cur_size,cur_hash=nsize,nhash; nblk+=1
    print('blocks applied',nblk)
    del img[new_isz:]
    return hdr,img
if __name__=='__main__':
    r=apply(sys.argv[1],sys.argv[2])
    if r:
        hdr,img=r; open(sys.argv[3]+'.hdr','wb').write(hdr); open(sys.argv[3],'wb').write(img); print('wrote',len(img),img[:2])
