import struct,sys,hashlib,os
P=sys.argv[1]; out=sys.argv[2]; os.makedirs(out,exist_ok=True)
d=open(P,'rb').read(); first=0xB000
def b2p(b): return b+(b//170)+1+(1 if b>=170 else 0)+(b//0x70E4 if b>=0x70E4 else 0)
def blk(b): o=first+b2p(b)*0x1000; return d[o:o+0x1000]
def nextb(b):
    g=b//170; tp=g*171+(1 if g>=1 else 0) if g>=1 else 0
    # table page for group g: 0 for g0; else g*171+1
    tp=0 if g==0 else g*171+1
    e=d[first+tp*0x1000+(b%170)*24:][:24]
    return int.from_bytes(e[0x15:0x18],'big')
ftb=struct.unpack('<H',d[0x379+3:0x379+5])[0]; fts=int.from_bytes(d[0x379+5:0x379+8],'little')
print('file table blocks',ftb,'start',fts)
ents=[]
b=fts
for i in range(ftb):
    pg=blk(b)
    for j in range(64):
        e=pg[j*0x40:(j+1)*0x40]
        if e[0]==0: continue
        name=e[:0x28].split(b'\0')[0].decode(); fl=e[0x28]
        alloc=int.from_bytes(e[0x29:0x2c],'little'); st=int.from_bytes(e[0x2f:0x32],'little'); sz=struct.unpack('>I',e[0x34:0x38])[0]
        ents.append((name,fl,alloc,st,sz))
    b=b+1  # file table is consecutive
for n,fl,al,st,sz in ents: print(n,hex(fl),al,st,sz)
for n,fl,al,st,sz in ents:
    if fl&0x80: continue
    buf=b''; b=st; need=(sz+0xFFF)//0x1000
    for i in range(need):
        buf+=blk(b)
        if fl&0x40: b+=1
        else: b=nextb(b)
    open(os.path.join(out,n),'wb').write(buf[:sz]); print('wrote',n,sz)
