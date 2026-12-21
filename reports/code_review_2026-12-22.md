# Code review 2026-12-22 (open findings, nothing fixed yet)

Read: `gbmp_transport.cpp`, `gbmp_xnet.inc`, `gbmp_stats.cpp`, `gbmp_frame.cpp`, `gbmp_ghostmove.cpp`,
`gbmp_physsend.cpp`, `gbmp_memfast.cpp`, `gbmp_xctdfix.cpp`, `gbmp_hunteraim.cpp` (all in `work/gbmp/src`).
Not read: the renderer (`nr/`), the launcher, keyboard, `gbmp_golemfix.cpp`, `gbmp_soundguard.cpp` and the rest.

## 1. Physics runs slower than real time below 60 fps

With `gbmp.native_hz` 60 the physics rate is fixed at 120 (`sub_823A10D8` hook in `gbmp_frame.cpp`), and the game
queues two steps of 1 / rate per frame whatever the frame took (`sub_826A0340`, `sub_8269FD78`; see `fps.md`).
At 45 fps that is 0.75 s of physics per second: player movement and ghosts should slow down accordingly.

- From the code, not measured at a low frame rate. The console has the same trait below 30 fps.
- An effect of low fps, not a cause of it.
- Idea: after computeTime set the rate to 2 / dt, clamped to 60..120 (a step never longer than the console's
  1/60 s), so the speed stays right down to 30 fps. Compare running speed with `gbmp.measure` at 60 and 45 fps.

## 2. A failed directory port bind leaves the game without network, silently

`Start()` in `gbmp_transport.cpp` binds UDP 3100 once. When that fails, no session is found or answered and the
player is not told. The log line shows `bind error 0`: `setsockopt` runs before `WSAGetLastError()` is read. After
it, `directory recvfrom error 10022` repeats. Seen twice in aleoo's log (2026-12-13 19:07 and 19:08; the second
time another copy of the game was still running).

- Idea: keep the bind error, retry for a while, tell the player.

## 3. Small

- `gbmp_stats.cpp` `LoadLocked`: `std::stoul` throws on a damaged statistics file, nothing catches it.
- `gbmp_physsend.cpp`: `g_motion` is cleaned only in `Report()`, which runs only with `physics_send_log` on.
- `gbmp_xctdfix.cpp` `DropDeadRecords`: on an unknown record after some were already moved, the table stays half
  compacted. Not seen in any log.

## Checked, no fault found

- `XSessionDelete` unpublishing the session after a host migration: the logged migrations create no new session,
  so nothing newer is unpublished.
- None of the findings explains aleoo's fps dips (`match_2026-12-20.md`).
