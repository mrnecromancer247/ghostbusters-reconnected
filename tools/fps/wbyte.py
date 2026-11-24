import sys,ctypes as C
k32=C.WinDLL('kernel32'); k32.OpenProcess.restype=C.c_void_p
h=k32.OpenProcess(0x1F0FFF,False,int(sys.argv[1]))
b=bytes([int(sys.argv[3])]); ok=k32.WriteProcessMemory(C.c_void_p(h),C.c_void_p(0x100000000+int(sys.argv[2],16)),b,1,None); print('write',ok)
