// gbmp - local Xbox LIVE statistics store (see gbmp_stats.h).

#include "gbmp_stats.h"

#include <rex/logging/log_category.h>
#include <rex/platform/file.h>
#include <rex/settings_registry.h>
#include <rex/setting.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <sstream>
#include <vector>

namespace gbmp::stats {

namespace {

struct Key {
  u32 view;
  u16 column;
  bool operator<(const Key& o) const { return view != o.view ? view < o.view : column < o.column; }
};

std::mutex g_mutex;
std::map<u64, std::map<Key, UserData>> g_data;  // XUID -> values
std::map<u64, bool> g_loaded;
std::map<u64, bool> g_remote;  // values from the player's own machine, not saved here

std::filesystem::path Dir() {
  static const std::filesystem::path dir = [] {
    std::string root = ".";
    if (auto found = REX_SETTINGS().Find("app.user_root"); found && *found) root = (*found)->GetText();
    // gbmp_stats2: keyed by attribute id (gbmp_stats from the first 5.3c run was keyed by property id)
    std::filesystem::path p = std::filesystem::path(root) / "gbmp_stats2";
    std::error_code ec;
    std::filesystem::create_directories(p, ec);
    return p;
  }();
  return dir;
}

std::filesystem::path FileOf(u64 xuid) {
  return Dir() / std::format("{:016X}.txt", xuid);
}

std::string Hex(const UserData& d) {
  std::string s;
  for (u8 b : d) s += std::format("{:02X}", b);
  return s;
}

// File format, one value per line: "<view hex> <column hex> <XUSER_DATA 32 hex chars>"
void LoadLocked(u64 xuid) {
  if (g_loaded[xuid]) return;
  g_loaded[xuid] = true;
  std::ifstream f(FileOf(xuid));
  std::string line;
  auto& m = g_data[xuid];
  while (std::getline(f, line)) {
    std::istringstream in(line);
    std::string v, c, h;
    if (!(in >> v >> c >> h) || h.size() != 32) continue;
    UserData d{};
    for (int i = 0; i < 16; ++i) d[i] = static_cast<u8>(std::stoul(h.substr(2 * i, 2), nullptr, 16));
    m[Key{static_cast<u32>(std::stoul(v, nullptr, 16)), static_cast<u16>(std::stoul(c, nullptr, 16))}] = d;
  }
  if (!m.empty()) REXLOG_INFO("gbmp-stats: loaded {} values for {:016X} from {}", m.size(), xuid, FileOf(xuid).string());
}

// Written to <file>.tmp and moved over the old file (WriteHostFile), so a game closed, killed or
// crashed while saving keeps the previous complete career instead of an empty or cut file.
void SaveLocked(u64 xuid) {
  std::string text;
  for (const auto& [k, d] : g_data[xuid]) text += std::format("{:08X} {:04X} {}\n", k.view, k.column, Hex(d));
  if (auto written = rex::platform::WriteHostFile(FileOf(xuid), std::string_view(text)); !written)
    REXLOG_WARN("gbmp-stats: save for {:016X} failed: {}", xuid, written.error().message);
}

// ---- XVC2 stats schema (layouts as tools/spa_stats.py / xenia-netplay spa_info.h) ----

std::map<u32, std::map<u32, u16>> g_schema;  // view -> property id -> attribute id
std::once_flag g_schema_once;

u32 Be32(const std::vector<u8>& b, size_t o) {
  return (u32(b[o]) << 24) | (u32(b[o + 1]) << 16) | (u32(b[o + 2]) << 8) | b[o + 3];
}
u16 Be16(const std::vector<u8>& b, size_t o) {
  return static_cast<u16>((b[o] << 8) | b[o + 1]);
}

void LoadSchema() {
  std::string root = ".";
  if (auto found = REX_SETTINGS().Find("title.game_root"); found && *found) root = (*found)->GetText();
  const auto path = std::filesystem::path(root) / "default.xex";
  std::ifstream f(path, std::ios::binary);
  std::vector<u8> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (d.size() < 16) {
    REXLOG_WARN("gbmp-stats: cannot read {} for the stats schema", path.string());
    return;
  }
  const size_t pe = Be32(d, 8);  // XEX2 PE data offset (uncompressed image)
  for (size_t pos = pe; pos + 24 < d.size(); ++pos) {
    if (d[pos] != 'X' || d[pos + 1] != 'D' || d[pos + 2] != 'B' || d[pos + 3] != 'F') continue;
    const u32 ver = Be32(d, pos + 4), etl = Be32(d, pos + 8), ec = Be32(d, pos + 12), ftl = Be32(d, pos + 16);
    if (ver != 0x10000 || ec > 4096 || etl < ec) continue;
    const size_t entries = pos + 24, data = entries + size_t(etl) * 18 + size_t(ftl) * 8;
    for (u32 i = 0; i < ec && entries + 18 * (i + 1) <= d.size(); ++i) {
      const size_t e = entries + 18 * i;
      const u64 id = (u64(Be32(d, e + 2)) << 32) | Be32(d, e + 6);
      if (Be16(d, e) != 1 || id != 0x58564332) continue;  // metadata section, 'XVC2'
      size_t q = data + Be32(d, e + 10) + 12;              // skip XdbfSectionHeader
      if (q + 2 > d.size()) return;
      const u16 nshared = Be16(d, q);
      q += 2;
      std::vector<std::vector<std::pair<u32, u16>>> shared;
      for (u16 s = 0; s < nshared && q + 12 <= d.size(); ++s) {
        const u16 cols = Be16(d, q), rows = Be16(d, q + 2);
        q += 12;
        std::vector<std::pair<u32, u16>> fields;
        for (u32 fi = 0; fi < u32(cols) + rows && q + 0x20 <= d.size(); ++fi, q += 0x20) {
          if (fi < cols) fields.emplace_back(Be32(d, q + 4), Be16(d, q + 12));  // property, attribute
        }
        if (q + 12 > d.size()) return;
        q += Be32(d, q + 8) + 4;  // XPBM section: header size field + 4
        shared.push_back(std::move(fields));
      }
      if (q + 2 > d.size()) return;
      const u16 nviews = Be16(d, q);
      q += 2;
      for (u16 v = 0; v < nviews && q + 16 <= d.size(); ++v, q += 16) {
        const u32 view = Be32(d, q);
        const u16 sidx = Be16(d, q + 8);
        if (sidx < shared.size())
          for (const auto& [prop, attr] : shared[sidx]) g_schema[view][prop] = attr;
      }
      REXLOG_INFO("gbmp-stats: XVC2 schema loaded from {}: {} views", path.string(), g_schema.size());
      return;
    }
  }
  REXLOG_WARN("gbmp-stats: no XVC2 stats schema found in {}", path.string());
}

}  // namespace

bool AttributeOf(u32 view, u32 property_id, u16& attribute) {
  std::call_once(g_schema_once, LoadSchema);
  auto v = g_schema.find(view);
  if (v == g_schema.end()) return false;
  auto p = v->second.find(property_id);
  if (p == v->second.end()) return false;
  attribute = p->second;
  return true;
}

size_t SchemaViews() {
  std::call_once(g_schema_once, LoadSchema);
  return g_schema.size();
}

bool Get(u64 xuid, u32 view, u16 column, UserData& out) {
  std::lock_guard lock(g_mutex);
  LoadLocked(xuid);
  auto& m = g_data[xuid];
  auto it = m.find(Key{view, column});
  if (it == m.end()) return false;
  out = it->second;
  return true;
}

void Set(u64 xuid, u32 view, u16 column, const UserData& value) {
  std::lock_guard lock(g_mutex);
  LoadLocked(xuid);
  g_data[xuid][Key{view, column}] = value;
  if (!g_remote[xuid]) SaveLocked(xuid);
}

void SetAll(u64 xuid, const std::vector<Value>& values) {
  std::lock_guard lock(g_mutex);
  LoadLocked(xuid);
  auto& m = g_data[xuid];
  for (const Value& v : values) m[Key{v.view, v.column}] = v.data;
  if (!g_remote[xuid]) SaveLocked(xuid);
}

std::vector<Value> All(u64 xuid) {
  std::lock_guard lock(g_mutex);
  LoadLocked(xuid);
  std::vector<Value> out;
  for (const auto& [k, d] : g_data[xuid]) out.push_back(Value{k.view, k.column, d});
  return out;
}

bool SetRemote(u64 xuid, const std::vector<Value>& values) {
  std::lock_guard lock(g_mutex);
  g_loaded[xuid] = true;
  auto& m = g_data[xuid];
  bool changed = false;
  if (!g_remote[xuid]) {  // first values from that machine: what this one had stored is not theirs
    g_remote[xuid] = true;
    changed = !m.empty();
    m.clear();
  }
  for (const Value& v : values) {
    UserData& d = m[Key{v.view, v.column}];
    if (d != v.data) {
      d = v.data;
      changed = true;
    }
  }
  return changed;
}

bool IsRemote(u64 xuid) {
  std::lock_guard lock(g_mutex);
  return g_remote[xuid];
}

void Flush(u64 xuid) {
  std::lock_guard lock(g_mutex);
  LoadLocked(xuid);
  if (!g_remote[xuid]) SaveLocked(xuid);
}

size_t Count(u64 xuid) {
  std::lock_guard lock(g_mutex);
  LoadLocked(xuid);
  return g_data[xuid].size();
}

std::string Directory() {
  return Dir().string();
}

}  // namespace gbmp::stats

// ---- Most Wanted: Glutton Slimer's job count (title bug) ----
//
// sub_82451038(r4 = player, r5 = location code 10/20/30/40 or -1 = any, r6 = job type 0..5 or 6 = any)
// returns the jobs completed. It turns the code into an index (code / 10 - 1) and clamps a negative one
// to 0 before testing it, so its own "any location" branch (the job_*_completed totals) is dead code and
// location -1 counts Library jobs. Only Glutton Slimer (data\mostwantedlist.txt: numJobsCompleted = 60,
// no locationCode) asks for any location, which made it need 60 Library jobs. This runs that branch.
#include "generated/default/gbmp_funcs.h"

#include <rex/ppc/hook.h>

#include <atomic>
#include <cstdlib>

REX_HOOK_RAW(sub_82451038) {
  const auto location = static_cast<int32_t>(ctx.r5.u32), type = static_cast<int32_t>(ctx.r6.u32);
  if (location / 10 - 1 >= 0 || type < 0 || type > 6) {
    __imp__sub_82451038(ctx, base);
    return;
  }
  auto be16 = [&](rex::u32 a) { return static_cast<int16_t>(_byteswap_ushort(*reinterpret_cast<rex::u16*>(base + a))); };
  auto be32 = [&](rex::u32 a) { return _byteswap_ulong(*reinterpret_cast<rex::u32*>(base + a)); };
  const rex::u32 r4 = ctx.r4.u32, r5 = ctx.r5.u32, r6 = ctx.r6.u32;
  __imp__sub_82451038(ctx, base);  // the original count (Library), only for the log
  const auto original = static_cast<int32_t>(ctx.r3.u32);
  ctx.r4.u64 = r4;
  ctx.r5.u64 = r5;
  ctx.r6.u64 = r6;
  const int32_t first = be16(0x838BBB04);       // stat index of job_containment_completed (sub_829EAB70)
  const rex::u32 table = be32(0x82ABF324 + 16);  // statistics entries, 96 bytes each
  const rex::u32 player = ctx.r4.u32;
  int32_t total = 0;
  for (int32_t t = type == 6 ? 0 : type; t < (type == 6 ? 6 : type + 1); ++t) {
    ctx.r3.u64 = table + static_cast<rex::u32>(static_cast<int16_t>(first + t)) * 96;
    ctx.r4.u64 = player;
    sub_82439BD0(ctx, base);  // value of a statistic for a player
    total += static_cast<int32_t>(ctx.r3.u32);
  }
  ctx.r3.u64 = static_cast<rex::u32>(total);
  static std::atomic<int64_t> logged{-1};
  const int64_t key = int64_t(original) << 32 | rex::u32(total);
  if (logged.exchange(key) != key)
    REXLOG_INFO("gbmp-stats: Most Wanted job count, any location, type {}: {} (title: {} = Library only)", type, total,
                original);
}
