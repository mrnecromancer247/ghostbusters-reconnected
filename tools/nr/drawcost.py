"""Frame time against draws per frame, from gbmp logs (native renderer, gbmp-frame + video: draws lines).
Each "video: draws (2 s)" line is paired with the two "gbmp-frame: draw N fps" lines before it, giving
fps and draws per frame for that 2 s window. Windows are grouped by draws per frame; a straight line
fitted over the windows that miss 60 fps (frame time > 17.2 ms) gives the cost per draw.
Compares runs even when they were played differently, since scene load is on the x axis.

usage: python -I drawcost.py [--from HH:MM] [--to HH:MM] <log> [<log> ...]
"""
import re
import sys

FPS = re.compile(r'^\S+ (\d\d:\d\d):\S+ .*gbmp-frame: draw ([\d.]+) fps')
DRAWS = re.compile(r'^\S+ (\d\d:\d\d):\S+ .*video: draws \(2 s\):.* drawn (\d+)')
BIN = 500


def windows(path, t_from, t_to):
    fps, out = [], []
    for line in open(path, encoding='utf-8', errors='replace'):
        m = FPS.match(line)
        if m:
            fps.append(float(m[2]))
            continue
        m = DRAWS.match(line)
        if not m:
            continue
        hhmm, drawn = m[1], int(m[2])
        if len(fps) >= 2 and (not t_from or hhmm >= t_from) and (not t_to or hhmm < t_to):
            f = (fps[-1] + fps[-2]) / 2
            if f > 5:  # loading screens: one frame of seconds
                out.append((drawn / (2 * f), 1000.0 / f))
        fps = []
    return out


def fit(points):
    pts = [(d, ms) for d, ms in points if ms > 17.2]
    if len(pts) < 5:
        return None
    n = len(pts)
    sx = sum(d for d, _ in pts); sy = sum(ms for _, ms in pts)
    sxx = sum(d * d for d, _ in pts); sxy = sum(d * ms for d, ms in pts)
    k = (n * sxy - sx * sy) / (n * sxx - sx * sx)
    return k * 1000.0, (sy - k * sx) / n, n  # us per draw, ms at 0 draws, windows used


def main():
    args, t_from, t_to = sys.argv[1:], None, None
    while args and args[0].startswith('--'):
        if args[0] == '--from':
            t_from = args[1]
        elif args[0] == '--to':
            t_to = args[1]
        args = args[2:]
    for path in args:
        w = windows(path, t_from, t_to)
        print(f'== {path}: {len(w)} windows of 2 s')
        bins = {}
        for d, ms in w:
            bins.setdefault(int(d // BIN), []).append(ms)
        for b in sorted(bins):
            v = bins[b]
            print(f'  {b * BIN:5d}-{(b + 1) * BIN:5d} draws/frame: {len(v):4d}  {sum(v) / len(v):5.1f} ms '
                  f'({1000 * len(v) / sum(v):4.1f} fps)')
        r = fit(w)
        if r:
            print(f'  fit over frames > 17.2 ms: {r[0]:.2f} us per draw + {r[1]:.1f} ms ({r[2]} windows)')


if __name__ == '__main__':
    main()
