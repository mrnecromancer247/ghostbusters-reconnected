#!/usr/bin/env python3
"""Small x64 reader for the PC Remastered ghost.exe (reference for the Xbox engine; read only).

usage (tools/pc/.venv python):
  pcx.py str <text>            addresses of a string and the code that references it (RIP-relative)
  pcx.py dis <rva> [count]     disassemble from an RVA (hex)
  pcx.py func <rva>            the function containing an RVA (from .pdata) and its disassembly
  pcx.py xref <rva>            code that references an RVA (RIP-relative operands, calls, jumps)
  pcx.py rtti <class>          the vtable(s) of a class by its RTTI name and their first entries

Addresses are RVAs (offsets from the image base), as gbforge's log prints them (ghost+0x...).
"""
import bisect
import struct
import sys

import capstone
import pefile

EXE = r'D:/SteamLibrary/steamapps/common/Ghostbusters The Video Game Remastered/ghost.exe'
pe = pefile.PE(EXE, fast_load=False)
image = pe.get_memory_mapped_image()
base = pe.OPTIONAL_HEADER.ImageBase
text = next(s for s in pe.sections if s.Name.startswith(b'.text'))
t0, t1 = text.VirtualAddress, text.VirtualAddress + text.Misc_VirtualSize
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
md.detail = False

funcs = []
if hasattr(pe, 'DIRECTORY_ENTRY_EXCEPTION'):
    funcs = sorted((e.struct.BeginAddress, e.struct.EndAddress) for e in pe.DIRECTORY_ENTRY_EXCEPTION)
starts = [f[0] for f in funcs]


def func_of(rva):
    i = bisect.bisect_right(starts, rva) - 1
    return funcs[i] if i >= 0 and funcs[i][0] <= rva < funcs[i][1] else None


def dis(rva, count=60, end=None):
    out = []
    data = image[rva:(end if end else rva + count * 15)]
    for ins in md.disasm(data, base + rva):
        out.append(f'  {ins.address - base:08X}  {ins.mnemonic:8s} {ins.op_str}')
        if end is None and len(out) >= count:
            break
    return '\n'.join(out)


def xrefs(target):
    """RIP-relative disp32 references and rel32 calls/jumps to target, by a byte scan of .text."""
    hits = []
    code = image[t0:t1]
    for i in range(len(code) - 4):
        disp = struct.unpack_from('<i', code, i)[0]
        # the instruction ends after the disp32 (or after an imm8/imm32 following it: try a few)
        for tail in (0, 1, 4):
            if t0 + i + 4 + tail + disp == target:
                hits.append(t0 + i)
                break
    # confirm by disassembling the containing function around each hit
    confirmed = []
    for h in hits:
        f = func_of(h)
        start = f[0] if f else max(t0, h - 16)
        for ins in md.disasm(image[start:(f[1] if f else h + 16)], base + start):
            a = ins.address - base
            if a <= h < a + ins.size:
                # capstone prints RIP-relative operands as [rip + disp], so check the address itself
                disp = struct.unpack_from('<i', image, h)[0]
                if a + ins.size + disp == target or hex(target + base)[2:].lower() in ins.op_str.lower():
                    confirmed.append((a, f[0] if f else None, f'{ins.mnemonic} {ins.op_str}'))
                break
    return confirmed


def find_str(text):
    out = []
    needle = text.encode()
    i = 0
    while True:
        i = image.find(needle, i)
        if i < 0:
            break
        out.append(i)
        i += 1
    return out


def rtti(name):
    # TypeDescriptor name ".?AVname@@"; the COL (complete object locator) points to the TD by RVA;
    # the vtable's word before entry 0 points to the COL.
    tds = [i - 16 for i in find_str('.?AV' + name + '@@')]
    out = []
    for td in tds:
        for col in range(0, len(image) - 24, 4):
            pass
        # COLs: signature 1 (x64), then offset, cdOffset, pTypeDescriptor (RVA) at +12
        needle = struct.pack('<I', td)
        j = 0
        while True:
            j = image.find(needle, j)
            if j < 0:
                break
            col = j - 12
            if col >= 0 and struct.unpack_from('<I', image, col)[0] == 1:
                colva = struct.pack('<Q', base + col)
                k = 0
                while True:
                    k = image.find(colva, k)
                    if k < 0:
                        break
                    vt = k + 8
                    entries = [struct.unpack_from('<Q', image, vt + 8 * e)[0] - base for e in range(12)]
                    out.append((vt, entries))
                    k += 8
            j += 4
    return out


def main():
    cmd = sys.argv[1]
    if cmd == 'str':
        for a in find_str(sys.argv[2]):
            print(f'string at {a:08X}')
            for ins_rva, f, text_ in xrefs(a):
                print(f'  used at {ins_rva:08X} in function {f:08X}: {text_}' if f else f'  used at {ins_rva:08X}: {text_}')
    elif cmd == 'dis':
        print(dis(int(sys.argv[2], 16), int(sys.argv[3]) if len(sys.argv) > 3 else 60))
    elif cmd == 'func':
        f = func_of(int(sys.argv[2], 16))
        print(f'function {f[0]:08X}-{f[1]:08X}' if f else 'no function')
        if f:
            print(dis(f[0], end=f[1]))
    elif cmd == 'xref':
        for ins_rva, f, text_ in xrefs(int(sys.argv[2], 16)):
            print(f'{ins_rva:08X} in {f:08X}: {text_}' if f else f'{ins_rva:08X}: {text_}')
    elif cmd == 'rtti':
        for vt, entries in rtti(sys.argv[2]):
            print(f'vtable {vt:08X}: ' + ' '.join(f'{e:08X}' for e in entries))


if __name__ == '__main__':
    main()
