import ctypes as C, struct, sys, time
k32=C.WinDLL('kernel32'); k32.OpenProcess.restype=C.c_void_p
pid=int(sys.argv[1]); h=k32.OpenProcess(0x10|0x400,False,pid)
def _find_base():
    # the guest image starts with 'MZ' at 0x82000000; the host base differs between runs
    for mb in range(0x100000000, 0x1000000000, 0x100000000):
        b=C.create_string_buffer(2); n=C.c_size_t()
        if k32.ReadProcessMemory(C.c_void_p(h),C.c_void_p(mb+0x82000000),b,2,C.byref(n)): return mb
    return 0x100000000
MB=_find_base()
def r32(a):
    b=C.create_string_buffer(4); n=C.c_size_t()
    if not k32.ReadProcessMemory(C.c_void_p(h),C.c_void_p(MB+a),b,4,C.byref(n)): return None
    return struct.unpack('>I',b.raw)[0]
def rf(a):
    v=r32(a); return None if v is None else struct.unpack('>f',struct.pack('>I',v))[0]
if __name__=='__main__':
    for a in sys.argv[2:]:
        a=int(a,16); print(hex(a), r32(a))
