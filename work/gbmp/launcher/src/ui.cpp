// gbmp_launcher - the launcher window (see ui.h).

#include "ui.h"

#include "../../src/gbmp_names.h"

#include "gfx.h"
#include "i18n.h"
#include "achievements_text.h"
#include "mostwanted.h"
#include "nvidia_profile.h"

#include <imgui.h>
#include <shellapi.h>  // ShellExecuteW (the update button)

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG  // launcher_background.jpg
#include <stb_image.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <tuple>
#include <format>
#include <fstream>

namespace launcher {

namespace {

const ImVec4 kGood{0.45f, 0.85f, 0.45f, 1.0f};
const ImVec4 kWarn{0.95f, 0.75f, 0.30f, 1.0f};
const ImVec4 kBad{0.95f, 0.40f, 0.35f, 1.0f};
const ImVec4 kDim{0.62f, 0.62f, 0.66f, 1.0f};

void Copy(char* dst, size_t n, const std::string& s) {
  std::snprintf(dst, n, "%s", s.c_str());
}

std::wstring Widen(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring w(n > 0 ? n - 1 : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
  return w;
}

std::string PathText(const fs::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}

std::wstring Quote(const std::wstring& s) {
  return L"\"" + s + L"\"";
}

std::string Money(int64_t v) {
  std::string digits = std::to_string(v < 0 ? -v : v), out;
  for (size_t i = 0; i < digits.size(); ++i) {
    if (i && (digits.size() - i) % 3 == 0) out += ' ';
    out += digits[i];
  }
  return (v < 0 ? "-$" : "$") + out;
}

int Bits(int64_t v) { return std::popcount(static_cast<uint32_t>(v)); }

// The post-job awards (the wrap-up screen's titles), in the title's order (the name table at 0x82ABF0B0,
// PlayerAward_<name>). Award i is a bit of player_awards1 (i < 23: bit 22 - i) or player_awards2 (bit 45 - i)
// (sub_8243A9A8); player_awards3 holds none of these. Overachiever (140) counts the bits of all three.
const char* const kPostJobAwards[45] = {
    "The Real Ghostbuster",
    "Ain't Afraid of No Ghost",
    "Medic",
    "Most Revived",
    "Marathon Runner",
    "Slowpoke",
    "Slime Magnet",
    "Rollin' in Dough",
    "Broke",
    "Tech Head",
    "Purist",
    "Itchy Trigger Finger",
    "Nice Shootin', Tex",
    "Light Show",
    "Dead Aim",
    "Darkest Matter",
    "Ghosticle",
    "Slimer",
    "Befriender",
    "Duckin' and Dodgin'",
    "Slammer",
    "Long Time Wrangler",
    "Demolitions Man",
    "Keeping an Eye Out",
    "My Ghosts, My Trap",
    "We Came, We Saw",
    "Destruction Master",
    "Smashy Smashy",
    "Blink Out",
    "Rampager",
    "Soul Survivor",
    "Team Savior",
    "First Death",
    "Commando",
    "MVP",
    "Slimer Wrangler",
    "Slimer Dodger",
    "Gloop Dreams",
    "Best Rescuer",
    "First Rescuer",
    "Red Handed",
    "Soccer Player",
    "True Protector",
    "Comeback Kid",
    "Vendetta"};

bool HasPostJobAward(const Profile& p, int i) {
  if (i < 23) return (p.Value(kStatAwardsFirst) >> (22 - i)) & 1;
  return (p.Value({kStatAwardsFirst.view, uint16_t(kStatAwardsFirst.attr + 1)}) >> (45 - i)) & 1;
}


// level_<location>_<job>_completed: 4 locations x 6 job types from kStatLevelsFirst.
int64_t LevelJobs(const Profile& p, int location, int job) {
  return p.Value({kStatLevelsFirst.view, uint16_t(kStatLevelsFirst.attr + location * 6 + job)});
}
// The maps of the four locations and their job types (level_data.txt in MP_COMMON.PODLZX). Gozer's Most Wanted
// (139, sub_824516C0): for every location, level_complete_<A..D> holds every bit of its maps' jobs, bit
// (map number - 1) * 6 + job type (sub_823F7D38; job types as kJobTypes).
struct MapJobs {
  const char* name;
  int jobs[4];
};
const MapJobs kMaps[4][3] = {
    {{"Reading Room", {0, 2, 1, 5}}, {"Basement Stacks", {0, 1, 5, 3}}, {"Twisted Stacks", {0, 1, 5, 3}}},
    {{"Streets", {0, 1, 5, 4}}, {"Office", {0, 2, 1, 4}}, {"Rooftops", {0, 1, 3, 4}}},
    {{"Rotunda", {0, 2, 1, 4}}, {"Mayan", {0, 2, 1, 5}}, {"Egypt", {0, 1, 3, 4}}},
    {{"Cemetery", {0, 2, 1, 4}}, {"Altar", {0, 1, 5, 3}}, {"Lost Island", {0, 2, 1, 3}}}};

bool MapJobDone(const Profile& p, int location, int map, int job) {
  const int64_t mask = p.Value({kStatLevelCompleteFirst.view, uint16_t(kStatLevelCompleteFirst.attr + location)});
  return (mask >> (map * 6 + job)) & 1;
}
bool MapHasJob(int location, int map, int job) {
  for (int j : kMaps[location][map].jobs)
    if (j == job) return true;
  return false;
}
int MapJobsDone(const Profile& p) {
  int n = 0;
  for (int l = 0; l < 4; ++l)
    for (int m = 0; m < 3; ++m)
      for (int j : kMaps[l][m].jobs) n += MapJobDone(p, l, m, j);
  return n;
}

int64_t LocationJobs(const Profile& p, int location) {
  int64_t n = 0;
  for (int j = 0; j < 6; ++j) n += LevelJobs(p, location, j);
  return n;
}

// A line of a tooltip: met, not met, or just information.
enum class Mark { kMet, kMissing, kInfo };
struct Line {
  Mark mark;
  std::string text;
};

Line Need(int64_t have, int64_t need, std::string what) {
  return {have >= need ? Mark::kMet : Mark::kMissing, std::format("{}: {} / {}", what, std::min(have, need), need)};
}

void DrawLines(const std::vector<Line>& lines) {
  for (const auto& l : lines) {
    if (l.mark == Mark::kInfo) {
      ImGui::TextColored(kDim, "%s", l.text.c_str());
      continue;
    }
    const bool met = l.mark == Mark::kMet;
    ImGui::TextColored(met ? kGood : kWarn, "%s %s", met ? "[x]" : "[ ]", l.text.c_str());
  }
}

// Progress towards an achievement from the saved statistics (the title's checks,
// reports/achievements_test.md): the bar's fill and text, and the tooltip's details.
struct AchievementState {
  float fill = 0;
  std::string bar;
  std::vector<Line> lines;
};

AchievementState StateOf(const Profile& p, const Achievement& a) {
  AchievementState s;
  // The game unlocks from the saved career plus the match being played, and saves the career only after a
  // won Ranked job (reports/achievements_test.md). An unlocked achievement so shows its conditions as met:
  // the game counted them when it unlocked it, whatever was saved.
  const bool done = a.unlocked;
  auto Need = [&](int64_t have, int64_t need, std::string what) {
    return ::launcher::Need(done ? std::max(have, need) : have, need, std::move(what));
  };
  auto count = [&](int64_t have, int64_t need) {
    s.fill = static_cast<float>(std::min(have, need)) / static_cast<float>(need);
    s.bar = std::format("{} / {}", std::min(have, need), need);
  };
  auto bits = [&](int64_t mask, const char* const* names, int n, const char* what) {
    for (int i = 0; i < n; ++i)
      s.lines.push_back({(done || (mask >> i & 1)) ? Mark::kMet : Mark::kMissing, std::format("{}: {}", T(what), T(names[i]))});
  };
  switch (a.id) {
    case 131: {
      const int64_t money = done ? std::max<int64_t>(p.Value(kStatMoney), 100000) : p.Value(kStatMoney);
      s.fill = std::min(1.0f, money / 100000.0f);
      s.bar = std::format("{} / {}", Money(std::min<int64_t>(money, 100000)), Money(100000));
      s.lines.push_back({money >= 100000 ? Mark::kMet : Mark::kMissing,
                         std::format("{}: {} / {}", T("Career money"), Money(money), Money(100000))});
      if (money < 100000) s.lines.push_back({Mark::kInfo, std::format("{} {}", T("Missing:"), Money(100000 - money))});
      break;
    }
    case 132:
      count(a.unlocked, 1);
      s.lines.push_back({a.unlocked ? Mark::kMet : Mark::kMissing, T("Finish a campaign without failing a job")});
      s.lines.push_back({Mark::kInfo, T("A Survival job never fails a campaign; a Protection job needs a full win.")});
      s.lines.push_back({Mark::kInfo, T("The game keeps no statistic for this one.")});
      break;
    case 133: {
      const int n = Bits(p.Value(kStatPowerupsUsed));
      count(n, 8);
      s.lines.push_back(Need(n, 8, T("Kinds of pickups used")));
      s.lines.push_back({Mark::kInfo, T("Power-ups and equipment both count; the game stores one bit per kind.")});
      break;
    }
    case 134: {
      const int64_t m = p.Value(kStatTopEarnerCampaign);
      count(Bits(m & 15), 4);
      bits(m, kLocations, 4, "Top earner of a campaign");
      break;
    }
    case 135:
      count(p.Value(kStatGhostsTrapped), 50);
      s.lines.push_back(Need(p.Value(kStatGhostsTrapped), 50, T("Ghosts trapped or destroyed")));
      break;
    case 136:
    case 138: {
      const int need = a.id == 136 ? 3 : 20;
      count(p.MostWantedCount(), need);
      s.lines.push_back(Need(p.MostWantedCount(), need, T("Most Wanted ghosts captured")));
      if (a.id == 138 && !done) {
        std::string missing;
        for (int i = 0; i < 20; ++i)
          if (!p.MostWantedCaptured(i)) missing += std::string(missing.empty() ? "" : ", ") + kMostWanted[i].name;
        if (!missing.empty()) s.lines.push_back({Mark::kInfo, std::format("{} {}", T("Missing:"), missing)});
      }
      break;
    }
    case 137: {
      const int64_t m = p.Value(kStatTopEarnerJob);
      count(Bits(m & 63), 6);
      bits(m, kJobTypes, 6, "Top earner of a job");
      break;
    }
    case 139: {
      count(MapJobsDone(p), 48);
      for (int l = 0; l < 4; ++l) {
        std::string missing;
        for (int m = 0; m < 3; ++m)
          for (int j : kMaps[l][m].jobs)
            if (!done && !MapJobDone(p, l, m, j))
              missing += std::format("{}{} {}", missing.empty() ? "" : ", ", T(kMaps[l][m].name), T(kJobTypes[j]));
        s.lines.push_back({missing.empty() ? Mark::kMet : Mark::kMissing,
                           std::format("{}: {}", T(kLocations[l]),
                                       missing.empty() ? std::string(T("every job on every map"))
                                                       : std::format("{} {}", T("missing"), missing))});
      }
      s.lines.push_back({Mark::kInfo, T("Each map's jobs, completed in a Ranked Match (the table under Post-job awards).")});
      break;
    }
    case 140: {
      const int64_t money = done ? std::max<int64_t>(p.Value(kStatMoney), 2500000) : p.Value(kStatMoney);
      int64_t jobs = 0;
      int awards = 0;
      for (uint16_t i = 0; i < 3; ++i) awards += Bits(p.Value({kStatAwardsFirst.view, uint16_t(kStatAwardsFirst.attr + i)}));
      for (int l = 0; l < 4; ++l) jobs += LocationJobs(p, l);
      if (done) awards = std::max(awards, 30), jobs = std::max<int64_t>(jobs, 50);
      // Each part weighs the same.
      s.fill = (std::min(1.0f, money / 2500000.0f) + std::min(1.0f, awards / 30.0f) + std::min(1.0f, jobs / 50.0f)) / 3;
      s.bar = std::format("{}%", int(s.fill * 100));
      s.lines.push_back({money >= 2500000 ? Mark::kMet : Mark::kMissing,
                         std::format("{}: {} / {}", T("Career money"), Money(money), Money(2500000))});
      s.lines.push_back(Need(awards, 30, T("Different post-job awards")));
      s.lines.push_back(Need(jobs, 50, T("Jobs completed")));
      break;
    }
    case kMasterAchievementId: {  // every other one (131..140)
      int have = 0, need = 0;
      for (const Achievement& other : p.Achievements()) {
        if (other.id == kMasterAchievementId) continue;
        ++need;
        have += other.unlocked;
        s.lines.push_back({other.unlocked ? Mark::kMet : Mark::kMissing, other.label});
      }
      if (need) count(have, need);
      break;
    }
    default: break;
  }
  if (a.unlocked) {
    s.fill = 1;
    s.bar = T("Unlocked");
  }
  return s;
}

// What makes a Most Wanted ghost appear (data\mostwantedlist.txt) against the saved statistics.
std::vector<Line> GhostLines(const Profile& p, int i) {
  const MostWantedRule& r = kMostWantedRules[i];
  std::vector<Line> lines;
  if (r.previous >= 0)
    lines.push_back({p.MostWantedCaptured(r.previous) ? Mark::kMet : Mark::kMissing,
                     std::format("{}: {}", T("Capture first"), kMostWanted[r.previous].name)});
  if (r.jobs) {
    if (r.location < 0) {
      // Glutton Slimer: every location (gbmp fixes the title's counter, which counted Library only).
      int64_t all = 0;
      for (int l = 0; l < 4; ++l) all += LocationJobs(p, l);
      lines.push_back(Need(all, r.jobs, std::format("{} ({})", T("Jobs completed"), T("any location"))));
    } else if (r.job_type < 0) {
      lines.push_back(Need(LocationJobs(p, r.location), r.jobs, std::format("{}: {}", T("Jobs completed"), T(kLocations[r.location]))));
    } else {
      lines.push_back(Need(LevelJobs(p, r.location, r.job_type), r.jobs,
                           std::format("{} {}: {}", T(kJobTypes[r.job_type]), T("jobs"), T(kLocations[r.location]))));
    }
  }
  if (r.kill_index >= 0)
    lines.push_back(Need(p.Value({2, uint16_t(0x04 + r.kill_index)}), r.kills, std::format("{}: {}", T("Defeat"), T(r.kill_what))));
  if (r.powerups) lines.push_back(Need(p.Value({2, 0x02}), r.powerups, T("Power-ups used")));
  if (r.location_money)
    lines.push_back({p.Value({1, uint16_t(0x37 + r.location)}) >= r.location_money ? Mark::kMet : Mark::kMissing,
                     std::format("{} ({}): {} / {}", T("Best earnings"), T(kLocations[r.location]),
                                 Money(std::min<int64_t>(p.Value({1, uint16_t(0x37 + r.location)}), r.location_money)),
                                 Money(r.location_money))});
  if (r.dunk_wins) lines.push_back(Need(p.Value({1, 0x0E}), r.dunk_wins, T("Slime Dunk jobs won")));
  if (r.dunks)
    lines.push_back({Mark::kInfo, std::format("{} {} ({})", T("Slime dunks needed:"), r.dunks,
                                              T("the game does not save this counter, the launcher cannot show it"))});
  lines.push_back({Mark::kInfo, r.location >= 0 ? std::format("{}: {}", T("Appears in"), T(kLocations[r.location]))
                                                : std::string(T("Appears on any map"))});
  return lines;
}

}  // namespace

void App::AchievementProgress(const Achievement& a) {
  const AchievementState s = StateOf(profile_, a);
  if (s.bar.empty()) return;
  ImGui::PushStyleColor(ImGuiCol_PlotHistogram, a.unlocked ? ImVec4(0.30f, 0.62f, 0.32f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_PlotHistogram));
  ImGui::ProgressBar(s.fill, ImVec2(-FLT_MIN, ImGui::GetFontSize() * 1.1f), s.bar.c_str());
  ImGui::PopStyleColor();
}

void App::AchievementTooltip(const Achievement& a) {
  const AchievementState s = StateOf(profile_, a);
  if (!ImGui::BeginTooltip()) return;
  ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30);
  ImGui::TextColored(a.unlocked ? kGood : ImVec4(1, 1, 1, 1), "%s", a.label.c_str());
  ImGui::TextColored(kDim, "%s", a.description.c_str());
  ImGui::Separator();
  if (a.unlocked) ImGui::TextColored(kGood, "%s", T("Unlocked"));
  DrawLines(s.lines);
  ImGui::PopTextWrapPos();
  ImGui::EndTooltip();
}

void App::MostWantedGrid() {
  if (!mw_tried_) {
    mw_tried_ = true;
    std::vector<Picture> ghosts;
    Picture busted;
    LoadMostWantedPictures(Resolve(paths_, s_.game_root), ghosts, busted, mw_error_);
    mw_tex_.assign(20, ImTextureID{});
    for (size_t i = 0; i < ghosts.size() && i < 20; ++i)
      if (!ghosts[i].rgba.empty()) mw_tex_[i] = CreateTextureRGBA(ghosts[i].rgba.data(), ghosts[i].width, ghosts[i].height);
    if (!busted.rgba.empty()) mw_busted_ = CreateTextureRGBA(busted.rgba.data(), busted.width, busted.height);
  }
  if (!mw_error_.empty()) ImGui::TextColored(kDim, "%s (%s)", T("Pictures unavailable"), mw_error_.c_str());

  // Hovering a ghost for kGhostHoverDelay seconds shows its conditions.
  constexpr double kGhostHoverDelay = 1.0;
  const float size = ImGui::GetFontSize() * 5.0f;
  int hovered = -1;
  if (ImGui::BeginTable("##mw", 5, ImGuiTableFlags_SizingStretchSame)) {
    const char* chains[5] = {"Library", "Times Square", "Museum", "Cemetery", "Slimers"};
    for (const char* c : chains) ImGui::TableSetupColumn(T(c));
    ImGui::TableHeadersRow();
    for (int row = 0; row < 4; ++row) {
      ImGui::TableNextRow();
      for (int col = 0; col < 5; ++col) {
        ImGui::TableNextColumn();
        const int i = col * 4 + row;
        const bool got = profile_.MostWantedCaptured(i);
        ImGui::BeginGroup();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (mw_tex_.size() > size_t(i) && mw_tex_[i]) {
          ImGui::ImageWithBg(ImTextureRef(mw_tex_[i]), ImVec2(size, size), ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0),
                             got ? ImVec4(1, 1, 1, 1) : ImVec4(0.40f, 0.40f, 0.40f, 0.65f));
          if (got && mw_busted_)
            ImGui::GetWindowDrawList()->AddImage(ImTextureRef(mw_busted_), at, ImVec2(at.x + size, at.y + size));
        } else {
          ImGui::Dummy(ImVec2(size, size));
        }
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + size * 1.4f);
        ImGui::TextColored(got ? kGood : kDim, "%s", kMostWanted[i].name);
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
        if (ImGui::IsItemHovered()) hovered = i;
      }
    }
    ImGui::EndTable();
  }
  if (hovered != mw_hovered_) {
    mw_hovered_ = hovered;
    mw_hover_since_ = ImGui::GetTime();
  }
  if (hovered >= 0 && ImGui::GetTime() - mw_hover_since_ >= kGhostHoverDelay && ImGui::BeginTooltip()) {
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30);
    const bool got = profile_.MostWantedCaptured(hovered);
    ImGui::Text("%s", kMostWanted[hovered].name);
    ImGui::TextColored(got ? kGood : kDim, "%s", got ? T("Captured") : T("Not captured yet"));
    ImGui::Separator();
    ImGui::TextColored(kDim, "%s", T("Appears when:"));
    DrawLines(GhostLines(profile_, hovered));
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
  }
}

namespace {

void Help(const char* text) {
  ImGui::SameLine();
  ImGui::TextDisabled("(?)");
  if (ImGui::BeginItemTooltip()) {
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
  }
}

void Wrapped(const ImVec4& color, const char* text) {
  ImGui::PushStyleColor(ImGuiCol_Text, color);
  ImGui::TextWrapped("%s", text);
  ImGui::PopStyleColor();
}

void DimWrapped(const char* text) { Wrapped(kDim, text); }

void Section(const char* title) {
  ImGui::Spacing();
  ImGui::SeparatorText(title);
}

// "IP" or "IP:port" with a valid IPv4.
bool ValidHost(const std::string& h) {
  const auto colon = h.find(':');
  const std::string ip = h.substr(0, colon);
  int parts = 0, value = -1;
  for (size_t i = 0; i <= ip.size(); ++i) {
    if (i == ip.size() || ip[i] == '.') {
      if (value < 0 || value > 255) return false;
      ++parts;
      value = -1;
    } else if (ip[i] >= '0' && ip[i] <= '9') {
      value = (value < 0 ? 0 : value * 10) + (ip[i] - '0');
    } else {
      return false;
    }
  }
  if (parts != 4) return false;
  if (colon == std::string::npos) return true;
  const int port = std::atoi(h.c_str() + colon + 1);
  return port > 0 && port < 65536 && h.find_first_not_of("0123456789", colon + 1) == std::string::npos;
}

std::string DefaultGamertag() {
  wchar_t name[256] = {};
  DWORD n = 256;
  std::string tag;
  if (GetEnvironmentVariableW(L"USERNAME", name, n))
    for (const wchar_t* w = name; *w && tag.size() < 15; ++w)
      if (*w > 32 && *w < 127) tag += static_cast<char>(*w);
  return tag.empty() ? "GBPlayer" : tag;
}

// play_solo.bat / host_lan.bat / join_lan.bat of the package: "set XUID=0x..." and "set GAMERTAG=...".
void ImportFromBatFiles(const fs::path& dir, Settings& s) {
  for (const char* name : {"play_solo.bat", "host_lan.bat", "join_lan.bat"}) {
    std::ifstream f(dir / name);
    std::string line, xuid, tag;
    while (std::getline(f, line)) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.rfind("set XUID=", 0) == 0) xuid = line.substr(9);
      if (line.rfind("set GAMERTAG=", 0) == 0) tag = line.substr(13);
    }
    uint64_t x = 0;
    if (ParseXuid(xuid, x) && ValidGamertag(tag)) {
      s.xuid = FormatXuid(x);
      s.gamertag = tag;
      return;
    }
  }
}

}  // namespace

App::App(Paths paths, SDL_Window* window, std::string initial_tab, bool play, bool build_shaders, bool first_run)
    : paths_(std::move(paths)),
      window_(window),
      initial_tab_(std::move(initial_tab)),
      play_at_start_(play),
      build_at_start_(build_shaders) {
  std::string error;
  const bool existed = Load(paths_, s_, error);
  if (first_run || !existed) welcome_ = 1;
  if (!error.empty()) load_error_ = std::format("settings.toml: {} (defaults are used)", error);
  // First run next to the .bat files of the package: keep their player profile.
  if (!existed) ImportFromBatFiles(paths_.exe_dir, s_);
  // One XUID per installation, generated the first time.
  uint64_t xuid = 0;
  if (!ParseXuid(s_.xuid, xuid)) s_.xuid = NewXuid();
  if (!ValidGamertag(s_.gamertag)) s_.gamertag = DefaultGamertag();
  LoadLanguage(paths_.exe_dir, s_.language);
  if (!existed || !(s_ == saved_)) {
    if (!Save(paths_, s_, error)) load_error_ = "cannot save settings.toml: " + error;
  }
  saved_ = s_;
  Copy(gamertag_input_, sizeof(gamertag_input_), s_.gamertag);
  Copy(xuid_input_, sizeof(xuid_input_), s_.xuid);
  Copy(game_root_input_, sizeof(game_root_input_), s_.game_root);
  Copy(user_root_input_, sizeof(user_root_input_), s_.user_root);
  RefreshGpus();
  RefreshMonitors();
  RefreshNetwork();
  PollRunning(SDL_GetTicks());
  ReloadProfile();
  game_check_ = CheckGameFolder(Resolve(paths_, s_.game_root));
  if (game_check_.xex) hasher_.Start(Resolve(paths_, s_.game_root) / "default.xex");
  RefreshDlc();
  LoadNativeGraphics(paths_, ng_);
  TakeNativeScale();
  ng_saved_ = ng_;
  cache_ = CheckShaderCache(paths_.exe_dir, Resolve(paths_, s_.game_root));
  ApplyColorScheme(s_.buttons == "playstation" ? "ps3" : "xbox");
  update_.Start();
  RemoveOldFiles(paths_.exe_dir);  // left by the last update
}

App::~App() {
  SaveIfChanged();
  for (auto& [k, t] : icons_)
    if (t) DestroyTexture(t);
  if (icon_) DestroyTexture(icon_);
  for (SDL_Gamepad* g : preview_pads_) SDL_CloseGamepad(g);
  if (game_process_) CloseHandle(game_process_);
}

void App::SaveIfChanged() {
  if (s_ == saved_) return;
  std::string error;
  if (Save(paths_, s_, error))
    saved_ = s_;
  else
    Status("Cannot save settings.toml: " + error, true);
}

// The F8 menu's Resolution (render_scale in GBReconnected_graphics.toml) as the launcher's render scale.
void App::TakeNativeScale() {
  if (ng_.render_scale <= 0) return;
  static constexpr double kScales[] = {1.0, 1.5, 2.0, 3.0};
  double best = kScales[0];
  for (double v : kScales)
    if (std::abs(v - ng_.render_scale) < std::abs(best - ng_.render_scale)) best = v;
  s_.native_scale = best;
}

void App::SaveNativeIfChanged() {
  if (GameRunning()) return;  // the game's F8 menu owns GBReconnected_graphics.toml while it runs
  ng_.render_scale = s_.native_scale;  // (the file's copy, read by the game only without gbmp.nr_render_scale)
  const bool missing = !fs::exists(NativeGraphicsFile(paths_));
  if (ng_ == ng_saved_ && !missing) return;
  std::string error;
  if (SaveNativeGraphics(paths_, ng_, error))
    ng_saved_ = ng_;
  else
    Status("Cannot save GBReconnected_graphics.toml: " + error, true);
}

void App::Status(std::string text, bool error) {
  status_ = std::move(text);
  status_error_ = error;
}

void App::RefreshGpus() {
  d3d12_ = D3D12Adapters();
  vulkan_error_.clear();
  vulkan_ = VulkanAdapters(vulkan_error_);
}

void App::RefreshMonitors() {
  monitors_.clear();
  int n = 0;
  if (SDL_DisplayID* ids = SDL_GetDisplays(&n)) {
    for (int i = 0; i < n; ++i) {
      const char* name = SDL_GetDisplayName(ids[i]);
      monitors_.push_back(name ? name : std::format("Display {}", i + 1));
    }
    SDL_free(ids);
  }
}

void App::RefreshNetwork() {
  net_ = NetAdapters();
}

void App::ReloadProfile() {
  profile_loaded_ = false;
  profile_error_.clear();
  if (GameRunning()) return;  // the game owns the files while it runs
  uint64_t xuid = 0;
  ParseXuid(s_.xuid, xuid);
  // Copies installed before the texts lost "Xbox LIVE" show the new ones at once, not after Play.
  UpdateAchievementList(paths_.exe_dir / "metadata" / "achievements.toml");
  profile_loaded_ = profile_.Load(Resolve(paths_, s_.user_root), paths_.exe_dir / "metadata", xuid, profile_error_);
}

ImTextureID App::Icon(const fs::path& png) {
  const std::string key = PathText(png);
  if (auto it = icons_.find(key); it != icons_.end()) return it->second;
  ImTextureID tex = 0;
  std::ifstream f(png, std::ios::binary);
  std::vector<unsigned char> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  int w = 0, h = 0, c = 0;
  if (unsigned char* px = data.empty() ? nullptr
                                       : stbi_load_from_memory(data.data(), static_cast<int>(data.size()), &w, &h, &c, 4)) {
    tex = CreateTextureRGBA(px, w, h);
    stbi_image_free(px);
  }
  icons_[key] = tex;
  return tex;
}

// Background picture: launcher_background.jpg (or .png) next to GBReconnected_Launcher.exe, optional. It covers
// the window (scaled to fill, the part around kBackgroundFocusY of its height kept in view) under a dark
// layer, so the controls stay readable; the windows over it are transparent.
constexpr float kBackgroundFocusY = 0.40f;
const ImVec4 kBackgroundShade{0.06f, 0.07f, 0.08f, 0.80f};

void App::DrawBackground() {
  if (!background_tried_) {
    background_tried_ = true;
    for (const char* name : {"launcher_background.jpg", "launcher_background.png"}) {
      std::ifstream f(paths_.exe_dir / name, std::ios::binary);
      std::vector<unsigned char> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      int c = 0;
      if (unsigned char* px = data.empty() ? nullptr
                                           : stbi_load_from_memory(data.data(), static_cast<int>(data.size()),
                                                                   &background_w_, &background_h_, &c, 4)) {
        background_ = CreateTextureRGBA(px, background_w_, background_h_);
        stbi_image_free(px);
        if (background_) break;
      }
    }
  }
  if (!background_ || background_w_ <= 0 || background_h_ <= 0) return;
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  const ImVec2 p0 = vp->Pos, size = vp->Size;
  // Cover: the picture's visible part in UV, the same aspect as the window.
  const float window_aspect = size.x / std::max(1.0f, size.y);
  const float picture_aspect = static_cast<float>(background_w_) / static_cast<float>(background_h_);
  ImVec2 uv0(0, 0), uv1(1, 1);
  if (picture_aspect < window_aspect) {  // taller than the window: a band of its height
    const float band = picture_aspect / window_aspect;
    const float top = std::clamp(kBackgroundFocusY - band * 0.5f, 0.0f, 1.0f - band);
    uv0.y = top;
    uv1.y = top + band;
  } else {  // wider: a band of its width, centred
    const float band = window_aspect / picture_aspect;
    uv0.x = (1.0f - band) * 0.5f;
    uv1.x = uv0.x + band;
  }
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  const ImVec2 p1(p0.x + size.x, p0.y + size.y);
  dl->AddImage(ImTextureRef(background_), p0, p1, uv0, uv1);
  dl->AddRectFilled(p0, p1, ImGui::GetColorU32(kBackgroundShade));
}

// ---------------------------------------------------------------- header

namespace {

// The program icon (resource 101 of the exe) as RGBA pixels; empty when there is none.
std::vector<unsigned char> ExeIcon(int size) {
  std::vector<unsigned char> rgba;
  HICON icon = static_cast<HICON>(
      LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101), IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
  if (!icon) return rgba;
  ICONINFO info{};
  if (GetIconInfo(icon, &info)) {
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    std::vector<unsigned char> bgra(static_cast<size_t>(size) * size * 4);
    HDC dc = GetDC(nullptr);
    if (info.hbmColor && GetDIBits(dc, info.hbmColor, 0, size, bgra.data(), &bi, DIB_RGB_COLORS) == size) {
      rgba.resize(bgra.size());
      for (size_t i = 0; i < bgra.size(); i += 4) {
        rgba[i] = bgra[i + 2];
        rgba[i + 1] = bgra[i + 1];
        rgba[i + 2] = bgra[i];
        rgba[i + 3] = bgra[i + 3];
      }
    }
    ReleaseDC(nullptr, dc);
    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.hbmMask) DeleteObject(info.hbmMask);
  }
  DestroyIcon(icon);
  return rgba;
}

// Text with extra space between the letters (the title).
float SpacedWidth(ImFont* font, float size, const char* text, float spacing) {
  float w = 0;
  for (const char* p = text; *p; ++p) w += font->CalcTextSizeA(size, FLT_MAX, 0, p, p + 1).x + (p[1] ? spacing : 0);
  return w;
}

void SpacedText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 col, const char* text, float spacing) {
  for (const char* p = text; *p; ++p) {
    dl->AddText(font, size, pos, col, p, p + 1);
    pos.x += font->CalcTextSizeA(size, FLT_MAX, 0, p, p + 1).x + spacing;
  }
}

}  // namespace

void App::Header() {
  if (!icon_tried_) {
    icon_tried_ = true;
    const std::vector<unsigned char> px = ExeIcon(128);
    if (!px.empty()) icon_ = CreateTextureRGBA(px.data(), 128, 128);
  }
  const float em = ImGui::GetFontSize();  // 17 px at 100 %
  const float k = em / 17.0f;
  const float height = 64 * k;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float right = p.x + ImGui::GetContentRegionAvail().x;
  float x = p.x;
  if (icon_) {
    dl->AddImage(ImTextureRef(icon_), ImVec2(x, p.y), ImVec2(x + height, p.y + height));
    x += height + 12 * k;
  }
  ImFont* medium = HeaderFont();
  ImFont* bold = HeaderBoldFont();
  if (medium && bold) {
    SpacedText(dl, medium, 15 * k, ImVec2(x + 1 * k, p.y + 6 * k), ImGui::GetColorU32(TitleColor()), "GHOSTBUSTERS",
               6 * k);
    SpacedText(dl, bold, 34 * k, ImVec2(x, p.y + 20 * k), IM_COL32(255, 255, 255, 255), "RECONNECTED", 4 * k);
  } else {
    dl->AddText(ImVec2(x, p.y + 20 * k), IM_COL32(255, 255, 255, 255), gbmp::names::kProduct);
  }

  // Right: the version (and the update button), under it the player.
  const std::string version = std::format("{} {}", T("Version"), GBR_VERSION_STRING);
  const float vw = ImGui::CalcTextSize(version.c_str()).x;
  ImGui::SetCursorScreenPos(ImVec2(right - vw, p.y + 4 * k));
  ImGui::TextColored(kDim, "%s", version.c_str());
  if (update_.Newer()) {
    // Under the version: "Update available: x.y.z" and the button that installs it.
    const std::string text = std::format("{}: {}", T("Update available"), update_.Version());
    const char* button = T("Update");
    const ImGuiStyle& style = ImGui::GetStyle();
    const float bw = ImGui::CalcTextSize(button).x + style.FramePadding.x * 2;
    const float tw = ImGui::CalcTextSize(text.c_str()).x;
    const float y = p.y + 30 * k;
    ImGui::SetCursorScreenPos(ImVec2(right - bw - 8 * k - tw, y + style.FramePadding.y));
    ImGui::TextColored(TitleColor(), "%s", text.c_str());
    ImGui::SetCursorScreenPos(ImVec2(right - bw, y));
    ImGui::PushStyleColor(ImGuiCol_Button, AccentColor());
    if (ImGui::Button(button)) {
      confirm_update_ = true;
      update_error_.clear();
    }
    ImGui::PopStyleColor();
    ImGui::SetItemTooltip("%s", T("Download the new version from GitHub and install it."));
  }
  ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + height + 6 * k));
  ImGui::Dummy(ImVec2(0, 0));
}

// ---------------------------------------------------------------- frame

bool App::Frame() {
  PollGame();
  {
    std::lock_guard lock(dialog_mutex_);
    if (dialog_result_) {
      if (dialog_target_ == 1) Copy(game_root_input_, sizeof(game_root_input_), *dialog_result_);
      if (dialog_target_ == 2) Copy(user_root_input_, sizeof(user_root_input_), *dialog_result_);
      if (dialog_target_ == 1) {
        s_.game_root = game_root_input_;
        game_check_ = CheckGameFolder(Resolve(paths_, s_.game_root));
        if (game_check_.xex) hasher_.Start(Resolve(paths_, s_.game_root) / "default.xex");
      }
      if (dialog_target_ == 2) {
        s_.user_root = user_root_input_;
        ReloadProfile();
      }
      dialog_result_.reset();
    }
    if (!dlc_picked_.empty()) {
      dlc_log_ = AddDlc(dlc_picked_, paths_.exe_dir / "dlc");
      dlc_picked_.clear();
      RefreshDlc();
    }
  }

  if (s_.background) DrawBackground();
  const bool see_through = s_.background && background_ != 0;
  if (see_through) {
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  }
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->WorkPos);
  ImGui::SetNextWindowSize(vp->WorkSize);
  ImGui::Begin("##main", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus);

  Header();
  if (!load_error_.empty()) ImGui::TextColored(kWarn, "%s", load_error_.c_str());

  const float bottom = ImGui::GetFrameHeightWithSpacing() * 2.2f;
  ImGui::BeginChild("##tabs", ImVec2(0, -bottom));
  if (ImGui::BeginTabBar("##tabbar")) {
    auto flags = [&](const char* id) {
      // --tab display (the tab is gone): its options are on Graphics.
      const bool display = initial_tab_ == "display" && std::string_view(id) == "graphics";
      const bool themes = initial_tab_ == "themes" && std::string_view(id) == "theme";
      return initial_tab_ == id || display || themes ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
    };
    if (ImGui::BeginTabItem(T("Graphics"), nullptr, flags("graphics"))) { TabGraphics(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem(T("Network"), nullptr, flags("network"))) { TabNetwork(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem(T("Profile"), nullptr, flags("profile"))) { TabProfile(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem(T("Game"), nullptr, flags("game"))) { TabGame(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem(T("Input"), nullptr, flags("input"))) { TabInput(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem(T("Theme"), nullptr, flags("theme"))) { TabTheme(); ImGui::EndTabItem(); }
    initial_tab_.clear();
    ImGui::EndTabBar();
  }
  ImGui::EndChild();
  BottomBar();
  Popups();
  UpdatePopup();
  WelcomePopups();
  ShaderBuildPopup();
  EndStuckPopup();
  ImGui::End();
  if (see_through) ImGui::PopStyleColor(2);
  if (build_at_start_) {
    build_at_start_ = false;
    if (game_check_.xex && cache_.compiler) StartShaderBuild(false);
  }
  if (play_at_start_) {
    play_at_start_ = false;
    if (game_check_.xex && ValidGamertag(s_.gamertag)) Play();
  }

  if (builder_.TakeFinished()) {
    cache_ = CheckShaderCache(paths_.exe_dir, Resolve(paths_, s_.game_root));
    if (builder_.Succeeded()) {
      Status(std::format("{} ({} {})", T("Shader cache built"), cache_.shaders, T("shaders")));
      if (play_after_build_) {
        play_after_build_ = false;
        close_build_popup_ = true;
        Play();
      }
    } else {
      play_after_build_ = false;
      Status(std::format("{}: {}", T("Shader cache not built"), builder_.Error()), true);
    }
  }

  static uint64_t last_save = 0;
  if (SDL_GetTicks() - last_save > 1000) {  // settings are saved as they change
    last_save = SDL_GetTicks();
    SaveIfChanged();
    if (s_.renderer == "native") SaveNativeIfChanged();
    if (!builder_.Running()) cache_ = CheckShaderCache(paths_.exe_dir, Resolve(paths_, s_.game_root));
  }
  return !quit_;
}

// ---------------------------------------------------------------- Graphics

void App::TabGraphics() {
  Section(T("Screen"));
  if (ImGui::RadioButton(T("Windowed"), !s_.fullscreen)) s_.fullscreen = false;
  ImGui::SameLine();
  if (ImGui::RadioButton(T("Fullscreen"), s_.fullscreen)) s_.fullscreen = true;
  ImGui::SameLine();
  ImGui::TextColored(kDim, "%s", T("F11 or Alt+Enter switches in the game."));
  {
    int monitor = -1;
    for (size_t i = 0; i < monitors_.size(); ++i)
      if (monitors_[i] == s_.monitor_name) monitor = static_cast<int>(i);
    std::string label = s_.monitor_name.empty() ? T("Primary display") : s_.monitor_name;
    if (!s_.monitor_name.empty() && monitor < 0) label += std::string("  [") + T("not connected") + "]";
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 20);
    if (ImGui::BeginCombo(T("Monitor"), label.c_str())) {
      if (ImGui::Selectable(T("Primary display"), s_.monitor_name.empty())) s_.monitor_name.clear();
      for (size_t i = 0; i < monitors_.size(); ++i)
        if (ImGui::Selectable(std::format("{}: {}", i + 1, monitors_[i]).c_str(), static_cast<int>(i) == monitor))
          s_.monitor_name = monitors_[i];
      ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Refresh##mon"))) RefreshMonitors();
  }

  ImGui::Spacing();
  AdapterCombo();
  IntegratedHint();
  NvidiaPowerRow();

  GraphicsNative();  // (the Xbox 360 GPU emulation is no longer offered: everyone plays on the native renderer)
}

// NVIDIA DLSS (a row under Anti-aliasing): not in the package (the game has no NVIDIA code); downloaded here
// on request. The game's F8 menu offers DLAA E / DLAA K only with it.
void App::DlssSection() {
  if (!AnyRtxGpu()) return;  // (only for NVIDIA RTX GPUs)
  ImGui::TextUnformatted(T("NVIDIA DLSS"));
  ImGui::SameLine();
  const bool installed = DlssInstaller::Installed(paths_.exe_dir);
  if (dlss_.TakeFinished()) dlss_error_ = dlss_.Succeeded() ? "" : dlss_.Error();
  if (dlss_.Running()) {
    float fraction = 0;
    const std::string stage = dlss_.Stage(fraction);
    ImGui::ProgressBar(fraction, ImVec2(ImGui::GetFontSize() * 20, 0), stage.c_str());
    return;
  }
  if (installed) {
    ImGui::BeginDisabled(GameRunning());
    if (ImGui::Button(T("Remove DLSS"))) {
      std::string error;
      dlss_error_ = DlssInstaller::Remove(paths_.exe_dir, error) ? "" : error;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextColored(kGood, "%s", T("Installed: DLAA E and DLAA K in the game's F8 menu (Neural AA)."));
  } else {
    ImGui::BeginDisabled(GameRunning());
    if (ImGui::Button(T("Download DLSS library (57 MB)"))) dlss_.Start(paths_.exe_dir);
    ImGui::EndDisabled();
  }
  Help(T("DLAA for NVIDIA RTX GPUs (preset E for RTX 20/30, preset K for RTX 40/50). Not part of the game's "
         "package: downloads NVIDIA's nvngx_dlss.dll from github.com/NVIDIA/DLSS (NVIDIA's license) and the "
         "DLSS plugin gbmp_dlss.dll from this project's latest release."));
  if (!dlss_error_.empty()) ImGui::TextColored(kBad, "%s", dlss_error_.c_str());
}

void App::AdapterCombo() {
  const bool native = s_.renderer == "native";
  const auto& list = native || s_.api == "vulkan" ? vulkan_ : d3d12_;
  const int index = ResolveAdapter(list, s_.adapter_name, s_.adapter_luid);
  const char* automatic = native ? T("Automatic (a dedicated GPU first)") : T("Automatic (first hardware adapter)");
  std::string current = s_.adapter_name.empty() ? automatic : s_.adapter_name;
  if (!s_.adapter_name.empty() && index < 0) current += std::string("  [") + T("not found, automatic") + "]";
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 26);
  if (ImGui::BeginCombo(T("Video adapter"), current.c_str())) {
    if (ImGui::Selectable(automatic, s_.adapter_name.empty())) {
      s_.adapter_name.clear();
      s_.adapter_luid = 0;
    }
    for (const auto& a : list) {
      // Software rasterizers (Microsoft Basic Render Driver = WARP, Vulkan CPU devices) draw on
      // the CPU: far too slow for the game. Hidden unless one is the saved choice.
      if (a.software && a.index != index) continue;
      std::string label = a.name;
      if (a.vram_mb) label += std::format("  ({} MB)", a.vram_mb);
      if (a.integrated) label += std::string("  [") + T("integrated") + "]";
      if (a.software) label += std::string("  [") + T("software") + "]";
      if (ImGui::Selectable(label.c_str(), a.index == index)) {
        s_.adapter_name = a.name;
        s_.adapter_luid = a.luid;
      }
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (ImGui::Button(T("Refresh##gpu"))) RefreshGpus();
  if ((native || s_.api == "vulkan") && !vulkan_error_.empty())
    ImGui::TextColored(kBad, "Vulkan: %s", vulkan_error_.c_str());
  std::string passed;
  if (index < 0)
    passed = native ? T("The game picks a dedicated GPU when there is one.") : T("The game picks the first hardware adapter.");
  else if (native)
    passed = std::format("{} gbmp.nr_gpu = \"{}\"", T("Passed to the game as"), list[size_t(index)].name);
  else
    passed = std::format("{} {} = {}", T("Passed to the game as"),
                         s_.api == "vulkan" ? "gpu.vulkan.device" : "gpu.d3d12.adapter", index);
  ImGui::TextColored(kDim, "%s", passed.c_str());
}

bool App::OnIntegratedGpu() const {
  const bool native = s_.renderer == "native";
  auto integrated = [&](uint64_t luid, const std::string& name) {
    for (const auto& v : vulkan_)
      if ((luid && v.luid == luid) || (!luid && v.name == name)) return v.integrated;
    return false;
  };
  const auto& list = native || s_.api == "vulkan" ? vulkan_ : d3d12_;
  const int index = ResolveAdapter(list, s_.adapter_name, s_.adapter_luid);
  if (index >= 0) {
    for (const auto& a : list)
      if (a.index == index) return integrated(a.luid, a.name);
    return false;
  }
  if (native) {  // automatic: a dedicated GPU when there is one
    bool any = false;
    for (const auto& v : vulkan_) {
      if (v.software) continue;
      if (!v.integrated) return false;
      any = true;
    }
    return any;
  }
  for (const auto& a : list)  // automatic: the first hardware adapter
    if (!a.software) return integrated(a.luid, a.name);
  return false;
}

const GpuAdapter* App::GameGpu() const {
  const int index = ResolveAdapter(vulkan_, s_.adapter_name, s_.adapter_luid);
  for (const auto& v : vulkan_)
    if (index >= 0 && v.index == index) return &v;
  for (const auto& v : vulkan_)
    if (!v.software && !v.integrated) return &v;
  for (const auto& v : vulkan_)
    if (!v.software) return &v;
  return nullptr;
}

namespace {
bool IsRtx(const GpuAdapter& a) {
  return !a.software && a.name.find("NVIDIA") != std::string::npos && a.name.find("RTX") != std::string::npos;
}
// FSR 4: AMD Radeon RX 9000 (RDNA 4) only, as AMD's library offers it (the game asks the library itself).
bool RunsFsr4(const GpuAdapter& a) {
  return !a.integrated && a.name.find("AMD") != std::string::npos && a.name.find("RX 9") != std::string::npos;
}
}  // namespace

bool App::AnyNvidiaGpu() const {
  for (const auto& v : vulkan_)
    if (!v.software && v.name.find("NVIDIA") != std::string::npos) return true;
  return false;
}

// "Power management mode = Prefer maximum performance" in the NVIDIA driver for GBReconnected.exe and for this
// launcher: written at Play (and removed again there when the box is cleared), shown here from the driver's state.
// Both programs: on an RTX 4060 Laptop the GPU stayed at 780 MHz with only the game in a maximum-performance
// profile and ran at full clock once the launcher was added too (the driver seems to go by the program that
// started the game). The launcher's own entry counts from its next start.
namespace {
NvidiaPowerResult NvidiaBoth(bool apply, bool enable) {
  const NvidiaPowerResult game = apply ? ApplyNvidiaPowerMode(gbmp::names::kGameExe, enable)
                                       : QueryNvidiaPowerMode(gbmp::names::kGameExe);
  if (!game.nvidia || !game.ok) return game;
  const NvidiaPowerResult launcher = apply ? ApplyNvidiaPowerMode(gbmp::names::kLauncherExe, enable)
                                           : QueryNvidiaPowerMode(gbmp::names::kLauncherExe);
  if (!launcher.ok) return launcher;
  NvidiaPowerResult r = game;
  r.set = game.set && launcher.set;
  r.ours = game.ours || launcher.ours;
  if (game.set && launcher.set)
    r.message = "Prefer maximum performance is set in the NVIDIA driver for the game and the launcher.";
  else if (!game.set && !launcher.set)
    r.message = "The NVIDIA driver uses its default power management for the game and the launcher.";
  else
    r.message = std::format("Prefer maximum performance is set in the NVIDIA driver only for the {}.",
                            game.set ? "game" : "launcher");
  return r;
}
}  // namespace

void App::NvidiaPowerRow() {
  if (!AnyNvidiaGpu()) return;
  if (!nv_queried_) {
    nv_queried_ = true;
    const NvidiaPowerResult r = NvidiaBoth(false, false);
    nv_status_ = r.message;
    nv_error_ = !r.ok;
    nv_set_ = r.set;
    nv_ours_ = r.ours;
  }
  ImGui::Checkbox(T("NVIDIA: prefer maximum performance"), &s_.nvidia_max_performance);
  Help(T("Sets Power management mode = Prefer maximum performance for the game and this launcher in the NVIDIA "
         "driver (a \"Ghostbusters Reconnected\" program profile, as NVIDIA App does), when you press Play. Some "
         "laptops otherwise keep the GPU at a low clock in the game and the frame rate halves. The launcher's own "
         "entry takes effect from its next start. Clearing the box removes the setting again at the next Play (a "
         "profile you made in NVIDIA App is left alone)."));
  if (nv_status_.empty()) return;
  std::string line = nv_status_;
  if (!nv_error_ && s_.nvidia_max_performance != nv_set_ && (s_.nvidia_max_performance || nv_ours_))
    line += s_.nvidia_max_performance ? T(" Play sets it.") : T(" Play removes it.");
  ImGui::TextColored(nv_error_ ? kBad : kDim, "%s", line.c_str());
}

void App::ApplyNvidiaPower() {
  if (!AnyNvidiaGpu()) return;
  const NvidiaPowerResult r = NvidiaBoth(true, s_.nvidia_max_performance);
  nv_queried_ = true;
  nv_status_ = r.message;
  nv_error_ = !r.ok;
  nv_set_ = r.set;
  nv_ours_ = r.ours;
  std::error_code ec;
  fs::create_directories(paths_.logs, ec);
  std::ofstream(paths_.logs / "nvidia_profile.txt") << r.message << "\n";
}

bool App::AnyRtxGpu() const {
  for (const auto& v : vulkan_)
    if (IsRtx(v)) return true;
  return false;
}

void App::IntegratedHint() {
  if (!OnIntegratedGpu()) return;
  ImGui::Spacing();
  if (s_.renderer == "emulated") {
    ImGui::TextColored(kWarn, "%s", T("Integrated GPU: the Xbox 360 emulation is far too slow here (Intel Iris Xe: 6-7 FPS, "
                                      "driver resets while a match loads). Use the native renderer."));
  } else {
    ImGui::TextColored(kWarn, "%s", T("Integrated GPU: for a steady picture use scale x1, FXAA instead of MSAA and no "
                                      "ambient occlusion."));
  }
  if (ImGui::Button(T("Use the settings for an integrated GPU"))) ApplyIntegratedPreset();
  Help(T("Native renderer, scale x1 (720p), frame limit 60, FXAA (medium) instead of MSAA, ambient occlusion off, "
         "CAS sharpening on. Everything can be changed afterwards, also in the game (F8)."));
}

void App::ApplyIntegratedPreset() {
  s_.renderer = "native";
  s_.native_scale = 1.0;
  if (!GameRunning()) {
    ng_.fxaa = true;
    ng_.fxaa_quality = 2;
    ng_.smaa = false;
    ng_.msaa = false;
    ng_.ao = false;
    ng_.cas = true;
  }
  Status(T("Settings for an integrated GPU applied."));
}

namespace {

// A small combo over fixed values.
bool ValueCombo(const char* id, int& value, std::initializer_list<std::pair<int, const char*>> items, float width) {
  const char* current = "?";
  for (const auto& [v, label] : items)
    if (v == value) current = label;
  bool changed = false;
  ImGui::SetNextItemWidth(width);
  if (ImGui::BeginCombo(id, current)) {
    for (const auto& [v, label] : items)
      if (ImGui::Selectable(label, v == value)) {
        value = v;
        changed = true;
      }
    ImGui::EndCombo();
  }
  return changed;
}

// mark: a notch at the default value, as in the F8 menu.
bool Slider01(const char* label, double& value, float width, float mark) {
  float f = static_cast<float>(value);
  ImGui::SetNextItemWidth(width);
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const bool changed = ImGui::SliderFloat(label, &f, 0.0f, 1.0f, "%.2f");
  // (where the grab's centre is at that value: ImGui's 2 px padding and grab size)
  const float grab = ImGui::GetStyle().GrabMinSize, h = ImGui::GetFrameHeight();
  const float x = std::round(at.x + 2 + grab / 2 + (width - 4 - grab) * mark);
  ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x - 1, at.y + h * 0.72f), ImVec2(x + 1, at.y + h),
                                            ImGui::GetColorU32(ImGuiCol_Text, 0.8f));
  if (!changed) return false;
  value = std::clamp(static_cast<double>(f), 0.0, 1.0);
  return true;
}

}  // namespace

void App::GraphicsNative() {
  const float em = ImGui::GetFontSize();
  Section(T("Resolution"));
  // (in GBReconnected_graphics.toml, which the game's F8 menu owns while it runs)
  ImGui::BeginDisabled(GameRunning());
  ImGui::TextUnformatted(T("Aspect ratio"));
  for (const char* aspect : {"16:9", "21:9"}) {
    ImGui::SameLine();
    if (ImGui::RadioButton(aspect, ng_.aspect == aspect)) ng_.aspect = aspect;
  }
  Help(T("21:9 shows more at the sides in matches (2560x1080, 3440x1440 screens); menus stay 16:9 with black "
         "bars. A window is made this shape."));
  ImGui::BeginDisabled(ng_.aspect != "21:9");
  ImGui::TextUnformatted(T("HUD"));
  ImGui::SameLine();
  if (ImGui::RadioButton(T("Screen edges"), ng_.hud != "16:9")) ng_.hud = "edges";
  ImGui::SameLine();
  if (ImGui::RadioButton(T("16:9 area"), ng_.hud == "16:9")) ng_.hud = "16:9";
  ImGui::EndDisabled();
  ImGui::EndDisabled();
  Help(T("At 21:9: the HUD at the screen's edges, or where it is at 16:9 (closer to the centre, less to look "
         "across on a large screen)."));
  ImGui::TextUnformatted(T("Render scale"));
  const bool wide = ng_.aspect == "21:9";
  const std::tuple<double, const char*, const char*> scales[] = {{1.0, "x1 (720p)", "x1 (1680x720)"},
                                                                 {1.5, "x1.5 (1080p)", "x1.5 (2560x1080)"},
                                                                 {2.0, "x2 (1440p)", "x2 (3440x1440)"},
                                                                 {3.0, "x3 (2160p)", "x3 (5120x2160)"}};
  for (const auto& [v, label, wideLabel] : scales) {
    ImGui::SameLine();
    if (ImGui::RadioButton(wide ? wideLabel : label, std::abs(s_.native_scale - v) < 0.01)) s_.native_scale = v;
  }
  Help(T("Internal resolution: the game's render targets at this many times the console's 1280x720 "
         "(gbmp.nr_render_scale). x2 suits most dedicated GPUs; x3 needs a fast one."));

  // GBReconnected_graphics.toml belongs to the game while it runs (its F8 menu writes it).
  const bool running = GameRunning();
  ImGui::BeginDisabled(running);
  // (always 60 FPS: the engine's own 60 Hz lock, as the PC version's "Lock to 60Hz"; no frame limit option)

  Section(T("Image"));
  ImGui::Checkbox(T("Ambient occlusion"), &ng_.ao);
  ImGui::SameLine();
  ImGui::BeginDisabled(!ng_.ao);
  ValueCombo("##aoq", ng_.ao_quality, {{1, T("Low")}, {2, T("Medium")}, {3, T("High")}}, em * 7);
  ImGui::SameLine();
  Slider01(T("strength##ao"), ng_.ao_strength, em * 10, 0.3f);
  ImGui::EndDisabled();
  Help(T("GTAO: soft contact shadows in corners and under objects. Medium is computed at half resolution; high "
         "costs about four times as much."));

  ImGui::Checkbox(T("Sharpening (AMD FidelityFX CAS)"), &ng_.cas);
  ImGui::SameLine();
  ImGui::BeginDisabled(!ng_.cas);
  Slider01(T("sharpness##cas"), ng_.cas_sharpness, em * 10, 0.2f);
  ImGui::EndDisabled();
  Help(T("Contrast adaptive sharpening of the picture, before the HUD is drawn."));

  ImGui::TextUnformatted(T("Anti-aliasing"));
  ImGui::SameLine();
  // FXAA, SMAA, MSAA, neural AA: one at a time (as the F8 menu). DLAA offered once DLSS is downloaded; FSR (the
  // F8 menu's other neural AA types) is kept as chosen there, none of these marked then.
  // (DLAA chosen but DLSS removed: FSR 3.1.6, as the game does without it)
  if (ng_.fsr && ng_.upscaler == "dlss" && !DlssInstaller::Installed(paths_.exe_dir) && !dlss_.Running()) {
    ng_.upscaler = "fsr3";
    ng_.fsr_sharpness = ng_.sharpness[2];
  }
  const bool dlaa = ng_.fsr && ng_.upscaler == "dlss";
  if (ImGui::RadioButton(T("Off##aa"), !ng_.msaa && !ng_.fxaa && !ng_.smaa && !ng_.fsr))
    ng_.msaa = ng_.fxaa = ng_.smaa = ng_.fsr = false;
  ImGui::SameLine();
  if (ImGui::RadioButton("FXAA", ng_.fxaa)) {
    ng_.fxaa = true;
    ng_.smaa = ng_.msaa = ng_.fsr = false;
  }
  ImGui::SameLine();
  if (ImGui::RadioButton("SMAA", ng_.smaa)) {
    ng_.smaa = true;
    ng_.fxaa = ng_.msaa = ng_.fsr = false;
  }
  ImGui::SameLine();
  if (ImGui::RadioButton("MSAA", ng_.msaa)) {
    ng_.msaa = true;
    ng_.fxaa = ng_.smaa = ng_.fsr = false;
  }
  // The neural upscalers, for the GPU the game will use: none on an integrated one (too heavy there), DLAA on
  // an RTX GPU once DLSS is downloaded, FSR 4 on a Radeon RX 9000.
  const GpuAdapter* gpu = GameGpu();
  const bool neural = gpu && !gpu->integrated;
  auto neuralRadio = [&](const char* label, bool on, const char* upscaler, int type) {
    ImGui::SameLine();
    if (ImGui::RadioButton(label, on)) {
      ng_.fsr = true;
      ng_.upscaler = upscaler;
      ng_.fxaa = ng_.smaa = ng_.msaa = false;
      ng_.fsr_sharpness = ng_.sharpness[type];
    }
  };
  // (DLAA last: its preset choice comes right after it)
  if (neural) neuralRadio("FSR 3.1.6", ng_.fsr && ng_.upscaler == "fsr3", "fsr3", 2);
  if (neural && RunsFsr4(*gpu)) neuralRadio("FSR 4", ng_.fsr && ng_.upscaler == "fsr4", "fsr4", 3);
  if (neural && IsRtx(*gpu) && DlssInstaller::Installed(paths_.exe_dir))
    neuralRadio("NVIDIA DLSS DLAA", dlaa, "dlss", ng_.dlss_preset == "E" ? 0 : 1);
  ImGui::SameLine();
  if (ng_.msaa) ValueCombo("##msaa", ng_.msaa_samples, {{2, "2x"}, {4, "4x"}}, em * 5);
  if (dlaa && neural) {
    int preset = ng_.dlss_preset == "E" ? 0 : 1;
    ValueCombo("##dlsspreset", preset, {{0, T("Preset E (RTX 20/30)")}, {1, T("Preset K (RTX 40/50)")}}, em * 12);
    ng_.dlss_preset = preset == 0 ? "E" : "K";
    ng_.fsr_sharpness = ng_.sharpness[preset];
  }
  if (ng_.fxaa) ValueCombo("##fxaaq", ng_.fxaa_quality, {{1, T("Low")}, {2, T("Medium")}, {3, T("High")}}, em * 7);
  if (ng_.smaa) ValueCombo("##smaaq", ng_.smaa_quality, {{1, T("Low")}, {2, T("Medium")}, {3, T("High")}}, em * 7);
  Help(T("FXAA: the cheapest filter on the final picture, for old or integrated GPUs; slightly soft. SMAA: finds "
         "the edges and blends only them, sharper than FXAA, a little more GPU time. MSAA: smooth geometry edges at "
         "the highest GPU cost (2x is the console's own). One at a time."));
  if (ng_.fsr && ng_.upscaler != "dlss" && neural) {
    Help(T("AMD FSR as anti-aliasing at full resolution: steadier edges than SMAA, costs more GPU time. FSR 3.1.6 "
           "runs on any GPU; FSR 4 (machine learning, sharper) only on Radeon RX 9000. Extremely taxing in 4K: "
           "better turn it off if the game lags."));
  }
  if (dlaa && neural) {
    Help(T("NVIDIA DLSS DLAA: NVIDIA's neural anti-aliasing at full resolution, the cleanest edges and least "
           "shimmer, for RTX GPUs. Preset E (the older CNN model) is lighter: for RTX 20/30. Preset K (the "
           "transformer model) is sharper and more stable but heavier on RTX 20/30: for RTX 40/50. Extremely "
           "taxing in 4K: better turn it off if the game lags."));
  }
  DlssSection();

  // (the F8 menu's V-Sync row; a mode the display does not offer: the game uses On)
  ImGui::TextUnformatted("V-Sync");
  for (const auto& [mode, label] : {std::pair{"on", T("On##vsync")}, {"adaptive", T("Adaptive##vsync")},
                                    {"off", T("Off##vsync")}}) {
    ImGui::SameLine();
    if (ImGui::RadioButton(label, ng_.vsync == mode)) ng_.vsync = mode;
  }
  Help(T("On: no tearing, a late frame waits for the next refresh. Adaptive: as On at a steady 60 FPS; when the FPS "
         "drops, frames are shown at once: shorter hitches, some tearing. Off: the lowest delay, the picture may tear."));

  ImGui::Checkbox(T("FPS counter"), &ng_.fps);
  ImGui::EndDisabled();
  ImGui::TextColored(kDim, "%s", running ? T("The game is running: change these in its F8 menu.")
                                         : T("F8 in the game opens the same options; both use GBReconnected_graphics.toml."));

  Section(T("Shader cache"));
  ShaderCacheStatus();
}

void App::ShaderCacheStatus() {
  if (!cache_.compiler) {
    ImGui::TextColored(kBad, "%s", T("shadercompiler\\XenosRecomp.exe is missing next to the launcher: the shader cache "
                                     "cannot be built."));
  }
  if (cache_.Ready()) {
    ImGui::TextColored(kGood, "%s", std::format("{} ({} {})", T("Ready"), cache_.shaders, T("shaders")).c_str());
    if (!cache_.stamped) {
      ImGui::SameLine();
      ImGui::TextColored(kDim, "%s", T("built outside the launcher"));
    }
  } else if (cache_.stale) {
    ImGui::TextColored(kWarn, "%s", std::format("{} ({} {})", T("Out of date"), cache_.stale_reason, T("changed")).c_str());
  } else {
    ImGui::TextColored(kWarn, "%s", T("Not built yet: it is built from your game files before the first start "
                                      "(several minutes, once)."));
  }
  Help(T("The native renderer's shaders are translated from your own game files (default.xex and four archives) "
         "on this PC with XenosRecomp, into cache\\gbmp_shaders.bin. Nothing translated comes with the package."));
  ImGui::BeginDisabled(GameRunning() || builder_.Running() || !cache_.compiler || !game_check_.xex);
  if (ImGui::Button(cache_.valid ? T("Rebuild shader cache") : T("Build shader cache"))) {
    if (cache_.valid)
      confirm_rebuild_ = true;  // asked first (Popups): a click by mistake costs several minutes
    else
      StartShaderBuild(false);
  }
  ImGui::EndDisabled();
}

void App::GraphicsEmulated() {
  Section(T("Emulation"));
  ImGui::TextUnformatted(T("Render scale"));
  const char* scales[] = {"x1 (720p)", "x2 (1440p)", "x3 (2160p)"};
  for (int i = 1; i <= 3; ++i) {
    ImGui::SameLine();
    if (ImGui::RadioButton(scales[i - 1], s_.render_scale == i)) s_.render_scale = i;
  }
  Help(T("Internal resolution of the game (gpu.resolution_scale). The console renders 720p; x3 needs a fast GPU."));


  Section(T("Image"));
  ImGui::Checkbox("FXAA", &s_.fxaa);
  ImGui::SameLine();
  ImGui::TextColored(kDim, "%s", T("slightly blurs the image and does little; recommended off"));
  Help(T("Anti-aliasing applied to the final image (gpu.xenos.swap_post_effect = fxaa)."));

  ImGui::BeginDisabled(s_.api != "d3d12");
  ImGui::Checkbox("AMD FidelityFX CAS", &s_.cas);
  ImGui::SameLine();
  ImGui::TextColored(kDim, "%s", s_.api == "d3d12" ? T("sharpening when the image is scaled to the window")
                                                   : T("Direct3D 12 only"));
  Help(T("Contrast Adaptive Sharpening instead of bilinear scaling of the game image to the window "
         "(gpu.xenos.present_cas). Works while the window is at most 2x the game image per axis. Also in the "
         "game: F4 settings."));
  ImGui::BeginDisabled(!s_.cas);
  float sharp = static_cast<float>(s_.cas_sharpness);
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
  if (ImGui::SliderFloat(T("CAS sharpness"), &sharp, 0.0f, 1.0f, "%.2f"))
    s_.cas_sharpness = std::clamp(static_cast<double>(sharp), 0.0, 1.0);
  ImGui::EndDisabled();
  ImGui::EndDisabled();

  ImGui::Checkbox(T("16:9 letterbox"), &s_.letterbox);
  Help(T("Keep the game's 16:9 picture with black bars on other window shapes (gpu.xenos.present_letterbox). Off stretches it."));

  ImGui::Checkbox("VSync", &s_.vsync);
  ImGui::SameLine();
  ImGui::TextColored(s_.vsync ? kDim : kBad, "%s",
                     T("do not turn off: the game runs faster without it. Off only with an external frame "
                       "limiter at 30 FPS"));
  Help(T("The game ties its speed to the console's vertical blank. With VSync off the SDK runs that vblank at "
         "1 kHz and the simulation speeds up (gpu.vsync). An external limiter (RivaTuner, driver) at 30 FPS "
         "holds the game at its normal 30 steps per second."));
}

// ---------------------------------------------------------------- Network

void App::TabNetwork() {
  ImGui::PushTextWrapPos(0);
  ImGui::TextUnformatted(T("Playing together needs no settings here. In the game: Create Match to host, or search for a "
                           "match to join. The search asks every network of this PC at once - LAN, Wi-Fi, Radmin VPN, "
                           "Hamachi, ZeroTier - and the host answers each player with its address on that network."));
  ImGui::PopTextWrapPos();
  DimWrapped(T("Every player must reach every other player, not only the host: the game is peer-to-peer and the "
               "clients exchange data with each other directly. Before a match, check in the VPN program that "
               "everyone pings everyone; a pair that cannot reach each other may not see each other in the match, "
               "which leads to errors and crashes. Below: Check firewall shows whether the game's ports are open, and "
               "Make Private turns a Public network (often Radmin VPN or Hamachi) into a home one that the firewall "
               "does not block. With a ping above 200 ms the game plays badly (as it did on "
               "the original consoles)."));
  DimWrapped(T("Who should host: a player at 60 FPS (Graphics tab: frame limit 60). The host moves the ghosts; a "
               "host at 30 FPS makes them move in steps for players at 60."));

  Section(T("Host addresses to ask directly"));
  ImGui::PushTextWrapPos(0);
  ImGui::TextColored(kDim, "%s", T("Only for networks without broadcast (Tailscale) or when a host is not found: the "
                                   "search also asks these addresses. Format IP or IP:port (default port = directory port)."));
  ImGui::PopTextWrapPos();
  int remove = -1;
  for (size_t i = 0; i < s_.hosts.size(); ++i) {
    ImGui::PushID(static_cast<int>(i));
    ImGui::BulletText("%s", s_.hosts[i].c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton(T("Remove"))) remove = static_cast<int>(i);
    ImGui::PopID();
  }
  if (remove >= 0) s_.hosts.erase(s_.hosts.begin() + remove);
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
  const bool enter = ImGui::InputTextWithHint("##host", "100.101.102.103", host_input_, sizeof(host_input_),
                                              ImGuiInputTextFlags_EnterReturnsTrue);
  ImGui::SameLine();
  const std::string host = host_input_;
  ImGui::BeginDisabled(!ValidHost(host));
  if ((ImGui::Button(T("Add")) || enter) && ValidHost(host)) {
    if (std::find(s_.hosts.begin(), s_.hosts.end(), host) == s_.hosts.end()) s_.hosts.push_back(host);
    host_input_[0] = 0;
  }
  ImGui::EndDisabled();
  if (!host.empty() && !ValidHost(host)) ImGui::TextColored(kWarn, "%s", T("Not an IPv4 address (IP or IP:port)."));

  Section(T("Network for the game"));
  {
    const char* automatic = T("Automatic");
    std::string current = s_.net_adapter.empty() ? automatic : s_.net_adapter;
    const auto chosen = std::find_if(net_.begin(), net_.end(), [&](const NetAdapter& a) { return a.name == s_.net_adapter; });
    if (!s_.net_adapter.empty()) {
      if (chosen != net_.end()) current += "  (" + IpToString(chosen->ip) + ")";
      else current += std::string("  [") + T("not connected, automatic") + "]";
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 26);
    if (ImGui::BeginCombo(T("Network"), current.c_str())) {
      if (ImGui::Selectable(automatic, s_.net_adapter.empty())) s_.net_adapter.clear();
      for (size_t i = 0; i < net_.size(); ++i) {
        const NetAdapter& a = net_[i];
        ImGui::PushID(static_cast<int>(i));
        const std::string label = std::format("{}  ({})", a.name, IpToString(a.ip));
        if (ImGui::Selectable(label.c_str(), a.name == s_.net_adapter)) s_.net_adapter = a.name;
        ImGui::PopID();
      }
      ImGui::EndCombo();
    }
    Help(T("The address this PC gives the other players (gbmp.public_ip). Choose the network you all play over "
           "(Radmin VPN, Hamachi, ...) when this PC is also on another one, such as a home LAN: a player who is "
           "not on that LAN could otherwise fail to reach you and not see you in the lobby. Automatic: the "
           "game picks one and the players exchange their other addresses."));
  }

  Section(T("This PC's addresses"));
  ImGui::TextColored(kDim, "%s", T("Give a player one of these if the search does not find your match."));
  if (ImGui::BeginTable("##addr", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit)) {
    ImGui::TableSetupColumn(T("Network"), ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(T("Address"));
    ImGui::TableSetupColumn(T("Search"));
    ImGui::TableSetupColumn(T("Windows profile"));
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (size_t i = 0; i < net_.size(); ++i) {
      const NetAdapter& a = net_[i];
      ImGui::PushID(static_cast<int>(i));
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(a.name.c_str());
      if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", a.description.c_str());
      ImGui::TableNextColumn();
      const std::string ip = IpToString(a.ip);
      ImGui::Text("%s/%u", ip.c_str(), a.prefix);
      ImGui::TableNextColumn();
      if (a.broadcast)
        ImGui::TextColored(kGood, "%s", T("broadcast"));
      else
        ImGui::TextColored(kWarn, "%s", T("address only"));
      if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", a.broadcast ? std::format("{} {}", T("Searches go to"), IpToString(a.broadcast)).c_str()
                                            : T("No broadcast on this network: players add this PC's address above."));
      ImGui::TableNextColumn();
      ImGui::TextColored(a.category == NetCategory::kPublic ? kWarn : kDim, "%s", T(CategoryName(a.category)));
      if (a.category == NetCategory::kPublic) {
        ImGui::SameLine();
        if (ImGui::SmallButton(T("Make Private..."))) confirm_private_ = a;
      }
      ImGui::TableNextColumn();
      if (ImGui::SmallButton(T("Copy"))) {
        SDL_SetClipboardText(ip.c_str());
        Status(std::format("{} {} ({})", T("Copied"), ip, a.name));
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  if (ImGui::Button(T("Refresh##net"))) {
    RefreshNetwork();
    firewall_.reset();
  }
  ImGui::PushTextWrapPos(0);
  ImGui::TextColored(kDim, "%s", T("Windows treats Public networks more strictly: VPN adapters (Radmin, Hamachi) are often "
                                   "Public. The firewall rule below covers Public too; Private is only needed if other "
                                   "programs block on it."));
  ImGui::PopTextWrapPos();

  Section(T("Windows Firewall"));
  const fs::path exe = paths_.exe_dir / gbmp::names::kGameExe;
  if (!firewall_) {
    if (ImGui::Button(T("Check firewall"))) firewall_ = CheckFirewall(exe, s_.port, s_.dir_port);
  } else if (!firewall_->read_ok) {
    ImGui::TextColored(kWarn, "%s", firewall_->error.c_str());
  } else {
    const char* names[3] = {"Domain", "Private", "Public"};
    bool all = true;
    for (int i = 0; i < 3; ++i) {
      const bool ok = !firewall_->enabled[i] || firewall_->allowed[i];
      all &= ok;
      ImGui::TextColored(ok ? kGood : kBad, "%s: %s", T(names[i]),
                         !firewall_->enabled[i] ? T("firewall off")
                                                : (firewall_->allowed[i] ? T("UDP to the game allowed") : T("incoming UDP blocked")));
    }
    if (!firewall_->rules.empty()) {
      std::string r;
      for (const auto& n : firewall_->rules) r += (r.empty() ? "" : ", ") + n;
      ImGui::TextColored(kDim, "%s: %s", T("Rules"), r.c_str());
    }
    if (!all) {
      ImGui::TextColored(kWarn, "%s", T("Other players cannot reach this PC's match on the blocked profiles."));
      if (ImGui::Button(T("Allow the game through the firewall..."))) confirm_firewall_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Check again"))) firewall_ = CheckFirewall(exe, s_.port, s_.dir_port);
  }

  if (ImGui::CollapsingHeader(T("Ports and instances"))) {
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::InputInt(T("Game port (UDP)"), &s_.port, 0);
    Help(T("gbmp.port: the game's own traffic. Default 1000."));
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::InputInt(T("Directory port (UDP)"), &s_.dir_port, 0);
    Help(T("gbmp.dir_port: match search and announcements. Default 3100. All players must use the same ports."));
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::SliderInt(T("Instance on this PC"), &s_.instance, 0, 7);
    Help(T("For several copies of the game on one PC: each adds 10 x instance to both ports. Normally 0."));
    s_.port = std::clamp(s_.port, 1, 65000);
    s_.dir_port = std::clamp(s_.dir_port, 1, 65000);
  }
}

// ---------------------------------------------------------------- Profile

void App::TabProfile() {
  const bool running = GameRunning();
  if (running)
    ImGui::TextColored(kWarn, "%s", T("The game is running: the profile is read and changed only while it is closed."));
  ImGui::BeginDisabled(running);

  Section(T("Player"));
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
  if (ImGui::InputText(T("Gamertag"), gamertag_input_, sizeof(gamertag_input_))) {
    if (ValidGamertag(gamertag_input_)) s_.gamertag = gamertag_input_;
  }
  Help(T("Your name in the game: other players see it in the lobby, in matches and on the scoreboard."));
  if (!ValidGamertag(gamertag_input_)) ImGui::TextColored(kBad, "%s", T("1 to 15 Latin letters, digits or symbols."));

  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
  ImGui::InputText("XUID", xuid_input_, sizeof(xuid_input_), ImGuiInputTextFlags_CharsHexadecimal);
  uint64_t typed = 0, cur = 0;
  ParseXuid(s_.xuid, cur);
  const bool typed_ok = ParseXuid(xuid_input_, typed) || ParseXuid(std::string("0x") + xuid_input_, typed);
  ImGui::SameLine();
  ImGui::BeginDisabled(!typed_ok || typed == cur);
  if (ImGui::Button(T("Use this XUID"))) pending_xuid_ = FormatXuid(typed);
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (ImGui::Button(T("Generate new XUID"))) pending_xuid_ = NewXuid();
  Help(T("Online-format player id (0x0009...). Every player in a match needs a different one; it is created once per "
         "installation. Statistics are stored per XUID."));
  if (!typed_ok) ImGui::TextColored(kWarn, "%s", T("An online XUID is 16 hex digits starting with 0009."));

  if (!profile_loaded_) {
    if (!running) ImGui::TextColored(kBad, "%s", profile_error_.c_str());
    ImGui::EndDisabled();
    if (!running && ImGui::Button(T("Reload"))) ReloadProfile();
    return;
  }

  Section(T("Ghostbusting career (Ranked)"));
  const int64_t money = profile_.Value(kStatMoney);
  const int rank = std::clamp(static_cast<int>(profile_.Value(kStatRank)), 0, 19);
  ImGui::Text("%s: %s", T("Money"), Money(money).c_str());
  ImGui::SameLine();
  ImGui::TextColored(kDim, "  (player_money)");
  ImGui::Text("%s: %d - %s", T("Rank"), rank + 1, T(kRanks[rank].name));
  const int by_money = RankForMoney(money);
  if (by_money != rank)
    ImGui::TextColored(kDim, "%s %d - %s", T("At the end of the next job the game sets rank"), by_money + 1,
                       T(kRanks[by_money].name));
  if (by_money < 19) {
    const int64_t lo = kRanks[by_money].money, hi = kRanks[by_money + 1].money;
    ImGui::ProgressBar(static_cast<float>(money - lo) / static_cast<float>(hi - lo), ImVec2(ImGui::GetFontSize() * 20, 0),
                       std::format("{} {} {}", T("next"), Money(hi), T(kRanks[by_money + 1].name)).c_str());
  }
  ImGui::Text("%s: %lld", T("Ghosts trapped"), static_cast<long long>(profile_.Value(kStatGhostsTrapped)));
  ImGui::TextColored(kDim, "%s", T("Campaign money exists only during a campaign; the game keeps career money."));

  Section(Trophies() ? T("Trophies") : T("Achievements"));
  int unlocked = 0;
  for (const auto& a : profile_.Achievements()) unlocked += a.unlocked;
  ImGui::Text("%d / %zu", unlocked, profile_.Achievements().size());
  const float icon = ImGui::GetFontSize() * 2.6f;
  auto cell = [&](const Achievement& a) {
    if (ImTextureID t = Icon(a.icon)) {
      ImGui::ImageWithBg(ImTextureRef(t), ImVec2(icon, icon), ImVec2(0, 0), ImVec2(1, 1),
                         ImVec4(0, 0, 0, 0), a.unlocked ? ImVec4(1, 1, 1, 1) : ImVec4(0.45f, 0.45f, 0.45f, 0.5f));
    } else {
      ImGui::Dummy(ImVec2(icon, icon));
    }
    const bool icon_hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip);
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::TextColored(a.unlocked ? kGood : kDim, "%s", a.label.c_str());
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(kDim, "%s", a.description.c_str());
    ImGui::PopTextWrapPos();
    AchievementProgress(a);
    ImGui::EndGroup();
    if (icon_hovered || ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) AchievementTooltip(a);
  };
  if (ImGui::BeginTable("##ach", 2, ImGuiTableFlags_SizingStretchSame)) {
    for (const auto& a : profile_.Achievements()) {
      if (a.id == kMasterAchievementId) continue;
      ImGui::TableNextColumn();
      cell(a);
    }
    ImGui::EndTable();
  }
  // 141 "Who You Gonna Call?" (every other one): last, across the whole width.
  for (const auto& a : profile_.Achievements()) {
    if (a.id != kMasterAchievementId) continue;
    ImGui::Spacing();
    cell(a);
  }

  Section(T("Most Wanted ghosts"));
  ImGui::Text("%s: %d / 20", T("Captured"), profile_.MostWantedCount());
  MostWantedGrid();
  ImGui::TextColored(kDim, "%s", T("Each chain unlocks in order, top to bottom. Hold the mouse over a ghost to see what makes it appear."));

  // The post-job awards: Overachiever (140) needs 30 different ones.
  Section(T("Post-job awards"));
  {
    int have = 0;
    for (int i = 0; i < 45; ++i) have += HasPostJobAward(profile_, i);
    ImGui::Text("%d / 45", have);
    ImGui::SameLine();
    ImGui::TextColored(kDim, "%s", T("(Overachiever needs 30 different ones; given on the wrap-up screen after a job)"));
    if (ImGui::BeginTable("##awards", 3, ImGuiTableFlags_SizingStretchSame)) {
      for (int i = 0; i < 45; ++i) {
        ImGui::TableNextColumn();
        const bool got = HasPostJobAward(profile_, i);
        ImGui::TextColored(got ? kGood : kDim, "%s %s", got ? "[x]" : "[ ]", kPostJobAwards[i]);
      }
      ImGui::EndTable();
    }
  }

  // Gozer's Most Wanted (139): every job of every map.
  Section(T("Maps and jobs"));
  {
    ImGui::Text("%d / 48", MapJobsDone(profile_));
    ImGui::SameLine();
    ImGui::TextColored(kDim, "%s", T("(Gozer's Most Wanted needs every job on every map, completed in Ranked Matches)"));
    if (ImGui::BeginTable("##mapjobs", 7, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
      ImGui::TableSetupColumn(T("Map"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
      for (int j = 0; j < 6; ++j) ImGui::TableSetupColumn(T(kJobTypes[j]), ImGuiTableColumnFlags_WidthStretch, 1.0f);
      ImGui::TableHeadersRow();
      for (int l = 0; l < 4; ++l) {
        for (int m = 0; m < 3; ++m) {
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::Text("%s", T(kMaps[l][m].name));
          ImGui::SameLine();
          ImGui::TextColored(kDim, "(%s)", T(kLocations[l]));
          for (int j = 0; j < 6; ++j) {
            ImGui::TableNextColumn();
            if (!MapHasJob(l, m, j)) {
              ImGui::TextColored(kDim, "%s", " -");
            } else {
              const bool got = MapJobDone(profile_, l, m, j);
              ImGui::TextColored(got ? kGood : kDim, "%s", got ? "[x]" : "[ ]");
            }
          }
        }
      }
      ImGui::EndTable();
    }
  }

  Section(T("Reset"));
  ImGui::TextColored(kDim, "%s",
                     Trophies() ? T("A backup of the statistics and trophies is written to user_data\\backups first.")
                                : T("A backup of the statistics and achievements is written to user_data\\backups first."));
  if (ImGui::Button(T("Most Wanted"))) confirm_reset_ = ResetKind::kMostWanted;
  ImGui::SameLine();
  if (ImGui::Button(T("Money and rank"))) confirm_reset_ = ResetKind::kMoneyRank;
  ImGui::SameLine();
  if (ImGui::Button(T("All statistics"))) confirm_reset_ = ResetKind::kStatistics;
  ImGui::SameLine();
  if (ImGui::Button(Trophies() ? T("Trophies") : T("Achievements"))) confirm_reset_ = ResetKind::kAchievements;
  ImGui::SameLine();
  if (ImGui::Button(T("Everything"))) confirm_reset_ = ResetKind::kAll;
  ImGui::EndDisabled();
  if (ImGui::Button(T("Open backups folder"))) OpenFolder(paths_.backups);
  ImGui::SameLine();
  if (ImGui::Button(T("Reload"))) ReloadProfile();
  ImGui::TextColored(kDim, "%s: %s", T("Statistics file"), PathText(profile_.StatsFile()).c_str());
}

// ---------------------------------------------------------------- Game

void App::TabGame() {
  Section(T("Game files"));
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 26);
  if (ImGui::InputText(T("Game folder"), game_root_input_, sizeof(game_root_input_),
                       ImGuiInputTextFlags_EnterReturnsTrue) ||
      ImGui::IsItemDeactivatedAfterEdit()) {
    s_.game_root = game_root_input_;
    game_check_ = CheckGameFolder(Resolve(paths_, s_.game_root));
    if (game_check_.xex) hasher_.Start(Resolve(paths_, s_.game_root) / "default.xex");
  }
  ImGui::SameLine();
  if (ImGui::Button(T("Browse...##game"))) {
    dialog_target_ = 1;
    SDL_ShowOpenFolderDialog(
        [](void* self, const char* const* files, int) {
          if (!files || !files[0]) return;
          auto* app = static_cast<App*>(self);
          std::lock_guard lock(app->dialog_mutex_);
          app->dialog_result_ = files[0];
        },
        this, window_, nullptr, false);
  }
  ImGui::TextColored(kDim, "%s %s", T("Resolved:"), PathText(Resolve(paths_, s_.game_root)).c_str());

  const GameCheck& c = game_check_;
  if (!c.folder) {
    ImGui::TextColored(kBad, "%s", T("Folder not found."));
  } else {
    ImGui::TextColored(c.xex ? kGood : kBad, "default.xex: %s",
                       c.xex ? std::format("{:.1f} MB", c.xex_size / 1048576.0).c_str() : T("missing"));
    if (c.xex) {
      const std::string h = hasher_.Result();
      if (hasher_.Running() || h.empty())
        ImGui::TextColored(kDim, "SHA-256: %s", T("computing..."));
      else if (h == kXexTu2Sha256)
        ImGui::TextColored(kGood, "SHA-256: %s (%s)", T("multiplayer build with Title Update 2"), h.substr(0, 16).c_str());
      else if (h.starts_with("error"))
        ImGui::TextColored(kBad, "%s", h.c_str());
      else
        ImGui::TextColored(kWarn, "SHA-256: %s... %s", h.substr(0, 16).c_str(),
                           T("is not the decrypted TU2 multiplayer xex (tools/applyxexp.py); the game may not work."));
    }
    ImGui::TextColored(c.missing.empty() ? kGood : kBad, "%s: %d / %d", T("Archives"), c.assets_found, c.assets_total);
    for (const auto& m : c.missing) ImGui::BulletText("%s %s", T("missing"), m.c_str());
  }
  if (ImGui::Button(T("Check again"))) {
    game_check_ = CheckGameFolder(Resolve(paths_, s_.game_root));
    if (game_check_.xex) hasher_.Start(Resolve(paths_, s_.game_root) / "default.xex");
  }

  Section(T("DLC"));
  DimWrapped(T("Ghoul/Mayor Heads adds the Mayor and the Ghoul to the multiplayer characters (LB in the game lobby). "
               "The Gold Pack gives your Ghostbuster the Golden Proton Pack, the Jumpsuit a Ghostbusters II "
               "shoulder patch. Bring your own Xbox 360 package: the file itself, a folder with it or a .zip. It is "
               "copied to the dlc folder next to the game and used from the next start. Peck and the Zombie are on the "
               "disc and need no package (off by default). A box turns each one on or off for you; the characters "
               "the others play are seen either way."));
  // Peck and the Zombie: the zombie_peck_heads key, art on the disc; no package exists.
  ImGui::PushID("peck_zombie");
  ImGui::TextColored(kGood, "%s", T("Peck/Zombie Heads"));
  ImGui::SameLine();
  ImGui::Checkbox("##on", &s_.peck_zombie);
  Help(T("gbmp.peck_zombie: Peck and the Zombie among the multiplayer characters (LB in the game lobby)."));
  ImGui::PopID();
  if (dlc_.empty()) {
    ImGui::TextColored(kDim, "%s", T("No DLC package installed."));
  } else {
    int remove = -1;
    for (int i = 0; i < int(dlc_.size()); ++i) {
      const DlcPackage& p = dlc_[i];
      ImGui::PushID(i);
      ImGui::TextColored(kGood, "%s", p.name.c_str());
      if (p.kind != DlcKind::kOther) {
        bool& on = p.kind == DlcKind::kGoldPack ? s_.gold_pack
                   : p.kind == DlcKind::kJumpsuit ? s_.jumpsuit
                                                  : s_.ghoul_mayor;
        ImGui::SameLine();
        ImGui::Checkbox("##on", &on);
        Help(p.kind == DlcKind::kGoldPack ? T("gbmp.gold_pack: your Ghostbuster wears the Golden Proton Pack.")
             : p.kind == DlcKind::kJumpsuit
                 ? T("gbmp.jumpsuit: your Ghostbuster wears the Ghostbusters II shoulder patch.")
                 : T("gbmp.ghoul_mayor: the Mayor and the Ghoul among the multiplayer characters (LB in the game lobby)."));
      }
      ImGui::SameLine();
      if (ImGui::SmallButton(T("Remove"))) remove = i;
      ImGui::PopID();
    }
    if (remove >= 0) {
      std::error_code ec;
      std::filesystem::remove(dlc_[remove].file, ec);
      dlc_log_ = {ec ? std::format("{}: {} ({})", dlc_[remove].name, T("not removed, close the game first"), ec.message())
                     : std::format("{}: {}", dlc_[remove].name, T("removed"))};
      RefreshDlc();
    }
  }
  if (ImGui::Button(T("Add DLC..."))) {
    static const SDL_DialogFileFilter kFilters[] = {{"Xbox 360 package or .zip", "*"}, {"Zip archive", "zip"}};
    SDL_ShowOpenFileDialog(
        [](void* self, const char* const* files, int) {
          if (!files) return;
          auto* app = static_cast<App*>(self);
          std::lock_guard lock(app->dialog_mutex_);
          for (; *files; ++files) app->dlc_picked_.push_back(std::filesystem::path(std::u8string(
                                      reinterpret_cast<const char8_t*>(*files))));
        },
        this, window_, kFilters, 2, nullptr, true);
  }
  ImGui::SameLine();
  if (ImGui::Button(T("Open DLC folder"))) {
    std::error_code ec;
    std::filesystem::create_directories(paths_.exe_dir / "dlc", ec);
    OpenFolder(paths_.exe_dir / "dlc");
  }
  ImGui::SameLine();
  if (ImGui::Button(T("Check again##dlc"))) RefreshDlc();
  for (const auto& line : dlc_log_) ImGui::TextColored(kDim, "%s", line.c_str());

  Section(T("Player data"));
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 26);
  if (ImGui::InputText(T("User folder"), user_root_input_, sizeof(user_root_input_),
                       ImGuiInputTextFlags_EnterReturnsTrue) ||
      ImGui::IsItemDeactivatedAfterEdit()) {
    s_.user_root = user_root_input_;
    ReloadProfile();
  }
  Help(T("app.user_root: statistics, achievements and the game's profile. The .bat files of the package use the same "
         "folder 'user'."));
  ImGui::SameLine();
  if (ImGui::Button(T("Browse...##user"))) {
    dialog_target_ = 2;
    SDL_ShowOpenFolderDialog(
        [](void* self, const char* const* files, int) {
          if (!files || !files[0]) return;
          auto* app = static_cast<App*>(self);
          std::lock_guard lock(app->dialog_mutex_);
          app->dialog_result_ = files[0];
        },
        this, window_, nullptr, false);
  }

  Section(T("Launcher"));
  ImGui::TextUnformatted(T("After Play"));
  ImGui::SameLine();
  if (ImGui::RadioButton(T("minimize the launcher"), s_.after_play == "minimize")) s_.after_play = "minimize";
  ImGui::SameLine();
  if (ImGui::RadioButton(T("close it"), s_.after_play == "close")) s_.after_play = "close";
  ImGui::SameLine();
  if (ImGui::RadioButton(T("keep it open"), s_.after_play == "keep")) s_.after_play = "keep";

  const auto langs = AvailableLanguages(paths_.exe_dir);
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
  if (ImGui::BeginCombo(T("Language"), s_.language.c_str())) {
    for (const auto& l : langs)
      if (ImGui::Selectable(l.c_str(), l == s_.language)) {
        s_.language = l;
        LoadLanguage(paths_.exe_dir, l);
      }
    ImGui::EndCombo();
  }
  Help(T("Translations are lang\\<code>.toml files next to the launcher."));

  ImGui::TextColored(kDim, "%s %s", T("Settings:"), PathText(paths_.settings).c_str());
}

void App::RefreshDlc() { dlc_ = ListDlc(paths_.exe_dir / "dlc"); }

// ---------------------------------------------------------------- Input

// Connected controllers, named the way the SDK's SDL3 input driver identifies them for
// hid.user_device (SDK patch 0013): XInput slot, else USB vendor/product/serial, else name (#K).
void App::RefreshControllers() {
  controllers_.clear();
  controllers_ms_ = SDL_GetTicks();
  int n = 0;
  SDL_JoystickID* ids = SDL_GetGamepads(&n);
  if (!ids) return;
  std::map<std::string, int> same_name;
  for (int i = 0; i < n; ++i) {
    const char* raw = SDL_GetGamepadNameForID(ids[i]);
    const std::string name = raw ? raw : "Controller";
    const char* path = SDL_GetGamepadPathForID(ids[i]);
    const int player = SDL_GetGamepadPlayerIndexForID(ids[i]);
    std::string serial;
    if (SDL_Gamepad* g = SDL_OpenGamepad(ids[i])) {
      if (const char* s = SDL_GetGamepadSerial(g)) serial = s;
      SDL_CloseGamepad(g);
    }
    const int rank = ++same_name[name];
    Controller c;
    c.id = ids[i];
    if (path && std::string_view(path).starts_with("XInput#") && player >= 0 && player < 4) {
      c.spec = std::format("xinput:{}", player);
      c.label = std::format("{}  (XInput, player {})", name, player + 1);
    } else if (!serial.empty()) {
      c.spec = std::format("pad:{:04X}:{:04X}:{}", SDL_GetGamepadVendorForID(ids[i]),
                           SDL_GetGamepadProductForID(ids[i]), serial);
      c.label = std::format("{}  (serial {})", name, serial);
    } else {
      c.spec = rank > 1 ? std::format("name:{}#{}", name, rank) : "name:" + name;
      c.label = rank > 1 ? std::format("{}  #{}", name, rank) : name;
    }
    controllers_.push_back(std::move(c));
  }
  SDL_free(ids);
}

void App::TabTheme() {
  struct Theme {
    const char* value;
    const char* name;
    const char* lines[3];
  };
  const Theme themes[2] = {
      {"playstation", "PlayStation 3", {T("Blue colours"), T("Trophies"), T("PlayStation button prompts")}},
      {"xbox", "Xbox 360", {T("Green colours"), T("Achievements"), T("Xbox 360 button prompts")}},
  };
  const float em = ImGui::GetFontSize();
  const float w = (ImGui::GetContentRegionAvail().x - em) / 2;
  ImGui::Spacing();
  for (int i = 0; i < 2; ++i) {
    const Theme& t = themes[i];
    const bool on = (s_.buttons == "playstation") == (i == 0);
    if (i) ImGui::SameLine(0, em);
    ImGui::PushID(i);
    ImGui::PushStyleColor(ImGuiCol_Border, on ? AccentColor() : ImGui::GetStyleColorVec4(ImGuiCol_Border));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, on ? 2.0f : 1.0f);
    ImGui::BeginChild("##theme", ImVec2(w, em * 7.5f), ImGuiChildFlags_Borders);
    if (ImGui::RadioButton(t.name, on) && !on) {
      s_.buttons = t.value;
      ApplyColorScheme(i == 0 ? "ps3" : "xbox");
    }
    ImGui::Spacing();
    for (const char* line : t.lines) ImGui::BulletText("%s", line);
    ImGui::EndChild();
    if (ImGui::IsItemClicked() && !on) {
      s_.buttons = t.value;
      ApplyColorScheme(i == 0 ? "ps3" : "xbox");
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopID();
  }
  ImGui::Spacing();
  DimWrapped(T("gbmp.buttons: the colours of this launcher, the button pictures in the game's menus and hints (the "
               "PS3 pictures come from the PS3 version's art on the same disc), and the notifications: PlayStation 3 "
               "shows a trophy at the top right, Xbox 360 an achievement bar at the bottom."));
  ImGui::Spacing();
  ImGui::Checkbox(T("Background picture"), &s_.background);
  Help(T("launcher_background.jpg (or .png) next to the launcher, dimmed, behind the options."));
}

void App::TabInput() {
  Section(T("Controller"));
  if (SDL_GetTicks() - controllers_ms_ > 2000) RefreshControllers();  // pads come and go
  std::string current = s_.controller.empty() ? T("First controller (default)")
                        : s_.controller == "any" ? T("Any controller")
                                                 : std::string();
  if (current.empty()) {
    for (const auto& c : controllers_)
      if (c.spec == s_.controller) current = c.label;
    if (current.empty()) current = s_.controller + "  [" + T("not connected") + "]";
  }
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 24);
  if (ImGui::BeginCombo(T("Controller of the player"), current.c_str())) {
    if (ImGui::Selectable(T("First controller (default)"), s_.controller.empty())) s_.controller.clear();
    if (ImGui::Selectable(T("Any controller"), s_.controller == "any")) s_.controller = "any";
    for (const auto& c : controllers_)
      if (ImGui::Selectable(c.label.c_str(), c.spec == s_.controller)) s_.controller = c.spec;
    ImGui::EndCombo();
  }
  Help(T("First controller: the pad in XInput slot 1, or the first one connected. Any controller: every pad "
         "controls the player (hid.shared_pads). A chosen pad: only it controls the player (hid.user_device); "
         "useful for several copies of the game on one PC, one pad each. If it is not connected, the game "
         "sees no controller."));
  if (controllers_.empty())
    ImGui::TextColored(kDim, "%s", T("No controllers connected."));
  else
    ImGui::TextColored(kDim, "%s %zu", T("Connected:"), controllers_.size());

  ImGui::Spacing();
  ImGui::Checkbox(T("Vibration"), &s_.vibration);
  Help(T("Controller rumble (hid.vibration)."));
  ImGui::Checkbox(T("Input only while the game window has focus"), &s_.focus_input);
  Help(T("gbmp.focus_input: with two copies of the game on one PC each reacts only while its window is active."));
  float l = static_cast<float>(s_.left_deadzone * 100), r = static_cast<float>(s_.right_deadzone * 100);
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
  if (ImGui::SliderFloat(T("Left stick deadzone"), &l, 0, 50, "%.0f %%")) s_.left_deadzone = l / 100.0;
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
  if (ImGui::SliderFloat(T("Right stick deadzone"), &r, 0, 50, "%.0f %%")) s_.right_deadzone = r / 100.0;
  ImGui::TextColored(kDim, "%s", T("0 % = the game's own deadzone only (hid.left_stick_deadzone / right_stick_deadzone)."));
  StickPreview();
  KeyboardSection();
}

namespace {

// gbmp.key_* (the game's gbmp_settings.h; same order and defaults).
struct KeyAction {
  const char* name;
  const char* label;
  const char* def;
};
constexpr KeyAction kKeyActions[] = {
    {"forward", "Move forward", "W"},
    {"back", "Move back", "S"},
    {"left", "Move left", "A"},
    {"right", "Move right", "D"},
    {"primary_fire", "Primary fire", "LMB"},
    {"secondary_fire", "Secondary fire / slam", "RMB"},
    {"proton_pack", "Proton Pack (Blast Stream / Boson Dart)", "1"},
    {"dark_matter", "Dark Matter Generator (Shock Blast / Stasis)", "2"},
    {"slime", "Plasm Distribution System (Slime Blower / Tether)", "3"},
    {"meson", "Composite Particle System (Meson / Overload)", "4"},
    {"vent", "Vent the Proton Pack", "R"},
    {"capture_stream", "Capture stream (hold)", "Shift"},
    {"interact", "Interact / pick up trap / revive", "E"},
    {"jump", "Jump / evade / sprint", "Space"},
    {"trap", "Throw the ghost trap", "F"},
    {"pke", "PKE meter / paragoggles", "X"},
    {"pause", "Pause menu", "Escape"},
    {"field_guide", "Field guide shortcut", "Tab"},
    {"menu_up", "Menu: up", "Up"},
    {"menu_down", "Menu: down", "Down"},
    {"menu_left", "Menu: left", "Left"},
    {"menu_right", "Menu: right", "Right"},
    {"menu_accept", "Menu: accept", "Return"},
    {"menu_back", "Menu: back", "Escape,Backspace"},
};

// An ImGui key as the SDK names it (rexglue-sdk src/base/virtual_key.cpp), "" when it has no name.
std::string SdkKeyName(ImGuiKey key) {
  if (key >= ImGuiKey_A && key <= ImGuiKey_Z) return std::string(1, char('A' + (key - ImGuiKey_A)));
  if (key >= ImGuiKey_0 && key <= ImGuiKey_9) return std::string(1, char('0' + (key - ImGuiKey_0)));
  if (key >= ImGuiKey_F1 && key <= ImGuiKey_F12) return std::format("F{}", 1 + (key - ImGuiKey_F1));
  if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9) return std::format("Numpad{}", key - ImGuiKey_Keypad0);
  switch (key) {
    case ImGuiKey_Tab: return "Tab";
    case ImGuiKey_LeftArrow: return "Left";
    case ImGuiKey_RightArrow: return "Right";
    case ImGuiKey_UpArrow: return "Up";
    case ImGuiKey_DownArrow: return "Down";
    case ImGuiKey_PageUp: return "PageUp";
    case ImGuiKey_PageDown: return "PageDown";
    case ImGuiKey_Home: return "Home";
    case ImGuiKey_End: return "End";
    case ImGuiKey_Insert: return "Insert";
    case ImGuiKey_Delete: return "Delete";
    case ImGuiKey_Backspace: return "Backspace";
    case ImGuiKey_Space: return "Space";
    case ImGuiKey_Enter: return "Return";
    case ImGuiKey_KeypadEnter: return "NumpadEnter";
    case ImGuiKey_Escape: return "Escape";
    case ImGuiKey_LeftShift: case ImGuiKey_RightShift: return "Shift";
    case ImGuiKey_LeftCtrl: case ImGuiKey_RightCtrl: return "Control";
    case ImGuiKey_LeftAlt: case ImGuiKey_RightAlt: return "Alt";
    case ImGuiKey_Apostrophe: return "Quote";
    case ImGuiKey_Comma: return "Comma";
    case ImGuiKey_Minus: return "Minus";
    case ImGuiKey_Period: return "Period";
    case ImGuiKey_Slash: return "Slash";
    case ImGuiKey_Semicolon: return "Semicolon";
    case ImGuiKey_Equal: return "Plus";
    case ImGuiKey_LeftBracket: return "LBracket";
    case ImGuiKey_Backslash: return "Backslash";
    case ImGuiKey_RightBracket: return "RBracket";
    case ImGuiKey_GraveAccent: return "Backtick";
    case ImGuiKey_CapsLock: return "CapsLock";
    case ImGuiKey_KeypadDivide: return "NumpadSlash";
    case ImGuiKey_KeypadMultiply: return "NumpadStar";
    case ImGuiKey_KeypadSubtract: return "NumpadMinus";
    case ImGuiKey_KeypadAdd: return "NumpadPlus";
    default: return "";
  }
}

}  // namespace

void App::KeyboardSection() {
  Section(T("Keyboard and mouse"));
  ImGui::Checkbox(T("Keyboard and mouse (KB+M)"), &s_.keyboard);
  Help(T("gbmp.keyboard: the PC version's layout, together with the controller. In menus: arrows, Enter "
         "(accept), Escape or Backspace (back). In a match Escape opens the pause menu, and the window "
         "holds the mouse (Alt+Tab lets it go).\n\nOff: controller only - the game window neither holds the "
         "mouse nor takes the keys (F8, F11, F12 still work)."));
  ImGui::TextColored(kDim, "%s", T("The controls are taken from the PC version of the game."));
  if (!s_.keyboard) {
    capturing_.clear();
    return;
  }
  float sens = static_cast<float>(s_.mouse_sensitivity);
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16);
  if (ImGui::SliderFloat(T("Mouse sensitivity"), &sens, 0.1f, 5.0f, "%.2f", ImGuiSliderFlags_Logarithmic))
    s_.mouse_sensitivity = sens;
  ImGui::Checkbox(T("Invert mouse look"), &s_.mouse_invert);

  // Capture: the next key, mouse button or wheel turn becomes the action's key.
  if (!capturing_.empty()) {
    if (capture_wait_ > 0) {
      --capture_wait_;
    } else {
      std::string got;
      const ImGuiIO& io = ImGui::GetIO();
      for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END && got.empty(); ++k)
        if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(k), false)) got = SdkKeyName(static_cast<ImGuiKey>(k));
      static const char* kMouse[] = {"LMB", "RMB", "MMB", "Mouse4", "Mouse5"};
      for (int b = 0; b < 5 && got.empty(); ++b)
        if (ImGui::IsMouseClicked(b)) got = kMouse[b];
      if (got.empty() && io.MouseWheel > 0) got = "WheelUp";
      if (got.empty() && io.MouseWheel < 0) got = "WheelDown";
      if (!got.empty()) {
        for (const auto& k : kKeyActions) {
          if (capturing_ != k.name) continue;
          if (got == k.def) s_.keys.erase(k.name);
          else s_.keys[k.name] = got;
        }
        capturing_.clear();
      }
    }
  }

  ImGui::TextColored(kDim, "%s", T("Click a key, then press the new key or mouse button."));
  if (ImGui::BeginTable("##keys", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
    ImGui::TableSetupColumn(T("Action"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 22);
    ImGui::TableSetupColumn(T("Key"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 10);
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 6);
    ImGui::TableHeadersRow();
    for (const auto& k : kKeyActions) {
      ImGui::PushID(k.name);
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted(T(k.label));
      ImGui::TableNextColumn();
      const auto it = s_.keys.find(k.name);
      const std::string text = capturing_ == k.name ? std::string(T("press a key..."))
                               : it != s_.keys.end() ? it->second
                                                     : std::string(k.def);
      if (ImGui::Button(text.empty() ? T("(none)") : text.c_str(), ImVec2(-FLT_MIN, 0)) && capturing_.empty()) {
        capturing_ = k.name;
        capture_wait_ = 2;
      }
      ImGui::TableNextColumn();
      if (it != s_.keys.end() && ImGui::SmallButton(T("Default"))) s_.keys.erase(k.name);
      ImGui::PopID();
    }
    ImGui::EndTable();
  }

  // Back to this package's defaults: the PC version's keys, sensitivity 1, no inversion.
  const Settings defaults;
  const bool changed = !s_.keys.empty() || s_.mouse_sensitivity != defaults.mouse_sensitivity ||
                       s_.mouse_invert != defaults.mouse_invert;
  ImGui::Spacing();
  ImGui::BeginDisabled(!changed);
  if (ImGui::Button(T("Reset to Defaults"))) ImGui::OpenPopup("##keys_reset");
  ImGui::EndDisabled();
  ImGui::SetItemTooltip("%s", T("All keys, the mouse sensitivity and the inversion back to the defaults."));
  if (ImGui::BeginPopup("##keys_reset")) {
    ImGui::TextUnformatted(T("Reset the keys and the mouse settings to the defaults?"));
    if (ImGui::Button(T("Reset"))) {
      s_.keys.clear();
      s_.mouse_sensitivity = defaults.mouse_sensitivity;
      s_.mouse_invert = defaults.mouse_invert;
      capturing_.clear();
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Cancel"))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
}

namespace {

// SDK deadzone (src/hid/merge.cpp ApplyRadial): an axis inside the radial cutoff is set to 0; the
// rest is passed unchanged (no rescaling).
void ApplyRadial(double percentage, double& x, double& y) {
  if (percentage <= 0.0 || percentage >= 1.0) return;
  const double theta = std::atan2(y, x);
  const double cx = std::cos(theta) * percentage, cy = std::sin(theta) * percentage;
  if (x > -cx && x < cx) x = 0;
  if (y > -cy && y < cy) y = 0;
}

// One stick: outer circle = full range, dashed circle = deadzone, grey dot = the stick as the pad
// reports it, green dot = what the game gets after the deadzone.
void DrawStick(const char* id, const char* title, double raw_x, double raw_y, double deadzone, float size,
               const std::deque<ImVec2>& trail, float max_reach) {
  ImGui::BeginGroup();
  ImGui::TextUnformatted(title);
  const ImVec2 p = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(id, ImVec2(size, size));
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 c(p.x + size / 2, p.y + size / 2);
  const float r = size / 2 - 4;
  dl->AddRectFilled(p, ImVec2(p.x + size, p.y + size), IM_COL32(24, 27, 30, 255), 6);
  dl->AddCircle(c, r, IM_COL32(110, 115, 120, 255), 64, 1.5f);
  dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), IM_COL32(60, 64, 68, 255));
  dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), IM_COL32(60, 64, 68, 255));
  if (deadzone > 0) {
    const float dr = static_cast<float>(r * deadzone);
    dl->AddCircleFilled(c, dr, IM_COL32(230, 160, 60, 40), 64);
    for (int i = 0; i < 48; i += 2) {  // dashed edge
      const float a0 = i * 6.2831853f / 48, a1 = (i + 1) * 6.2831853f / 48;
      dl->AddLine(ImVec2(c.x + std::cos(a0) * dr, c.y + std::sin(a0) * dr),
                  ImVec2(c.x + std::cos(a1) * dr, c.y + std::sin(a1) * dr), IM_COL32(230, 160, 60, 220), 1.5f);
    }
  }
  // Trail of the last positions (as in gamepad testers): rotating the stick draws its range.
  for (size_t i = 1; i < trail.size(); ++i) {
    const int alpha = static_cast<int>(30 + 200.0 * i / trail.size());
    dl->AddLine(ImVec2(c.x + trail[i - 1].x * r, c.y + trail[i - 1].y * r),
                ImVec2(c.x + trail[i].x * r, c.y + trail[i].y * r), IM_COL32(90, 170, 255, alpha), 2.0f);
  }
  double x = raw_x, y = raw_y;
  ApplyRadial(deadzone, x, y);
  const ImVec2 raw(c.x + static_cast<float>(raw_x) * r, c.y + static_cast<float>(raw_y) * r);
  const ImVec2 out(c.x + static_cast<float>(x) * r, c.y + static_cast<float>(y) * r);
  dl->AddCircleFilled(raw, 7, IM_COL32(170, 170, 175, 255));
  dl->AddCircleFilled(out, 5, IM_COL32(110, 220, 110, 255));
  ImGui::Text("%+.2f %+.2f  ->  %+.2f %+.2f", raw_x, -raw_y, x, -y);
  ImGui::TextColored(ImVec4(0.62f, 0.62f, 0.66f, 1), "max %.2f", max_reach);
  ImGui::EndGroup();
}

}  // namespace

void App::StickPreview() {
  Section(T("Sticks"));
  // The pads the game will read: all of them for "Any controller" (hid.shared_pads), else the
  // selected pad, else (first controller) the first one connected.
  std::vector<SDL_JoystickID> want;
  if (s_.controller == "any") {
    for (const auto& c : controllers_) want.push_back(c.id);
  } else {
    for (const auto& c : controllers_)
      if (c.spec == s_.controller) want.push_back(c.id);
    if (want.empty() && s_.controller.empty() && !controllers_.empty()) want.push_back(controllers_.front().id);
  }
  if (want != preview_ids_) {
    for (SDL_Gamepad* g : preview_pads_) SDL_CloseGamepad(g);
    preview_pads_.clear();
    for (SDL_JoystickID id : want)
      if (SDL_Gamepad* g = SDL_OpenGamepad(id)) preview_pads_.push_back(g);
    preview_ids_ = want;
    trail_[0].clear();
    trail_[1].clear();
    max_reach_[0] = max_reach_[1] = 0;
  }
  if (preview_pads_.empty()) {
    ImGui::TextColored(kDim, "%s", controllers_.empty() ? T("Connect a controller to see its sticks here.")
                                                        : T("The chosen controller is not connected."));
    return;
  }
  // Several pads (Any controller): per axis the larger deflection wins, as the SDK merges them.
  auto axis = [&](SDL_GamepadAxis a) {
    int best = 0;
    for (SDL_Gamepad* g : preview_pads_) {
      const int v = SDL_GetGamepadAxis(g, a);
      if (std::abs(v) > std::abs(best)) best = v;
    }
    return std::clamp(best / 32767.0, -1.0, 1.0);
  };
  const float size = ImGui::GetFontSize() * 11;
  const double lx = axis(SDL_GAMEPAD_AXIS_LEFTX), ly = axis(SDL_GAMEPAD_AXIS_LEFTY);
  const double rx = axis(SDL_GAMEPAD_AXIS_RIGHTX), ry = axis(SDL_GAMEPAD_AXIS_RIGHTY);
  const double pos[2][2] = {{lx, ly}, {rx, ry}};
  for (int s = 0; s < 2; ++s) {
    trail_[s].push_back(ImVec2(static_cast<float>(pos[s][0]), static_cast<float>(pos[s][1])));
    while (trail_[s].size() > 90) trail_[s].pop_front();  // ~1.5 s at 60 FPS
    max_reach_[s] = std::max(max_reach_[s], static_cast<float>(std::hypot(pos[s][0], pos[s][1])));
  }
  DrawStick("##ls", T("Left stick"), lx, ly, s_.left_deadzone, size, trail_[0], max_reach_[0]);
  ImGui::SameLine(0, ImGui::GetFontSize() * 3);
  DrawStick("##rs", T("Right stick"), rx, ry, s_.right_deadzone, size, trail_[1], max_reach_[1]);
  if (ImGui::SmallButton(T("Reset max"))) max_reach_[0] = max_reach_[1] = 0;
  if (preview_pads_.size() > 1) {
    ImGui::SameLine();
    ImGui::TextColored(kDim, "%s %zu", T("controllers combined:"), preview_pads_.size());
  }
  ImGui::TextColored(kDim, "%s",
                     T("Grey: the stick as the controller reports it. Green: what the game gets after the deadzone "
                       "(orange circle). The game adds its own small deadzone on top."));
}

// ---------------------------------------------------------------- bottom bar, launching

void App::BottomBar() {
  ImGui::Separator();
  const bool can_play = game_check_.xex && ValidGamertag(s_.gamertag) && !builder_.Running();
  ImGui::BeginDisabled(!can_play);
  const ImVec4 accent = AccentColor();
  ImGui::PushStyleColor(ImGuiCol_Button, accent);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(std::min(1.0f, accent.x * 1.2f), std::min(1.0f, accent.y * 1.2f),
                                                       std::min(1.0f, accent.z * 1.2f), 1));
  if (ImGui::Button(T("Play"), ImVec2(ImGui::GetFontSize() * 8, ImGui::GetFrameHeight() * 1.3f))) Play();
  ImGui::PopStyleColor(2);
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (ImGui::Button(T("Open logs folder"))) OpenFolder(paths_.logs);
  ImGui::SameLine();
  if (GameRunning()) {
    ImGui::TextColored(kWarn, "%s (%d)", T("Game running"), running_count_);
    if (!stuck_.empty()) {
      ImGui::SameLine();
      if (ImGui::Button(std::format("{} ({})###endstuckbtn", T("End stuck game"), stuck_.size()).c_str()))
        confirm_end_stuck_ = true;
      ImGui::SetItemTooltip("%s", T("A game process has had no window for 10 seconds."));
    }
  } else if (!can_play) ImGui::TextColored(kBad, "%s", T("Check the Game tab: default.xex not found."));
  else if (s_.renderer == "native" && !cache_.Ready())
    ImGui::TextColored(kWarn, "%s", T("Play builds the shader cache first (several minutes, once)."));
  ImGui::SameLine();
  if (!status_.empty()) ImGui::TextColored(status_error_ ? kBad : kDim, "%s", status_.c_str());
}

std::wstring App::CommandLine(std::string& summary) {
  const bool native = s_.renderer == "native";
  const auto& list = native || s_.api == "vulkan" ? vulkan_ : d3d12_;
  const int adapter = ResolveAdapter(list, s_.adapter_name, s_.adapter_luid);
  std::string adapter_name;
  for (const auto& a : list)
    if (a.index == adapter) adapter_name = a.name;
  int monitor = 0;  // ui.monitor: 1-based SDL display index, 0 = default
  for (size_t i = 0; i < monitors_.size(); ++i)
    if (monitors_[i] == s_.monitor_name) monitor = static_cast<int>(i) + 1;
  std::string join;
  for (const auto& h : s_.hosts) join += (join.empty() ? "" : ",") + h;
  std::string public_ip;  // the chosen network's current address (it can change: DHCP, VPN reconnect)
  if (!s_.net_adapter.empty())
    for (const NetAdapter& n : NetAdapters())
      if (n.name == s_.net_adapter) {
        public_ip = IpToString(n.ip);
        break;
      }

  std::vector<std::pair<std::string, std::string>> a = {
      {"title.game_root", PathText(Resolve(paths_, s_.game_root))},
      {"title.metadata_root", PathText(paths_.exe_dir / "metadata")},
      {"app.user_root", PathText(Resolve(paths_, s_.user_root))},
      {"log.file_name", PathText(paths_.logs / gbmp::names::kLogFile)},
      {"kernel.headless", "true"},
      {"gbmp.xuid", s_.xuid},
      {"gbmp.gamertag", s_.gamertag},
      {"gbmp.net_mode", "auto"},
      {"gbmp.instance", std::to_string(s_.instance)},
      {"gbmp.port", std::to_string(s_.port)},
      {"gbmp.dir_port", std::to_string(s_.dir_port)},
      {"gbmp.join", join},
      {"gbmp.focus_input", s_.focus_input ? "true" : "false"},
      {"hid.shared_pads", s_.controller == "any" ? "true" : "false"},
      {"hid.user_device", s_.controller == "any" ? std::string() : s_.controller},
      {"hid.vibration", s_.vibration ? "true" : "false"},
      {"gbmp.buttons", s_.buttons},
      {"gbmp.gold_pack", s_.gold_pack ? "true" : "false"},
      {"gbmp.jumpsuit", s_.jumpsuit ? "true" : "false"},
      {"gbmp.ghoul_mayor", s_.ghoul_mayor ? "true" : "false"},
      {"gbmp.peck_zombie", s_.peck_zombie ? "true" : "false"},
      // Both renderers without decouple: the engine's own pacing (the emulation at the console's 30 FPS,
      // the native renderer at 60 through gbmp.native_hz, which the game sets itself).
      {"gbmp.decouple", "false"},
      {"ui.fullscreen", s_.fullscreen ? "true" : "false"},
      // (21:9: a window of that shape at the set height, as the game's F8 menu makes it)
      {"ui.window_width", std::to_string(s_.renderer == "native" && ng_.aspect == "21:9"
                                             ? static_cast<int>(std::lround(s_.window_height * 64.0 / 27.0))
                                             : s_.window_width)},
      {"ui.window_height", std::to_string(s_.window_height)},
      {"ui.monitor", std::to_string(monitor)},
      {"hid.left_stick_deadzone", std::format("{:.2f}", s_.left_deadzone)},
      {"hid.right_stick_deadzone", std::format("{:.2f}", s_.right_deadzone)},
      {"gbmp.keyboard", s_.keyboard ? "true" : "false"},
      {"gbmp.mouse_sensitivity", std::format("{:.2f}", s_.mouse_sensitivity)},
      {"gbmp.mouse_invert", s_.mouse_invert ? "true" : "false"},
  };
  for (const auto& [action, keys] : s_.keys) a.push_back({"gbmp.key_" + action, keys});
  // Only when chosen: otherwise a public_ip set by hand in GBReconnected.toml stays in effect.
  if (!public_ip.empty()) a.push_back({"gbmp.public_ip", public_ip});
  if (native) {
    // The frame limit and the image options come from GBReconnected_graphics.toml (shared with the F8 menu):
    // given here they would override the menu's choices.
    a.insert(a.end(), {
        {"gbmp.nr_primary", "true"},
        {"gpu.driver", "null"},
        {"gbmp.nr_gpu", adapter_name},
        {"gbmp.nr_render_scale", std::format("{:g}", s_.native_scale)},
        {"gpu.vsync", "true"},
    });
  } else {
    a.insert(a.end(), {
        {"gpu.driver", s_.api},
        {s_.api == "vulkan" ? "gpu.vulkan.device" : "gpu.d3d12.adapter", std::to_string(adapter)},
        {"gpu.resolution_scale_x", std::to_string(s_.render_scale)},
        {"gpu.resolution_scale_y", std::to_string(s_.render_scale)},
        {"gpu.xenos.swap_post_effect", s_.fxaa ? "fxaa" : "none"},
        {"gpu.vsync", s_.vsync ? "true" : "false"},
        {"gpu.xenos.present_cas", s_.cas && s_.api == "d3d12" ? "true" : "false"},
        {"gpu.xenos.present_cas_sharpness", std::format("{:.2f}", s_.cas_sharpness)},
        {"gpu.xenos.present_letterbox", s_.letterbox ? "true" : "false"},
    });
  }
  // Copies installed before the achievement texts lost "Xbox LIVE": fixed on the way to the game.
  UpdateAchievementList(paths_.exe_dir / "metadata" / "achievements.toml");
  std::wstring cmd = Quote((paths_.exe_dir / gbmp::names::kGameExe).wstring());
  for (const auto& [k, v] : a) {
    cmd += L" " + Quote(Widen("--" + k + "=" + v));
    summary += std::format("--{}={}\n", k, v);
  }
  return cmd;
}

void App::Play() {
  if (!ValidGamertag(s_.gamertag)) return Status(T("Set a valid gamertag on the Profile tab."), true);
  if (builder_.Running()) return;
  if (s_.renderer == "native") {
    if (!vulkan_error_.empty())
      return Status(std::format("{}: {}", T("The native renderer needs Vulkan"), vulkan_error_), true);
    cache_ = CheckShaderCache(paths_.exe_dir, Resolve(paths_, s_.game_root));
    if (!cache_.Ready()) {
      if (!cache_.compiler)
        return Status(T("shadercompiler\\XenosRecomp.exe is missing: cannot build the shader cache."), true);
      return StartShaderBuild(true);
    }
    SaveNativeIfChanged();
  }
  SaveIfChanged();
  std::error_code ec;
  fs::create_directories(paths_.logs, ec);
  std::string summary;
  std::wstring cmd = CommandLine(summary);
  std::ofstream(paths_.logs / "last_launch.txt") << summary;

  ApplyNvidiaPower();  // before the game starts: the driver reads the profile at process start

  SetEnvironmentVariableW(L"GBMP_TRACE", L"0");  // quiet log, as the .bat files do
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, paths_.exe_dir.wstring().c_str(), &si,
                      &pi)) {
    return Status(std::format("{} (error {})", T("Cannot start the game"), GetLastError()), true);
  }
  CloseHandle(pi.hThread);
  if (game_process_) CloseHandle(game_process_);
  game_process_ = pi.hProcess;
  running_count_ = std::max(running_count_, 1);
  profile_loaded_ = false;
  Status(T("Game started."));
  if (s_.after_play == "close") {
    quit_ = true;
  } else if (s_.after_play == "minimize") {
    SDL_MinimizeWindow(window_);
    minimized_for_game_ = true;
  }
}

void App::PollGame() {
  const uint64_t now = SDL_GetTicks();
  if (game_process_ && WaitForSingleObject(game_process_, 0) == WAIT_OBJECT_0) {
    DWORD code = 0;
    GetExitCodeProcess(game_process_, &code);
    CloseHandle(game_process_);
    game_process_ = nullptr;
    Status(std::format("{} {}", T("Game closed, exit code"), code));
    if (minimized_for_game_) {
      SDL_RestoreWindow(window_);
      SDL_RaiseWindow(window_);
      minimized_for_game_ = false;
    }
    last_poll_ms_ = 0;
  }
  if (now - last_poll_ms_ < 1000) return;
  last_poll_ms_ = now;
  const int before = running_count_;
  PollRunning(now);
  if (before && !running_count_) {
    ReloadProfile();
    LoadNativeGraphics(paths_, ng_);  // what the F8 menu changed
    TakeNativeScale();
    ng_saved_ = ng_;
  }
}

void App::PollRunning(uint64_t now) {
  running_ = RunningGames(paths_.exe_dir);
  running_count_ = static_cast<int>(running_.size());
  std::map<uint32_t, uint64_t> since;
  stuck_.clear();
  for (const auto& g : running_) {
    if (g.has_window) continue;
    auto it = windowless_since_.find(g.pid);
    const uint64_t t = it == windowless_since_.end() ? now : it->second;
    since[g.pid] = t;
    if (now - t >= 10000) stuck_.push_back(g.pid);
  }
  windowless_since_ = std::move(since);
}

void App::EndStuckPopup() {
  const char* id = "###endstuck";
  if (confirm_end_stuck_) {
    ImGui::OpenPopup(id);
    confirm_end_stuck_ = false;
  }
  const ImVec2 c = ImGui::GetMainViewport()->GetCenter();
  ImGui::SetNextWindowPos(c, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0));
  if (!ImGui::BeginPopupModal((std::string(T("Game without a window")) + id).c_str(), nullptr,
                              ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    return;
  ImGui::TextWrapped("%s", T("These game processes have no window: they did not finish closing (or never opened). "
                             "They still hold the game's files, memory and network port. End them?"));
  for (const auto& g : running_)
    if (std::find(stuck_.begin(), stuck_.end(), g.pid) != stuck_.end())
      DimWrapped(std::format("PID {}  {}", g.pid, g.path.empty() ? std::string("?") : PathText(g.path)).c_str());
  ImGui::Spacing();
  if (ImGui::Button(T("End them"))) {
    int failed = 0;
    for (uint32_t pid : stuck_)
      if (!EndGameProcess(pid)) ++failed;
    last_poll_ms_ = 0;
    if (failed) Status(std::format("{} {}", T("Could not end processes:"), failed), true);
    else Status(T("Stuck game processes ended."));
    ImGui::CloseCurrentPopup();
  }
  ImGui::SameLine();
  if (ImGui::Button(T("Cancel"))) ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
}

// ---------------------------------------------------------------- shader cache

void App::StartShaderBuild(bool play_after) {
  if (builder_.Running() || GameRunning()) return;
  play_after_build_ = play_after;
  open_build_popup_ = true;
  builder_.Start(paths_.exe_dir, Resolve(paths_, s_.game_root));
}

void App::ShaderBuildPopup() {
  const char* id = "###shaders";
  if (open_build_popup_) {
    ImGui::OpenPopup(id);
    open_build_popup_ = false;
  }
  ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0));
  const std::string title = std::string(T("Building the shader cache")) + id;
  if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) return;
  if (close_build_popup_) {  // built for Play: the game is starting
    close_build_popup_ = false;
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return;
  }
  float fraction = 0;
  const std::string stage = builder_.Stage(fraction);
  ImGui::TextWrapped("%s", T("The native renderer's shaders are translated from your game files. This is done once "
                             "(again only after the game files or the launcher's shader compiler change)."));
  ImGui::Spacing();
  ImGui::TextUnformatted(stage.empty() ? T("Starting...") : stage.c_str());
  ImGui::ProgressBar(fraction, ImVec2(-1, 0));
  if (builder_.Running()) {
    if (ImGui::Button(T("Cancel"))) {
      builder_.Cancel();
      play_after_build_ = false;
    }
    if (play_after_build_) {
      ImGui::SameLine();
      ImGui::TextColored(kDim, "%s", T("The game starts when it is done."));
    }
  } else {
    if (!builder_.Succeeded() && !builder_.Error().empty()) ImGui::TextWrapped("%s", builder_.Error().c_str());
    if (ImGui::Button(T("Close"))) ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

void App::WelcomePopups() {
  auto center = [] {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0));
  };
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
  if (welcome_ == 1 && !ImGui::IsPopupOpen("###welcome")) ImGui::OpenPopup("###welcome");
  center();
  if (ImGui::BeginPopupModal((std::string(T("Welcome")) + "###welcome").c_str(), nullptr, flags)) {
    ImGui::TextWrapped("%s", T("Choose your gamertag: the name other players see in matches (1-15 letters, digits "
                               "or symbols)."));
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 14);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    ImGui::InputText("##welcome_tag", gamertag_input_, 16);
    const bool valid = ValidGamertag(gamertag_input_);
    if (!valid) ImGui::TextColored(kBad, "%s", T("1-15 characters, Latin letters, digits and symbols."));
    ImGui::Spacing();
    ImGui::TextWrapped("%s", std::format("{} {}", T("Your player ID (XUID):"), s_.xuid).c_str());
    DimWrapped(T("Made for this installation: your statistics and achievements are kept under "
                                     "it. Every PC in a match needs its own; the Profile tab can change it."));
    ImGui::Spacing();
    ImGui::BeginDisabled(!valid);
    if (ImGui::Button(T("Continue")) || (valid && ImGui::IsKeyPressed(ImGuiKey_Enter))) {
      s_.gamertag = gamertag_input_;
      SaveIfChanged();
      welcome_ = 2;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::EndPopup();
  }
  if (welcome_ == 2) {
    if (s_.renderer != "native" || cache_.Ready() || !cache_.compiler || !game_check_.xex) {
      welcome_ = 0;
    } else if (!ImGui::IsPopupOpen("###shaderask")) {
      ImGui::OpenPopup("###shaderask");
    }
  }
  center();
  if (ImGui::BeginPopupModal((std::string(T("Shaders")) + "###shaderask").c_str(), nullptr, flags)) {
    ImGui::TextWrapped("%s", T("The game's renderer needs its shaders translated from your game files once. This "
                               "takes several minutes; the PC stays usable. Build them now?"));
    DimWrapped(T("Otherwise it is done when you press Play the first time."));
    ImGui::Spacing();
    if (ImGui::Button(T("Build now"))) {
      welcome_ = 0;
      ImGui::CloseCurrentPopup();
      StartShaderBuild(false);
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Later"))) {
      welcome_ = 0;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
}

// ---------------------------------------------------------------- popups

void App::UpdatePopup() {
  if (installer_.TakeFinished()) {
    if (installer_.Succeeded() && installer_.Changed() > 0) return RestartAfterUpdate();
    if (installer_.Succeeded()) update_error_ = T("Nothing to change: the files are already this version.");
    else update_error_ = installer_.Error();
  }
  if (confirm_update_) {
    ImGui::OpenPopup("##update");
    confirm_update_ = false;
  }
  const float em = ImGui::GetFontSize();
  ImGui::SetNextWindowSize(ImVec2(em * 30, 0));
  ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  if (!ImGui::BeginPopupModal("##update", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize)) return;
  ImGui::TextColored(TitleColor(), "%s %s", T("Version"), update_.Version().c_str());
  ImGui::Spacing();
  if (installer_.Running()) {
    float fraction = 0;
    const std::string stage = installer_.Stage(fraction);
    ImGui::TextUnformatted(T(stage.c_str()));
    ImGui::ProgressBar(fraction, ImVec2(-FLT_MIN, 0), "");
    ImGui::TextColored(kDim, "%s", T("The launcher restarts when it is done."));
  } else {
    ImGui::TextWrapped("%s", T("Download the new version from GitHub and install it? Only the program files that "
                               "changed are replaced; settings, profile, game files and the shader cache stay. The "
                               "launcher restarts afterwards."));
    if (!update_error_.empty()) {
      ImGui::Spacing();
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(kWarn, "%s", update_error_.c_str());
      ImGui::PopTextWrapPos();
    }
    const bool game = GameRunning();
    if (game) ImGui::TextColored(kWarn, "%s", T("Close the game first."));
    ImGui::Spacing();
    ImGui::BeginDisabled(game || update_.Asset().empty());
    ImGui::PushStyleColor(ImGuiCol_Button, AccentColor());
    if (ImGui::Button(T("Update now"))) {
      update_error_.clear();
      SaveIfChanged();
      installer_.Start(update_.Asset(), paths_.exe_dir, paths_.data_dir / "update");
    }
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    if (update_.Asset().empty()) ImGui::SetItemTooltip("%s", T("This release has no .zip to download."));
    ImGui::SameLine();
    if (ImGui::Button(T("What's new")))
      ShellExecuteW(nullptr, L"open", Widen(update_.Url()).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    ImGui::SameLine();
    if (ImGui::Button(T("Later"))) ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

// The new launcher starts with the same user_data folder; this one closes (its exe is now <name>.old,
// deleted by the new one).
void App::RestartAfterUpdate() {
  SaveIfChanged();
  std::wstring cmd = L"\"" + (paths_.exe_dir / "GBReconnected_Launcher.exe").wstring() + L"\"";
  if (paths_.data_dir != paths_.exe_dir / "user_data") cmd += L" --data \"" + paths_.data_dir.wstring() + L"\"";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, paths_.exe_dir.wstring().c_str(), &si,
                      &pi)) {
    update_error_ = std::format("{} ({})", T("Updated, but the new launcher did not start: start it yourself"),
                                GetLastError());
    return;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  quit_ = true;
}

void App::Popups() {
  const fs::path user_root = Resolve(paths_, s_.user_root);
  auto center = [] {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 30, 0));
  };

  if (confirm_reset_) ImGui::OpenPopup("##reset");
  center();
  if (ImGui::BeginPopupModal("##reset", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
    const ResetKind kind = confirm_reset_.value_or(ResetKind::kAll);
    const char* what = kind == ResetKind::kAll            ? (Trophies() ? T("all statistics and trophies") : T("all statistics and achievements"))
                       : kind == ResetKind::kStatistics   ? T("all statistics (money, rank, Most Wanted, records)")
                       : kind == ResetKind::kAchievements ? (Trophies() ? T("all trophies") : T("all achievements"))
                       : kind == ResetKind::kMostWanted   ? T("the captured Most Wanted ghosts")
                                                          : T("money and hunter rank");
    ImGui::PushTextWrapPos(0);
    ImGui::Text("%s %s?", T("Reset"), what);
    ImGui::TextColored(kDim, "%s", T("A backup is made in user_data\\backups first."));
    ImGui::PopTextWrapPos();
    if (ImGui::Button(T("Reset"))) {
      std::string error;
      fs::path backup;
      uint64_t xuid = 0;
      ParseXuid(s_.xuid, xuid);
      if (GameRunning())
        Status(T("Close the game first."), true);
      else if (!launcher::Backup(user_root, paths_.backups, ResetName(kind), backup, error))
        Status(std::format("{}: {}", T("Backup failed, nothing reset"), error), true);
      else if (!Reset(user_root, xuid, kind, error))
        Status(std::format("{}: {}", T("Reset failed"), error), true);
      else
        Status(std::format("{} {}", T("Done. Backup:"), PathText(backup)));
      ReloadProfile();
      confirm_reset_.reset();
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Cancel"))) {
      confirm_reset_.reset();
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  if (!pending_xuid_.empty()) ImGui::OpenPopup("##xuid");
  center();
  if (ImGui::BeginPopupModal("##xuid", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
    uint64_t old_x = 0, new_x = 0;
    ParseXuid(s_.xuid, old_x);
    ParseXuid(pending_xuid_, new_x);
    const bool has_stats = fs::exists(StatsPath(user_root, old_x));
    ImGui::Text("%s %s -> %s", T("Change XUID"), s_.xuid.c_str(), pending_xuid_.c_str());
    ImGui::PushTextWrapPos(0);
    if (has_stats)
      ImGui::TextUnformatted(T("Move the statistics (money, rank, Most Wanted) of the old XUID to the new one? "
                               "Achievements are kept either way."));
    else
      ImGui::TextColored(kDim, "%s", T("The old XUID has no statistics."));
    ImGui::PopTextWrapPos();
    auto apply = [&](bool move) {
      std::string error;
      fs::path backup;
      if (move && has_stats) {
        if (GameRunning()) return Status(T("Close the game first."), true);
        if (!launcher::Backup(user_root, paths_.backups, "xuid-change", backup, error) ||
            !MoveStatistics(user_root, old_x, new_x, error))
          return Status(std::format("{}: {}", T("XUID not changed"), error), true);
      }
      s_.xuid = pending_xuid_;
      Copy(xuid_input_, sizeof(xuid_input_), s_.xuid);
      SaveIfChanged();
      ReloadProfile();
      Status(std::format("{} {}{}", T("XUID is now"), s_.xuid,
                         move && has_stats ? std::format(" ({} {})", T("statistics moved, backup"), PathText(backup)) : ""));
    };
    ImGui::BeginDisabled(GameRunning());
    if (has_stats && ImGui::Button(T("Move statistics"))) {
      apply(true);
      pending_xuid_.clear();
      ImGui::CloseCurrentPopup();
    }
    if (has_stats) ImGui::SameLine();
    if (ImGui::Button(has_stats ? T("Start with empty statistics") : T("Change"))) {
      apply(false);
      pending_xuid_.clear();
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(T("Cancel"))) {
      pending_xuid_.clear();
      Copy(xuid_input_, sizeof(xuid_input_), s_.xuid);
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  if (confirm_rebuild_) ImGui::OpenPopup("##rebuild");
  center();
  if (ImGui::BeginPopupModal("##rebuild", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(T("Rebuild the shader cache?"));
    ImGui::TextColored(kDim, "%s", T("It takes several minutes. The current cache stays in use until the new one is ready."));
    ImGui::PopTextWrapPos();
    if (ImGui::Button(T("Rebuild"))) {
      confirm_rebuild_ = false;
      ImGui::CloseCurrentPopup();
      StartShaderBuild(false);
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Cancel"))) {
      confirm_rebuild_ = false;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  if (confirm_firewall_) ImGui::OpenPopup("##fw");
  center();
  if (ImGui::BeginPopupModal("##fw", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(T("Add an inbound Windows Firewall rule \"Ghostbusters Reconnected (UDP)\" for GBReconnected.exe, UDP ports of instances 0-7, "
                             "all network profiles? Windows asks for administrator rights."));
    ImGui::TextColored(kDim, "netsh advfirewall firewall add rule name=\"Ghostbusters Reconnected (UDP)\" dir=in action=allow protocol=UDP "
                             "localport=%d-%d,%d-%d program=\"...\\GBReconnected.exe\"",
                       s_.port, s_.port + 79, s_.dir_port, s_.dir_port + 79);
    ImGui::PopTextWrapPos();
    if (ImGui::Button(T("Add rule"))) {
      std::string error;
      if (AddFirewallRule(paths_.exe_dir / gbmp::names::kGameExe, s_.port, s_.dir_port, error))
        Status(T("Firewall rule added."));
      else
        Status(std::format("{}: {}", T("Firewall rule not added"), error), true);
      firewall_ = CheckFirewall(paths_.exe_dir / gbmp::names::kGameExe, s_.port, s_.dir_port);
      confirm_firewall_ = false;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Cancel"))) {
      confirm_firewall_ = false;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  if (confirm_private_) ImGui::OpenPopup("##private");
  center();
  if (ImGui::BeginPopupModal("##private", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
    const NetAdapter a = confirm_private_.value_or(NetAdapter{});
    ImGui::PushTextWrapPos(0);
    ImGui::Text("%s \"%s\" %s", T("Set the Windows network profile of"), a.name.c_str(), T("to Private?"));
    ImGui::TextColored(kDim, "%s", T("Only for networks you trust (your LAN, your VPN group). Windows asks for "
                                     "administrator rights."));
    ImGui::PopTextWrapPos();
    if (ImGui::Button(T("Make Private"))) {
      std::string error;
      if (SetNetworkPrivate(a.if_index, error))
        Status(std::format("{} {}", a.name, T("is now Private.")));
      else
        Status(std::format("{}: {}", T("Profile not changed"), error), true);
      RefreshNetwork();
      confirm_private_.reset();
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Cancel"))) {
      confirm_private_.reset();
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
}

}  // namespace launcher
