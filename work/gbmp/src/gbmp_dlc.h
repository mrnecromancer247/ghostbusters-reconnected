#pragma once

#include <cstdint>

namespace rex::kernel {
class TitleRuntime;
}

namespace gbmp::dlc {

// Registers the packages in <exe dir>\dlc with the content manager (in place) and drops the ones that
// left the folder. Call from OnTitleLaunch, after the executable is loaded.
void Register(rex::kernel::TitleRuntime& title);

// Puts gbmp.gold_pack / gbmp.jumpsuit into the title's DLC option (single player menu only). Every flip.
void ApplyOptions(uint8_t* base);

}  // namespace gbmp::dlc
