// gbmp_launcher - is there a newer release on GitHub? (the latest release of gbmp::names::kGitHubRepo)
//
// One request to api.github.com/repos/<repo>/releases/latest on a worker thread when the launcher starts
// (WinHTTP; no data about the player is sent, the User-Agent is the program name). Its tag (v1.2.3 or
// 1.2.3) is compared with GBR_VERSION_*.
//
// UpdateInstaller downloads the release's .zip (the package of tools/make_package.ps1), unpacks it with
// Windows' own tar.exe and puts in place only the files whose bytes differ: a file in use (this launcher)
// is renamed to <name>.old first, which Windows allows, and RemoveOldFiles deletes those at the next start.
// user_data, user, game, metadata and cache are never touched, so settings, profile, game files and the
// shader cache stay (the cache is rebuilt only when the shader compiler itself changed: its stamp).
//
// Testing without a release: GBR_UPDATE_TEST=<version>|<local .zip> makes the check report that version
// with that file.
#pragma once

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace launcher {

class UpdateCheck {
 public:
  ~UpdateCheck();
  void Start();
  /** True once the check is done and the latest release is newer than this build. */
  bool Newer() const { return done_ && newer_; }
  bool Done() const { return done_; }
  /** The newer release's version text ("1.1.0") and its page. */
  std::string Version() const;
  std::string Url() const;
  /** The release's .zip (download URL, or a local file under GBR_UPDATE_TEST); "" when it has none. */
  std::string Asset() const;
  /** Why the check failed ("" when it worked or is running). */
  std::string Error() const;

 private:
  void Run();
  std::thread thread_;
  std::atomic<bool> done_{false};
  std::atomic<bool> newer_{false};
  mutable std::mutex mutex_;
  std::string version_, url_, asset_, error_;
};

class UpdateInstaller {
 public:
  ~UpdateInstaller();
  void Start(std::string asset, std::filesystem::path exe_dir, std::filesystem::path work_dir);
  bool Running() const { return running_; }
  /** True once after a run ended. */
  bool TakeFinished();
  bool Succeeded() const { return succeeded_; }
  int Changed() const { return changed_; }
  std::string Error() const;
  std::string Stage(float& fraction) const;

 private:
  void Run(std::string asset, std::filesystem::path exe_dir, std::filesystem::path work_dir);
  void SetStage(std::string text, float fraction);
  std::thread thread_;
  std::atomic<bool> running_{false}, finished_{false}, succeeded_{false};
  std::atomic<int> changed_{0};
  std::atomic<float> fraction_{0};
  mutable std::mutex mutex_;
  std::string stage_, error_;
};

// DlssInstaller: NVIDIA DLSS for the game, which has no NVIDIA code of its own. Downloads the DLSS plugin
// gbmp_dlss.dll (MIT, holds NVIDIA's NGX library: a file of the latest release, apart from the GPL zip) and
// NVIDIA's nvngx_dlss.dll (github.com/NVIDIA/DLSS, the SDK version the plugin was built with) next to the
// game. Testing without a release: GBR_DLSS_TEST=<folder> takes gbmp_dlss.dll from that folder.
class DlssInstaller {
 public:
  ~DlssInstaller();
  /** Both files next to the game. */
  static bool Installed(const std::filesystem::path& exe_dir);
  /** Deletes both (the game not running); false and why when one could not be. */
  static bool Remove(const std::filesystem::path& exe_dir, std::string& error);
  void Start(std::filesystem::path exe_dir);
  bool Running() const { return running_; }
  /** True once after a run ended. */
  bool TakeFinished() { return finished_.exchange(false); }
  bool Succeeded() const { return succeeded_; }
  std::string Error() const;
  std::string Stage(float& fraction) const;

 private:
  void Run(std::filesystem::path exe_dir);
  void SetStage(std::string text, float fraction);
  std::thread thread_;
  std::atomic<bool> running_{false}, finished_{false}, succeeded_{false};
  std::atomic<float> fraction_{0};
  mutable std::mutex mutex_;
  std::string stage_, error_;
};

/** Deletes the <name>.old files an update left next to the programs (retried for a while on a worker
 *  thread: the old launcher may still be closing). */
void RemoveOldFiles(const std::filesystem::path& exe_dir);

/** "v1.2.3" / "1.2.3" -> 10203... style comparable number; -1 when it is not a version. */
long long VersionNumber(const std::string& tag);

}  // namespace launcher
