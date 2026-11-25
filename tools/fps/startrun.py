"""Timeline of a match start from a host / client log pair (gbmp.start_trace runs).
usage: python -I startrun.py <name> [...]     e.g. ab1_3  (reads reports/run/<name>_i0.log and _i1.log)
Prints, per instance, from the client's join on: session calls, Net-Z job steps and waits, the
pre-match wait loop, CGame::loop, loading markers, the first simulation tick, and a verdict.
"""
import os, re, sys
RUN = 'D:/DEV/GB360_MP_recompilation_ReXGlue/reports/run/'
KEEP = re.compile(r'gbmp-start:|XSession(Create|Join|Start|End|Leave|Delete|Arbitration|Migrate)|'
                  r'loading_protection|\.PODLZX|NtCreateFile\(.*\.(lvl|LVL)|sim [1-9][0-9.]* ticks')
TIME = re.compile(r'^\S+ (\d\d):(\d\d):(\d\d\.\d+)')


def secs(line):
    m = TIME.match(line)
    return int(m[1]) * 3600 + int(m[2]) * 60 + float(m[3]) if m else None


def short(line):
    line = re.sub(r'^\S+ (\S+) . \S+\s+(t\w+) ', r'\1 \2 ', line.rstrip())
    line = re.sub(r'gbmp-trace: XMsgStartIORequest\(app=\w+, msg=\w+ (\w+).*?-> (\w+).*', r'\1 -> \2', line)
    line = re.sub(r'gbmp-trace: DONE XMsgStartIORequest\(msg=\w+ (\w+)\).*result=(\w+).*', r'DONE \1 result \2', line)
    line = re.sub(r'gbmp-trace: NtCreateFile\(\'([^\']+)\'.*', r'open \1', line)
    line = re.sub(r'gbmp-frame: (draw [^,]+, sim [^,]+),.*', r'\1', line)
    return line[:230]


def timeline(path):
    lines = open(path, encoding='utf-8', errors='replace').read().splitlines()
    t0 = next((secs(l) for l in lines if 'XSessionJoinRemote' in l), None)
    out, seen_tick, seen_load, seen_start, seen_loop = [], False, False, False, False
    for l in lines:
        if not KEEP.search(l):
            continue
        if 'gbmp-start:' in l and ' waits (' in l and 'step <' in l:
            continue  # background jobs with unnamed steps retrying forever
        t = secs(l)
        if t0 is not None and t is not None and t < t0 - 1:
            continue
        if 'sim ' in l and 'ticks' in l:
            if seen_tick:
                continue
            seen_tick = True
        if 'PODLZX' in l or 'loading_protection' in l:
            if seen_load and 'loading_protection' not in l:
                continue
            seen_load = True
        if 'XSessionStart' in l:
            seen_start = True
        if 'CGame::loop enter' in l:
            seen_loop = True
        l = re.sub(r'; last flip: ', ' | ', l)
        out.append(('%+8.2f ' % (t - t0) if t0 and t else '         ') + short(l))
    verdict = 'tick' if seen_tick else 'loop' if seen_loop else 'loading' if seen_load else \
        'XSessionStart only' if seen_start else 'stayed in lobby'
    return out, verdict


for name in sys.argv[1:]:
    for inst in ('i0', 'i1'):
        p = RUN + '%s_%s.log' % (name, inst)
        if not os.path.exists(p):
            print('missing', p)
            continue
        out, verdict = timeline(p)
        print('=== %s %s (%s): reached %s' % (name, inst, 'host' if inst == 'i0' else 'client', verdict))
        for l in out[:80]:
            print('  ' + l)
        if len(out) > 80:
            print('  ... %d more' % (len(out) - 80))
