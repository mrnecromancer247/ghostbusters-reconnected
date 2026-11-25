"""Keeps only the multiplayer achievements in a rexglue achievements.toml.
usage: python -I tools/achievements_mp_only.py <metadata_dir>

The MP xex carries the metadata of all 50 Ghostbusters achievements, but the multiplayer title
awards only ids 131..140 (see reports/achievements_test.md). The achievements overlay (F7) lists
every achievement of the title and counts them in its "x / N unlocked" line. The 40 single-player
entries are removed and `only_listed = true` is set, which makes the runtime (SDK patch 0012) drop
the title's XDBF entries missing from the file. Icons are left in place. Running it again is
harmless.
"""
import os
import re
import sys

MP_IDS = range(131, 141)

path = os.path.join(sys.argv[1], 'achievements.toml')
text = open(path, encoding='utf-8').read()
head, *blocks = re.split(r'(?m)^(?=\[\[achievements\]\])', text)
kept = []
for block in blocks:
    m = re.search(r'(?m)^id\s*=\s*(\d+)', block)
    if m and int(m.group(1)) in MP_IDS:
        kept.append(block)
if len(kept) != len(MP_IDS):
    sys.exit(f'expected {len(MP_IDS)} multiplayer achievements, found {len(kept)}')
head = re.sub(r'(?m)^# \d+ achievements.*$', f'# {len(kept)} achievements (multiplayer only)', head)
head = re.sub(r'(?m)^only_listed\s*=.*\n', '', head).rstrip('\n') + '\n\nonly_listed = true\n\n'
kept[-1] = kept[-1].rstrip('\n') + '\n'
with open(path, 'w', encoding='utf-8', newline='') as f:
    f.write(head + ''.join(kept))
print(f'{path}: {len(blocks)} -> {len(kept)} achievements, '
      f'{sum(int(re.search(r"(?m)^gamerscore\s*=\s*(\d+)", b).group(1)) for b in kept)}G')
