# 0009 - Achievement toast: animation and sound

Approved by the project owner (2026-11-25). Independent of the other patches.

The Xbox 360 achievement animation and sound belong to the console's dashboard, not to the game
files, and are not shipped. This patch gives the SDK's achievement toast its own animation and a
synthesized sound:

- `ui.achievement_toast_style`: `slide` (default) - a rounded bar rises from the bottom edge at the
  bottom centre, the achievement icon pops, a light band sweeps across it once, and after 5 s it
  sinks out again; `classic` - the previous box fading in at the bottom right.
- `ui.achievement_sound` (bool, default true): plays a sound when a toast appears.
- `ui.achievement_sound_volume` (0..1, default 0.6): volume of the built-in sound, two short rounded
  "bloops" gliding upward, the second higher and longer. It was chosen by the owner from candidates
  made by `tools/achievement_sounds.py` (variant `14_bloop_bright`, an approximation by
  description, not the console's audio).
- `ui.achievement_sound_file` (path): a WAV file of the player's choice played instead (its own
  volume; the slider does not apply).

All settings are in the settings overlay (F4, section `ui`) and apply at once. Sound on Windows only:
`PlaySoundW`, loaded from `winmm.dll` at first use because the UI library may link only rexbase
(link audit).

Files: `include/rex/ui/ui_system.h` (settings), `src/ui/overlay/achievement_sound.h` (new: synthesis
and playback), `src/ui/overlay/achievement_toast.h/.cpp` (slide style, sound when a toast appears).
