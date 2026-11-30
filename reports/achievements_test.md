# Multiplayer achievements: how the title awards them, and a test profile

Date: 2026-11-25. Tool: `tools/ach_test.ps1` (fresh user root `work\user_achtest`, XUID
`0x0009000047420077`, gamertag `AchTest`, LIVE statistics seeded at the thresholds; a second instance
joins because money and most checks need a Ranked Match).

## Award path

- The MP executable awards only achievement indices 40..50 (index + 91 = achievement id, 131..140):
  virtual method at vtable slot 0x1C0 of the game object (`sub_823B62B0`, rejects indices outside
  40..50) -> `sub_823A1F40` (per-session "already awarded" bit) -> `sub_82745488` ->
  `XGIUserWriteAchievements`. The SDK stores unlocks in `<user_root>\achievements\494707F4.toml`.
- Statistics are registered by name at startup (`sub_82439D78(name, type, ..., persisted)`, 168
  stats, e.g. `player_money`, `ghosts_trapped`, `top_earner_campaign`). Persisted ones are packed in
  registration order into LIVE view 1 attributes 1..61, then view 2 (`sub_82439D78`, view table
  `0x82ABF294` = {1, 2}). This explains the column list the title reads and the known attribute 6 =
  career money; attribute 3 (`0x601080` in an earlier report) is `player_awards2`, not a Most Wanted
  mask.

## Conditions (checked by the title)

| Id | Name | Condition | When |
|---|---|---|---|
| 131 | Loans Paid Off | `player_money` >= 100000 | end of a job (`sub_823C0A30`) |
| 132 | On the Payroll | campaign ended successfully (result 1; `[game+316]` stays 0) | end of a campaign |
| 133 | Egon's Guinea Pig | `which_powerups_used` has >= 8 bits | pickup used (`sub_823C0DD0`) |
| 134 | Payday! | `top_earner_campaign` == 15: bit 0 Library (A), 1 Times Square (B), 2 Museum (C), 3 Cemetery (D). Set by `sub_82452CD8` from `sub_823C7D80` at the end of a successful campaign (match type 2, not 3) for the campaign's top earner: bit `1 << (level code / 10 - 1)`, the level code from `sub_823F7760` | end of a campaign |
| 135 | It's a Living | `ghosts_trapped` >= 50 | a ghost defeated, trapped or destroyed (`sub_823C4848`; with the seed it fired when a ghost was only shot down) |
| 136 | Wanted! | >= 3 Most Wanted captured | Most Wanted ghost defeated |
| 137 | Employee of the Month | `top_earner_job` has >= 6 bits | end of a job |
| 138 | No Job Too Big | all Most Wanted captured | Most Wanted ghost defeated |
| 139 | Gozer's Most Wanted | `level_complete_A..D` cover the required masks | end of a job |
| 140 | Overachiever | money >= 2500000, >= 30 awards (bits of `player_awards1..3`), >= 50 jobs summed from `level_*_completed` | end of a job |

Most Wanted count: bits 0..20 of `mostwanted_ghost_captured | mostwanted_ghost_captured2 << 18`
(constants `0x82098C60` = 20, `0x82098C64` = 18). Seeding all 32 bits broke the in-game Most Wanted
list; the script seeds 2 captured so that the next Most Wanted capture gives 136.

## Ranks and suits

Rank table `0x82ABF364`, 20 records of 28 bytes: money threshold, suit index, three colour words,
rank number. Earlier reports listed only 8 ranks; there are 20:

| Ranks | From | Suit | Colour |
|---|---|---|---|
| 1-3 | $0 / 108 000 / 216 000 | 0 | `AA948C` |
| 4-6 | $324 000 / 468 000 / 612 000 | 1 | `9696BE` |
| 7-9 | $756 000 / 900 000 / 1 080 000 | 2 | `0A1E28` |
| 10-12 | $1 260 000 / 1 440 000 / 1 620 000 | 3 | `7DC873` |
| 13-15 | $1 836 000 / 2 052 000 / 2 268 000 | 4 | `5A64C8` |
| 16-18 | $2 484 000 / 2 736 000 / 2 988 000 | 5 | `C86E00` (yellow-orange) |
| 19 | $3 276 000 | 6 | `960000` |
| 20 | $3 636 000 | 7 | `000005` (black) |

The stored rank (`player_rank`, attribute 5, 0-based) is recomputed from money at the end of a job;
the suit is taken from the stored rank when the character is created, so a money change shows in
the next job. The script seeds $3 700 000 and rank index 19 (black suit from the first job).

## Results (two instances on one PC, Ranked)

Unlocked on the test profile: 133, 135 (first pickup / trap), 131, 137, 139 (end of the first job),
140 (after the `level_*_completed` seed was added), 134 (end of the campaign). Not yet: 132 (the
campaign was not completed successfully), 136 / 138 (need a Most Wanted capture with a valid mask;
retest pending). 138 additionally needs every Most Wanted captured, i.e. one missing ghost that
spawns in the played location - not set up.

## Most Wanted ghosts: spawn conditions (exact, from the code)

Table object `0x82ABCB08` (20 entries of 116 bytes, filled at startup from `data\mostwantedlist.txt` in MP_COMMON.PODLZX), check `sub_82401D08`. Kill counters: `special_<classTypeIndex + 1>` (view 2 attr 0x04 + index).
All of these must hold: the previous ghost of the chain (`+44`) is captured; the current map is in
the entry's map list (`+60` count, `+64` list; empty for slimers = any map); campaign setting
`+68` (6 = any); and the entry's own requirements:

| Field | Meaning | Read via |
|---|---|---|
| +72 / +76 / +80 | jobs completed at location (+72: 10 library, 20 Times Square, 30 museum, 40 cemetery) of job type (+76: 0 containment, 1 survival, 2 destruction, 3 slime dunk, 4 protection, 5 thief, 6 any) >= +80 | `sub_82451038` |
| +84 | `powerups_used` >= | `sub_82450FD8` |
| +88 | `player_money` >= (float, unused) | `sub_82450A50` |
| +92 | `objects_destroyed` >= (unused) | `sub_82450CA8` |
| +96 | `ghosts_dunks` >= (skipped for the name "PolarSlimer", string 0x82098E4C; `ghosts_dunks` is not saved) | `sub_82450C00` |
| +100 | `ghosts_slime_dunk_wins` >= | `sub_82451008` |
| +36 / +40 | `special_01 + (+36)` >= +40 (per-ghost counter) | `sub_82451190` |
| +104 / +108 | `max_location_money_<+104>` >= +108 | `sub_824511C0` |

| Chain | Ghost | Requirement |
|---|---|---|
| A library | Book of Pain | 1 library job |
| | Captain of the Guard | special_02 >= 20 (Centurions, Paper Constructs) |
| | Olga the Terrible | 5 library jobs |
| | Dredge | 10 library thief jobs |
| B Times Square | Smelly Ned | 5 Times Square containment jobs |
| | Dolnansky the Foreman | powerups used >= 50 |
| | Grimgreave | special_07 >= 20 (Stone Gargoyles) |
| | Binky | 10 Times Square survival jobs |
| C museum | Grundel | 5 museum protection jobs |
| | Sharpshooter Bailey | special_10 >= 15 (Union soldier ghosts) |
| | The Maestro | 10 museum survival jobs |
| | Grand Pappy Sargassi | 15 museum jobs |
| D cemetery | Mad Mad Minimo | max_location_money_cemetery >= 50000 |
| | Darkest | special_14 >= 15 (Black Slime floaters) |
| | The Clawed Menace | special_15 >= 50 (Gravestone Crawlers) |
| | The Uprising | 10 cemetery survival jobs |
| E slimers | Rotten Slimer | special_17 >= 10 (green Slimers) |
| | Wee Slimer | 5 slime dunk job wins |
| | Polar Slimer | none beyond Wee Slimer: its `dunks = 20` is skipped by name (above). The skip came with the title update: the disc's ghost_360_MP.xex (decrypted) has the mostwantedlist parser strings but no "PolarSlimer"; TU2 adds it. At launch Polar needed 20 dunks in a counter that is never saved, which blocked No Job Too Big; the PS3 patch of August 2009 likewise lists a fix for the "capture all Most Wanted ghosts" trophy |
| | Glutton Slimer | 60 jobs of any type at any location. Title bug: `sub_82451038` clamps location -1 to index 0 before its "any location" test, so the original counts Library jobs only; gbmp hooks it to run the dead branch (`job_*_completed` totals, gbmp_stats.cpp) |

The special counters are increased in the same handler as 135 (`sub_823C4848` -> `sub_824012F0`), which also runs for destroyed ghosts (observed: 135 fired after a ghost was only shot down), matching the "destroy enough ..." descriptions. The caller of the handler was not traced.

## Campaign result (132)

The end-of-job hook in `gbmp_trace.cpp` logs `gbmp-ach:` lines. A lost final job gave
`mode 2 result 4 setting 5 fail 1`: 132 needs a won campaign.

The campaign fail flag (`[game+316]`, cleared when a campaign starts in `sub_8240BB78`) is set at the
end of every campaign job (match type `+28504` == 2) by `sub_823C5FA0` / `sub_823C7D80` unless the job
counts as passed: result (`+28508`) 1, or result 2 in any job but type 4, or job type (`+28492`) 1 with
any result. In the logs result 2 is a won job and 3 / 4 lost ones; type 1 is Survival (ends when the team
is down, so it cannot fail a campaign) and type 4 Protection (only result 1 passes; what makes a
Protection job end with 1 instead of 2 was not traced). 132 is checked when the campaign ends
(`r4` != 0) and needs the flag still 0: no failed job in the whole campaign.

## Player Match vs Ranked (2026-11-30)

Fresh profiles (TestPlayer / TestPlayer2), one job of each type; the end-of-job hook now logs the
flags the checks read:

| | Player Match | Ranked |
|---|---|---|
| `stats` (`0x8398D6CC`; 0 = no statistics lookup, every check but 131 sees 0) | 1 | 1 |
| `money` (`[*0x82AC13EC]+59`; 0 = the 131 money check is skipped) | 0 | 1 |
| `kill` (`[*0x82AC5FF0]+200`; non-zero = the ghost handler skips) | 0 | 0 |
| `XSessionWriteStats` / `FlushStats` (career statistics saved) | not called | called |

So the career achievements (131, 134, 135, 137, 139, 140; Most Wanted needs saved statistics too)
progress only in Ranked Matches. 132 (a won campaign) and 133 (8 pickups) were not checked in
Player Match. The achievement texts say so (`launcher/src/achievements_text.h`, same table in
`tools/achievements_mp_only.py`): "Earn more than $100,000 career money in Ranked Matches." etc.;
the launcher rewrites an installed `metadata\achievements.toml` before starting the game.

The post-job "AWARD" on the Round Over screen (e.g. Soul Survivor) is the game's own award, not
an achievement (it counts towards 140).

## Unlock toast in the native renderer

The SDK's toast is drawn by its presenter, which the null driver does not run. `nr_window.cpp`
registers on the achievement manager's notification (`RegisterNotificationCallback`, at the first
frame) and queues a toast; `video.cpp` shows it 1 s (Xbox look) or 3 s (PS3 look) after the unlock, one
after another with a 1 s pause, each 5 s, with
the unlock sound; `toast_bitmap.cpp` draws (GDI+, icons from `metadata\icons`) and places them. The
look follows `gbmp.buttons`:

- `xbox`: the SDK's slide toast (patch 0009): a rounded bar rising at the bottom centre, round icon
  popping once, a light band sweeping across, the SDK's synthesized two-note chime.
- `playstation`: a PS3 trophy notification: dark rounded box at the top right fading in and out,
  square icon, bronze cup + "You have earned a trophy.", the name below; a synthesized trophy sound
  (`tools/trophy_sound.py`: C5 -> C7 -> G5 bell arpeggio over ~0.75 s, pitches and decay measured from
  a reference clip, nothing copied). The PS3 build's trophy set (NPWR00345, from RPCS3's
  `dev_hdd0/home/*/trophy`) has the ten multiplayer trophies at 041..050, all bronze, with the same
  icon art as the 360 achievements.

`ui.achievement_sound` / `ui.achievement_sound_volume` / `ui.achievement_sound_file` apply to both.
`GBMP_TEST_TOAST=N` shows the first N achievements' toasts at start (nothing is unlocked).

## Retest 2026-11-30 (native renderer, Ranked, two instances)

Unlocked on the reseeded test profile: 133, 135, 136 (a Most Wanted capture with 2 seeded captured:
works), 131, 137, 139, 140 at the end of the first job, 134 at the end of the campaign. Not 132 (the
campaign was not won). Toasts seen live, queued one after another.

## Statistics between players (2026-11-30)

In a match only the host calls `XUserReadStats`, for every player's XUID (the client never does), and
the client's achievement checks run on the client with the values the host read: on LIVE they came
from the servers. With a local store the host had nothing for a client, so a client never got a
career achievement (seen: right window, 133 / 135 never came; copying the client's stats file to the
host's root made them come). Now (`gbmp_transport.cpp`, `gbmp_stats`):

- every machine sends its own player's statistics to its peers ("GBMS": on hello / ack and every
  3 s to peers with game traffic); the receiver keeps them in memory for that XUID
  (`stats::SetRemote`, not on its disk) and answers `XUserReadStats` with them;
- every machine's game writes all players' statistics at the end of a job (`XSessionWriteStats` for
  each XUID, on the host and on the clients alike: ach_p1 / ach_p2, duo_ps3 / duo_xbox logs), so each
  player's machine stores its own; another player's values are kept in memory only (not on this disk).
  A first version also forwarded the host's write to the owner ("GBMU"): dropped, the owner writes them
  itself and a forwarded copy could overwrite that;
- a peer that never sent its statistics (older build) is handled as before (the host's disk).
- guard 1 (host): before answering `XUserReadStats`, a player whose statistics have not arrived is
  asked again (a hello, answered with its "GBMS") and waited for: 1 s, or 3 round trips when longer
  (the ping the overlay measures); otherwise answered from this disk with a warning;
- guard 2 (every machine): a write of our own player's statistics whose career money (view 1,
  attribute 6) is below the stored value is not stored (warning in the log): the host read zeros for
  us, and the write would reset the career. Before the exchange this happened to every client: the
  host had no statistics for it, and its game wrote the career back from zero at the end of a job.
- The launcher's profile resets work only while the game is closed; the game then reads and sends the
  reset values, and guard 2 compares with what is on disk now, so it does not undo a reset.

Checked (two instances, PS3 look left, Xbox look right, both seeded): the host read 94 values (both
players); both got 135, 133 and 131 / 137 / 139 / 140 at the end of the job, toasts in both looks.
No statistics were written in that run: the job ended with `r4=0 ... fail=1` (lost), and the title
writes them only after a job that ends with `r4=1` (all earlier logs with writes).

Write path checked (2026-11-30 03:49, Ranked job won: `r4=1 result=2`): both machines called
`XSessionWriteStats` for both XUIDs; each stored its own player's on its own disk and kept the other's
in memory only ("memory only (that player's machine keeps them)"); career money 3 700 000 ->
3 709 515 (host) and 3 714 625 (client); no guard warnings; 2 s later each sent its new statistics to
the other. Guard 1 (waiting for missing statistics) was not exercised (they had arrived long before).
