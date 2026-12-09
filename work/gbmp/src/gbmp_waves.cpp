// gbmp - Survival waves: the museum Egypt wave 9 statue fix, and wave counters for diagnostics.
//
// A level's waves (CWave, .lvl <wave> blocks) are run on the host only: their end check sub_824888D0
// (r3 = the wave, called each frame for a running wave; true = it ended). With endCondition 0
// (wave+0xA4) and groupBehavior 0 (+0xBC) a wave ends when numberOfEnemies(all groups) (sub_82487458) is
// 0: per wave group, the enemies still to come (per group entry, entry+0x88; entries at group+0xF8,
// count +0xF4) plus the ones out and not defeated yet (group+0x138; their actors listed at +0x114).
// The wave's group names: wave+0x168 count, wave+0x16C array of char*; the groups are found by name
// (inline at group+0x4C) in the game rules' list (wave+0x170 -> +0x9C count, +0xA0 array), as
// sub_823AFF90 does. The wave's own name is inline at wave+0x4C.
//
// The bug (original, reproduced 2026-12-09): museum Egypt Survival (mp_c3_egypt_survival.lvl), Wave9 =
// Wave9_Possessors (6-8 female possessors from the portals) + Wave9_Statue1..4 (one egyptianStatue
// CBiped each, no spawn event). A statue comes alive only when a possessor enters it; one never entered
// can be aimed at (red reticle) but not destroyed. Trap every possessor before it entered every statue and
// the wave keeps counting the idle statues: no ghost left, wave 10 never starts.
// gbmp.statue_wave_fix (default on): when a running wave's only enemies left are in statue groups
// (name contains "Statue") - every other group has none to come and none out, and there is at least one
// such other group (so the decorative all-statue waves "Statues" / "StatueSetup" / "StatueWave" are left
// alone) - for 2 s, those statue groups are cleared with sub_82486DB0(group, 1, 0, 0, 1), the call the
// end check itself makes for each group when a wave ends; the next end check then ends the wave as usual
// (its end event, the next wave). No possessor is out then, so none can be inside a statue.
//
// GBMP_WAVE_LOG=1: each wave's counters whenever they change ("gbmp-wave: <wave> end=<c> state=<s> |
// group=<out>[+<to come>] ... | total=<n>"), and every CBiped::activateStatue (sub_821AF098: the
// armour of waves 6/10, by script; possessed statues come alive another way).
// GBMP_WAVE_SKIP_TO=N (test aid, host): the numbered waves before N end as soon as they run.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

namespace {

bool LogEnabled() {
  static const bool on = [] {
    const char* v = std::getenv("GBMP_WAVE_LOG");
    return v && *v && *v != '0';
  }();
  return on;
}

uint32_t Be32(const uint8_t* base, uint32_t at) {
  uint32_t v;
  std::memcpy(&v, base + at, 4);
  return _byteswap_ulong(v);
}

// A guest pointer worth following (the title's heap and image; not null or small).
bool Valid(uint32_t p) {
  return p >= 0x40000000u && p < 0xFFFF0000u;
}

std::string CStr(const uint8_t* base, uint32_t at, size_t max = 63) {
  if (!Valid(at)) return "?";
  const char* s = reinterpret_cast<const char*>(base + at);
  return std::string(s, strnlen(s, max));
}

uint32_t FindGroup(const uint8_t* base, uint32_t rules, uint32_t name) {
  if (!Valid(rules) || !Valid(name)) return 0;
  const uint32_t count = Be32(base, rules + 0x9C);
  const uint32_t list = Be32(base, rules + 0xA0);
  if (!Valid(list) || count > 4096) return 0;
  const char* want = reinterpret_cast<const char*>(base + name);
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t g = Be32(base, list + 4 * i);
    if (Valid(g) && std::strncmp(reinterpret_cast<const char*>(base + g + 0x4C), want, 64) == 0) return g;
  }
  return 0;
}

struct Group {
  std::string name;
  uint32_t at = 0;  // 0: not found
  int out = 0;      // out and not defeated yet
  int to_come = 0;
};

struct Wave {
  std::string name;
  uint32_t end = 0, behavior = 0;
  int32_t state = 0;
  std::vector<Group> groups;
  bool ok = true;
};

Wave Read(const uint8_t* base, uint32_t wave) {
  Wave w;
  w.name = CStr(base, wave + 0x4C);
  w.end = Be32(base, wave + 0xA4);
  w.behavior = Be32(base, wave + 0xBC);
  w.state = static_cast<int32_t>(Be32(base, wave + 0x174));
  const uint32_t n = Be32(base, wave + 0x168);
  const uint32_t names = Be32(base, wave + 0x16C);
  const uint32_t rules = Be32(base, wave + 0x170);
  if (n > 64 || (n && !Valid(names))) {
    w.ok = false;
    return w;
  }
  for (uint32_t i = 0; i < n; ++i) {
    Group g;
    const uint32_t name = Be32(base, names + 4 * i);
    g.name = CStr(base, name);
    g.at = FindGroup(base, rules, name);
    if (!g.at) {
      w.ok = false;
    } else {
      g.out = static_cast<int32_t>(Be32(base, g.at + 0x138));
      const uint32_t entries = Be32(base, g.at + 0xF4);
      const uint32_t list = Be32(base, g.at + 0xF8);
      if (entries > 64 || (entries && !Valid(list))) {
        w.ok = false;
      } else {
        for (uint32_t e = 0; e < entries; ++e) {
          const uint32_t entry = Be32(base, list + 4 * e);
          if (Valid(entry)) g.to_come += static_cast<int32_t>(Be32(base, entry + 0x88));
        }
      }
    }
    w.groups.push_back(std::move(g));
  }
  return w;
}

std::string Describe(const Wave& w) {
  std::string out = "end=" + std::to_string(w.end) + " behavior=" + std::to_string(w.behavior) +
                    " state=" + std::to_string(w.state) + " |";
  int total = 0;
  for (const Group& g : w.groups) {
    out += " " + g.name + "=";
    if (!g.at) {
      out += "?";
      continue;
    }
    out += std::to_string(g.out);
    if (g.to_come) out += "+" + std::to_string(g.to_come);
    total += g.out + g.to_come;
  }
  if (!w.ok) out += " (unreadable)";
  return out + " | total=" + std::to_string(total);
}

bool IsStatueGroup(const Group& g) {
  return g.name.find("Statue") != std::string::npos;
}

// Only idle statues left: every other group done, at least one other group, a statue still out.
bool OnlyStatuesLeft(const Wave& w) {
  if (!w.ok || w.end != 0 || w.behavior != 0 || w.state != 1) return false;
  bool other = false, statue_out = false;
  for (const Group& g : w.groups) {
    if (IsStatueGroup(g)) {
      if (g.to_come) return false;
      statue_out |= g.out > 0;
    } else {
      if (g.out || g.to_come) return false;
      other = true;
    }
  }
  return other && statue_out;
}

// Test aid GBMP_WAVE_SKIP_TO=N: the numbered waves before N ("Wave<n>", "Wave<letter><n>", as the
// Survival levels name them; not the helper waves such as VenomCrawlerWave) are cleared as soon as they
// run, so they end at once and the level goes on to the next one (its own scripts, timers between waves).
int SkipTo() {
  static const int n = [] {
    const char* v = std::getenv("GBMP_WAVE_SKIP_TO");
    return v ? std::atoi(v) : 0;
  }();
  return n;
}

int WaveNumber(const std::string& name) {
  if (name.rfind("Wave", 0) != 0) return 0;
  size_t i = 4;
  if (i < name.size() && name[i] >= 'A' && name[i] <= 'Z') ++i;
  if (i >= name.size()) return 0;
  int n = 0;
  for (; i < name.size(); ++i) {
    if (name[i] < '0' || name[i] > '9') return 0;
    n = n * 10 + (name[i] - '0');
  }
  return n;
}

// Clears groups as the end check does for each group of an ending wave (the caller's registers kept).
template <typename Pick>
std::string ClearGroups(PPCContext& ctx, uint8_t* base, const Wave& w, Pick pick) {
  const PPCContext saved = ctx;
  std::string cleared;
  for (const Group& g : w.groups) {
    if (!g.at || !pick(g)) continue;
    ctx.r3.u64 = g.at;
    ctx.r4.u64 = 1;
    ctx.r5.u64 = 0;
    ctx.r6.u64 = 0;
    ctx.r7.u64 = 1;
    sub_82486DB0(ctx, base);
    cleared += " " + g.name;
  }
  ctx = saved;
  return cleared;
}

constexpr auto kStatueGrace = std::chrono::seconds(2);

std::mutex g_mutex;
std::unordered_map<uint32_t, std::string> g_last;  // wave -> its last logged counters
std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> g_idle_since;  // wave -> statues only

}  // namespace

REX_HOOK_RAW(sub_824888D0) {
  const uint32_t wave = ctx.r3.u32;
  __imp__sub_824888D0(ctx, base);
  const bool log = LogEnabled();
  const bool fix = gbmp::Settings().statue_wave_fix.Get();
  const int skip_to = SkipTo();
  if ((!log && !fix && !skip_to) || !Valid(wave)) return;
  const bool ended = (ctx.r3.u32 & 0xFF) != 0;
  const Wave w = Read(base, wave);

  std::lock_guard lock(g_mutex);
  if (skip_to && !ended && w.ok && w.state == 1) {
    const int number = WaveNumber(w.name);
    if (number > 0 && number < skip_to) {
      const std::string cleared = ClearGroups(ctx, base, w, [](const Group& g) { return g.out || g.to_come; });
      if (!cleared.empty()) REXLOG_INFO("gbmp-wave: {}: skipped (GBMP_WAVE_SKIP_TO={}):{}", w.name, skip_to, cleared);
      return;
    }
  }
  if (log) {
    std::string now = Describe(w);
    if (ended) now += " ENDED";
    std::string& last = g_last[wave];
    if (now != last) {
      last = now;
      REXLOG_INFO("gbmp-wave: {} {}", w.name, now);
    }
  }
  if (!fix || ended || !OnlyStatuesLeft(w)) {
    g_idle_since.erase(wave);
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  const auto [it, first] = g_idle_since.try_emplace(wave, now);
  if (first || now - it->second < kStatueGrace) return;
  g_idle_since.erase(it);

  const std::string cleared =
      ClearGroups(ctx, base, w, [](const Group& g) { return IsStatueGroup(g) && g.out > 0; });
  REXLOG_INFO("gbmp-wave: {}: only statues no possessor entered were left; removed:{} (the wave ends)", w.name,
              cleared);
}

REX_HOOK_RAW(sub_821AF098) {
  const uint32_t biped = ctx.r3.u32;
  if (LogEnabled() && Valid(biped)) {
    REXLOG_INFO("gbmp-wave: activateStatue {:08X} '{}'", biped, CStr(base, biped + 0x4C));
  }
  __imp__sub_821AF098(ctx, base);
}
