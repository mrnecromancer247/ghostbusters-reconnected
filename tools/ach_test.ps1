# Achievement test profile: a fresh user root (all achievements locked) whose Xbox LIVE career
# statistics already meet the thresholds of the multiplayer achievements, so the title's own checks
# award them in the first job. The real profiles (work\user_inst*) are not touched.
# usage: powershell -File tools\ach_test.ps1 [-Keep] [-Scale 1] [-NoClient] [-Native] [-Extra "..."]
#   -Keep: reuse the profile (no reseed). Money and most checks need a Ranked Match, which needs two
#   players, so a client (instance 1, its own normal profile) is started too unless -NoClient.
#   -Native: native renderer (gpu.driver=null + nr_primary). -Extra: more flags for both instances.
#   Vibration and decouple are always off in test runs.
#   -SeedClient: the client gets its own seeded test profile too (work\user_achtest2, AchTest2) instead
#   of its normal one. -HostExtra / -ClientExtra: flags for one instance (e.g. --gbmp.buttons=playstation).
#
# How the title decides (see reports/achievements_test.md): stats are registered by name; persisted
# ones are packed in registration order into LIVE view 1 attributes 1..61, then view 2.
#   131 Loans Paid Off      player_money >= 100000                (end of a job)
#   134 Payday!             top_earner_campaign == 15             (end of a job)
#   137 Employee of Month   top_earner_job has >= 6 bits          (end of a job)
#   139 Gozer's Most Wanted level_complete_A..D cover each level  (end of a job)
#   140 Overachiever        money >= 2500000, >= 30 awards, >= 50 jobs (end of a job; jobs are
#                           summed from level_*_completed)
#   135 It's a Living       ghosts_trapped >= 50                  (when a ghost is trapped)
#   136 Wanted!             >= 3 Most Wanted captured             (when a Most Wanted ghost is trapped)
#   138 No Job Too Big      all Most Wanted captured              (when a Most Wanted ghost is trapped)
#   132 and 134 are checked only when a whole campaign ends.
#   133 Egon's Guinea Pig   which_powerups_used has >= 8 bits     (when a pickup is used)
#   132 On the Payroll      complete one campaign                 (not seeded)
param([switch]$Keep, [int]$Scale = 1, [switch]$NoClient, [switch]$Native, [string]$Extra = "",
      [switch]$SeedClient, [string]$HostExtra = "", [string]$ClientExtra = "")
$root = "D:\DEV\GB360_MP_recompilation_ReXGlue"
$user = "$root\work\user_achtest"
$xuid = "0009000047420077"
$user2 = "$root\work\user_achtest2"
$xuid2 = "0009000047420078"

function Seed([string]$user, [string]$xuid) {
  if (Test-Path $user) { Remove-Item -Recurse -Force $user }
  New-Item -ItemType Directory -Force "$user\gbmp_stats2" | Out-Null
  Copy-Item -Recurse "$root\work\gbmp\out\build\win-amd64-sdk\Release\user\494707F4" $user
  # "<view> <attribute> <XUSER_DATA>": type 02 (INT64), 7 pad bytes, 64-bit value.
  function Line([int]$view, [int]$attr, [uint64]$value) {
    "{0:X8} {1:X4} 02{2}{3:X16}" -f $view, $attr, "00000000000000", $value
  }
  $lines = @(
    (Line 1 0x01 1002),          # stats_version (as written by the title)
    (Line 1 0x02 2147483647),    # player_awards1
    (Line 1 0x03 2147483647),    # player_awards2
    (Line 1 0x04 2147483647),    # player_awards3
    (Line 1 0x05 19),            # player_rank: 0-based, 19 = rank 20 (black suit)
    (Line 1 0x06 3700000),       # player_money (rank 20 starts at 3636000)
    (Line 1 0x0D 60),            # ghosts_trapped
    (Line 1 0x0F 3),             # mostwanted_ghost_captured: 2 ghosts; bits 0..20 of captured | captured2 << 18 are valid
    (Line 1 0x11 9), (Line 1 0x12 9), (Line 1 0x13 9),   # job_containment / survival / destruction
    (Line 1 0x14 9), (Line 1 0x15 9), (Line 1 0x16 9),   # job_slimedunk / protection / thieves
    # level_<location>_<job>_completed (4 locations x 6 jobs, attributes 0x1B..0x32): the
    # "50 jobs" of 140 is summed from these, not from job_*_completed.
    @(0x1B..0x32 | ForEach-Object { Line 1 $_ 9 }),
    (Line 1 0x33 4294967295), (Line 1 0x34 4294967295),  # level_complete_A / B
    (Line 1 0x35 4294967295), (Line 1 0x36 4294967295),  # level_complete_C / D
    (Line 1 0x3B 15),            # top_earner_campaign
    (Line 1 0x3C 0x3F),          # top_earner_job
    (Line 2 0x03 0xFF),          # which_powerups_used
    (Line 2 0x14 9),             # special_17: Rotten Slimer counter (slimers trapped); appears at 10
    (Line 2 0x18 0)              # mostwanted_ghost_captured2
  )
  Set-Content -Encoding ascii -Path "$user\gbmp_stats2\$xuid.txt" -Value ($lines | ForEach-Object { $_ })
  "profile seeded: $user"
}
if (-not $Keep) {
  Seed $user $xuid
  if ($SeedClient) { Seed $user2 $xuid2 }
}

$net = "--kernel.headless=true --gbmp.bind_ip=127.0.0.1 --gbmp.public_ip=127.0.0.1 --gpu.resolution_scale_x=$Scale --gpu.resolution_scale_y=$Scale --hid.vibration=false --gbmp.decouple=false"
if ($Native) { $net += " --gpu.driver=null --gbmp.nr_primary=true" }
if ($Extra) { $net += " $Extra" }
powershell -File "$root\run_gbmp.ps1" -Name ach_test_i0 -Instance 0 -UserRoot $user -Seconds 14400 -NoWait -X 0 -Y 40 `
  -Extra "$net --gbmp.net_mode=host --gbmp.xuid=0x$xuid --gbmp.gamertag=AchTest $HostExtra"
if (-not $NoClient) {
  Start-Sleep 4
  $client = "$net --gbmp.net_mode=join --gbmp.join=127.0.0.1:3100 $ClientExtra"
  if ($SeedClient) {
    powershell -File "$root\run_gbmp.ps1" -Name ach_test_i1 -Instance 1 -UserRoot $user2 -Seconds 14400 -NoWait `
      -X 960 -Y 40 -Extra "$client --gbmp.xuid=0x$xuid2 --gbmp.gamertag=AchTest2"
  } else {
    powershell -File "$root\run_gbmp.ps1" -Name ach_test_i1 -Instance 1 -Seconds 14400 -NoWait -X 960 -Y 40 `
      -Extra $client
  }
}
