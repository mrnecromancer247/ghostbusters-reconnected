"""Small x86 reader for the 2009 PC ghost_w32.exe (refs/pc2009, unpacked; single player; read only):
for each function address given (hex VA), the strings it references and the calls it makes, with the
strings of the callees. Run with tools/pc/.venv python.
usage: pc32.py <va> [<va> ...]       e.g. pc32.py 58C510 5887D0
"""
import pefile,capstone,re,sys
EXE=r'D:/DEV/GB360_MP_recompilation_ReXGlue/refs/pc2009/ghost_w32.exe.unpacked.exe'
pe=pefile.PE(EXE,fast_load=False); img=pe.get_memory_mapped_image(); base=pe.OPTIONAL_HEADER.ImageBase
md=capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
def s(va):
    r=va-base
    if 0<r<len(img) and 32<=img[r]<127:
        e=img.find(b'\0',r); t=img[r:e]
        if len(t)>=4 and all(32<=c<127 for c in t): return t.decode()[:45]
    return None
def body(fva, limit=0x3000):
    out=[]
    for ins in md.disasm(img[fva-base:fva-base+limit], fva):
        out.append(ins)
        if ins.mnemonic=='ret' : break
    return out
def strings(fva, depth=0):
    res=[]
    for ins in body(fva):
        for x in re.findall(r'0x[0-9a-f]{6,8}', ins.op_str):
            t=s(int(x,16))
            if t: res.append(t)
    return res
def calls(fva):
    return [ (ins.address, ins.op_str) for ins in body(fva) if ins.mnemonic=='call']
for f in sys.argv[1:]:
    fva=int(f,16)
    print('=== %X strings: %s'%(fva, strings(fva)[:8]))
    for a,t in calls(fva)[:40]:
        h=''
        if t.startswith('0x'):
            st=strings(int(t,16))
            h=' | '.join(st[:3])
        print('   %X call %s  %s'%(a,t,h))
