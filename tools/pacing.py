"""Frame pacing report from a gpu.pacing_log file (SDK patch 0006 + gbmp hooks).

usage: python -I tools/pacing.py <pacing.csv> [--skip SECONDS] [--from-note TEXT]

Splits the log at the `# <qpc> mode ...` notes written by gbmp.pacing_ab (the whole log is one
segment without them) and prints per segment:
  - title Flip end -> Flip end, CGame::simulate begin -> begin, command processor swap -> swap:
    mean, standard deviation, p99 / p99.9 interval, "1% low" / "0.1% low" fps (mean fps of the
    slowest 1% / 0.1% intervals), count over 40 ms;
  - guest vblanks per Flip;
  - display (D3D12 only, from DXGI frame statistics): refreshes each new guest frame stayed on
    screen (2 at 60 Hz is perfect), the share of frames that were not 2, and the on-screen time;
  - latency: pad read -> next simulate begin, simulate begin -> Flip end, Flip end -> swap,
    swap -> first scan-out of that frame (D3D12);
  - frame latency waits (gpu.max_frame_latency).
Event kinds: see rexglue-sdk include/rex/frame_pacing.h.
"""
import bisect
import statistics as st
import sys

GUEST_VBLANK, DISPLAY_VBLANK, SWAP, PAINT_BEGIN, PAINT_END, FRAME_STATS, FLIP, SIM, INPUT, LAT = (
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10)


def load(path):
    freq, ev, notes = 1e7, [], []
    for line in open(path, encoding='utf-8', errors='replace'):
        if line.startswith('# qpc_frequency'):
            freq = float(line.split()[2])
        elif line.startswith('# '):
            parts = line[2:].strip().split(' ', 1)
            if parts[0].isdigit():
                notes.append((int(parts[0]), parts[1] if len(parts) > 1 else ''))
        elif line.strip():
            f = line.strip().split(',')
            if len(f) == 6:
                ev.append(tuple(int(x) for x in f))
    return freq, ev, notes


def interval_stats(times_ms):
    d = [b - a for a, b in zip(times_ms, times_ms[1:])]
    if len(d) < 3:
        return None
    s = sorted(d)

    def low(frac):
        n = max(1, int(len(s) * frac))
        return 1000.0 / st.mean(s[-n:])

    return dict(n=len(d), mean=st.mean(d), sd=st.pstdev(d), p99=s[min(len(s) - 1, int(len(s) * 0.99))],
                p999=s[min(len(s) - 1, int(len(s) * 0.999))], max=s[-1], low1=low(0.01), low01=low(0.001),
                over40=sum(1 for x in d if x > 40.0), fps=1000.0 / st.mean(d))


def fmt(name, r):
    if not r:
        return f'  {name:<22} -'
    return (f'  {name:<22} n={r["n"]:5d} {r["fps"]:6.2f} fps  mean {r["mean"]:6.2f} ms  sd {r["sd"]:5.2f}  '
            f'p99 {r["p99"]:6.2f}  p99.9 {r["p999"]:6.2f}  max {r["max"]:6.1f}  '
            f'1%low {r["low1"]:5.1f}  0.1%low {r["low01"]:5.1f}  >40ms {r["over40"]}')


def hist(values):
    out = {}
    for v in values:
        out[v] = out.get(v, 0) + 1
    return ' '.join(f'{k}:{out[k]}' for k in sorted(out))


def segment_report(freq, ev, title):
    ms = lambda t: t * 1000.0 / freq
    by = {}
    for e in ev:
        by.setdefault(e[1], []).append(e)
    print(f'== {title}  ({ms(ev[-1][0] - ev[0][0]) / 1000.0:.1f} s, {len(ev)} events)')
    flips_end = [e for e in by.get(FLIP, []) if e[2] == 1]
    flips_begin = [e for e in by.get(FLIP, []) if e[2] == 0]
    sims = [e for e in by.get(SIM, []) if e[2] == 0]
    swaps = by.get(SWAP, [])
    print(fmt('title Flip', interval_stats([ms(e[0]) for e in flips_end])))
    print(fmt('CGame::simulate', interval_stats([ms(e[0]) for e in sims])))
    print(fmt('GPU swap (CP thread)', interval_stats([ms(e[0]) for e in swaps])))
    gv = by.get(GUEST_VBLANK, [])
    if gv:
        src = hist(['timer' if e[3] == 0 else 'display' for e in gv])
        print(fmt('guest vblank', interval_stats([ms(e[0]) for e in gv])) + f'  [{src}]')
    dv = by.get(DISPLAY_VBLANK, [])
    if dv:
        print(fmt('display vblank (DXGI)', interval_stats([ms(e[0]) for e in dv])))
    if flips_end:
        vb = [b[3] - a[3] for a, b in zip(flips_end, flips_end[1:])]
        print(f'  guest vblanks per Flip  {hist(vb)}')
        if flips_begin:
            inside = [ms(e[0] - b[0]) for b, e in zip(flips_begin, flips_end) if e[0] >= b[0]]
            if inside:
                print(f'  time inside Flip        mean {st.mean(inside):.2f} ms  max {max(inside):.1f} ms')

    # Display. A new guest frame is the first paint of a new generation; its Present returned at
    # the paint end. With the window composed by DWM the frame reaches the screen at the first
    # display vblank after that (plus DWM's constant one refresh), so the number of display vblanks
    # between consecutive new frames is how many refreshes each frame stays on screen. The display
    # vblanks come from the probe thread (kind 12), or from the display vblank source (kind 2).
    probe = [e[0] for e in by.get(12, [])] or [e[0] for e in by.get(DISPLAY_VBLANK, [])]
    paints = by.get(PAINT_BEGIN, [])
    ends = [e[0] for e in by.get(PAINT_END, [])]
    if probe and paints and ends:
        new_ends = []
        last_gen = None
        for p in paints:
            if p[2] != last_gen:
                j = bisect.bisect_left(ends, p[0])
                if j < len(ends):
                    new_ends.append((p[2], ends[j]))
            last_gen = p[2]
        period = st.median([b - a for a, b in zip(probe, probe[1:])]) if len(probe) > 2 else 0
        vis, phase = [], []
        for g, t in new_ends:
            k = bisect.bisect_right(probe, t)
            if 0 < k < len(probe):
                vis.append((g, k, t))
                phase.append(ms(t - probe[k - 1]))
        dur = [b[1] - a[1] for a, b in zip(vis, vis[1:])]
        if dur:
            bad = sum(1 for x in dur if x != 2)
            per = ms(period)
            edge = sum(1 for x in phase if x < 1.5 or x > per - 1.5)
            print(f'  display refresh         {1000.0 / per:.3f} Hz (period {per:.3f} ms)')
            print(f'  refreshes per frame     {hist(dur)}  -> not 2: {bad} of {len(dur)} '
                  f'({100.0 * bad / len(dur):.2f} %)')
            print(f'  Present phase in frame  mean {st.mean(phase):.2f} ms  sd {st.pstdev(phase):.2f}  '
                  f'min {min(phase):.2f}  max {max(phase):.2f}  within 1.5 ms of a vblank: {edge}')
            if swaps:
                # The paint of a new frame follows the swap that published it (NotifySwap wakes the
                # present thread), so the frame's swap is the last one before its Present returned.
                swap_t = [e[0] for e in swaps]
                lat = []
                for g, k, t in vis:
                    j = bisect.bisect_left(swap_t, t) - 1
                    if j >= 0:
                        lat.append(ms(probe[k] - swap_t[j]) + per)
                if lat:
                    print(f'  swap -> on screen (est) mean {st.mean(lat):.2f} ms  sd {st.pstdev(lat):.2f}  '
                          f'max {max(lat):.1f}  (first vblank after Present + 1 DWM refresh)')
    # Cross-check: DXGI frame statistics (sampled sparsely in windowed mode) give the average.
    fs = [e for e in by.get(FRAME_STATS, []) if e[3]]
    if len(fs) > 2 and fs[-1][3] > fs[0][3]:
        print(f'  DXGI average            {(fs[-1][4] - fs[0][4]) / (fs[-1][3] - fs[0][3]):.3f} '
              f'refreshes per present over {fs[-1][3] - fs[0][3]} presents')
    # Title side latencies.
    inputs = by.get(INPUT, [])
    if inputs and sims:
        it = [e[0] for e in inputs]
        gaps = []
        for s in sims:
            i = bisect.bisect_left(it, s[0]) - 1
            if i >= 0:
                gaps.append(ms(s[0] - it[i]))
        if gaps:
            print(f'  last pad read -> sim    mean {st.mean(gaps):.2f} ms  max {max(gaps):.1f}  '
                  f'(pad reads per sim {len(inputs) / max(1, len(sims)):.2f})')
    if sims and flips_end:
        ft = [e[0] for e in flips_end]
        d = []
        for s in sims:
            i = bisect.bisect_left(ft, s[0])
            if i < len(ft):
                d.append(ms(ft[i] - s[0]))
        if d:
            print(f'  sim begin -> Flip end   mean {st.mean(d):.2f} ms  max {max(d):.1f}')
    if flips_end and swaps:
        stt = [e[0] for e in swaps]
        d = []
        for f in flips_end:
            i = bisect.bisect_left(stt, f[0] - int(freq * 0.002))
            if i < len(stt):
                d.append(ms(stt[i] - f[0]))
        if d:
            print(f'  Flip end -> GPU swap    mean {st.mean(d):.2f} ms  max {max(d):.1f}')
    late = by.get(11, [])
    if late:
        d = [e[2] / 1000.0 for e in late]
        print(f'  late frame start delay  mean {st.mean(d):.2f} ms  min {min(d):.2f}  max {max(d):.2f}  '
              f'({len(d)} frames)')
    lw = by.get(LAT, [])
    if lw:
        us = [e[2] for e in lw]
        print(f'  frame latency wait      mean {st.mean(us) / 1000:.2f} ms  max {max(us) / 1000:.1f} ms')


def main():
    args = sys.argv[1:]
    path = args[0]
    skip = float(args[args.index('--skip') + 1]) if '--skip' in args else 3.0
    freq, ev, notes = load(path)
    if not ev:
        print('no events')
        return
    cuts = [(ev[0][0], 'whole log')] if not notes else [(t, n) for t, n in notes]
    if '--from-note' in args:
        text = args[args.index('--from-note') + 1]
        cuts = [c for c in cuts if text in c[1]] or cuts
    for i, (t0, name) in enumerate(cuts):
        t1 = cuts[i + 1][0] if i + 1 < len(cuts) and '--from-note' not in args else (
            next((t for t, n in notes if t > t0), ev[-1][0] + 1))
        start = t0 + int(skip * freq)
        seg = [e for e in ev if start <= e[0] < t1]
        if len(seg) > 50:
            segment_report(freq, seg, name)


if __name__ == '__main__':
    main()
