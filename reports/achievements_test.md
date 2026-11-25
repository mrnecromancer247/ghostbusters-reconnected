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
| 134 | Payday! | `top_earner_campaign` == 15 | end of a campaign |
| 135 | It's a Living | `ghosts_trapped` >= 50 | ghost trapped (`sub_823C4848`) |
| 136 | Wanted! | >= 3 Most Wanted captured | Most Wanted ghost trapped |
| 137 | Employee of the Month | `top_earner_job` has >= 6 bits | end of a job |
| 138 | No Job Too Big | all Most Wanted captured | Most Wanted ghost trapped |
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
