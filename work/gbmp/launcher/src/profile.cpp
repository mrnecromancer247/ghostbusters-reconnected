// gbmp_launcher - local profile data (see profile.h).

#include "profile.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <sstream>

#define TOML_EXCEPTIONS 0
#include <toml.hpp>

namespace launcher {

// Money thresholds: rank table 0x82ABF364 (28-byte records, first field). Names: the PlayerRank_*
// string ids the pointer table 0x82ABF2B4 lists in rank order, written as words.
const Rank kRanks[20] = {
    {0, "Intern Ghostbuster"},          {108000, "Rookie"},
    {216000, "Greenhorn"},              {324000, "Supernatural Investigator"},
    {468000, "Novice Ghostbuster"},     {612000, "Paranormal Examiner"},
    {756000, "Slime Collector"},        {900000, "Spook Spotter"},
    {1080000, "Spirit Trapper"},        {1260000, "Ghostbuster"},
    {1440000, "Proton Slinger"},        {1620000, "Slimer Snagger"},
    {1836000, "Phantom Blaster"},       {2052000, "Ecto Exterminator"},
    {2268000, "Elite Ghostbuster"},     {2484000, "Wraith Wrangler"},
    {2736000, "Soul Hunter"},           {2988000, "Specter Slayer"},
    {3276000, "Defender of New York"},  {3636000, "Ghostbuster of the Year"},
};

// Most Wanted table 0x82ABCB08 in index order (= bit order), four chains of four plus the slimers.
const MostWantedGhost kMostWanted[20] = {
    {"Book of Pain", "Library"},           {"Captain of the Guard", "Library"},
    {"Olga the Terrible", "Library"},      {"Dredge", "Library"},
    {"Smelly Ned", "Times Square"},        {"Dolnansky the Foreman", "Times Square"},
    {"Grimgreave", "Times Square"},        {"Binky", "Times Square"},
    {"Grundel", "Museum"},                 {"Sharpshooter Bailey", "Museum"},
    {"The Maestro", "Museum"},             {"Grand Pappy Sargassi", "Museum"},
    {"Mad Mad Minimo", "Cemetery"},        {"Darkest", "Cemetery"},
    {"The Clawed Menace", "Cemetery"},     {"The Uprising", "Cemetery"},
    {"Rotten Slimer", "Slimers"},          {"Wee Slimer", "Slimers"},
    {"Polar Slimer", "Slimers"},           {"Glutton Slimer", "Slimers"},
};

int RankForMoney(int64_t money) {
  int r = 0;
  for (int i = 0; i < 20; ++i)
    if (money >= kRanks[i].money) r = i;
  return r;
}

fs::path StatsPath(const fs::path& user_root, uint64_t xuid) {
  return user_root / "gbmp_stats2" / std::format("{:016X}.txt", xuid);
}

namespace {

fs::path AchievementsPath(const fs::path& user_root) {
  return user_root / "achievements" / std::format("{:08X}.toml", kTitleId);
}

int64_t ValueOf(const std::string& hex32) {
  // XUSER_DATA: type byte, 7 padding bytes, 8-byte value (big endian, LONG / LONGLONG)
  const uint8_t type = static_cast<uint8_t>(std::stoul(hex32.substr(0, 2), nullptr, 16));
  const uint64_t v = std::stoull(hex32.substr(16, 16), nullptr, 16);
  if (type == 1) return static_cast<int32_t>(v >> 32);  // XUSER_DATA_TYPE_INT32 sits in the first 4 bytes
  return static_cast<int64_t>(v);
}

struct StatLines {
  std::vector<std::pair<StatKey, std::string>> lines;
};

bool ReadStats(const fs::path& path, StatLines& out, std::string& error) {
  std::ifstream f(path);
  if (!f) return true;  // no file = no statistics yet
  std::string line;
  int n = 0;
  while (std::getline(f, line)) {
    ++n;
    std::istringstream in(line);
    std::string v, c, h;
    if (!(in >> v >> c >> h)) continue;
    if (h.size() != 32 || h.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
      error = std::format("{}: bad value on line {}", path.string(), n);
      return false;
    }
    out.lines.emplace_back(StatKey{static_cast<uint32_t>(std::stoul(v, nullptr, 16)),
                                   static_cast<uint16_t>(std::stoul(c, nullptr, 16))},
                           h);
  }
  return true;
}

bool WriteStats(const fs::path& path, const StatLines& in, std::string& error) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  const fs::path tmp = path.string() + ".tmp";
  {
    std::ofstream f(tmp, std::ios::trunc);
    if (!f) {
      error = "cannot write " + tmp.string();
      return false;
    }
    for (const auto& [k, h] : in.lines) f << std::format("{:08X} {:04X} {}\n", k.view, k.attr, h);
  }
  fs::rename(tmp, path, ec);
  if (ec) {
    error = ec.message();
    return false;
  }
  return true;
}

}  // namespace

bool Profile::Load(const fs::path& user_root, const fs::path& metadata_root, uint64_t xuid, std::string& error) {
  raw_.clear();
  values_.clear();
  achievements_.clear();
  stats_file_ = StatsPath(user_root, xuid);
  achievements_file_ = AchievementsPath(user_root);

  StatLines sf;
  if (!ReadStats(stats_file_, sf, error)) return false;
  for (const auto& [k, h] : sf.lines) {
    raw_[k] = h;
    values_[k] = ValueOf(h);
  }

  // Achievement list: metadata\achievements.toml (only the multiplayer ones are listed).
  const fs::path meta = metadata_root / "achievements.toml";
  if (auto r = toml::parse_file(meta.u8string())) {
    if (auto arr = r.table()["achievements"].as_array()) {
      for (auto& node : *arr) {
        auto* t = node.as_table();
        if (!t) continue;
        Achievement a;
        a.id = static_cast<uint32_t>((*t)["id"].value_or(int64_t{0}));
        a.label = (*t)["label"].value_or(std::string{});
        a.description = (*t)["description"].value_or(std::string{});
        a.gamerscore = static_cast<int>((*t)["gamerscore"].value_or(int64_t{0}));
        const std::string icon = (*t)["icon_path"].value_or(std::string{});
        if (!icon.empty()) a.icon = metadata_root / fs::path(reinterpret_cast<const char8_t*>(icon.c_str()));
        achievements_.push_back(std::move(a));
      }
    }
  } else if (fs::exists(meta)) {
    error = std::format("{}: {}", meta.string(), r.error().description());
    return false;
  }
  if (fs::exists(achievements_file_)) {
    auto r = toml::parse_file(achievements_file_.u8string());
    if (!r) {
      error = std::format("{}: {}", achievements_file_.string(), r.error().description());
      return false;
    }
    if (auto unlocked = r.table()["unlocked"].as_table()) {
      for (auto& a : achievements_) {
        if (auto e = (*unlocked)[std::to_string(a.id)].as_table()) {
          a.unlocked = true;
          a.filetime = static_cast<uint64_t>((*e)["filetime"].value_or(int64_t{0}));
        }
      }
    }
  }
  return true;
}

int64_t Profile::Value(StatKey k) const {
  auto it = values_.find(k);
  return it == values_.end() ? 0 : it->second;
}

bool Profile::MostWantedCaptured(int index) const {
  if (index < 18) return (Value(kStatMostWanted) >> index) & 1;
  return (Value(kStatMostWanted2) >> (index - 18)) & 1;
}

int Profile::MostWantedCount() const {
  int n = 0;
  for (int i = 0; i < 20; ++i) n += MostWantedCaptured(i);
  return n;
}

const char* ResetName(ResetKind k) {
  switch (k) {
    case ResetKind::kAll: return "all";
    case ResetKind::kStatistics: return "statistics";
    case ResetKind::kAchievements: return "achievements";
    case ResetKind::kMostWanted: return "mostwanted";
    case ResetKind::kMoneyRank: return "money-rank";
  }
  return "reset";
}

bool Backup(const fs::path& user_root, const fs::path& backups, const std::string& what, fs::path& out,
            std::string& error) {
  SYSTEMTIME t;
  GetLocalTime(&t);
  out = backups / std::format("{:04}{:02}{:02}-{:02}{:02}{:02}-{}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                              t.wSecond, what);
  std::error_code ec;
  fs::create_directories(out, ec);
  if (ec) {
    error = ec.message();
    return false;
  }
  const fs::path stats = user_root / "gbmp_stats2";
  if (fs::exists(stats)) {
    fs::copy(stats, out / "gbmp_stats2", fs::copy_options::recursive, ec);
    if (ec) {
      error = "backup of statistics: " + ec.message();
      return false;
    }
  }
  const fs::path ach = AchievementsPath(user_root);
  if (fs::exists(ach)) {
    fs::create_directories(out / "achievements", ec);
    fs::copy_file(ach, out / "achievements" / ach.filename(), ec);
    if (ec) {
      error = "backup of achievements: " + ec.message();
      return false;
    }
  }
  std::ofstream(out / "README.txt") << "gbmp profile backup. To restore, copy these folders into "
                                    << user_root.string() << " while the game is closed.\n";
  return true;
}

bool Reset(const fs::path& user_root, uint64_t xuid, ResetKind kind, std::string& error) {
  std::error_code ec;
  const fs::path stats = StatsPath(user_root, xuid);
  if (kind == ResetKind::kAll || kind == ResetKind::kStatistics) {
    fs::remove(stats, ec);
    if (ec) {
      error = ec.message();
      return false;
    }
  }
  if (kind == ResetKind::kAll || kind == ResetKind::kAchievements) {
    fs::remove(AchievementsPath(user_root), ec);
    if (ec) {
      error = ec.message();
      return false;
    }
  }
  if (kind == ResetKind::kMostWanted || kind == ResetKind::kMoneyRank) {
    StatLines sf;
    if (!ReadStats(stats, sf, error)) return false;
    std::vector<StatKey> keys = kind == ResetKind::kMostWanted
                                    ? std::vector<StatKey>{kStatMostWanted, kStatMostWantedDlc, kStatMostWanted2}
                                    : std::vector<StatKey>{kStatRank, kStatMoney};
    for (auto& [k, h] : sf.lines)
      if (std::find(keys.begin(), keys.end(), k) != keys.end()) h = h.substr(0, 16) + std::string(16, '0');
    if (!WriteStats(stats, sf, error)) return false;
  }
  return true;
}

bool MoveStatistics(const fs::path& user_root, uint64_t old_xuid, uint64_t new_xuid, std::string& error) {
  const fs::path from = StatsPath(user_root, old_xuid), to = StatsPath(user_root, new_xuid);
  if (!fs::exists(from)) return true;
  std::error_code ec;
  fs::remove(to, ec);
  fs::rename(from, to, ec);
  if (ec) {
    error = ec.message();
    return false;
  }
  return true;
}

}  // namespace launcher
