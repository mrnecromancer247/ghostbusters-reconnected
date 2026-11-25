# 0009 - Sound when an achievement unlocks

Approved by the project owner (2026-11-25). Independent of the other patches.

The Xbox 360 achievement sound and animation belong to the console's dashboard, not to the game
files, and cannot be shipped. This patch plays a sound when the SDK's achievement toast appears:

- `ui.achievement_sound` (bool, default true): on / off.
- `ui.achievement_sound_volume` (0..1, default 0.6): volume of the built-in sound, a synthesized
  soft two-note rising chime (no copied audio).
- `ui.achievement_sound_file` (path): a WAV file of the player's choice played instead (its own
  volume; the slider does not apply).

All three are in the settings overlay (F4, section `ui`). Windows only: `PlaySoundW`, loaded from
`winmm.dll` at first use because the UI library may link only rexbase (link audit).

Files: `include/rex/ui/ui_system.h` (settings), `src/ui/overlay/achievement_sound.h` (new: synthesis
and playback), `src/ui/overlay/achievement_toast.h/.cpp` (play when a toast becomes visible).
