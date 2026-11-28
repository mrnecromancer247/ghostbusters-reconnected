#!/usr/bin/env python3
"""Reflection census: constant and sampler names of every shader container (stage 0 of rt-reflections).

usage: shader_names.py <containers dir> <census.json> <out.json> [--top N]

<containers dir>: the dump of tools/nr/pod_shaders.py --dump (<container hash>.vs|ps, game data).
<census.json>: that run's report (microcode hash -> files where it was found).

For each container the D3DX constant table (big-endian, at container +16) gives the names of
its samplers and float constants. The report groups pixel shaders by sampler set and lists:
- sampler names by how many pixel shaders use them;
- the shaders that read an environment / reflection map (name match, see ENV_WORDS) and the
  files (materials, packages) they come from, so we know which surfaces reflect today;
- the most common sampler sets.
"""
import collections
import hashlib
import json
import os
import re
import struct
import sys

ENV_WORDS = re.compile(r'env|refl|cube|mirror|spec|gloss|fresnel|water', re.I)
REGISTER_SET = {0: 'bool', 1: 'int4', 2: 'float4', 3: 'sampler'}


def u32(b, o):
    return struct.unpack_from('>I', b, o)[0]


def u16(b, o):
    return struct.unpack_from('>H', b, o)[0]


def cstr(b, o):
    e = b.index(b'\0', o)
    return b[o:e].decode('latin-1')


def names(data):
    """[(name, register set, register index, count)] from the container's constant table."""
    ctab = u32(data, 16)
    if not ctab:
        return []
    base = ctab + 4  # ConstantTableContainer: size, then D3DXSHADER_CONSTANTTABLE
    count, info = u32(data, base + 12), u32(data, base + 16)
    out = []
    for i in range(count):
        o = base + info + i * 20
        name = cstr(data, base + u32(data, o))
        out.append((name, REGISTER_SET.get(u16(data, o + 4), '?'), u16(data, o + 6), u16(data, o + 8)))
    return out


def microcode_hash(data):
    vsize = u32(data, 4)
    soff = u32(data, 24)
    poff, size = u32(data, soff), u32(data, soff + 4)
    return hashlib.sha1(data[vsize + poff: vsize + poff + size]).hexdigest()[:16]


def main():
    args = sys.argv[1:]
    top = 40
    if '--top' in args:
        k = args.index('--top')
        top = int(args[k + 1])
        del args[k:k + 2]
    cdir, census_path, out = args
    census = json.load(open(census_path))['unique']

    sampler_use = collections.Counter()
    float_use = collections.Counter()
    sets = collections.Counter()
    env = {}
    ps_total = 0
    for fn in sorted(os.listdir(cdir)):
        if not fn.endswith('.ps'):
            continue
        data = open(os.path.join(cdir, fn), 'rb').read()
        ps_total += 1
        consts = names(data)
        samplers = sorted({n for n, rs, _, _ in consts if rs == 'sampler'})
        floats = sorted({n for n, rs, _, _ in consts if rs == 'float4'})
        sampler_use.update(samplers)
        float_use.update(floats)
        sets[tuple(samplers)] += 1
        hits = [n for n in samplers + floats if ENV_WORDS.search(n)]
        if hits:
            files = census.get(microcode_hash(data), {}).get('files', [])
            env[fn[:-3]] = {'hits': hits, 'samplers': samplers,
                            'materials': sorted({f.split(':', 1)[1].split('+')[0] for f in files
                                                 if f.endswith('.mtb') or '.mtb+' in f})[:20],
                            'files': len(files)}

    report = {
        'pixel shaders': ps_total,
        'pixel shaders with env/reflection names': len(env),
        'sampler names': sampler_use.most_common(),
        'float constant names': float_use.most_common(top * 3),
        'sampler sets': [[list(s), c] for s, c in sets.most_common(top)],
        'env shaders': env,
    }
    with open(out, 'w') as f:
        json.dump(report, f, indent=1)
    print(f'{ps_total} pixel shaders, {len(env)} with env/reflection names')
    for n, c in sampler_use.most_common(top):
        print(f'{c:6}  {n}')


if __name__ == '__main__':
    main()
