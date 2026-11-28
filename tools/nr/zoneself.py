"""Self time (minus nested zones) of each zone of the game's own profiler on the main thread, ms per
CGame_loop frame, for frames longer than --min ms (default 17). Captures from tools/fps/prof.py.
usage: python -I zoneself.py [--min 17] <capture.pkl> [...]
"""
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from phases import FREQ, events, zone_names


def main():
    args, min_ms = sys.argv[1:], 17.0
    if args[:1] == ['--min']:
        min_ms, args = float(args[1]), args[2:]
    zn = zone_names()
    loop = next(k for k, v in zn.items() if v == 'CGame_loop')
    total, frames, frame_ms = collections.Counter(), 0, 0.0
    for path in args:
        ev = events(path)
        main_th = next((th for _, th, z in ev if z == (loop | 0x8000)), None)
        stack, cur = [], None  # stack entries: [zid, start, child time]
        for t, th, z in ev:
            if th != main_th:
                continue
            zid = z & 0x3fff
            if z & 0x8000:
                stack.append([zid, t, 0])
                if zid == loop:
                    cur = collections.Counter()
            elif z & 0x4000:
                while stack and stack[-1][0] != zid:
                    stack.pop()
                if not stack:
                    continue
                zid, t0, child = stack.pop()
                dur = t - t0
                if stack:
                    stack[-1][2] += dur
                if cur is not None:
                    cur[zn.get(zid, f'zone {zid}')] += (dur - child) / FREQ * 1000
                if zid == loop and cur is not None:
                    ms = dur / FREQ * 1000
                    if ms > min_ms:
                        total.update(cur)
                        frames += 1
                        frame_ms += ms
                    cur = None
    if not frames:
        print('no frames')
        return
    print(f'{frames} frames over {min_ms} ms, avg {frame_ms / frames:.2f} ms; self time ms per frame:')
    for name, v in total.most_common(30):
        print(f'  {v / frames:6.2f}  {name}')


if __name__ == '__main__':
    main()
