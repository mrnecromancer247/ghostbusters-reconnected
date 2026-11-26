#!/usr/bin/env python3
"""Prints functions' assembly from the index (gen_index.py).
usage: dump.py <idx.pkl> <addr> [<addr>...]   (hex, with or without 0x)"""
import pickle
import sys

idx = pickle.load(open(sys.argv[1], 'rb'))
for a in sys.argv[2:]:
    a = int(a, 16)
    callers = sorted(idx['callers'].get(a, ()))
    print(f'== sub_{a:08X} ({len(idx["asm"][a])} ins) callers: ' + ' '.join(f'{c:08X}' for c in callers[:12]))
    for line in idx['asm'][a]:
        print('  ' + line)
