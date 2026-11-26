#!/usr/bin/env python3
"""Shader container census straight from the POD archives (no files written).

usage: pod_shaders.py <out.json> <pod>... [--ext .mtb,.pkg,.bst] [--image <xex image>] [--dump <dir>]

<pod>: a .PODLZX archive (the slow Python LZX decoder) or a .pod unpacked by tools/nr/podx.

--dump writes each distinct container once (<container hash>.vs|ps): game data, keep it outside
the repository.

Like mtb_shaders.py, over every archived file with one of the extensions (default:
.mtb, .pkg, .bst: materials, packages of characters and objects, map sets). The
report keeps, per unique microcode, where it was found ("<pod>:<file>+offset").
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..'))
import mtb_shaders  # noqa: E402
import pzx  # noqa: E402


def main():
    args = sys.argv[1:]
    out = args.pop(0)
    exts = ('.mtb', '.pkg', '.bst')
    image = None
    if '--ext' in args:
        k = args.index('--ext')
        exts = tuple(args[k + 1].split(','))
        del args[k:k + 2]
    dump = None
    if '--dump' in args:
        k = args.index('--dump')
        dump = args[k + 1]
        del args[k:k + 2]
        os.makedirs(dump, exist_ok=True)
    if '--image' in args:
        k = args.index('--image')
        image = args[k + 1]
        del args[k:k + 2]
    report = {'containers': 0, 'unique': {}, 'failed': [], 'per_file': {}, 'dump': dump}
    for pod in args:
        p = pzx.PodRaw(pod) if pod.lower().endswith('.pod') else pzx.PodLzx(pod)
        tag = os.path.basename(pod)
        for name, size, off, zsize, flag in p.index():
            if os.path.splitext(name)[1].lower() in exts:
                try:
                    data = p.read(off, size)
                except Exception as e:  # tools/lzx.py is a minimal decoder: some blocks fail
                    report.setdefault('unreadable', []).append(f'{tag}:{name} ({e})')
                    p.cache.clear()
                    continue
                mtb_shaders.scan(f'{tag}:{name}', data, 0, report)
        print(tag, 'done', report['containers'], 'containers,', len(report['unique']), 'unique', flush=True)
    if image:
        mtb_shaders.scan('xex', open(image, 'rb').read(), 0x82000000, report)
    u = report['unique']
    report['summary'] = {
        'containers parsed': report['containers'], 'failed': len(report['failed']),
        'unique vs': sum(1 for e in u.values() if e['kind'] == 'vs'),
        'unique ps': sum(1 for e in u.values() if e['kind'] == 'ps'),
        'memexport ps': sum(1 for e in u.values() if e['kind'] == 'ps' and e['exports']),
        'memexport vs': sum(1 for e in u.values() if e['kind'] == 'vs' and e['exports']),
        'unreadable files': len(report.get('unreadable', [])),
    }
    report.pop('dumped', None)
    report['summary']['containers dumped'] = len(os.listdir(dump)) if dump else 0
    json.dump(report, open(out, 'w'), indent=1)
    print(json.dumps(report['summary'], indent=1))


if __name__ == '__main__':
    main()
