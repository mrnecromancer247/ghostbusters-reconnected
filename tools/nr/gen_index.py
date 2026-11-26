#!/usr/bin/env python3
"""Index of the ReXGlue generated code for native-renderer analysis.

usage: gen_index.py <generated dir> <out.pkl>

Keeps, for every function: its PPC assembly (the `// <asm>` comments, with the
guest address of each instruction where the generator printed one), its direct
callees (sub_XXXXXXXX and __imp__ imports) and its callers. Other tools in
tools/nr load the pickle instead of re-reading 150 MB of C++.
"""
import collections
import glob
import os
import pickle
import re
import sys

FUNC = re.compile(r'^DEFINE_REX_FUNC\((sub_[0-9A-F]{8})\) \{')
CALL = re.compile(r'\b(sub_[0-9A-F]{8}|__imp__\w+)\(ctx, base\)')


def main():
    gen, out = sys.argv[1], sys.argv[2]
    asm, calls = {}, {}
    cur = None
    for path in sorted(glob.glob(os.path.join(gen, '*_recomp.*.cpp'))):
        with open(path, encoding='utf-8', errors='replace') as f:
            for line in f:
                m = FUNC.match(line)
                if m:
                    cur = int(m.group(1)[4:], 16)
                    asm[cur], calls[cur] = [], []
                    continue
                if cur is None:
                    continue
                s = line.strip()
                if s.startswith('// ') and not s.startswith('// ---'):
                    asm[cur].append(s[3:])
                for c in CALL.findall(line):
                    calls[cur].append(c)
    callers = collections.defaultdict(set)
    for a, cs in calls.items():
        for c in set(cs):
            if c.startswith('sub_'):
                callers[int(c[4:], 16)].add(a)
    with open(out, 'wb') as f:
        pickle.dump({'asm': asm, 'calls': calls, 'callers': dict(callers)}, f)
    print(len(asm), 'functions')


if __name__ == '__main__':
    main()
