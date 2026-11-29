"""Keeps only the multiplayer achievements in a rexglue achievements.toml.
usage: python -I tools/achievements_mp_only.py <metadata_dir>

The MP xex carries the metadata of all 50 Ghostbusters achievements, but the multiplayer title
awards only ids 131..140 (see reports/achievements_test.md). The achievements overlay (F7) lists
every achievement of the title and counts them in its "x / N unlocked" line. The 40 single-player
entries are removed and `only_listed = true` is set, which makes the runtime (SDK patch 0012) drop
the title's XDBF entries missing from the file. Icons are left in place. The texts lose "Xbox LIVE" and
say where they can be earned (Ranked Matches for the career statistics). Running it again is harmless.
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
# Texts without "Xbox LIVE" and with where they can be earned: career statistics are saved only in
# Ranked Matches (same table: work/gbmp/launcher/src/achievements_text.h).
TEXTS = {
    'More than $100,000 earned in Xbox LIVE.': 'Earn more than $100,000 career money in Ranked Matches.',
    'Successfully complete one Xbox LIVE campaign.': 'Successfully complete one campaign.',
    'Be the overall top earner in each Xbox LIVE campaign setting.':
        'Be the overall top earner in each campaign setting in Ranked Matches.',
    'Trap over 50 ghosts in your Xbox LIVE Ghostbusting career.': 'Trap or destroy 50 ghosts in Ranked Matches.',
    'Be top earner in each Xbox LIVE job type.': 'Be top earner in each job type in Ranked Matches.',
    'Successfully complete each Xbox LIVE job in every location.':
        'Successfully complete each job in every location in Ranked Matches.',
    'Get over $2,500,000 in Xbox LIVE, over 30 post-job awards, 50 jobs completed.':
        'Get over $2,500,000, over 30 post-job awards and 50 completed jobs in Ranked Matches.',
}
def retext(b):
    for old, new in TEXTS.items():
        b = b.replace(f'"{old}"', f'"{new}"')
    return b.replace(' in Xbox LIVE', ' online').replace('Xbox LIVE', 'online')
kept = [retext(b) for b in kept]
with open(path, 'w', encoding='utf-8', newline='') as f:
    f.write(head + ''.join(kept))
print(f'{path}: {len(blocks)} -> {len(kept)} achievements, '
      f'{sum(int(re.search(r"(?m)^gamerscore\s*=\s*(\d+)", b).group(1)) for b in kept)}G')
