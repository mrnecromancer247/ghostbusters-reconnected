// gbmp launcher / setup: the achievement texts of metadata\achievements.toml without "Xbox LIVE" and
// with where they can be earned: 132, 133 and 135 in any match, the others in Ranked Matches only. Career
// statistics (money, ghosts, jobs) are saved only in Ranked Matches (reports/achievements_test.md).
// Same table in tools/achievements_mp_only.py. The setup runs it after reading the achievements; the
// launcher on the way to the game, for copies installed before.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

// art/platinum_141.png, embedded by CMakeLists.txt (cmake/embed_file.cmake).
extern const uint8_t g_icon_141[];
extern const size_t g_icon_141_size;

namespace launcher {

// The title's English descriptions, those of the "online" build and of gbmp 1.0.0 .. 1.0.3 -> the new
// text, which says where each can be earned. Player Matches save no career, so only what can be done
// within one match counts there: 132 (no statistic), 133 and 135 (checked against the career plus the
// match; both seen unlocking in a Player Match). 131 and 140 are checked (sub_823C0A30) only with a flag
// set in Ranked Matches only, which also starts the Most Wanted ghosts (136, 138); 134, 137 and 139 need
// several campaigns or jobs of saved career.
inline const std::pair<const char*, const char*> kAchievementTexts[] = {
    {"More than $100,000 earned in Xbox LIVE.",
     "Earn more than $100,000 career money. Ranked Matches only."},
    {"More than $100,000 earned online.",
     "Earn more than $100,000 career money. Ranked Matches only."},
    {"Earn more than $100,000 career money in Ranked Matches.",
     "Earn more than $100,000 career money. Ranked Matches only."},
    {"Successfully complete one Xbox LIVE campaign.",
     "Successfully complete one campaign. Player or Ranked Match."},
    {"Successfully complete one online campaign.",
     "Successfully complete one campaign. Player or Ranked Match."},
    {"Successfully complete one campaign.",
     "Successfully complete one campaign. Player or Ranked Match."},
    {"Use one of every pickup (both power-ups and equipment).",
     "Use one of every pickup (both power-ups and equipment). Player or Ranked Match."},
    {"Be the overall top earner in each Xbox LIVE campaign setting.",
     "Be the overall top earner in each campaign setting. Ranked Matches only."},
    {"Be the overall top earner in each online campaign setting.",
     "Be the overall top earner in each campaign setting. Ranked Matches only."},
    {"Be the overall top earner in each campaign setting in Ranked Matches.",
     "Be the overall top earner in each campaign setting. Ranked Matches only."},
    {"Be the overall top earner in each campaign setting. Player or Ranked Match.",
     "Be the overall top earner in each campaign setting. Ranked Matches only."},
    {"Trap over 50 ghosts in your Xbox LIVE Ghostbusting career.",
     "Trap or destroy 50 ghosts. Player or Ranked Match."},
    {"Trap over 50 ghosts in your online Ghostbusting career.",
     "Trap or destroy 50 ghosts. Player or Ranked Match."},
    {"Trap or destroy 50 ghosts in Ranked Matches.",
     "Trap or destroy 50 ghosts. Player or Ranked Match."},
    {"Defeat three Most Wanted Ghosts.",
     "Defeat three Most Wanted Ghosts. Ranked Matches only."},
    {"Defeat three Most Wanted Ghosts. Player or Ranked Match.",
     "Defeat three Most Wanted Ghosts. Ranked Matches only."},
    {"Be top earner in each Xbox LIVE job type.",
     "Be top earner in each job type. Ranked Matches only."},
    {"Be top earner in each online job type.",
     "Be top earner in each job type. Ranked Matches only."},
    {"Be top earner in each job type in Ranked Matches.",
     "Be top earner in each job type. Ranked Matches only."},
    {"Be top earner in each job type. Player or Ranked Match.",
     "Be top earner in each job type. Ranked Matches only."},
    {"Defeat all Most Wanted Ghosts.",
     "Defeat all Most Wanted Ghosts. Ranked Matches only."},
    {"Defeat all Most Wanted Ghosts. Player or Ranked Match.",
     "Defeat all Most Wanted Ghosts. Ranked Matches only."},
    {"Successfully complete each Xbox LIVE job in every location.",
     "Successfully complete each job in every location. Ranked Matches only."},
    {"Successfully complete each online job in every location.",
     "Successfully complete each job in every location. Ranked Matches only."},
    {"Successfully complete each job in every location in Ranked Matches.",
     "Successfully complete each job in every location. Ranked Matches only."},
    {"Successfully complete each job in every location. Player or Ranked Match.",
     "Successfully complete each job in every location. Ranked Matches only."},
    {"Get over $2,500,000 in Xbox LIVE, over 30 post-job awards, 50 jobs completed.",
     "Get over $2,500,000, over 30 post-job awards and 50 completed jobs. Ranked Matches only."},
    {"Get over $2,500,000 online, over 30 post-job awards, 50 jobs completed.",
     "Get over $2,500,000, over 30 post-job awards and 50 completed jobs. Ranked Matches only."},
    {"Get over $2,500,000, over 30 post-job awards and 50 completed jobs in Ranked Matches.",
     "Get over $2,500,000, over 30 post-job awards and 50 completed jobs. Ranked Matches only."},
};

/** Rewrites the file only when it changes; false when it cannot be read or written. */
inline bool RenameXboxInAchievements(const std::filesystem::path& toml) {
  std::string text;
  {
    std::ifstream in(toml, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    text = ss.str();
  }
  const std::string before = text;
  auto replace_all = [&](const std::string& from, const std::string& to) {
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
      text.replace(at, from.size(), to);
  };
  for (const auto& [from, to] : kAchievementTexts) replace_all(std::string("\"") + from + "\"", std::string("\"") + to + "\"");
  // Anything else (another language, a text not in the table).
  replace_all(" in Xbox LIVE", " online");
  replace_all("Xbox LIVE", "online");
  if (text == before) return true;
  std::ofstream o(toml, std::ios::binary | std::ios::trunc);
  o << text;
  return static_cast<bool>(o);
}

// Achievement 141, added by this package (not the title's): "Who You Gonna Call?", unlocked by the game
// (src/nr/nr_window.cpp) once 131..140 all are. Listed last; its icon is ours (art/platinum_141.png).
inline constexpr unsigned kMasterAchievementId = 141;
inline constexpr char kMasterAchievementEntry[] =
    "\n"
    "[[achievements]]\n"
    "id                    = 141\n"
    "label                 = \"Who You Gonna Call?\"\n"
    "description           = \"Become an absolute Ghostbuster: earn all the others.\"\n"
    "unachieved_description = \"Become an absolute Ghostbuster: earn all the others.\"\n"
    "gamerscore            = 0\n"
    "image_id              = 141\n"
    "icon_path             = \"icons/141.png\"\n"
    "flags                 = 9\n";

/** Adds achievement 141 to achievements.toml (at the end) and its icon, when missing. */
inline bool AddMasterAchievement(const std::filesystem::path& toml) {
  std::string text;
  {
    std::ifstream in(toml, std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    text = ss.str();
  }
  std::error_code ec;
  const std::filesystem::path icon = toml.parent_path() / "icons" / "141.png";
  if (!std::filesystem::exists(icon, ec)) {
    std::filesystem::create_directories(icon.parent_path(), ec);
    std::ofstream o(icon, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(g_icon_141), static_cast<std::streamsize>(g_icon_141_size));
  }
  if (text.find("id                    = 141") != std::string::npos) return true;
  std::ofstream o(toml, std::ios::binary | std::ios::app);
  o << kMasterAchievementEntry;
  return static_cast<bool>(o);
}

/** The texts without "Xbox LIVE", then achievement 141. */
inline bool UpdateAchievementList(const std::filesystem::path& toml) {
  const bool renamed = RenameXboxInAchievements(toml);
  return AddMasterAchievement(toml) && renamed;
}

}  // namespace launcher
