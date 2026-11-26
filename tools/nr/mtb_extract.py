#!/usr/bin/env python3
"""Extracts the material files (.mtb) from the game's POD archives.

usage: mtb_extract.py <out dir> <pod>...

The .mtb files hold the material shader containers (see mtb_shaders.py). They
are game data: write them outside the repository (the shader cache is built from
the player's own files, nothing extracted is committed or distributed).
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import pzx  # noqa: E402  (tools/pzx.py: .PODLZX reader)


def main():
    out = sys.argv[1]
    total = 0
    for pod in sys.argv[2:]:
        p = pzx.PodLzx(pod)
        tag = os.path.splitext(os.path.basename(pod))[0]
        for name, size, off, zsize, flag in p.index():
            if not name.lower().endswith('.mtb'):
                continue
            dest = os.path.join(out, tag, name.replace(chr(92), os.sep))
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with open(dest, 'wb') as f:
                f.write(p.read(off, size))
            total += 1
    print(total, 'files')


if __name__ == '__main__':
    main()
