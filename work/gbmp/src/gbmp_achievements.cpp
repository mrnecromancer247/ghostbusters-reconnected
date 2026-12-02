// gbmp - achievement 141 (see gbmp_achievements.h).

#include "gbmp_achievements.h"

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"
#include "gbmp_stats.h"
#include "nr/nr.h"

#include <rex/ppc/hook.h>

#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/xam/achievement_manager.h>

#include <windows.h>

#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace gbmp {

namespace {

// A statistic of our player as a number (XUSER_DATA: the 8-byte value at offset 8, big-endian); 0 when
// none is stored.
rex::u64 OwnStat(rex::u32 view, rex::u16 column) {
  stats::UserData data{};
  if (!stats::Get(UserXuid(), view, column, data)) return 0;
  rex::u64 v = 0;
  for (int i = 8; i < 16; ++i) v = v << 8 | data[i];
  return v;
}

// 136 "Wanted!" (3 Most Wanted) and 138 "No Job Too Big" (all 20) are checked by the title only when a
// Most Wanted ghost is captured. After the launcher's reset of the achievements alone (statistics kept),
// a player who has them all might never see that check again: awarded here from the statistics, as the
// title would (reports/achievements_test.md: bits 0..17 of mostwanted_ghost_captured, 18..19 from
// mostwanted_ghost_captured2). Once a run.
void RestoreMostWantedAchievements(rex::xam::IAchievementManager& manager) {
  static bool done = false;
  if (done) return;
  done = true;
  if (!UserXuid()) return;
  const rex::u64 mask = (OwnStat(1, 0x0F) & 0x3FFFF) | (OwnStat(2, 0x18) & 0x3) << 18;
  const int captured = std::popcount(mask);
  auto award = [&](rex::u32 id, bool earned, const char* name) {
    if (!earned || manager.IsUnlocked(id)) return;
    REXLOG_INFO("gbmp: {} Most Wanted captured in the statistics: {} {} awarded", captured, id, name);
    manager.UnlockAchievement(id, rex::xam::AchievementNotification::kShow);
  };
  award(136, captured >= 3, "Wanted!");
  award(138, captured >= 20, "No Job Too Big");
}

}  // namespace

void CheckMasterAchievement() {
  // Every 2 s: also covers a profile whose unlocks are read after the first frames, and players who had
  // all ten before this achievement existed (they get it at the first check).
  static std::atomic<ULONGLONG> next{0};
  static std::atomic<bool> done{false};
  if (done.load(std::memory_order_relaxed)) return;
  const ULONGLONG now = GetTickCount64();
  if (now < next.load(std::memory_order_relaxed)) return;
  next.store(now + 2000, std::memory_order_relaxed);

  // With the native renderer, not before its toast watcher is there (the unlock would go unseen).
  if (nr::Enabled() && !nr::ToastsReady()) return;
  rex::kernel::TitleRuntime* runtime = REX_RUNTIME();
  if (!runtime) return;
  auto& manager = runtime->GetAchievementManager();
  RestoreMostWantedAchievements(manager);
  const auto list = manager.ListAchievements();
  bool listed = false;
  int others = 0;
  for (const auto& a : list) {
    if (a.id == kMasterAchievementId) {
      listed = true;
      continue;
    }
    if (!manager.IsUnlocked(a.id)) return;
    ++others;
  }
  if (!listed || others == 0) {
    done.store(true, std::memory_order_relaxed);  // an older metadata file: nothing to do this run
    return;
  }
  if (manager.IsUnlocked(kMasterAchievementId)) {
    done.store(true, std::memory_order_relaxed);
    return;
  }
  REXLOG_INFO("gbmp: all {} achievements unlocked: 141 Who You Gonna Call?", others);
  manager.UnlockAchievement(kMasterAchievementId, rex::xam::AchievementNotification::kShow);
  done.store(true, std::memory_order_relaxed);
}

namespace {

uint32_t Rd32(const uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}

constexpr uint32_t kEgonsGuineaPig = 133;
constexpr uint32_t kGameRulesPtr = 0x82ABB77C;  // the r3 sub_822855E8 passes to sub_823C0DD0
// The local player of the last pickup and when to check 133 again (0: nothing pending).
std::atomic<uint32_t> g_recheck_player{0};
std::atomic<ULONGLONG> g_recheck_at{0};

bool Unlocked(uint32_t id) {
  rex::kernel::TitleRuntime* runtime = REX_RUNTIME();
  return !runtime || runtime->GetAchievementManager().IsUnlocked(id);
}

}  // namespace

void RecheckPickupAchievement(PPCContext& ctx, uint8_t* base) {
  const ULONGLONG at = g_recheck_at.load(std::memory_order_relaxed);
  if (!at || GetTickCount64() < at) return;
  g_recheck_at.store(0, std::memory_order_relaxed);
  const uint32_t player = g_recheck_player.exchange(0, std::memory_order_relaxed);
  const uint32_t rules = Rd32(base, kGameRulesPtr);
  if (!player || !rules || Unlocked(kEgonsGuineaPig)) return;
  if (Rd32(base, player + 4) != 0) return;  // no longer a local player
  const PPCContext saved = ctx;
  ctx.r3.u64 = rules;
  ctx.r4.u64 = player;
  sub_823C0DD0(ctx, base);
  ctx = saved;
  if (Unlocked(kEgonsGuineaPig)) REXLOG_INFO("gbmp: 133 Egon's Guinea Pig on the second check after a pickup");
}

}  // namespace gbmp

// 133 "Egon's Guinea Pig" counts the kinds of pickups used (which_powerups_used, 8 bits) right when a pickup is
// used (sub_822855E8 -> sub_823C0DD0). On a client the pickup just used is counted only later (found
// 2026-12-03: the award came one pickup late), so a local player's pickup is checked again 0.5 s later
// (RecheckPickupAchievement, at the engine flip). [player+4] != 0: not a local player.
REX_HOOK_RAW(sub_822855E8) {
  const uint32_t player = ctx.r3.u32;
  const bool local = player && gbmp::Rd32(base, player + 4) == 0;
  __imp__sub_822855E8(ctx, base);
  if (local && !gbmp::Unlocked(gbmp::kEgonsGuineaPig)) {
    gbmp::g_recheck_player.store(player, std::memory_order_relaxed);
    gbmp::g_recheck_at.store(GetTickCount64() + 500, std::memory_order_relaxed);
  }
}
