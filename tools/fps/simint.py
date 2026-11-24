"""Intervals between CGame_simulate starts and swaps per tick in a prof.py capture.
usage: python -I simint.py <capture.pkl> [...]"""
import sys, os, pickle, statistics
here = os.path.dirname(os.path.abspath(__file__))
zones = pickle.load(open(here + '/zones.pkl', 'rb'))
inv = {l[0][1]: i for i, l in zones.items()}
SIM, SWAP = inv['CGame_simulate'], inv['rendd3d_swap']
for f in sys.argv[1:]:
    ev = pickle.load(open(f, 'rb'))
    E = sorted(((((q & 0xffffffff) << 32) | (q >> 32)), w & 0xffff) for q, w in ev)
    sims = [t for t, z in E if z == (SIM | 0x8000)]
    swaps = [t for t, z in E if z == (SWAP | 0x8000)]
    d = [(b - a) / 5e4 for a, b in zip(sims, sims[1:])]
    span = (E[-1][0] - E[0][0]) / 50e6
    print('%s: span %.3f s, %d sim starts, %d swaps (%.1f swaps/s, %.2f per tick)' % (
        os.path.basename(f), span, len(sims), len(swaps), len(swaps) / span, len(swaps) / max(1, len(sims))))
    if d:
        print('  sim interval ms: min %.2f avg %.2f max %.2f stdev %.2f' % (
            min(d), statistics.mean(d), max(d), statistics.pstdev(d)))
