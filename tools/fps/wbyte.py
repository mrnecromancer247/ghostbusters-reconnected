import sys,os,ctypes as C; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from gmem import MB
k32=C.WinDLL('kernel32'); k32.OpenProcess.restype=C.c_void_p
h=k32.OpenProcess(0x1F0FFF,False,int(sys.argv[1]))
b=bytes([int(sys.argv[3])]); ok=k32.WriteProcessMemory(C.c_void_p(h),C.c_void_p(MB+int(sys.argv[2],16)),b,1,None); print('write',ok)
