// gbmp - profile-guided optimization: an instrumented build (step4_gbmp_pgo.bat gen: -fprofile-instr-generate,
// -DGBMP_PGO_GENERATE) writes its profile (LLVM_PROFILE_FILE) when the file pgo.dump appears in the working
// directory, then removes it: the game is usually closed by killing it, which skips the profile runtime's exit
// handler. A build with work/gbmp/pgo/gbmp.profdata present compiles with it (CMakeLists.txt).
#if defined(GBMP_PGO_GENERATE)
#include <chrono>
#include <filesystem>
#include <thread>

extern "C" int __llvm_profile_write_file(void);

namespace {
struct PgoDumper {
  PgoDumper() {
    std::thread([] {
      for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        std::error_code ec;
        if (std::filesystem::exists("pgo.dump", ec)) {
          __llvm_profile_write_file();
          std::filesystem::remove("pgo.dump", ec);
        }
      }
    }).detach();
  }
} g_pgo_dumper;
}  // namespace
#endif
