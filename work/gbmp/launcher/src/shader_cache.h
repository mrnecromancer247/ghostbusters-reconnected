// gbmp_launcher - the native renderer's shader cache, built on the player's PC from the player's own
// game files (nothing translated is distributed):
//  1. the shader containers of the game: default.xex and the .mtb / .pkg / .bst files inside four
//     .PODLZX archives (LZX chunks decoded with libmspack, several threads; tools/nr/podx does the
//     same for developers), each distinct container written to a temporary folder;
//  2. XenosRecomp (shadercompiler\ next to the launcher, with DXC) translates them to SPIR-V and
//     writes cache\gbmp_shaders.bin (gbmp.nr_shader_cache's default).
// A stamp file next to the cache records the inputs (sizes and times of the game files and of the
// compiler), so a changed game folder or a newer compiler asks for a new cache.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

#include <windows.h>

namespace launcher {

namespace fs = std::filesystem;

struct ShaderCacheInfo {
  fs::path file;               // <exe dir>\cache\gbmp_shaders.bin
  bool exists = false;
  bool valid = false;          // "GBSC" header readable
  uint32_t shaders = 0;
  bool stamped = false;        // built by the launcher (stamp present)
  bool stale = false;          // stamp differs from the current inputs
  std::string stale_reason;
  bool compiler = false;       // shadercompiler\XenosRecomp.exe present
  /** Usable for Play: valid and not stale (a cache without stamp, built by tools\nr, counts as usable). */
  bool Ready() const { return valid && !stale; }
};

ShaderCacheInfo CheckShaderCache(const fs::path& exe_dir, const fs::path& game_root);

class ShaderCacheBuilder {
 public:
  ~ShaderCacheBuilder();
  void Start(const fs::path& exe_dir, const fs::path& game_root);
  void Cancel();
  bool Running() const { return running_; }
  /** True once after a run ended (success, failure or cancel). */
  bool TakeFinished();
  bool Succeeded() const { return succeeded_; }
  std::string Error() const;
  /** Current stage text and overall fraction 0..1. */
  std::string Stage(float& fraction) const;

 private:
  void Run(fs::path exe_dir, fs::path game_root);
  void SetStage(std::string text);
  void Fail(std::string error);

  std::thread thread_;
  std::atomic<bool> running_{false}, cancel_{false}, finished_{false}, succeeded_{false};
  std::atomic<float> fraction_{0};
  mutable std::mutex mutex_;
  std::string stage_, error_;
  HANDLE process_ = nullptr;  // XenosRecomp while it runs (guarded by mutex_)
};

}  // namespace launcher
