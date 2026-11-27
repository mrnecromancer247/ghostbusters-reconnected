// gbmp_launcher - checks of the game folder (title.game_root).
#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace launcher {

/** SHA-256 of the decrypted, TU2-patched multiplayer default.xex (tools/applyxexp.py output). */
constexpr const char* kXexTu2Sha256 = "411ec4b8df39ead1ffe57aec364761be0cbbfb14cc05fda0eb1e81aa48dde63c";

/** The archives the multiplayer build reads (CheckGameFolder; the setup requires them on the disc). */
extern const char* const kGameAssets[20];

struct GameCheck {
  bool folder = false;
  bool xex = false;
  uint64_t xex_size = 0;
  std::vector<std::string> missing;  // asset files not found
  int assets_found = 0;
  int assets_total = 0;
};

GameCheck CheckGameFolder(const std::filesystem::path& game_root);

/** SHA-256 of default.xex on a worker thread. */
class XexHasher {
 public:
  ~XexHasher();
  void Start(const std::filesystem::path& xex);
  bool Running() const { return running_; }
  /** Empty while running or when never started; "error: ..." on failure. */
  std::string Result() const;
  std::filesystem::path File() const;

 private:
  std::thread thread_;
  std::atomic<bool> running_{false};
  mutable std::mutex mutex_;
  std::string result_;
  std::filesystem::path file_;
};

}  // namespace launcher
