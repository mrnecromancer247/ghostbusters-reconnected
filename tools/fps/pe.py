import struct,re
def parse(img):
    e=struct.unpack('<I',img[0x3c:0x40])[0]
    assert img[e:e+4]==b'PE\0\0'
    nsec=struct.unpack('<H',img[e+6:e+8])[0]; opt=struct.unpack('<H',img[e+20:e+22])[0]
    base=struct.unpack('<I',img[e+24+28:e+24+32])[0]
    so=e+24+opt; secs=[]
    for i in range(nsec):
        n,vs,va,rs,ro=struct.unpack('<8sIIII',img[so+40*i:so+40*i+24])
        ch=struct.unpack('<I',img[so+40*i+36:so+40*i+40])[0]
        secs.append((n.rstrip(b'\0').decode(),va,vs,ro,rs,ch))
    return base,secs
