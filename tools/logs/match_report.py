"""Per-player summary of a match from GBReconnected.log files.

Usage: python -I tools/logs/match_report.py LOG[:HOURS_OFFSET] ... [--from HH:MM:SS] [--to HH:MM:SS]

HOURS_OFFSET is added to the log's clock to put all players on one time line (a player 4 hours
behind the others: LOG:4). Only the last session date in each log is read.

Prints for every log:
  - relayed datagrams per peer (third-peer relay, "relayed out N in M" in gbmp-net traffic/s lines)
  - the largest inbound gaps during match seconds (40+ packets/s out)
  - fps percentiles and dip episodes (seconds under 53 fps, merged when <= 2.5 s apart) with the
    spacing between them: a constant spacing (e.g. 30 s) points at something periodic
"""
import re
import sys


def parse_time(s):
    h, m, sec = s.split(":")
    return int(h) * 3600 + int(m) * 60 + float(sec)


def fmt(t):
    t = int(t) % 86400
    return "%02d:%02d:%02d" % (t // 3600, t % 3600 // 60, t % 60)


def report(path, off, t_from, t_to):
    lines = open(path, encoding="utf-8", errors="replace").readlines()
    dates = [l[:10] for l in lines if re.match(r"\d{4}-\d\d-\d\d ", l)]
    if not dates:
        print(path, ": no dated lines")
        return
    last = dates[-1]
    relayed, fps, gaps, eps = {}, [], [], []
    cur = None
    for l in lines:
        if not l.startswith(last):
            continue
        t = (parse_time(l[11:23]) + off * 3600) % 86400
        if t_from is not None and t < t_from or t_to is not None and t > t_to:
            continue
        if "gbmp-net: traffic/s" in l:
            m = re.search(r"traffic/s out (\d+) pkt.*?max in-gap (\d+) ms", l)
            if m and int(m.group(1)) >= 40:
                gaps.append((int(m.group(2)), fmt(t)))
            for seg in l.split("; ")[1:]:
                m = re.match(r"(\S+) \([\d.]+\):.*?relayed out (\d+) in (\d+)", seg)
                if m:
                    r = relayed.setdefault(m.group(1), [0, 0, 0, fmt(t), fmt(t)])
                    r[0] += int(m.group(2))
                    r[1] += int(m.group(3))
                    r[2] += 1
                    r[4] = fmt(t)
        m = re.search(r"gbmp-frame: draw ([\d.]+) fps", l)
        if m:
            f = float(m.group(1))
            fps.append(f)
            if 5 < f < 53:
                if cur and t - cur[1] <= 2.5:
                    cur[1] = t
                    cur[2] = min(cur[2], f)
                else:
                    cur = [t, t, f]
                    eps.append(cur)
    print("==", path, "(%s, offset %+dh)" % (last, off))
    for k, (o, i, n, a, b) in relayed.items():
        print("  relayed %-14s out %4d in %4d over %3d s (%s-%s)" % (k, o, i, n, a, b))
    if not relayed:
        print("  relayed: none")
    gaps.sort(reverse=True)
    print("  match seconds %d, top in-gaps %s, >200 ms: %d" % (len(gaps), gaps[:5], sum(g > 200 for g, _ in gaps)))
    if fps:
        s = sorted(fps)
        n = len(s)
        print("  fps n %d p1 %.1f p5 %.1f median %.1f, under 55: %d s" % (n, s[n // 100], s[n // 20], s[n // 2], sum(x < 55 for x in s)))
    prev = None
    for a, b, mn in eps:
        print("    dip %s %2d s min %4.1f  spacing %s" % (fmt(a), b - a + 1, mn, "-" if prev is None else int(a - prev)))
        prev = a
    print("  dip episodes:", len(eps))


def main():
    args = sys.argv[1:]
    t_from = t_to = None
    if "--from" in args:
        i = args.index("--from")
        t_from = parse_time(args[i + 1])
        del args[i:i + 2]
    if "--to" in args:
        i = args.index("--to")
        t_to = parse_time(args[i + 1])
        del args[i:i + 2]
    for a in args:
        path, off = a, 0
        m = re.match(r"(.*):(-?\d+)$", a)
        if m and not re.match(r"^[A-Za-z]$", m.group(1)):
            path, off = m.group(1), int(m.group(2))
        report(path, off, t_from, t_to)


if __name__ == "__main__":
    main()
