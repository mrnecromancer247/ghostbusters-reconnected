// gbmp_launcher - checks of the game folder (see game_files.h).

#include "game_files.h"

#include <windows.h>
#include <bcrypt.h>

#include <format>
#include <fstream>

namespace launcher {

namespace fs = std::filesystem;

namespace {

// Archives the multiplayer build reads (the disc's MP file set; video\ and banners are optional).
const char* const kAssets[] = {
    "COMMON.PODLZX",     "LANGUAGE.PODLZX",    "MP_COMMON.PODLZX", "MP_LANGUAGE.PODLZX", "MP_XB2ENPKG.POD",
    "MP_XB2ENSND.POD",   "MP_XB2MODEL.PODLZX", "MP_XB2MUSND.POD",  "MP_XB2PKG.PODLZX",   "MP_XB2PKGART.PODLZX",
    "MP_XB2SET.PODLZX",  "MP_XB2SOUND.POD",    "XB2MODEL.PODLZX",  "XB2PKG.PODLZX",      "XB2PKG02.PODLZX",
    "XB2PKGART.PODLZX",  "XB2PKGEN.POD",       "XB2PKGENSND.POD",  "XB2PKGSND.POD",      "XB2SET.PODLZX",
};

}  // namespace

GameCheck CheckGameFolder(const fs::path& game_root) {
  GameCheck c;
  std::error_code ec;
  c.folder = fs::is_directory(game_root, ec);
  const fs::path xex = game_root / "default.xex";
  c.xex = fs::is_regular_file(xex, ec);
  if (c.xex) c.xex_size = fs::file_size(xex, ec);
  for (const char* a : kAssets) {
    ++c.assets_total;
    if (fs::is_regular_file(game_root / a, ec))
      ++c.assets_found;
    else
      c.missing.push_back(a);
  }
  return c;
}

XexHasher::~XexHasher() {
  if (thread_.joinable()) thread_.join();
}

void XexHasher::Start(const fs::path& xex) {
  if (running_) return;
  if (thread_.joinable()) thread_.join();
  {
    std::lock_guard lock(mutex_);
    result_.clear();
    file_ = xex;
  }
  running_ = true;
  thread_ = std::thread([this, xex] {
    std::string out;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::ifstream f(xex, std::ios::binary);
    if (!f) {
      out = "error: cannot open " + xex.string();
    } else if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0 ||
               BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) != 0) {
      out = "error: SHA-256 not available";
    } else {
      std::vector<char> buf(1 << 20);
      while (f) {
        f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        if (f.gcount() > 0) BCryptHashData(hash, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(f.gcount()), 0);
      }
      unsigned char digest[32] = {};
      BCryptFinishHash(hash, digest, sizeof(digest), 0);
      for (unsigned char b : digest) out += std::format("{:02x}", b);
    }
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    {
      std::lock_guard lock(mutex_);
      result_ = out;
    }
    running_ = false;
  });
}

std::string XexHasher::Result() const {
  std::lock_guard lock(mutex_);
  return result_;
}

fs::path XexHasher::File() const {
  std::lock_guard lock(mutex_);
  return file_;
}

}  // namespace launcher
