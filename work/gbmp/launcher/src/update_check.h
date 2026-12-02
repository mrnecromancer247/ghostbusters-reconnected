// gbmp_launcher - is there a newer release on GitHub? (the latest release of gbmp::names::kGitHubRepo)
//
// One request to api.github.com/repos/<repo>/releases/latest on a worker thread when the launcher starts
// (WinHTTP; no data about the player is sent, the User-Agent is the program name). Its tag (v1.2.3 or
// 1.2.3) is compared with GBR_VERSION_*.
#pragma once

#include <atomic>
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
  /** Why the check failed ("" when it worked or is running). */
  std::string Error() const;

 private:
  void Run();
  std::thread thread_;
  std::atomic<bool> done_{false};
  std::atomic<bool> newer_{false};
  mutable std::mutex mutex_;
  std::string version_, url_, error_;
};

/** "v1.2.3" / "1.2.3" -> 10203... style comparable number; -1 when it is not a version. */
long long VersionNumber(const std::string& tag);

}  // namespace launcher
