// gbmp_launcher - DLC packages (see dlc.h).

#include "dlc.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <fstream>

namespace launcher {

namespace fs = std::filesystem;

namespace {

uint32_t Be32(const unsigned char* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

std::string Narrow(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

std::string FileText(const fs::path& p) { return Narrow(p.filename().wstring()); }

bool IsZip(const fs::path& p) {
  std::wstring ext = p.extension().wstring();
  std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
  return ext == L".zip";
}

// tar.exe (bsdtar, in Windows 10 1803 and later) unpacks zip archives.
bool Unzip(const fs::path& zip, const fs::path& to) {
  wchar_t sys[MAX_PATH] = {};
  GetSystemDirectoryW(sys, MAX_PATH);
  std::wstring cmd = std::format(L"\"{}\\tar.exe\" -xf \"{}\" -C \"{}\"", sys, zip.wstring(), to.wstring());
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
    return false;
  WaitForSingleObject(pi.hProcess, 60000);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return code == 0;
}

void Collect(const fs::path& source, std::vector<DlcPackage>& out) {
  std::error_code ec;
  if (fs::is_directory(source, ec)) {
    for (auto it = fs::recursive_directory_iterator(source, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
      if (ec) break;
      std::error_code fec;
      if (it->is_regular_file(fec))
        if (auto p = ReadDlcPackage(it->path())) out.push_back(std::move(*p));
    }
  } else if (auto p = ReadDlcPackage(source)) {
    out.push_back(std::move(*p));
  }
}

}  // namespace

std::optional<DlcPackage> ReadDlcPackage(const fs::path& file) {
  std::error_code ec;
  const auto size = fs::file_size(file, ec);
  if (ec || size < 0xB000 || size > 64ull << 20) return std::nullopt;
  std::ifstream in(file, std::ios::binary);
  unsigned char h[0x511] = {};
  if (!in.read(reinterpret_cast<char*>(h), sizeof(h))) return std::nullopt;
  const std::string magic(reinterpret_cast<const char*>(h), 4);
  if (magic != "LIVE" && magic != "PIRS" && magic != "CON ") return std::nullopt;
  if (Be32(h + 0x344) != 2 || Be32(h + 0x360) != kDlcTitleId) return std::nullopt;
  std::wstring name;
  for (size_t i = 0x411; i + 1 < sizeof(h); i += 2) {
    const wchar_t c = wchar_t(h[i] << 8 | h[i + 1]);
    if (!c) break;
    name.push_back(c);
  }
  DlcPackage p;
  p.file = file;
  p.name = name.empty() ? FileText(file) : Narrow(name);
  if (p.name.find("Ghoul") != std::string::npos || p.name.find("Mayor") != std::string::npos)
    p.kind = DlcKind::kGhoulMayor;
  else if (p.name.find("Gold") != std::string::npos)
    p.kind = DlcKind::kGoldPack;
  else if (p.name.find("Jumpsuit") != std::string::npos)
    p.kind = DlcKind::kJumpsuit;
  return p;
}

std::vector<DlcPackage> ListDlc(const fs::path& dir) {
  std::vector<DlcPackage> out;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(dir, ec)) {
    std::error_code fec;
    if (e.is_regular_file(fec))
      if (auto p = ReadDlcPackage(e.path()); p && p->kind != DlcKind::kOther) out.push_back(std::move(*p));
  }
  std::sort(out.begin(), out.end(), [](const DlcPackage& a, const DlcPackage& b) { return a.name < b.name; });
  return out;
}

std::vector<std::string> AddDlc(const std::vector<fs::path>& sources, const fs::path& dir) {
  std::vector<std::string> log;
  std::error_code ec;
  fs::create_directories(dir, ec);
  for (const auto& source : sources) {
    std::vector<DlcPackage> found;
    fs::path temp;
    if (IsZip(source)) {
      wchar_t tmp[MAX_PATH] = {};
      GetTempPathW(MAX_PATH, tmp);
      temp = fs::path(tmp) / std::format(L"gbr_dlc_{}", GetTickCount64());
      fs::create_directories(temp, ec);
      if (!Unzip(source, temp)) log.push_back(std::format("{}: could not be unpacked", FileText(source)));
      Collect(temp, found);
    } else {
      Collect(source, found);
    }
    std::erase_if(found, [](const DlcPackage& p) { return p.kind == DlcKind::kOther; });
    if (found.empty()) log.push_back(std::format("{}: no Ghostbusters DLC package", FileText(source)));
    for (const auto& p : found) {
      std::error_code cec;
      fs::copy_file(p.file, dir / p.file.filename(), fs::copy_options::overwrite_existing, cec);
      log.push_back(cec ? std::format("{}: not copied ({})", p.name, cec.message()) : std::format("{}: added", p.name));
    }
    if (!temp.empty()) fs::remove_all(temp, ec);
  }
  return log;
}

}  // namespace launcher
