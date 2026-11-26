# 0012 - `only_listed` in achievements.toml

Approved by the project owner (2026-11-25). Apply after 0010 (same function).

The runtime builds the achievement list from the title's XDBF and then applies `achievements.toml`
on top of it: the file can change or add entries but not remove them. The multiplayer executable
carries the metadata of all 50 Ghostbusters achievements, while the MP title awards only ids
131..140, so the achievements overlay (F7) listed 40 that can never unlock and counted x / 50.

A top-level `only_listed = true` in `achievements.toml` (before the first `[[achievements]]`) now
makes the file the whole list: XDBF entries missing from it are dropped. Without the key nothing
changes. `tools/achievements_mp_only.py` writes the key together with the 10 MP entries.

File: `src/xam/achievement_manager.cpp`.
