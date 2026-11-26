# 0010 - Achievement icon paths relative to achievements.toml

Approved by the project owner (2026-11-25). Independent of the other patches.

`rexglue init achievements` writes `icon_path = "icons/<id>.png"`, relative to the metadata
directory, but `AchievementManager::LoadMetadataFile` kept the path as written and
`TitleContext::GetAchievementIcon` opened it relative to the process working directory (the
executable's folder). No icon was ever found: the achievement toast and the achievements overlay
showed no pictures. Relative paths are now resolved against the directory of `achievements.toml`.

File: `src/xam/achievement_manager.cpp`.
