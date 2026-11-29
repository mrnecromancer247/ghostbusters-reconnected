// gbmp launcher / setup: the achievement texts of metadata\achievements.toml without "Xbox LIVE" and
// with where they can be earned. Career statistics (money, ghosts, jobs) are saved only in Ranked
// Matches (XSessionWriteStats), and the money check (131) runs only there (reports/achievements_test.md).
// Same table in tools/achievements_mp_only.py. The setup runs it after reading the achievements; the
// launcher on the way to the game, for copies installed before.
#pragma once

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

namespace launcher {

// The title's English descriptions (and the "online" ones of an earlier build) -> the new text.
inline const std::pair<const char*, const char*> kAchievementTexts[] = {
    {"More than $100,000 earned in Xbox LIVE.", "Earn more than $100,000 career money in Ranked Matches."},
    {"More than $100,000 earned online.", "Earn more than $100,000 career money in Ranked Matches."},
    {"Successfully complete one Xbox LIVE campaign.", "Successfully complete one campaign."},
    {"Successfully complete one online campaign.", "Successfully complete one campaign."},
    {"Be the overall top earner in each Xbox LIVE campaign setting.",
     "Be the overall top earner in each campaign setting in Ranked Matches."},
    {"Be the overall top earner in each online campaign setting.",
     "Be the overall top earner in each campaign setting in Ranked Matches."},
    {"Trap over 50 ghosts in your Xbox LIVE Ghostbusting career.", "Trap or destroy 50 ghosts in Ranked Matches."},
    {"Trap over 50 ghosts in your online Ghostbusting career.", "Trap or destroy 50 ghosts in Ranked Matches."},
    {"Be top earner in each Xbox LIVE job type.", "Be top earner in each job type in Ranked Matches."},
    {"Be top earner in each online job type.", "Be top earner in each job type in Ranked Matches."},
    {"Successfully complete each Xbox LIVE job in every location.",
     "Successfully complete each job in every location in Ranked Matches."},
    {"Successfully complete each online job in every location.",
     "Successfully complete each job in every location in Ranked Matches."},
    {"Get over $2,500,000 in Xbox LIVE, over 30 post-job awards, 50 jobs completed.",
     "Get over $2,500,000, over 30 post-job awards and 50 completed jobs in Ranked Matches."},
    {"Get over $2,500,000 online, over 30 post-job awards, 50 jobs completed.",
     "Get over $2,500,000, over 30 post-job awards and 50 completed jobs in Ranked Matches."},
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

}  // namespace launcher
