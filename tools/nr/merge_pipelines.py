"""Merges pipeline lists (cache/gbmp_pipelines.bin of any install, "NG2P" v1, 96-byte keys) into the
package's pipeline seed, work/gbmp/pipelines/gbmp_pipelines_seed.bin (tools/make_package.ps1 ships it as
ng2-pipelines-seed.bin; the native renderer makes every listed pipeline in the background at start, so
a new install does not leave out draws the first time an effect appears). Keys already there are skipped.
usage: python -I merge_pipelines.py <gbmp_pipelines.bin> [...]
"""
import os
import struct
import sys

SEED = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'work', 'gbmp', 'pipelines',
                    'gbmp_pipelines_seed.bin')
HEADER = struct.pack('<III', 0x4E473250, 1, 96)


def read(path):
    data = open(path, 'rb').read()
    if data[:12] != HEADER:
        raise SystemExit(f'{path}: not a pipeline list (NG2P v1, 96-byte keys)')
    return [data[12 + i * 96:12 + (i + 1) * 96] for i in range((len(data) - 12) // 96)]


def main():
    keys = read(SEED) if os.path.exists(SEED) else []
    have = set(keys)
    keys = list(dict.fromkeys(keys))
    for path in sys.argv[1:]:
        added = 0
        for key in read(path):
            if key not in have:
                have.add(key)
                keys.append(key)
                added += 1
        print(f'{path}: {added} new')
    open(SEED, 'wb').write(HEADER + b''.join(keys))
    print(f'seed: {len(keys)} pipelines')


if __name__ == '__main__':
    main()
