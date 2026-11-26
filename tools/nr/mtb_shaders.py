#!/usr/bin/env python3
"""Census of the Xbox 360 shader containers in the game's files.

usage: mtb_shaders.py <out.json> <file or dir>... [--image <xex image> --image-base 0x82000000]

Scans every file (the .mtb materials from mtb_extract.py, and the XEX image) for
shader containers (first word 0x102A11xx: bit 0 vertex, bit 4 set on the
memory-export shaders seen so far, as NG2's extract_shaders.py), checks each
one the way XenosRecomp reads it, and reports:
- containers by file, unique microcode (by hash) by kind;
- the ones that do not parse, with the reason;
- memory export: a control-flow `alloc` of the memory kind in the microcode
  (Xenos alloc type 3), separately for vertex and pixel shaders.

Container layout (XenosRecomp shader.h, matching sub_828F8BC8 in our D3D):
  +0 flags (magic | kind), +4 virtualSize (header part), +8 physicalSize
  (microcode part, right after the header), +16 constant table offset, +20
  definition table offset, +24 shader offset (Shader: +0 physicalOffset, +4 size).
"""
import hashlib
import json
import os
import struct
import sys


def u32(b, o):
    return struct.unpack_from('>I', b, o)[0]


CF_ALLOC = 12
EXEC_OPS = {1, 2, 3, 4, 5, 6, 13, 14}


def control_flow(code):
    """The control-flow program at the start of the microcode: (alloc types, exec count, error)."""
    allocs, execs = [], 0
    n = len(code) // 12
    limit = n  # in 3-dword units; the first exec's address bounds the CF part
    i = 0
    while i < limit and i < n:
        d0, d1, d2 = struct.unpack_from('>III', code, i * 12)
        for cf in (d0 | (d1 & 0xFFFF) << 32, (d1 >> 16) | d2 << 16):
            op = (cf >> 44) & 0xF
            if op in EXEC_OPS:
                execs += 1
                addr = cf & 0xFFF
                if addr:
                    limit = min(limit, addr)
            elif op == CF_ALLOC:
                allocs.append((cf >> 41) & 3)
        i += 1
    return allocs, execs


def check(blob, off):
    """(kind, container bytes, microcode, error or None)."""
    flags = u32(blob, off)
    kind = 'vs' if flags & 1 else 'ps'
    if off + 36 > len(blob):
        return kind, None, None, 'header past end of file'
    vsize, psize = u32(blob, off + 4), u32(blob, off + 8)
    ctab, dtab, soff = u32(blob, off + 16), u32(blob, off + 20), u32(blob, off + 24)
    if vsize < 36 or vsize > 0x100000 or psize > 0x100000:
        return kind, None, None, f'implausible sizes virtual={vsize} physical={psize}'
    if off + vsize + psize > len(blob):
        return kind, None, None, f'container ({vsize}+{psize}) runs past end of file'
    if psize == 0:
        return kind, None, None, 'no microcode (physicalSize 0)'
    for name, o in (('constant table', ctab), ('definition table', dtab), ('shader', soff)):
        if o and not (36 <= o < vsize):
            return kind, None, None, f'{name} offset {o:#x} outside header {vsize:#x}'
    if not soff:
        return kind, None, None, 'no shader record'
    if soff + 24 > vsize:
        return kind, None, None, 'shader record past header'
    poff, size = u32(blob, off + soff), u32(blob, off + soff + 4)
    if poff + size > psize or size == 0:
        return kind, None, None, f'microcode {poff:#x}+{size:#x} outside physical part {psize:#x}'
    if size % 12:
        return kind, None, None, f'microcode size {size} not a multiple of 12'
    data = blob[off:off + vsize + psize]
    code = blob[off + vsize + poff: off + vsize + poff + size]
    return kind, data, code, None


def scan(path, blob, base, report):
    i = 0
    found = 0
    while True:
        i = blob.find(b'\x10\x2A\x11', i)
        if i < 0:
            break
        if i % 4 == 0 and i + 4 <= len(blob):
            found += 1
            kind, data, code, err = check(blob, i)
            where = f'{path}@{base + i:#x}' if base else f'{path}+{i:#x}'
            if err:
                report['failed'].append({'where': where, 'kind': kind, 'reason': err})
            else:
                h = hashlib.sha1(code).hexdigest()[:16]
                allocs, execs = control_flow(code)
                entry = report['unique'].setdefault(h, {'kind': kind, 'size': len(code), 'exports': 3 in allocs,
                                                        'flags': f'{u32(blob, i):08X}', 'files': []})
                entry['files'].append(where)
                if report.get('dump'):
                    # every distinct container (one microcode can come with different headers)
                    ch = hashlib.sha1(data).hexdigest()[:16]
                    if ch not in report.setdefault('dumped', set()):
                        report['dumped'].add(ch)
                        with open(os.path.join(report['dump'], f'{ch}.{kind}'), 'wb') as f:
                            f.write(data)
                report['containers'] += 1
            i += 4
        else:
            i += 1
    report['per_file'][path] = found


def main():
    args = sys.argv[1:]
    out = args.pop(0)
    image, image_base = None, 0x82000000
    if '--image' in args:
        k = args.index('--image')
        image = args[k + 1]
        del args[k:k + 2]
    if '--image-base' in args:
        k = args.index('--image-base')
        image_base = int(args[k + 1], 16)
        del args[k:k + 2]
    report = {'containers': 0, 'unique': {}, 'failed': [], 'per_file': {}}
    files = []
    for a in args:
        if os.path.isdir(a):
            for root, _, names in os.walk(a):
                files += [os.path.join(root, n) for n in names]
        else:
            files.append(a)
    for f in sorted(files):
        scan(os.path.relpath(f, os.path.commonpath(args) if len(args) > 1 else args[0]), open(f, 'rb').read(), 0,
             report)
    if image:
        scan('xex', open(image, 'rb').read(), image_base, report)
    u = report['unique']
    summary = {
        'containers parsed': report['containers'],
        'failed': len(report['failed']),
        'unique vs': sum(1 for e in u.values() if e['kind'] == 'vs'),
        'unique ps': sum(1 for e in u.values() if e['kind'] == 'ps'),
        'memexport vs': sum(1 for e in u.values() if e['kind'] == 'vs' and e['exports']),
        'memexport ps': sum(1 for e in u.values() if e['kind'] == 'ps' and e['exports']),
        'failure reasons': {},
    }
    for f in report['failed']:
        r = f['reason'].split(' ')[0:3]
        key = ' '.join(r)
        summary['failure reasons'][key] = summary['failure reasons'].get(key, 0) + 1
    report['summary'] = summary
    json.dump(report, open(out, 'w'), indent=1)
    print(json.dumps(summary, indent=1))


if __name__ == '__main__':
    main()
