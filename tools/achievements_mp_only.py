"""Keeps only the multiplayer achievements in a rexglue achievements.toml.
usage: python -I tools/achievements_mp_only.py <metadata_dir>

The MP xex carries the metadata of all 50 Ghostbusters achievements, but the multiplayer title
awards only ids 131..140 (see reports/achievements_test.md). The achievements overlay (F7) lists
every achievement of the title and counts them in its "x / N unlocked" line. The 40 single-player
entries are removed and `only_listed = true` is set, which makes the runtime (SDK patch 0012) drop
the title's XDBF entries missing from the file. Icons are left in place. The texts lose "Xbox LIVE" and
say where they can be earned (132, 133, 135 in any match, the others in Ranked Matches only). Running it again is harmless.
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
# Texts without "Xbox LIVE" and with where they can be earned: 132, 133 and 135 in any
# match, the others in Ranked Matches only (same table: work/gbmp/launcher/src/achievements_text.h).
TEXTS = {
    'More than $100,000 earned in Xbox LIVE.':
        'Earn more than $100,000 career money. Ranked Matches only.',
    'More than $100,000 earned online.':
        'Earn more than $100,000 career money. Ranked Matches only.',
    'Earn more than $100,000 career money in Ranked Matches.':
        'Earn more than $100,000 career money. Ranked Matches only.',
    'Successfully complete one Xbox LIVE campaign.':
        'Successfully complete one campaign. Player or Ranked Match.',
    'Successfully complete one online campaign.':
        'Successfully complete one campaign. Player or Ranked Match.',
    'Successfully complete one campaign.':
        'Successfully complete one campaign. Player or Ranked Match.',
    'Use one of every pickup (both power-ups and equipment).':
        'Use one of every pickup (both power-ups and equipment). Player or Ranked Match.',
    'Be the overall top earner in each Xbox LIVE campaign setting.':
        'Be the overall top earner in each campaign setting. Ranked Matches only.',
    'Be the overall top earner in each online campaign setting.':
        'Be the overall top earner in each campaign setting. Ranked Matches only.',
    'Be the overall top earner in each campaign setting in Ranked Matches.':
        'Be the overall top earner in each campaign setting. Ranked Matches only.',
    'Be the overall top earner in each campaign setting. Player or Ranked Match.':
        'Be the overall top earner in each campaign setting. Ranked Matches only.',
    'Trap over 50 ghosts in your Xbox LIVE Ghostbusting career.':
        'Trap or destroy 50 ghosts. Player or Ranked Match.',
    'Trap over 50 ghosts in your online Ghostbusting career.':
        'Trap or destroy 50 ghosts. Player or Ranked Match.',
    'Trap or destroy 50 ghosts in Ranked Matches.':
        'Trap or destroy 50 ghosts. Player or Ranked Match.',
    'Defeat three Most Wanted Ghosts.':
        'Defeat three Most Wanted Ghosts. Ranked Matches only.',
    'Defeat three Most Wanted Ghosts. Player or Ranked Match.':
        'Defeat three Most Wanted Ghosts. Ranked Matches only.',
    'Be top earner in each Xbox LIVE job type.':
        'Be top earner in each job type. Ranked Matches only.',
    'Be top earner in each online job type.':
        'Be top earner in each job type. Ranked Matches only.',
    'Be top earner in each job type in Ranked Matches.':
        'Be top earner in each job type. Ranked Matches only.',
    'Be top earner in each job type. Player or Ranked Match.':
        'Be top earner in each job type. Ranked Matches only.',
    'Defeat all Most Wanted Ghosts.':
        'Defeat all Most Wanted Ghosts. Ranked Matches only.',
    'Defeat all Most Wanted Ghosts. Player or Ranked Match.':
        'Defeat all Most Wanted Ghosts. Ranked Matches only.',
    'Successfully complete each Xbox LIVE job in every location.':
        'Successfully complete each job in every location. Ranked Matches only.',
    'Successfully complete each online job in every location.':
        'Successfully complete each job in every location. Ranked Matches only.',
    'Successfully complete each job in every location in Ranked Matches.':
        'Successfully complete each job in every location. Ranked Matches only.',
    'Successfully complete each job in every location. Player or Ranked Match.':
        'Successfully complete each job in every location. Ranked Matches only.',
    'Get over $2,500,000 in Xbox LIVE, over 30 post-job awards, 50 jobs completed.':
        'Get over $2,500,000, over 30 post-job awards and 50 completed jobs. Ranked Matches only.',
    'Get over $2,500,000 online, over 30 post-job awards, 50 jobs completed.':
        'Get over $2,500,000, over 30 post-job awards and 50 completed jobs. Ranked Matches only.',
    'Get over $2,500,000, over 30 post-job awards and 50 completed jobs in Ranked Matches.':
        'Get over $2,500,000, over 30 post-job awards and 50 completed jobs. Ranked Matches only.',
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
