"""Frame pacing by step of a GBMP_PACE_TEST run (tools/diag/pace_test.bat). usage: pace_report.py [log]"""
import os
import re
import sys

path = sys.argv[1] if len(sys.argv) > 1 else "reports/run/pace_test.log"
steps, cur = [], None
for line in open(path, encoding="utf-8", errors="replace"):
    m = re.match(r"\S+ (\d\d):(\d\d):(\d\d)", line)
    if not m:
        continue
    t = int(m[1]) * 3600 + int(m[2]) * 60 + int(m[3])
    if x := re.search(r"gbmp-pace: step .*frame wait ([\d.]+) Hz", line):
        cur = {"hz": x[1], "t": t, "fps": [], "hitch": [], "disp": [], "lat": [], "gpu": []}
        steps.append(cur)
    if not cur:
        continue
    if (x := re.search(r"gbmp-frame: draw ([\d.]+) fps", line)) and float(x[1]) > 5:
        cur["fps"].append((t, float(x[1])))
    elif x := re.search(r"video: hitch ([\d.]+) ms", line):
        cur["hitch"].append(t)
    elif x := re.search(r"video: display ([\d.]+) Hz.*, (\d+) stayed", line):
        cur["disp"].append((float(x[1]), int(x[2])))
    elif x := re.search(r"pad to screen ([\d.]+) ms", line):
        cur["lat"].append(float(x[1]))
gpu = path[:-4] + "_gpu.csv"  # pace_ab.bat: time, clock MHz, load %, W, C, reasons
if os.path.exists(gpu):
    for line in open(gpu):
        f = [v.strip() for v in line.split(",")]
        if len(f) < 5 or not (m := re.search(r" (\d\d):(\d\d):(\d\d)", f[0])):
            continue
        t = int(m[1]) * 3600 + int(m[2]) * 60 + int(m[3])
        for s in reversed(steps):
            if s["t"] <= t:
                low = any(a == t and v < 57 for a, v in s["fps"])
                try:
                    s["gpu"].append((low, *map(float, f[1:5])))
                except ValueError:
                    pass
                break
for s in steps:
    n = len(s["fps"]) or 1
    low = [t - s["t"] for t, f in s["fps"] if f < 57]
    lat = f"{sum(s['lat']) / len(s['lat']):.1f} ms" if s["lat"] else "-"
    disp = f"{sum(h for h, _ in s['disp']) / len(s['disp']):.3f}" if s["disp"] else "-"
    print(f"{s['hz']:>7} Hz: {len(s['fps'])} s, avg {sum(f for _, f in s['fps']) / n:.1f} fps, under 57: "
          f"{len(low)} s at {low[:12]}; display {disp} Hz, repeats {sum(r for _, r in s['disp'])}; "
          f"long frames {len(s['hitch'])}; pad to screen {lat}")
    for name, want in (("dips", True), ("smooth", False)):
        if g := [v[1:] for v in s["gpu"] if v[0] == want]:
            clock, load, watt, temp = (sum(c) / len(g) for c in zip(*g))
            print(f"         card in {name}: {clock:.0f} MHz, {load:.0f}%, {watt:.0f} W, {temp:.0f} C ({len(g)} s)")
