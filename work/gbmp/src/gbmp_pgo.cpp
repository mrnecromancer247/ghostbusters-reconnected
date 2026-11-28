// gbmp - profile-guided optimization: an instrumented build (step4_gbmp_pgo.bat gen: -fprofile-instr-generate,
// -DGBMP_PGO_GENERATE) writes its profile (LLVM_PROFILE_FILE) each time the file pgo.dump in the working directory
// is created or touched: the game is usually closed by killing it, which skips the profile runtime's exit handler.
// The file is left in place so that every running instance sees it (tools\nr\pgo_net.ps1 runs two); each write
// is followed by a counter reset, so a later write (appended to the same file) adds only what ran since and
// nothing is counted twice. A build with work/gbmp/pgo/gbmp.profdata present compiles with it (CMakeLists.txt).
#if defined(GBMP_PGO_GENERATE)
#include <chrono>
#include <filesystem>
#include <thread>

extern "C" int __llvm_profile_write_file(void);
extern "C" void __llvm_profile_reset_counters(void);

namespace {
struct PgoDumper {
  PgoDumper() {
    std::thread([] {
      std::filesystem::file_time_type seen{};
      std::error_code ec;
      if (std::filesystem::exists("pgo.dump", ec)) {
        seen = std::filesystem::last_write_time("pgo.dump", ec);  // (one left from before: not a request)
      }
      for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (!std::filesystem::exists("pgo.dump", ec)) {
          continue;
        }
        auto stamp = std::filesystem::last_write_time("pgo.dump", ec);
        if (ec || stamp == seen) {
          continue;
        }
        seen = stamp;
        if (__llvm_profile_write_file() == 0) {
          __llvm_profile_reset_counters();
        }
      }
    }).detach();
  }
} g_pgo_dumper;
}  // namespace
#endif
