// gbmp_launcher - the player's local data written by GBReconnected.exe under app.user_root:
//  - gbmp_stats2\<XUID>.txt: LIVE statistics (gbmp_stats.cpp), "<view> <attribute> <XUSER_DATA hex>"
//  - achievements\494707F4.toml: unlocked achievements (SDK)
// and the game facts needed to show them (reports\launcher.md "Profile data"):
//  - view 1 / view 2 attribute of each persisted statistic (registration order, tools\stat_names.py)
//  - hunter ranks: money thresholds (table 0x82ABF364) and names (PlayerRank_* ids, 0x82ABF2B4)
//  - Most Wanted: bit n of mostwanted_ghost_captured (n < 18) / bit n-18 of ..._captured2 (n < 20),
//    n = index in the Most Wanted table (sub_82452DB0)
// Only touched while GBReconnected.exe is not running.
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace launcher {

namespace fs = std::filesystem;

constexpr uint32_t kTitleId = 0x494707F4;

struct StatKey {
  uint32_t view;
  uint16_t attr;
  auto operator<=>(const StatKey&) const = default;
};

// Persisted statistics used by the launcher (view, attribute).
constexpr StatKey kStatRank{1, 0x05};              // player_rank (0-based)
constexpr StatKey kStatMoney{1, 0x06};             // player_money (career, Ranked)
constexpr StatKey kStatGhostsTrapped{1, 0x0D};     // ghosts_trapped
constexpr StatKey kStatMostWanted{1, 0x0F};        // mostwanted_ghost_captured
constexpr StatKey kStatMostWantedDlc{1, 0x10};     // mostwanted_ghost_captured_dlc
constexpr StatKey kStatMostWanted2{2, 0x18};       // mostwanted_ghost_captured2
constexpr StatKey kStatJobsFirst{1, 0x11};         // job_containment_completed .. job_thieves_completed (0x16)
constexpr StatKey kStatTopEarnerCampaign{1, 0x3B}; // top_earner_campaign
constexpr StatKey kStatAwardsFirst{1, 0x02};       // player_awards1 .. player_awards3 (0x04), one bit per award
constexpr StatKey kStatLevelsFirst{1, 0x1B};       // level_<location>_<job>_completed: 4 locations x 6 jobs (.. 0x32)
constexpr StatKey kStatLevelCompleteFirst{1, 0x33}; // level_complete_A .. _D (0x36): a bit per map and job type
constexpr StatKey kStatTopEarnerJob{1, 0x3C};      // top_earner_job (bit per job type)
constexpr StatKey kStatPowerupsUsed{2, 0x03};      // which_powerups_used (bit per pickup)

struct Rank {
  int64_t money;
  const char* name;
};
extern const Rank kRanks[20];
/** 0-based rank for an amount of money (what the title stores at the end of a job). */
int RankForMoney(int64_t money);

struct MostWantedGhost {
  const char* name;
  const char* chain;  // location of its chain
};
extern const MostWantedGhost kMostWanted[20];

struct Achievement {
  uint32_t id = 0;
  std::string label;
  std::string description;
  int gamerscore = 0;
  fs::path icon;
  bool unlocked = false;
  uint64_t filetime = 0;
};

class Profile {
 public:
  /** Reads the statistics of `xuid` and the achievements; returns false with error on bad files. */
  bool Load(const fs::path& user_root, const fs::path& metadata_root, uint64_t xuid, std::string& error);

  bool Has(StatKey k) const { return values_.count(k) != 0; }
  int64_t Value(StatKey k) const;
  bool MostWantedCaptured(int index) const;
  int MostWantedCount() const;
  const std::vector<Achievement>& Achievements() const { return achievements_; }
  size_t StatCount() const { return values_.size(); }
  fs::path StatsFile() const { return stats_file_; }
  fs::path AchievementsFile() const { return achievements_file_; }

 private:
  std::map<StatKey, std::string> raw_;  // XUSER_DATA hex as stored
  std::map<StatKey, int64_t> values_;
  std::vector<Achievement> achievements_;
  fs::path stats_file_, achievements_file_;
};

enum class ResetKind { kAll, kStatistics, kAchievements, kMostWanted, kMoneyRank };
const char* ResetName(ResetKind k);

/** Copies the statistics folder and the achievements file to backups\<time>-<what>; returns the folder. */
bool Backup(const fs::path& user_root, const fs::path& backups, const std::string& what, fs::path& out,
            std::string& error);

/** Resets part of the profile of `xuid` (after a Backup). */
bool Reset(const fs::path& user_root, uint64_t xuid, ResetKind kind, std::string& error);

/** Moves gbmp_stats2\<old>.txt to <new>.txt (an existing target is replaced; Backup first). */
bool MoveStatistics(const fs::path& user_root, uint64_t old_xuid, uint64_t new_xuid, std::string& error);

fs::path StatsPath(const fs::path& user_root, uint64_t xuid);

}  // namespace launcher
