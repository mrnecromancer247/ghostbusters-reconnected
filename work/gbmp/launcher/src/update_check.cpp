// gbmp_launcher - newer release check (see update_check.h).

#include "update_check.h"

#include "../../src/gbmp_names.h"

#include <windows.h>
#include <winhttp.h>

#include <cctype>
#include <format>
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

std::string UpdateCheck::Error() const {
  std::lock_guard lock(mutex_);
  return error_;
}

}  // namespace launcher
