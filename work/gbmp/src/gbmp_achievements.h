// gbmp - achievement 141, "Who You Gonna Call?": added by this package (the launcher writes it into
// metadata\achievements.toml, launcher/src/achievements_text.h) and unlocked here once every other
// achievement (the title's 131..140) is.
#pragma once

#include <cstdint>

struct PPCContext;

namespace gbmp {

inline constexpr unsigned kMasterAchievementId = 141;

// At each engine flip (both renderers): every 2 s, unlocks 141 (with its notification) when all the
// others are unlocked; nothing when the list has no 141.
void CheckMasterAchievement();

// At the engine flip (a guest thread): 133 checked again 0.5 s after a local player's pickup, once that
// pickup is counted (a client counts it late).
void RecheckPickupAchievement(PPCContext& ctx, uint8_t* base);

}  // namespace gbmp
