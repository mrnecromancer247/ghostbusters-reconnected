import sys,struct,bisect
sys.path.insert(0,'/home/claude/work')
import lzx
class PodLzx:
    def __init__(s,path):
        s.d=open(path,'rb').read(); n=len(s.d)
        s.N=-(-n//0x20000)
        s.sizes=[struct.unpack('>I',s.d[16+4*i:20+4*i])[0] for i in range(s.N)]
        s.start=[0]
        for z in s.sizes: s.start.append(s.start[-1]+z)
        s.total=s.start[-1]; s.cache={}
    def block(s,i):
        if i not in s.cache:
            base=0x20000*i if i else 16+4*s.N
            s.cache[i]=lzx.decode(s.d,base+2,17,s.sizes[i],intel=True)
            if len(s.cache)>8: s.cache.pop(next(iter(s.cache)))
        return s.cache[i]
    def read(s,off,size):
        out=bytearray()
        while size>0:
            i=bisect.bisect_right(s.start,off)-1
            b=s.block(i); o=off-s.start[i]; k=min(size,len(b)-o)
            out+=b[o:o+k]; off+=k; size-=k
        return bytes(out)
    def index(s):
        nf=struct.unpack('<I',s.read(0x58,4))[0]; it=struct.unpack('<I',s.read(0x108,4))[0]
        tab=s.read(it,nf*0x1c); st=it+nf*0x1c
        names=s.read(st,s.total-st)
        ents=[]
        for i in range(nf):
            no,size,off,zs,flag,u1,u2=struct.unpack('<7I',tab[i*0x1c:i*0x1c+0x1c])
            e=names.find(b'\0',no); ents.append((names[no:e].decode('latin1'),size,off,zs,flag))
        return ents


class PodRaw:
    """A POD already unpacked by tools/nr/podx (podx unpack <in.PODLZX> <out.pod>): same index()."""
    def __init__(s, path):
        import mmap
        s.f = open(path, 'rb')
        s.d = mmap.mmap(s.f.fileno(), 0, access=mmap.ACCESS_READ)
        s.total = len(s.d); s.cache = {}
    def read(s, off, size):
        return bytes(s.d[off:off + size])
    index = PodLzx.index
