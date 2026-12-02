// gbmp_setup - installing the game files (see install.h).

#include "install.h"

#include "achievements_text.h"

#include "game_files.h"
#include "lzx_mem.h"

#include <bcrypt.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <set>
#include <sstream>

namespace launcher {

namespace {

constexpr uint64_t kSector = 2048;

std::string Narrow(const fs::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}

std::string Lower(std::string s) {
  for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string Gb(uint64_t bytes) { return std::format("{:.1f} GB", double(bytes) / (1024.0 * 1024 * 1024)); }

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t Be16(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }
uint32_t Be24(const uint8_t* p) { return uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | p[2]; }
uint32_t Le16(const uint8_t* p) { return uint32_t(p[1]) << 8 | p[0]; }
uint32_t Le24(const uint8_t* p) { return uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }
uint32_t Le32(const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }
void PutBe32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24);
  p[1] = uint8_t(v >> 16);
  p[2] = uint8_t(v >> 8);
  p[3] = uint8_t(v);
}

// ---- BCrypt: AES-128-CBC (zero IV, no padding), SHA-1, SHA-256 ----

bool AesDecrypt(const uint8_t key[16], uint8_t* data, size_t size) {
  size &= ~size_t(15);
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_KEY_HANDLE k = nullptr;
  bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) == 0 &&
            BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC,
                              sizeof(BCRYPT_CHAIN_MODE_CBC), 0) == 0 &&
            BCryptGenerateSymmetricKey(alg, &k, nullptr, 0, (PUCHAR)key, 16, 0) == 0;
  if (ok) {
    uint8_t iv[16] = {};
    ULONG done = 0;
    // (in place: BCrypt allows the same buffer for input and output)
    ok = size == 0 || BCryptDecrypt(k, data, ULONG(size), nullptr, iv, 16, data, ULONG(size), &done, 0) == 0;
  }
  if (k) BCryptDestroyKey(k);
  if (alg) BCryptCloseAlgorithmProvider(alg, 0);
  return ok;
}

template <size_t N>
bool Hash(LPCWSTR algorithm, const uint8_t* data, size_t size, uint8_t (&out)[N]) {
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE h = nullptr;
  bool ok = BCryptOpenAlgorithmProvider(&alg, algorithm, nullptr, 0) == 0 &&
            BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0;
  for (size_t done = 0; ok && done < size;) {  // (ULONG chunks)
    const ULONG n = ULONG(std::min<size_t>(size - done, 1u << 30));
    ok = BCryptHashData(h, const_cast<PUCHAR>(data + done), n, 0) == 0;
    done += n;
  }
  ok = ok && BCryptFinishHash(h, out, ULONG(N), 0) == 0;
  if (h) BCryptDestroyHash(h);
  if (alg) BCryptCloseAlgorithmProvider(alg, 0);
  return ok;
}

std::string Hex(const uint8_t* p, size_t n) {
  std::string s;
  for (size_t i = 0; i < n; ++i) s += std::format("{:02x}", p[i]);
  return s;
}

// ---- the disc: an XDVDFS image or a folder ----

class Source {
 public:
  struct File {
    std::string path;  // relative, '/' separated, as on the disc
    uint64_t size = 0;
    uint64_t offset = 0;  // in the image
  };

  ~Source() {
    if (iso_ != INVALID_HANDLE_VALUE) CloseHandle(iso_);
  }

  bool Open(const fs::path& path, std::string& error) {
    std::error_code ec;
    if (fs::is_directory(path, ec)) {
      folder_ = path;
      for (auto it = fs::recursive_directory_iterator(path, ec); !ec && it != fs::recursive_directory_iterator();
           it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        File f;
        f.path = Narrow(fs::relative(it->path(), path, ec));
        std::replace(f.path.begin(), f.path.end(), '\\', '/');
        f.size = it->file_size(ec);
        files_.push_back(std::move(f));
      }
      return true;
    }
    iso_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (iso_ == INVALID_HANDLE_VALUE) {
      error = "cannot open " + Narrow(path);
      return false;
    }
    // The volume descriptor (sector 32 of the game partition): "MICROSOFT*XBOX*MEDIA", root sector,
    // root size. XGD2 (most 360 discs), XGD3, XGD1 partition offsets, or a plain XISO.
    for (uint64_t base : {0xFD90000ull, 0x2080000ull, 0x18300000ull, 0ull}) {
      uint8_t vd[28] = {};
      if (ReadAt(base + 32 * kSector, vd, sizeof(vd)) && std::memcmp(vd, "MICROSOFT*XBOX*MEDIA", 20) == 0) {
        base_ = base;
        std::set<uint64_t> seen;
        if (!Walk(Le32(vd + 20), Le32(vd + 24), "", seen, 0)) {
          error = "the image's directory is damaged";
          return false;
        }
        return true;
      }
    }
    error = "not an Xbox 360 disc image (no XDVDFS volume found)";
    return false;
  }

  bool IsImage() const { return iso_ != INVALID_HANDLE_VALUE; }
  const std::vector<File>& Files() const { return files_; }

  const File* Find(const std::string& path) const {
    const std::string want = Lower(path);
    for (const auto& f : files_)
      if (Lower(f.path) == want) return &f;
    return nullptr;
  }

  // Calls `sink` with consecutive pieces of the file; false on a read error or when sink returns false.
  bool Read(const File& f, const std::function<bool(const uint8_t*, size_t)>& sink) const {
    std::vector<uint8_t> buf(4 << 20);
    if (IsImage()) {
      for (uint64_t done = 0; done < f.size;) {
        const size_t n = size_t(std::min<uint64_t>(buf.size(), f.size - done));
        if (!ReadAt(f.offset + done, buf.data(), n) || !sink(buf.data(), n)) return false;
        done += n;
      }
      return true;
    }
    std::ifstream in(folder_ / fs::path(reinterpret_cast<const char8_t*>(f.path.c_str())), std::ios::binary);
    if (!in) return false;
    for (uint64_t done = 0; done < f.size;) {
      const size_t n = size_t(std::min<uint64_t>(buf.size(), f.size - done));
      if (!in.read(reinterpret_cast<char*>(buf.data()), std::streamsize(n)) || !sink(buf.data(), n)) return false;
      done += n;
    }
    return true;
  }

  bool ReadAll(const File& f, std::vector<uint8_t>& out) const {
    out.clear();
    out.reserve(size_t(f.size));
    return Read(f, [&](const uint8_t* p, size_t n) {
      out.insert(out.end(), p, p + n);
      return true;
    });
  }

 private:
  bool ReadAt(uint64_t offset, void* buf, size_t size) const {
    OVERLAPPED o{};
    o.Offset = DWORD(offset);
    o.OffsetHigh = DWORD(offset >> 32);
    DWORD got = 0;
    return ReadFile(iso_, buf, DWORD(size), &got, &o) && got == size;
  }

  // A directory: a binary tree of entries (u16 left and right subtree offsets in dwords, u32 sector,
  // u32 size, u8 attributes, u8 name length, name), 0xFF padding between sectors.
  bool Walk(uint32_t sector, uint32_t size, const std::string& prefix, std::set<uint64_t>& seen, int depth) {
    if (depth > 32 || size == 0) return size == 0;
    if (!seen.insert(sector).second || size > (64u << 20)) return false;
    std::vector<uint8_t> table(size);
    if (!ReadAt(base_ + sector * kSector, table.data(), size)) return false;
    std::function<bool(uint32_t, int)> visit = [&](uint32_t at, int level) -> bool {
      if (level > 4096 || at + 14 > size) return true;
      const uint8_t* e = table.data() + at;
      const uint32_t left = Le16(e), right = Le16(e + 2);
      if (left == 0xFFFF && right == 0xFFFF) return true;  // empty directory / padding
      if (left && !visit(left * 4, level + 1)) return false;
      const uint32_t start = Le32(e + 4), length = Le32(e + 8);
      const uint8_t attr = e[12], name_len = e[13];
      if (at + 14 + name_len > size) return false;
      const std::string name(reinterpret_cast<const char*>(e + 14), name_len);
      if (attr & 0x10) {
        if (!Walk(start, length, prefix + name + "/", seen, depth + 1)) return false;
      } else {
        files_.push_back({prefix + name, length, base_ + uint64_t(start) * kSector});
      }
      return !right || visit(right * 4, level + 1);
    };
    return visit(0, 0);
  }

  HANDLE iso_ = INVALID_HANDLE_VALUE;
  uint64_t base_ = 0;
  fs::path folder_;
  std::vector<File> files_;
};

// What goes into game\: the files at the disc's root except the executables (default.xex = the
// campaign, ghost_360_MP.xex = v1 multiplayer) and archives of other tools, plus video\.
bool Installed(const std::string& path) {
  const std::string p = Lower(path);
  if (p.rfind("video/", 0) == 0) return true;
  if (p.find('/') != std::string::npos) return false;
  if (p == "default.xex" || p == "ghost_360_mp.xex") return false;
  return !(p.size() > 4 && p.substr(p.size() - 4) == ".rar");
}

// ---- Title Update: STFS package ----

// Read-only STFS (one hash table per group, the TU packages): block b is at page
// b + b/170 + 1 (+1 from block 170 on: the level 1 table), after the header rounded to 4 KB.
bool ReadStfsFile(const fs::path& path, const std::string& wanted, std::vector<uint8_t>& out, std::string& error) {
  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (d.size() < 0x1000 || (std::memcmp(d.data(), "LIVE", 4) && std::memcmp(d.data(), "PIRS", 4) &&
                            std::memcmp(d.data(), "CON ", 4))) {
    error = "not an Xbox 360 package (LIVE / PIRS / CON)";
    return false;
  }
  const uint32_t header = Be32(d.data() + 0x340);
  const size_t first = (size_t(header) + 0xFFF) & ~size_t(0xFFF);
  if (((header + 0xFFF) & 0xB000) != 0xB000) {
    error = "unsupported package layout (expected a read-only title update package)";
    return false;
  }
  auto page = [](uint32_t b) -> size_t { return size_t(b) + b / 170 + 1 + (b >= 170 ? 1 : 0); };
  auto block = [&](uint32_t b) -> const uint8_t* {
    const size_t o = first + page(b) * 0x1000;
    return b < 28900 && o + 0x1000 <= d.size() ? d.data() + o : nullptr;
  };
  auto next = [&](uint32_t b) -> uint32_t {
    const uint32_t group = b / 170;
    const size_t table = first + (page(group * 170) - 1) * 0x1000 + (b % 170) * 24;
    return table + 24 <= d.size() ? Be24(d.data() + table + 0x15) : 0xFFFFFF;
  };
  const uint32_t table_blocks = Le16(d.data() + 0x37C), table_start = Le24(d.data() + 0x37E);
  uint32_t b = table_start;
  for (uint32_t i = 0; i < table_blocks && b != 0xFFFFFF; ++i, b = next(b)) {
    const uint8_t* pg = block(b);
    if (!pg) break;
    for (int j = 0; j < 64; ++j) {
      const uint8_t* e = pg + j * 0x40;
      const int name_len = e[0x28] & 0x3F;
      if (!name_len || (e[0x28] & 0x80)) continue;
      const std::string name(reinterpret_cast<const char*>(e), size_t(name_len));
      if (Lower(name) != Lower(wanted)) continue;
      const bool consecutive = e[0x28] & 0x40;
      const uint32_t size = Be32(e + 0x34);
      uint32_t at = Le24(e + 0x2F);
      out.clear();
      while (out.size() < size) {
        const uint8_t* data = block(at);
        if (!data) {
          error = "package truncated";
          return false;
        }
        out.insert(out.end(), data, data + std::min<size_t>(0x1000, size - out.size()));
        at = consecutive ? at + 1 : next(at);
      }
      return true;
    }
  }
  error = wanted + " not found in the package";
  return false;
}

bool ReadUpdate(const fs::path& path, std::vector<uint8_t>& xexp, std::string& error) {
  std::ifstream f(path, std::ios::binary);
  char magic[4] = {};
  f.read(magic, 4);
  if (std::memcmp(magic, "XEX2", 4) == 0) {  // the .xexp itself
    f.seekg(0);
    xexp.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
  }
  return ReadStfsFile(path, "ghost_360_MP.xexp", xexp, error);
}

// ---- XEX: base file + delta patch (tools/applyxexp.py) ----

const uint8_t kRetailKey[16] = {0x20, 0xB1, 0x85, 0xA5, 0x9D, 0x28, 0xFD, 0xC3,
                                0x40, 0x58, 0x3F, 0xBB, 0x08, 0x96, 0xBF, 0x91};

struct XexHeader {
  uint32_t pe = 0, security = 0;
  std::vector<std::pair<uint32_t, uint32_t>> options;
  uint32_t Option(uint32_t key) const {
    for (auto [k, v] : options)
      if (k == key) return v;
    return 0;
  }
};

bool ParseXex(const std::vector<uint8_t>& d, XexHeader& h) {
  if (d.size() < 24 || std::memcmp(d.data(), "XEX2", 4)) return false;
  h.pe = Be32(d.data() + 8);
  h.security = Be32(d.data() + 16);
  const uint32_t n = Be32(d.data() + 20);
  if (24 + size_t(n) * 8 > d.size() || h.pe > d.size()) return false;
  for (uint32_t i = 0; i < n; ++i) h.options.push_back({Be32(d.data() + 24 + 8 * i), Be32(d.data() + 28 + 8 * i)});
  return true;
}

void Key(const uint8_t* encrypted, const uint8_t* with, uint8_t out[16]) {
  std::memcpy(out, encrypted, 16);
  AesDecrypt(with, out, 16);
}

// Delta records: u32 old offset, u32 new offset, u16 size, u16 compressed size (0: zeros, 1: copy,
// else LZX with the old bytes as reference), compressed bytes.
bool ApplyDelta(std::vector<uint8_t>& buf, const uint8_t* patch, size_t size, int window_bits) {
  for (size_t p = 0; p + 12 <= size;) {
    const uint32_t old_off = Be32(patch + p), new_off = Be32(patch + p + 4);
    const uint32_t len = Be16(patch + p + 8), packed = Be16(patch + p + 10);
    if (!old_off && !new_off && !len && !packed) break;
    if (size_t(new_off) + len > buf.size()) buf.resize(size_t(new_off) + len);
    if (packed == 0) {
      std::fill_n(buf.begin() + new_off, len, 0);
    } else if (packed == 1) {
      if (size_t(old_off) + len > buf.size()) return false;
      std::vector<uint8_t> copy(buf.begin() + old_off, buf.begin() + old_off + len);
      std::copy(copy.begin(), copy.end(), buf.begin() + new_off);
    } else {
      if (size_t(old_off) + len > buf.size() || p + 12 + packed > size) return false;
      std::vector<uint8_t> ref(buf.begin() + old_off, buf.begin() + old_off + len), out(len);
      if (!DecodeLzx(patch + p + 12, packed, window_bits, ref.data(), ref.size(), out.data(), out.size())) return false;
      std::copy(out.begin(), out.end(), buf.begin() + new_off);
      p += packed;
    }
    p += 12;
  }
  return true;
}

bool BuildXex(const std::vector<uint8_t>& base, const std::vector<uint8_t>& x, std::vector<uint8_t>& result,
              std::string& error) {
  XexHeader bh, xh;
  if (!ParseXex(base, bh)) return (error = "ghost_360_MP.xex is not an XEX2 file", false);
  if (!ParseXex(x, xh)) return (error = "ghost_360_MP.xexp is not an XEX2 patch", false);

  // Base: header + image (decrypted, "basic" compression = data blocks followed by zero runs).
  std::vector<uint8_t> hdr(base.begin(), base.begin() + bh.pe);
  std::vector<uint8_t> data(base.begin() + bh.pe, base.end());
  const uint32_t ffi = bh.Option(0x3FF);
  if (!ffi || ffi + 8 > base.size()) return (error = "ghost_360_MP.xex: no file format info", false);
  const uint32_t ffi_size = Be32(&base[ffi]), enc = Be16(&base[ffi + 4]), comp = Be16(&base[ffi + 6]);
  if (enc == 1) {
    uint8_t key[16];
    Key(&base[bh.security + 0x150], kRetailKey, key);
    AesDecrypt(key, data.data(), data.size());
  }
  std::vector<uint8_t> img;
  if (comp == 1) {
    size_t pos = 0;
    for (uint32_t i = 0; i < (ffi_size - 8) / 8; ++i) {
      const uint32_t ds = Be32(&base[ffi + 8 + 8 * i]), zs = Be32(&base[ffi + 12 + 8 * i]);
      if (pos + ds > data.size()) return (error = "ghost_360_MP.xex: damaged", false);
      img.insert(img.end(), data.begin() + pos, data.begin() + pos + ds);
      img.insert(img.end(), zs, 0);
      pos += ds;
    }
  } else if (comp == 0) {
    img = std::move(data);
  } else {
    return (error = "ghost_360_MP.xex: unexpected compression (not the disc's file?)", false);
  }

  // Patch descriptor.
  const uint32_t pd = xh.Option(0x5FF), xffi = xh.Option(0x3FF);
  if (!pd || !xffi || pd + 0x4C > x.size() || xffi + 36 > x.size())
    return (error = "the update's xexp has no delta patch", false);
  const uint8_t* digest_src = &x[pd + 12];
  const uint32_t tgt_hdr_size = Be32(&x[pd + 0x30]), h_src_off = Be32(&x[pd + 0x34]), h_src_sz = Be32(&x[pd + 0x38]),
                 h_tgt_off = Be32(&x[pd + 0x3C]), i_src_off = Be32(&x[pd + 0x40]), i_src_sz = Be32(&x[pd + 0x44]),
                 i_tgt_off = Be32(&x[pd + 0x48]);
  const uint32_t info_off = pd + 0x4C;
  const uint32_t xenc = Be16(&x[xffi + 4]);
  const uint32_t window = Be32(&x[xffi + 8]), first_size = Be32(&x[xffi + 12]);
  int window_bits = 0;
  while ((1u << (window_bits + 1)) <= window) ++window_bits;
  uint8_t sha[20];
  Hash(BCRYPT_SHA1_ALGORITHM, &hdr[bh.security + 8], 0x100, sha);
  if (std::memcmp(sha, digest_src, 20) != 0)
    return (error = "this update is not for this ghost_360_MP.xex (different disc version?)", false);

  // Header patch.
  const uint32_t tgt = tgt_hdr_size ? tgt_hdr_size : h_tgt_off + h_src_sz;
  if (tgt > hdr.size()) hdr.resize(tgt);
  if (h_src_off) {
    std::vector<uint8_t> copy(hdr.begin() + h_src_off, hdr.begin() + h_src_off + h_src_sz);
    std::copy(copy.begin(), copy.end(), hdr.begin() + h_tgt_off);
  }
  if (tgt < hdr.size()) std::fill(hdr.begin() + tgt, hdr.end(), 0);
  const uint32_t ccl = Be16(&x[info_off + 10]);
  if (!ApplyDelta(hdr, &x[info_off], ccl + 0xC, window_bits)) return (error = "header patch failed", false);
  hdr.resize(tgt);

  // Keys: the new image key from the patched header, the patch data key from it.
  const uint32_t nsec = Be32(&hdr[16]);
  const uint32_t new_isz = Be32(&hdr[nsec + 4]);
  uint8_t new_key[16], pkey[16];
  Key(&hdr[nsec + 0x150], kRetailKey, new_key);
  Key(&x[xh.security + 0x150], new_key, pkey);
  std::vector<uint8_t> pdata(x.begin() + xh.pe, x.end());
  if (xenc == 1) AesDecrypt(pkey, pdata.data(), pdata.size());

  // Image patch: blocks chained by size + SHA-1 of the next.
  const size_t old_sz = img.size();
  if (new_isz > img.size()) img.resize(new_isz);
  if (i_src_off) {
    std::vector<uint8_t> copy(img.begin() + i_src_off, img.begin() + i_src_off + i_src_sz);
    std::copy(copy.begin(), copy.end(), img.begin() + i_tgt_off);
  }
  const size_t tsz = size_t(i_tgt_off) + i_src_sz;
  if (tsz < old_sz) std::fill(img.begin() + tsz, img.begin() + old_sz, 0);
  uint32_t cur_size = first_size;
  uint8_t cur_hash[20];
  std::memcpy(cur_hash, &x[xffi + 16], 20);
  for (size_t p = 0; cur_size;) {
    if (p + cur_size > pdata.size() || cur_size < 24) return (error = "update patch truncated", false);
    Hash(BCRYPT_SHA1_ALGORITHM, &pdata[p], cur_size, sha);
    if (std::memcmp(sha, cur_hash, 20) != 0) return (error = "update patch damaged (block hash)", false);
    const uint32_t next_size = Be32(&pdata[p]);
    std::memcpy(cur_hash, &pdata[p + 4], 20);
    if (!ApplyDelta(img, &pdata[p + 24], cur_size - 24, window_bits)) return (error = "image patch failed", false);
    p += cur_size;
    cur_size = next_size;
  }
  img.resize(new_isz);

  // The file GBReconnected.exe runs: no encryption, no compression (file format info = size 8, 0, 0).
  const uint32_t nffi = [&] {
    const uint32_t count = Be32(&hdr[20]);
    for (uint32_t i = 0; i < count; ++i)
      if (Be32(&hdr[24 + 8 * i]) == 0x3FF) return Be32(&hdr[28 + 8 * i]);
    return 0u;
  }();
  if (!nffi) return (error = "patched header has no file format info", false);
  const uint32_t old_ffi_size = Be32(&hdr[nffi]);
  std::fill_n(hdr.begin() + nffi, old_ffi_size, 0);
  PutBe32(&hdr[nffi], 8);
  result = std::move(hdr);
  result.insert(result.end(), img.begin(), img.end());
  return true;
}

}  // namespace

// ---------------------------------------------------------------- probes

SourceProbe ProbeGameSource(const fs::path& path) {
  SourceProbe p;
  Source s;
  if (!s.Open(path, p.error)) return p;
  p.iso = s.IsImage();
  if (!s.Find("ghost_360_MP.xex")) {
    p.error = "ghost_360_MP.xex not found: not the Ghostbusters: The Video Game disc (Xbox 360)";
    return p;
  }
  std::vector<std::string> missing;
  for (const char* a : kGameAssets)
    if (!s.Find(a)) missing.push_back(a);
  if (!missing.empty()) {
    p.error = std::format("missing on the disc: {}{}", missing.front(), missing.size() > 1 ? " ..." : "");
    return p;
  }
  int files = 0;
  for (const auto& f : s.Files())
    if (Installed(f.path)) {
      p.copy_bytes += f.size;
      ++files;
    }
  p.ok = true;
  p.summary = std::format("{}: {} files to copy, {}", p.iso ? "Xbox 360 disc image" : "Disc files", files,
                          Gb(p.copy_bytes));
  return p;
}

UpdateProbe ProbeUpdate(const fs::path& path) {
  UpdateProbe p;
  std::vector<uint8_t> xexp;
  if (!ReadUpdate(path, xexp, p.error)) return p;
  XexHeader h;
  if (!ParseXex(xexp, h) || !h.Option(0x5FF)) {
    p.error = "no XEX delta patch inside";
    return p;
  }
  p.ok = true;
  p.summary = std::format("ghost_360_MP.xexp, {} KB", xexp.size() / 1024);
  return p;
}

void FindInputsNear(const fs::path& dir, fs::path& source, fs::path& update) {
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(dir, ec)) {
    const std::string name = Lower(Narrow(e.path().filename()));
    if (source.empty() && e.is_regular_file(ec) && name.size() > 4 && name.substr(name.size() - 4) == ".iso")
      source = e.path();
    if (source.empty() && e.is_directory(ec) && fs::exists(e.path() / "ghost_360_MP.xex", ec)) source = e.path();
    if (update.empty() && e.is_regular_file(ec) && (name.rfind("tu_", 0) == 0 || name == "ghost_360_mp.xexp"))
      update = e.path();
  }
}

// ---------------------------------------------------------------- the install

Installer::~Installer() {
  cancel_ = true;
  if (thread_.joinable()) thread_.join();
}

void Installer::Start(const fs::path& source, const fs::path& update, const fs::path& exe_dir) {
  if (running_) return;
  if (thread_.joinable()) thread_.join();
  cancel_ = false;
  finished_ = false;
  succeeded_ = false;
  fraction_ = 0;
  {
    std::lock_guard lock(mutex_);
    error_.clear();
    stage_.clear();
  }
  running_ = true;
  thread_ = std::thread(&Installer::Run, this, source, update, exe_dir);
}

std::string Installer::Error() const {
  std::lock_guard lock(mutex_);
  return error_;
}

std::string Installer::Stage(float& fraction) const {
  fraction = fraction_;
  std::lock_guard lock(mutex_);
  return stage_;
}

void Installer::SetStage(std::string text) {
  std::lock_guard lock(mutex_);
  stage_ = std::move(text);
}

bool Installer::Fail(std::string error) {
  {
    std::lock_guard lock(mutex_);
    error_ = cancel_ ? "Cancelled." : std::move(error);
  }
  succeeded_ = false;
  running_ = false;
  finished_ = true;
  return false;
}

void Installer::Run(fs::path source_path, fs::path update_path, fs::path exe_dir) {
  const fs::path game = exe_dir / "game";
  std::error_code ec;
  Source src;
  std::string error;
  SetStage("Reading the disc");
  if (!src.Open(source_path, error)) return (void)Fail(error);

  // 1. default.xex first (a wrong disc or update fails before gigabytes are copied).
  SetStage("Applying Title Update 2 to the multiplayer executable");
  std::vector<uint8_t> base, xexp, xex;
  const Source::File* mp = src.Find("ghost_360_MP.xex");
  if (!mp || !src.ReadAll(*mp, base)) return (void)Fail("cannot read ghost_360_MP.xex from the disc");
  if (!ReadUpdate(update_path, xexp, error)) return (void)Fail("Title Update: " + error);
  if (!BuildXex(base, xexp, xex, error)) return (void)Fail(error);
  uint8_t digest[32];
  Hash(BCRYPT_SHA256_ALGORITHM, xex.data(), xex.size(), digest);
  if (Hex(digest, 32) != kXexTu2Sha256)
    return (void)Fail(std::format("the patched executable is not the expected TU2 multiplayer build (SHA-256 {}); "
                                  "check that the disc is the Xbox 360 one and the update is Title Update 2",
                                  Hex(digest, 32)));
  fraction_ = 0.02f;

  // 2. The disc's archives and videos.
  std::vector<const Source::File*> files;
  uint64_t total = 0;
  for (const auto& f : src.Files())
    if (Installed(f.path)) {
      files.push_back(&f);
      total += f.size;
    }
  fs::create_directories(game, ec);
  ULARGE_INTEGER free_bytes{};
  if (GetDiskFreeSpaceExW(game.c_str(), &free_bytes, nullptr, nullptr) && free_bytes.QuadPart < total + (256u << 20))
    return (void)Fail(std::format("not enough free disk space: {} needed, {} free", Gb(total), Gb(free_bytes.QuadPart)));
  uint64_t done = 0;
  for (const Source::File* f : files) {
    if (cancel_) return (void)Fail("");
    const fs::path out = game / fs::path(reinterpret_cast<const char8_t*>(f->path.c_str()));
    SetStage("Copying " + f->path);
    if (fs::exists(out, ec) && fs::file_size(out, ec) == f->size) {  // (a repeated install)
      done += f->size;
      continue;
    }
    fs::create_directories(out.parent_path(), ec);
    const fs::path part = out.string() + ".part";
    {
      std::ofstream o(part, std::ios::binary | std::ios::trunc);
      const bool ok = o && src.Read(*f, [&](const uint8_t* p, size_t n) {
        if (cancel_) return false;
        o.write(reinterpret_cast<const char*>(p), std::streamsize(n));
        done += n;
        fraction_ = 0.02f + 0.93f * float(double(done) / double(std::max<uint64_t>(total, 1)));
        return bool(o);
      });
      if (!ok) {
        o.close();
        fs::remove(part, ec);
        return (void)Fail(cancel_ ? "" : "cannot copy " + f->path + " (disk full or the source unreadable)");
      }
    }
    fs::rename(part, out, ec);
    if (ec) return (void)Fail("cannot write " + Narrow(out) + ": " + ec.message());
  }
  {
    std::ofstream o(game / "default.xex", std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(xex.data()), std::streamsize(xex.size()));
    if (!o) return (void)Fail("cannot write game\\default.xex");
  }
  fraction_ = 0.96f;

  // 3. Achievements metadata (names, descriptions, icons) from the executable: the SDK's tool.
  SetStage("Reading the achievements");
  const fs::path metadata = exe_dir / "metadata";
  const fs::path tool = exe_dir / "rexglue.exe";
  const bool had_logs = fs::exists(exe_dir / "logs", ec);  // (rexglue.exe writes logs\ there)
  std::wstring cmd = L"\"" + tool.wstring() + L"\" init achievements \"" + (game / "default.xex").wstring() + L"\" \"" +
                     metadata.wstring() + L"\"";
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, exe_dir.c_str(), &si,
                      &pi))
    return (void)Fail(std::format("cannot start rexglue.exe (error {})", GetLastError()));
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  if (!had_logs) fs::remove_all(exe_dir / "logs", ec);
  if (code != 0 || !fs::exists(metadata / "achievements.toml", ec))
    return (void)Fail(std::format("rexglue.exe could not read the achievements (exit code {})", code));
  if (!KeepMultiplayerAchievements(metadata / "achievements.toml", error)) return (void)Fail(error);
  RenameXboxInAchievements(metadata / "achievements.toml");

  fraction_ = 1;
  SetStage(std::format("Installed: {} files, {}", files.size() + 1, Gb(total + xex.size())));
  succeeded_ = true;
  running_ = false;
  finished_ = true;
}

bool KeepMultiplayerAchievements(const fs::path& toml, std::string& error) {
  std::ifstream in(toml, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  const std::string text = ss.str();
  const std::string marker = "[[achievements]]";
  std::vector<std::string> blocks;
  size_t at = text.find(marker);
  std::string head = text.substr(0, at == std::string::npos ? text.size() : at);
  while (at != std::string::npos) {
    size_t next = text.find("\n" + marker, at + marker.size());
    next = next == std::string::npos ? text.size() : next + 1;
    blocks.push_back(text.substr(at, next - at));
    at = next < text.size() ? next : std::string::npos;
  }
  std::vector<std::string> kept;
  for (const auto& b : blocks) {
    const size_t id = b.find("\nid");
    if (id == std::string::npos) continue;
    const size_t eq = b.find('=', id);
    const int value = eq == std::string::npos ? 0 : std::atoi(b.c_str() + eq + 1);
    if (value >= 131 && value <= 140) kept.push_back(b);
  }
  if (kept.size() != 10) {
    error = std::format("expected 10 multiplayer achievements, found {}", kept.size());
    return false;
  }
  // Header comment "# N achievements" -> multiplayer only; only_listed = true (SDK patch 0012).
  std::istringstream lines(head);
  std::string line, new_head;
  while (std::getline(lines, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("only_listed", 0) == 0) continue;
    if (line.rfind("# ", 0) == 0 && line.find(" achievements") != std::string::npos &&
        std::isdigit(static_cast<unsigned char>(line[2])))
      line = "# 10 achievements (multiplayer only)";
    new_head += line + "\n";
  }
  while (!new_head.empty() && new_head.back() == '\n') new_head.pop_back();
  std::string out = new_head + "\n\nonly_listed = true\n\n";
  for (size_t i = 0; i < kept.size(); ++i) {
    std::string b = kept[i];
    if (i + 1 == kept.size())
      while (!b.empty() && (b.back() == '\n' || b.back() == '\r')) b.pop_back();
    out += b;
  }
  out += "\n";
  std::ofstream o(toml, std::ios::binary | std::ios::trunc);
  o << out;
  if (!o) {
    error = "cannot write " + Narrow(toml);
    return false;
  }
  return true;
}

}  // namespace launcher
