// gbmp_launcher - newer release check (see update_check.h).

#include "update_check.h"

#include "../../src/gbmp_names.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cwctype>
#include <format>
#include <fstream>
#include <functional>
#include <vector>

namespace launcher {

namespace {

// The value of "key": "..." in a JSON text (first occurrence; GitHub's release object is flat at the top).
std::string JsonString(const std::string& json, const std::string& key) {
  const std::string k = "\"" + key + "\"";
  size_t p = json.find(k);
  if (p == std::string::npos) return {};
  p = json.find(':', p + k.size());
  if (p == std::string::npos) return {};
  p = json.find('"', p);
  if (p == std::string::npos) return {};
  std::string out;
  for (size_t i = p + 1; i < json.size(); ++i) {
    if (json[i] == '\\' && i + 1 < json.size()) {
      out += json[++i];
      continue;
    }
    if (json[i] == '"') return out;
    out += json[i];
  }
  return {};
}

bool HttpsGet(const std::wstring& host, const std::wstring& path, std::string& body, DWORD& status, std::string& error) {
  HINTERNET session = WinHttpOpen(L"GBReconnected-Launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) {
    error = std::format("WinHttpOpen {}", GetLastError());
    return false;
  }
  WinHttpSetTimeouts(session, 5000, 5000, 5000, 8000);
  bool ok = false;
  HINTERNET connect = WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
  HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                   WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                              : nullptr;
  const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
  if (request && WinHttpSendRequest(request, headers, static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(request, nullptr)) {
    DWORD size = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &size, WINHTTP_NO_HEADER_INDEX);
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(request, &avail) && avail && body.size() < (1u << 20)) {
      std::vector<char> buf(avail);
      DWORD read = 0;
      if (!WinHttpReadData(request, buf.data(), avail, &read) || !read) break;
      body.append(buf.data(), read);
    }
    ok = true;
  } else {
    error = std::format("no connection ({})", GetLastError());
  }
  if (request) WinHttpCloseHandle(request);
  if (connect) WinHttpCloseHandle(connect);
  WinHttpCloseHandle(session);
  return ok;
}

// Every "key": "..." value in a JSON text.
std::vector<std::string> JsonStrings(const std::string& json, const std::string& key) {
  std::vector<std::string> out;
  const std::string k = "\"" + key + "\"";
  for (size_t p = json.find(k); p != std::string::npos; p = json.find(k, p + k.size()))
    out.push_back(JsonString(json.substr(p), key));
  return out;
}

std::wstring Wide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}

// Downloads an https URL to a file (redirects are followed: GitHub sends release files on to its storage
// host).
bool DownloadFile(const std::string& url, const std::filesystem::path& file,
                  const std::function<void(uint64_t, uint64_t)>& progress, std::string& error) {
  const std::wstring wurl = Wide(url);
  URL_COMPONENTS parts{};
  parts.dwStructSize = sizeof(parts);
  wchar_t host[256] = {}, path[4096] = {};
  parts.lpszHostName = host;
  parts.dwHostNameLength = 256;
  parts.lpszUrlPath = path;
  parts.dwUrlPathLength = 4096;
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) {
    error = "not an https address: " + url;
    return false;
  }
  HINTERNET session = WinHttpOpen(L"GBReconnected-Launcher", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!session) {
    error = std::format("WinHttpOpen {}", GetLastError());
    return false;
  }
  WinHttpSetTimeouts(session, 10000, 10000, 15000, 30000);
  bool ok = false;
  HINTERNET connect = WinHttpConnect(session, host, parts.nPort, 0);
  HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                                   WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                              : nullptr;
  if (request && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(request, nullptr)) {
    DWORD status = 0, size = sizeof(status);
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &size, WINHTTP_NO_HEADER_INDEX);
    wchar_t length_text[32] = {};
    DWORD length_size = sizeof(length_text);
    uint64_t total = 0;
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length_text,
                            &length_size, WINHTTP_NO_HEADER_INDEX))
      total = _wcstoui64(length_text, nullptr, 10);
    if (status != 200) {
      error = std::format("the download answered {}", status);
    } else {
      std::ofstream out(file, std::ios::binary);
      uint64_t got = 0;
      DWORD avail = 0;
      std::vector<char> buf;
      const bool opened = static_cast<bool>(out);
      while (opened && WinHttpQueryDataAvailable(request, &avail) && avail) {
        buf.resize(avail);
        DWORD read = 0;
        if (!WinHttpReadData(request, buf.data(), avail, &read) || !read) break;
        out.write(buf.data(), read);
        got += read;
        progress(got, total);
      }
      out.close();
      if (!opened || !out) error = "cannot write " + file.string();
      else if (total && got != total) error = std::format("the download stopped at {} of {} bytes", got, total);
      else if (!got) error = "the download was empty";
      else ok = true;
    }
  } else {
    error = std::format("no connection ({})", GetLastError());
  }
  if (request) WinHttpCloseHandle(request);
  if (connect) WinHttpCloseHandle(connect);
  WinHttpCloseHandle(session);
  return ok;
}

// Unpacks a .zip with Windows' tar.exe (bsdtar, in System32 since Windows 10 1803).
bool Unzip(const std::filesystem::path& zip, const std::filesystem::path& dir, std::string& error) {
  wchar_t sys[MAX_PATH] = {};
  GetSystemDirectoryW(sys, MAX_PATH);
  std::wstring cmd = L"\"" + std::wstring(sys) + L"\\tar.exe\" -xf \"" + zip.wstring() + L"\" -C \"" + dir.wstring() + L"\"";
  STARTUPINFOW si{};
  si.cb = sizeof(si);
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    error = std::format("cannot start tar.exe ({})", GetLastError());
    return false;
  }
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  if (code != 0) error = std::format("cannot unpack the update (tar.exe {})", code);
  return code == 0;
}

bool SameBytes(const std::filesystem::path& a, const std::filesystem::path& b) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(b, ec)) return false;
  if (std::filesystem::file_size(a, ec) != std::filesystem::file_size(b, ec)) return false;
  std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
  if (!fa || !fb) return false;
  std::vector<char> ba(1 << 16), bb(1 << 16);
  while (true) {
    fa.read(ba.data(), ba.size());
    fb.read(bb.data(), bb.size());
    if (fa.gcount() != fb.gcount()) return false;
    if (!std::equal(ba.begin(), ba.begin() + fa.gcount(), bb.begin())) return false;
    if (!fa || !fb) return fa.eof() && fb.eof();
  }
}

// The player's data next to the programs: an update never writes there.
bool Protected(const std::filesystem::path& rel) {
  if (rel.empty()) return false;
  std::wstring first = rel.begin()->wstring();
  for (auto& ch : first) ch = static_cast<wchar_t>(std::towlower(ch));
  return first == L"user_data" || first == L"user" || first == L"game" || first == L"metadata" || first == L"cache";
}

}  // namespace

long long VersionNumber(const std::string& tag) {
  size_t i = 0;
  while (i < tag.size() && !std::isdigit(static_cast<unsigned char>(tag[i]))) ++i;  // "v", "release-"
  long long parts[3] = {};
  for (int n = 0; n < 3; ++n) {
    if (i >= tag.size() || !std::isdigit(static_cast<unsigned char>(tag[i]))) {
      if (n == 0) return -1;
      break;
    }
    while (i < tag.size() && std::isdigit(static_cast<unsigned char>(tag[i]))) parts[n] = parts[n] * 10 + (tag[i++] - '0');
    if (i < tag.size() && tag[i] == '.') ++i;
    else break;
  }
  return parts[0] * 1000000 + parts[1] * 1000 + parts[2];
}

UpdateCheck::~UpdateCheck() {
  if (thread_.joinable()) thread_.join();
}

void UpdateCheck::Start() {
  if (thread_.joinable()) return;
  thread_ = std::thread([this] { Run(); });
}

void UpdateCheck::Run() {
  if (const char* test = std::getenv("GBR_UPDATE_TEST")) {  // "<version>|<local .zip>"
    const std::string t = test;
    const size_t bar = t.find('|');
    std::lock_guard lock(mutex_);
    version_ = t.substr(0, bar);
    asset_ = bar == std::string::npos ? "" : t.substr(bar + 1);
    url_ = "https://github.com/" + std::string(gbmp::names::kGitHubRepo) + "/releases";
    newer_ = VersionNumber(version_) > GBR_VERSION_MAJOR * 1000000LL + GBR_VERSION_MINOR * 1000LL + GBR_VERSION_PATCH;
    done_ = true;
    return;
  }
  std::string body, error;
  DWORD status = 0;
  const std::string repo = gbmp::names::kGitHubRepo;
  const std::wstring path = L"/repos/" + std::wstring(repo.begin(), repo.end()) + L"/releases/latest";
  if (HttpsGet(L"api.github.com", path, body, status, error)) {
    if (status == 200) {
      const std::string tag = JsonString(body, "tag_name");
      const long long latest = VersionNumber(tag);
      const long long mine = GBR_VERSION_MAJOR * 1000000LL + GBR_VERSION_MINOR * 1000LL + GBR_VERSION_PATCH;
      std::lock_guard lock(mutex_);
      version_ = tag.size() > 1 && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
      url_ = JsonString(body, "html_url");
      if (url_.empty()) url_ = "https://github.com/" + repo + "/releases/latest";
      for (const std::string& u : JsonStrings(body, "browser_download_url"))
        if (u.size() > 4 && _stricmp(u.c_str() + u.size() - 4, ".zip") == 0) {
          asset_ = u;
          break;
        }
      newer_ = latest > mine;
    } else {
      std::lock_guard lock(mutex_);
      error_ = status == 404 ? "no release published" : std::format("GitHub answered {}", status);
    }
  } else {
    std::lock_guard lock(mutex_);
    error_ = error;
  }
  done_ = true;
}

std::string UpdateCheck::Version() const {
  std::lock_guard lock(mutex_);
  return version_;
}

std::string UpdateCheck::Url() const {
  std::lock_guard lock(mutex_);
  return url_;
}

std::string UpdateCheck::Asset() const {
  std::lock_guard lock(mutex_);
  return asset_;
}

std::string UpdateCheck::Error() const {
  std::lock_guard lock(mutex_);
  return error_;
}

// ---------------------------------------------------------------- installer

UpdateInstaller::~UpdateInstaller() {
  if (thread_.joinable()) thread_.join();
}

void UpdateInstaller::Start(std::string asset, std::filesystem::path exe_dir, std::filesystem::path work_dir) {
  if (running_) return;
  if (thread_.joinable()) thread_.join();
  running_ = true;
  finished_ = false;
  succeeded_ = false;
  changed_ = 0;
  {
    std::lock_guard lock(mutex_);
    error_.clear();
    stage_.clear();
  }
  thread_ = std::thread([this, asset = std::move(asset), exe_dir = std::move(exe_dir),
                         work_dir = std::move(work_dir)] { Run(asset, exe_dir, work_dir); });
}

bool UpdateInstaller::TakeFinished() { return finished_.exchange(false); }

std::string UpdateInstaller::Error() const {
  std::lock_guard lock(mutex_);
  return error_;
}

std::string UpdateInstaller::Stage(float& fraction) const {
  std::lock_guard lock(mutex_);
  fraction = fraction_;
  return stage_;
}

void UpdateInstaller::SetStage(std::string text, float fraction) {
  std::lock_guard lock(mutex_);
  stage_ = std::move(text);
  fraction_ = fraction;
}

void UpdateInstaller::Run(std::string asset, std::filesystem::path exe_dir, std::filesystem::path work_dir) {
  namespace fs = std::filesystem;
  std::string error;
  std::error_code ec;
  fs::remove_all(work_dir, ec);
  fs::create_directories(work_dir / "files", ec);
  const fs::path zip = work_dir / "package.zip";
  bool ok = true;

  // 1. The package.
  if (asset.empty()) {
    ok = false;
    error = "the release has no .zip to download";
  } else if (asset.starts_with("https://")) {
    SetStage("Downloading", 0);
    ok = DownloadFile(
        asset, zip,
        [&](uint64_t got, uint64_t total) {
          SetStage(total ? std::format("Downloading: {:.1f} / {:.1f} MB", got / 1048576.0, total / 1048576.0)
                         : std::format("Downloading: {:.1f} MB", got / 1048576.0),
                   total ? 0.8f * static_cast<float>(got) / static_cast<float>(total) : 0.0f);
        },
        error);
  } else {
    SetStage("Copying the package", 0);
    ok = fs::copy_file(fs::u8path(asset), zip, fs::copy_options::overwrite_existing, ec);
    if (!ok) error = "cannot read " + asset + ": " + ec.message();
  }

  // 2. Unpacked; a package with one top folder is taken from inside it.
  fs::path root = work_dir / "files";
  if (ok) {
    SetStage("Unpacking", 0.82f);
    ok = Unzip(zip, root, error);
  }
  if (ok && !fs::exists(root / "GBReconnected_Launcher.exe")) {
    for (const auto& e : fs::directory_iterator(root, ec))
      if (e.is_directory() && fs::exists(e.path() / "GBReconnected_Launcher.exe")) root = e.path();
  }
  if (ok && (!fs::exists(root / "GBReconnected_Launcher.exe") || !fs::exists(root / "GBReconnected.exe"))) {
    ok = false;
    error = "the download is not a Ghostbusters Reconnected package";
  }

  // 3. The files whose bytes differ.
  std::vector<fs::path> changed;
  if (ok) {
    SetStage("Comparing files", 0.88f);
    for (auto it = fs::recursive_directory_iterator(root, ec); it != fs::recursive_directory_iterator();
         it.increment(ec)) {
      if (ec) break;
      if (!it->is_regular_file()) continue;
      const fs::path rel = fs::relative(it->path(), root);
      if (Protected(rel)) continue;
      if (!SameBytes(it->path(), exe_dir / rel)) changed.push_back(rel);
    }
  }

  // 4. Put in place: the installed file becomes <name>.old (allowed for a running exe or a loaded DLL),
  //    then the new one is copied; on any failure everything done is undone.
  std::vector<std::pair<fs::path, bool>> done;  // target, had an installed file
  if (ok) {
    SetStage(std::format("Installing {} files", changed.size()), 0.92f);
    for (const fs::path& rel : changed) {
      const fs::path target = exe_dir / rel;
      fs::path old = target;
      old += ".old";
      fs::create_directories(target.parent_path(), ec);
      const bool existed = fs::exists(target);
      if (existed) {
        fs::remove(old, ec);
        fs::rename(target, old, ec);
        if (ec) {
          ok = false;
          error = std::format("cannot replace {} ({}); close the game and try again", rel.string(), ec.message());
          break;
        }
      }
      done.emplace_back(target, existed);
      if (!fs::copy_file(root / rel, target, fs::copy_options::overwrite_existing, ec)) {
        ok = false;
        error = std::format("cannot write {} ({})", rel.string(), ec.message());
        break;
      }
    }
    if (!ok) {
      for (auto it = done.rbegin(); it != done.rend(); ++it) {
        fs::path old = it->first;
        old += ".old";
        fs::remove(it->first, ec);
        if (it->second) fs::rename(old, it->first, ec);
      }
    }
  }

  fs::remove_all(work_dir, ec);
  if (ok) {
    changed_ = static_cast<int>(changed.size());
    SetStage("Done", 1.0f);
  } else {
    std::lock_guard lock(mutex_);
    error_ = error;
  }
  succeeded_ = ok;
  running_ = false;
  finished_ = true;
}

void RemoveOldFiles(const std::filesystem::path& exe_dir) {
  std::thread([exe_dir] {
    namespace fs = std::filesystem;
    for (int attempt = 0; attempt < 30; ++attempt) {
      bool left = false;
      std::error_code ec;
      for (auto it = fs::recursive_directory_iterator(exe_dir, ec); !ec && it != fs::recursive_directory_iterator();
           it.increment(ec)) {
        if (it->is_directory() && Protected(fs::relative(it->path(), exe_dir))) {
          it.disable_recursion_pending();
          continue;
        }
        if (it->is_regular_file() && it->path().extension() == ".old") {
          std::error_code rm;
          fs::remove(it->path(), rm);
          if (rm) left = true;
        }
      }
      if (!left) return;
      Sleep(500);
    }
  }).detach();
}

namespace {
// NVIDIA's DLL: the DLSS SDK version the plugin is built with (deps/DLSS, CMakeLists.txt).
constexpr char kNvngxUrl[] =
    "https://github.com/NVIDIA/DLSS/raw/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlss.dll";
constexpr uint64_t kNvngxSize = 58956912;
}  // namespace

DlssInstaller::~DlssInstaller() {
  if (thread_.joinable()) thread_.join();
}

bool DlssInstaller::Installed(const std::filesystem::path& exe_dir) {
  std::error_code ec;
  return std::filesystem::exists(exe_dir / "gbmp_dlss.dll", ec) &&
         std::filesystem::file_size(exe_dir / "nvngx_dlss.dll", ec) == kNvngxSize;
}

bool DlssInstaller::Remove(const std::filesystem::path& exe_dir, std::string& error) {
  bool ok = true;
  for (const char* name : {"gbmp_dlss.dll", "nvngx_dlss.dll"}) {
    std::error_code ec;
    std::filesystem::remove(exe_dir / name, ec);
    if (ec) {
      error = std::format("{}: {}", name, ec.message());
      ok = false;
    }
  }
  return ok;
}

void DlssInstaller::Start(std::filesystem::path exe_dir) {
  if (running_) return;
  if (thread_.joinable()) thread_.join();
  running_ = true;
  succeeded_ = false;
  {
    std::lock_guard lock(mutex_);
    error_.clear();
  }
  thread_ = std::thread([this, exe_dir] { Run(exe_dir); });
}

std::string DlssInstaller::Error() const {
  std::lock_guard lock(mutex_);
  return error_;
}

std::string DlssInstaller::Stage(float& fraction) const {
  std::lock_guard lock(mutex_);
  fraction = fraction_;
  return stage_;
}

void DlssInstaller::SetStage(std::string text, float fraction) {
  std::lock_guard lock(mutex_);
  stage_ = std::move(text);
  fraction_ = fraction;
}

void DlssInstaller::Run(std::filesystem::path exe_dir) {
  std::string error;
  auto fail = [&](std::string why) {
    std::lock_guard lock(mutex_);
    error_ = std::move(why);
  };
  // Each file to <name>.part, then in place: a broken download leaves nothing the game would load.
  auto fetch = [&](const std::string& url, const char* name, float from, float to) {
    const std::filesystem::path part = exe_dir / (std::string(name) + ".part");
    const bool ok = DownloadFile(url, part, [&](uint64_t got, uint64_t total) {
      SetStage(std::format("{} {:.1f} MB", name, got / 1048576.0), from + (to - from) * (total ? float(got) / total : 0));
    }, error);
    std::error_code ec;
    if (!ok) {
      std::filesystem::remove(part, ec);
      fail(std::format("{}: {}", name, error));
      return false;
    }
    std::filesystem::rename(part, exe_dir / name, ec);
    if (ec) {
      std::filesystem::remove(part, ec);
      fail(std::format("{}: {}", name, ec.message()));
      return false;
    }
    return true;
  };
  bool ok = true;
  const char* test = std::getenv("GBR_DLSS_TEST");
  if (test && *test) {
    std::error_code ec;
    std::filesystem::copy_file(std::filesystem::path(test) / "gbmp_dlss.dll", exe_dir / "gbmp_dlss.dll",
                               std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) fail(std::format("gbmp_dlss.dll: {}", ec.message())), ok = false;
  } else {
    ok = fetch(std::format("https://github.com/{}/releases/latest/download/gbmp_dlss.dll", gbmp::names::kGitHubRepo),
               "gbmp_dlss.dll", 0.0f, 0.02f);
  }
  std::error_code ec;
  if (ok && std::filesystem::file_size(exe_dir / "nvngx_dlss.dll", ec) != kNvngxSize) {
    ok = fetch(kNvngxUrl, "nvngx_dlss.dll", 0.02f, 1.0f);
  }
  SetStage("", 1.0f);
  succeeded_ = ok;
  running_ = false;
  finished_ = true;
}

}  // namespace launcher
