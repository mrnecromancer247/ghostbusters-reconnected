"""The game's frame phases from its own profiler (captures of tools/fps/prof.py): per CGame_loop frame on
the main thread, the time of each zone directly under CGame_loop (simulation, display list, render,
flip, ...), averaged over the frames. Frames are grouped by their length, so heavy frames can be told
from light ones, and phases compared between builds.

usage: python -I phases.py [--under <zone>] <capture.pkl> [...]
(children of <zone>, default CGame_loop; prof.py writes <out_prefix>.pkl)
"""
import collections
import os
import pickle
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FPS_TOOLS = os.path.join(HERE, '..', 'fps')
FREQ = 50e6  # the title's profiler clock (QPC of the console, 50 MHz)


def zone_names():
    zones = pickle.load(open(os.path.join(FPS_TOOLS, 'zones.pkl'), 'rb'))
    return {i: l[0][1] for i, l in zones.items()}


def events(path):
    out = []
    for q, w in pickle.load(open(path, 'rb')):
        t = ((q & 0xffffffff) << 32) | (q >> 32)
        out.append((t, (w >> 24, (w >> 16) & 0xff), w & 0xffff))
    out.sort(key=lambda e: e[0])
    return out


def frames(path, zn, parent='CGame_loop'):
    loop = next(k for k, v in zn.items() if v == 'CGame_loop')
    par = next(k for k, v in zn.items() if v == parent)
    ev = events(path)
    main = next((th for _, th, z in ev if z == (loop | 0x8000)), None)
    if main is None:
        return []
    stack, result, cur = [], [], None
    for t, th, z in ev:
        if th != main:
            continue
        zid = z & 0x3fff
        if z & 0x8000:
            stack.append((zid, t))
            if zid == loop:
                cur = collections.Counter()
        elif z & 0x4000:
            while stack and stack[-1][0] != zid:
                stack.pop()  # an end without its begin (capture started inside it)
            if not stack:
                continue
            _, t0 = stack.pop()
            ms = (t - t0) / FREQ * 1000
            if zid == loop and cur is not None:
                cur['(frame)'] = ms
                result.append(cur)
                cur = None
            elif cur is not None and stack and stack[-1][0] == par:
                cur[zn.get(zid, f'zone {zid}')] += ms
            if cur is not None and zid == par and par != loop:
                cur['(parent)'] += ms
    return result


def main():
    zn = zone_names()
    args, parent = sys.argv[1:], 'CGame_loop'
    if args and args[0] == '--under':
        parent, args = args[1], args[2:]
    all_frames = []
    for path in args:
        all_frames += frames(path, zn, parent)
    if not all_frames:
        print('no CGame_loop frames (not in a match?)')
        return
    groups = collections.OrderedDict([('all', all_frames)])
    groups['frames > 17 ms'] = [f for f in all_frames if f['(frame)'] > 17.0]
    names = collections.Counter()
    for f in all_frames:
        for k, v in f.items():
            if k not in ('(frame)', '(parent)'):
                names[k] += v
    order = [k for k, _ in names.most_common(14)]
    for label, fs in groups.items():
        if not fs:
            continue
        n = len(fs)
        print(f'== {label}: {n} frames, avg {sum(f["(frame)"] for f in fs) / n:.2f} ms')
        if parent != 'CGame_loop':
            print(f'  {sum(f["(parent)"] for f in fs) / n:7.2f} ms  {parent} (whole)')
            rest = sum(f['(parent)'] - sum(v for k, v in f.items() if k not in ('(frame)', '(parent)')) for f in fs) / n
        else:
            rest = sum(f['(frame)'] - sum(v for k, v in f.items() if k != '(frame)') for f in fs) / n
        for k in order:
            print(f'  {sum(f[k] for f in fs) / n:7.2f} ms  {k}')
        print(f'  {rest:7.2f} ms  (outside zones)')


if __name__ == '__main__':
    main()
