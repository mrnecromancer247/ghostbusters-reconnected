#pragma once

namespace rex::kernel {
class TitleRuntime;
}

namespace gbmp::dlc {

// Registers the packages in <exe dir>\dlc with the content manager (in place) and drops the ones that
// left the folder. Call from OnTitleLaunch, after the executable is loaded.
void Register(rex::kernel::TitleRuntime& title);

}  // namespace gbmp::dlc
