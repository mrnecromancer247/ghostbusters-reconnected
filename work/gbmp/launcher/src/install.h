// gbmp_setup - installing the game files from the player's own copy of the game:
//  - the disc: an .iso (Xbox 360 XDVDFS image: XGD1/2/3 game partition, or a plain XISO) or a folder
//    with the disc's files (extract-xiso and similar tools);
//  - Title Update 2: the TU package (STFS "LIVE" file, e.g. TU_14KE1VK_0000004000000.00000000000G1) or
//    its ghost_360_MP.xexp.
// The multiplayer executable ghost_360_MP.xex (disc, v1) + ghost_360_MP.xexp (TU2) are turned into the
// decrypted, uncompressed v2 default.xex that GBReconnected.exe runs (tools/applyxexp.py, then the file format
// header set to "no encryption, no compression"); its SHA-256 must be kXexTu2Sha256. The disc's
// archives and video\ are copied next to it into game\, and the achievements metadata (metadata\) is
// written from it by the SDK's rexglue.exe.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

namespace launcher {

namespace fs = std::filesystem;

struct SourceProbe {
  bool ok = false;
  bool iso = false;
  std::string error;
  std::string summary;     // "Xbox 360 disc image, 7.3 GB to copy" ...
  uint64_t copy_bytes = 0; // what the install copies
};
SourceProbe ProbeGameSource(const fs::path& path);

struct UpdateProbe {
  bool ok = false;
  std::string error;
  std::string summary;
};
UpdateProbe ProbeUpdate(const fs::path& path);

/** Files next to the setup: the first .iso or disc folder and TU package found (for prefilling). */
void FindInputsNear(const fs::path& dir, fs::path& source, fs::path& update);

class Installer {
 public:
  ~Installer();
  void Start(const fs::path& source, const fs::path& update, const fs::path& exe_dir);
  void Cancel() { cancel_ = true; }
  bool Running() const { return running_; }
  bool TakeFinished() { return finished_.exchange(false); }
  bool Succeeded() const { return succeeded_; }
  std::string Error() const;
  std::string Stage(float& fraction) const;

 private:
  void Run(fs::path source, fs::path update, fs::path exe_dir);
  bool Fail(std::string error);
  void SetStage(std::string text);

  std::thread thread_;
  std::atomic<bool> running_{false}, cancel_{false}, finished_{false}, succeeded_{false};
  std::atomic<float> fraction_{0};
  mutable std::mutex mutex_;
  std::string stage_, error_;
};

/** The multiplayer achievements (ids 131-140) of a rexglue achievements.toml (tools/achievements_mp_only.py). */
bool KeepMultiplayerAchievements(const fs::path& toml, std::string& error);

}  // namespace launcher
