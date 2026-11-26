// gbmp_launcher_tests - checks the profile code (profile.cpp) on a copy of a user folder.
// usage: gbmp_launcher_tests <user_root copy> <metadata dir> <backups dir> <xuid>
//        gbmp_launcher_tests --system <gbmp.exe>   (prints GPUs, adapters, firewall state; read only)
// Exit code 0 = all checks passed. The user_root copy is modified (backups, resets, XUID move).

#include "profile.h"
#include "settings.h"
#include "system_info.h"

#include <cstdio>
#include <format>
#include <string>

using namespace launcher;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
  if (!ok) ++g_failed;
}

static int SystemReport(const fs::path& exe) {
  for (const auto& a : D3D12Adapters())
    std::printf("D3D12 %d: %s luid %016llX%s\n", a.index, a.name.c_str(), (unsigned long long)a.luid,
                a.software ? " (software)" : "");
  std::string err;
  for (const auto& a : VulkanAdapters(err))
    std::printf("Vulkan %d: %s luid %016llX\n", a.index, a.name.c_str(), (unsigned long long)a.luid);
  if (!err.empty()) std::printf("Vulkan: %s\n", err.c_str());
  for (const auto& n : NetAdapters())
    std::printf("net %-20s %s/%u broadcast %s profile %s if %u\n", n.name.c_str(), IpToString(n.ip).c_str(), n.prefix,
                n.broadcast ? IpToString(n.broadcast).c_str() : "-", CategoryName(n.category), n.if_index);
  const FirewallStatus f = CheckFirewall(exe, 1000, 3100);
  std::printf("firewall read %s %s\n", f.read_ok ? "ok" : "failed", f.error.c_str());
  const char* names[3] = {"domain", "private", "public"};
  for (int i = 0; i < 3; ++i)
    std::printf("  %s: firewall %s, gbmp UDP %s\n", names[i], f.enabled[i] ? "on" : "off",
                f.allowed[i] ? "allowed" : "not allowed");
  for (const auto& r : f.rules) std::printf("  rule: %s\n", r.c_str());
  return f.read_ok ? 0 : 1;
}

int main(int argc, char** argv) {
  if (argc == 3 && std::string(argv[1]) == "--system") return SystemReport(argv[2]);
  if (argc < 5) {
    std::printf("usage: gbmp_launcher_tests <user_root copy> <metadata> <backups> <xuid>\n");
    return 2;
  }
  const fs::path user = argv[1], meta = argv[2], backups = argv[3];
  uint64_t xuid = 0;
  Check(ParseXuid(argv[4], xuid), std::format("parse XUID {}", argv[4]));

  Profile p;
  std::string err;
  Check(p.Load(user, meta, xuid, err), "load profile " + err);
  const int64_t money = p.Value(kStatMoney), rank = p.Value(kStatRank), trapped = p.Value(kStatGhostsTrapped);
  const size_t stats = p.StatCount();
  int unlocked = 0;
  for (auto& a : p.Achievements()) unlocked += a.unlocked;
  std::printf("money %lld rank %lld (%s) trapped %lld stats %zu achievements %d/%zu most wanted %d\n",
              (long long)money, (long long)rank, kRanks[rank < 20 ? rank : 0].name, (long long)trapped, stats, unlocked,
              p.Achievements().size(), p.MostWantedCount());
  Check(p.Achievements().size() == 10, "10 multiplayer achievements listed");
  Check(RankForMoney(0) == 0 && RankForMoney(107999) == 0 && RankForMoney(108000) == 1 && RankForMoney(3636000) == 19,
        "rank thresholds");

  fs::path b1;
  Check(Backup(user, backups, "test-mw", b1, err), "backup before Most Wanted reset " + err);
  Check(fs::exists(b1 / "gbmp_stats2" / StatsPath(user, xuid).filename()), "backup has the statistics file");
  Check(Reset(user, xuid, ResetKind::kMostWanted, err), "reset Most Wanted " + err);
  p.Load(user, meta, xuid, err);
  Check(p.MostWantedCount() == 0, "Most Wanted count 0 after reset");
  Check(p.Value(kStatMoney) == money && p.StatCount() == stats, "money and other statistics kept");

  Check(Reset(user, xuid, ResetKind::kMoneyRank, err), "reset money and rank " + err);
  p.Load(user, meta, xuid, err);
  Check(p.Value(kStatMoney) == 0 && p.Value(kStatRank) == 0, "money and rank 0");
  Check(p.Value(kStatGhostsTrapped) == trapped, "ghosts trapped kept");

  const uint64_t other = 0x0009000047420FFFull;
  Check(MoveStatistics(user, xuid, other, err), "move statistics to another XUID " + err);
  Check(!fs::exists(StatsPath(user, xuid)) && fs::exists(StatsPath(user, other)), "statistics file renamed");
  p.Load(user, meta, other, err);
  Check(p.Value(kStatGhostsTrapped) == trapped, "moved statistics readable under the new XUID");
  MoveStatistics(user, other, xuid, err);

  fs::path b2;
  Check(Backup(user, backups, "test-all", b2, err), "backup before full reset " + err);
  Check(Reset(user, xuid, ResetKind::kAll, err), "reset everything " + err);
  p.Load(user, meta, xuid, err);
  int left = 0;
  for (auto& a : p.Achievements()) left += a.unlocked;
  Check(p.StatCount() == 0 && left == 0, "no statistics and no achievements after full reset");
  Check(fs::exists(b2 / "achievements"), "full-reset backup has the achievements");

  std::printf("%s\n", g_failed ? "FAILED" : "ALL PASSED");
  return g_failed ? 1 : 0;
}
