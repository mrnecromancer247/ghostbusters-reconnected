// gbmp - a name badge for Walter Peck's multiplayer jumpsuit (native renderer).
//
// The unreleased Peck character (zombie_peck_heads) wears the single player NPC head texture
// art\char\npc\peck\walter_diff.tex, which has the multiplayer head layout but an empty (black) badge
// area: the badge on his chest showed no name. The other heads carry their badges in that area
// ("ROOKIE", "MAYOR", "ED"). "PECK" is put together at run time from the Rookie's letters on the
// Zombie's plate, read from the player's own MP_XB2PKGART.PODLZX: nothing of the game's art is in this
// repository, only the recipe (which strokes go where).
#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace gbmp::peck_badge {

// FNV-1a 64 of the first 64 KB of walter_diff.tex's level 0 as uploaded (untiled BC3, little endian).
constexpr uint64_t kHash = 0x1863149f03fff83bull;
constexpr uint32_t kSize = 1024;

// Writes the badge into the texture's levels (BC3 as uploaded, level 0 first); only the colour half
// of the blocks changes. The badge is made once (the first call reads the archive); false when it
// cannot be made (logged once), the texture then stays as it was.
bool Apply(std::vector<uint8_t*>& levels, const std::vector<std::pair<uint32_t, uint32_t>>& sizes);

}  // namespace gbmp::peck_badge
