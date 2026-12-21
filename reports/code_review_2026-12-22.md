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

# Second pass, same day: renderer, remaining hooks, launcher

Read: the draw worker, frame end / present, periodic work and timing logs of `nr/ng2/gpu/video.cpp` (not the whole
file), `nr_window.cpp`, the small hooks, the launcher's updater, installer, profile and settings. Not read: the rest
of `video.cpp`, `interp.cpp`, `fsr.cpp`, `dlss.cpp`, `toast_bitmap.cpp`, `gbmp_effects.cpp`, `gbmp_camera.cpp`, the
trace files, the launcher's `ui.cpp`, `shader_cache.cpp`, `system_info.cpp`, `nvidia_profile.cpp`.

## 4. A folder name outside the Windows code page stops the launcher and the game

`std::filesystem::path::string()` throws when the path has a letter the system's code page lacks (checked with a
small program, code page 1251: Latin and Cyrillic folders pass, Japanese and "José" throw). Nothing catches it. The
executables have no `activeCodePage` UTF-8 manifest. Places that run on every start or save: `main.cpp`
`ApplyTitleDefaults` (`root.string()`), `nr_window.cpp` `Ready()` (`cache.string()`), the launcher's
`settings.cpp` `Save` / `SaveNativeGraphics`, `install.cpp` `Run` (`out.string() + ".part"`), `profile.cpp`
`WriteStats`. From the code: neither the launcher nor the game has been run from such a folder.

- Idea: append to the path itself (`tmp += ".tmp"`), pass UTF-8 text (`u8string`) to settings and logs; or a
  manifest with `activeCodePage` UTF-8 for the three executables. Test from a folder with such a name.

## 5. Small

- Launcher `WriteStats`, `Save`, `SaveNativeGraphics`: the write's result is not checked before the rename, so a
  full disk can replace a good file with a cut one (the statistics too, on a Most Wanted or money reset).
- Updater, comparing files: a directory read error ends the loop and the update goes on with the files found so far.
- `shader_cache_file.cpp`: sizes from the file's header are used unchecked; a damaged file can throw.
- `gbmp_menu_exit.cpp`: the text "Are you sure want to quit?" lacks "you".

## aleoo's dips

- Not a frame counter: median period 1965 / 1948 frames on 12-13, 1729 / 1747 on 12-20 (34 s and 30-31 s).
- Input Latency is Standard in her log, so the renderer's 5 s pauses do not run. No fault found in the draw worker.
- No test build is needed for the next step: `tools/diag/GBReconnected_diag.bat` (with `gpu_3d_log.ps1`) works with
  the released exe and logs GPU ms a frame, CPU by thread, long frames, GPU clocks and the clock limit reasons. It
  does not log CPU clocks. Its thread scan makes a short hitch every 5 s.
