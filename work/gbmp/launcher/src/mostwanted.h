// gbmp_launcher - the Most Wanted ghosts as the game shows them: its pictures (art\ui_tw\MW_*.tex in
// MP_XB2PKGART.PODLZX, read from the player's game folder, never shipped) and the conditions under
// which each one appears (the game's data\mostwantedlist.txt in MP_COMMON.PODLZX, checked by
// sub_82401D08; reports/achievements_test.md "Most Wanted ghosts").
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace launcher {

// Job types in the order of the level_<location>_<job>_completed statistics and of the bits of
// top_earner_job.
extern const char* const kJobTypes[6];
// Locations (codes A..D) in the order of the level_* statistics and of top_earner_campaign.
extern const char* const kLocations[4];

struct MostWantedRule {
  const char* file;     // picture: art\ui_tw\<file>.tex
  int previous;         // killOtherMW: index of the ghost that must be captured first, -1 none
  int location;         // locationCode: 0..3 (A..D), -1 = any map
  int job_type;         // jobType: 0..5, -1 = any type
  int jobs;             // numJobsCompleted (at `location`; any location counts Library jobs, see .cpp)
  int kill_index;       // classTypeIndex: statistic special_<n+1>, -1 none
  int kills;            // numKilled
  const char* kill_what;
  int powerups;         // equipmentPowerups: powerups_used
  int location_money;   // locationMoney: max_location_money_<location>
  int dunk_wins;        // slimeDunksWon: ghosts_slime_dunk_wins
  int dunks;            // dunks: ghosts_dunks (not a saved statistic)
};
extern const MostWantedRule kMostWantedRules[20];

struct Picture {
  int width = 0, height = 0;
  std::vector<uint8_t> rgba;
};

/** The 20 pictures (kMostWantedRules order) and the game's "busted" check mark; false with error when
 *  the archive cannot be read (the pictures that were found are kept). */
bool LoadMostWantedPictures(const std::filesystem::path& game_root, std::vector<Picture>& ghosts, Picture& busted,
                            std::string& error);

/** An Xbox 360 texture file (.tex: width/height at 0x1C, DXT1 or DXT5 tiled data from 0x34) to RGBA. */
bool DecodeTex(const std::vector<uint8_t>& file, Picture& out);

}  // namespace launcher
