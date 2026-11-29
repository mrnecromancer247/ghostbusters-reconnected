// gbmp_launcher - reading files out of the game's .PODLZX archives (layout: tools/pzx.py; chunks
// decoded by lzx_mem). Used by the shader cache step and the Most Wanted pictures.
#pragma once

#include "lzx_mem.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace launcher {

inline std::string PodName(const std::filesystem::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}

inline uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
inline uint32_t Le32(const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }

// A .PODLZX archive (the game's packed archives), memory-mapped; files read by their offset in the unpacked archive.
class Pod {
 public:
  struct Entry {
    std::string name;
    uint64_t offset = 0, size = 0;
  };
  struct Cache {  // per thread: the last chunk decoded
    size_t index = SIZE_MAX;
    std::vector<uint8_t> data;
  };

  ~Pod() {
    if (data_) UnmapViewOfFile(data_);
    if (mapping_) CloseHandle(mapping_);
    if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
  }

  bool Open(const std::filesystem::path& path, std::string& error) {
    file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                        FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    LARGE_INTEGER size{};
    if (file_ == INVALID_HANDLE_VALUE || !GetFileSizeEx(file_, &size) || size.QuadPart < 16) {
      error = "cannot open " + PodName(path);
      return false;
    }
    size_ = size_t(size.QuadPart);
    mapping_ = CreateFileMappingW(file_, nullptr, PAGE_READONLY, 0, 0, nullptr);
    data_ = mapping_ ? static_cast<const uint8_t*>(MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    if (!data_) {
      error = "cannot map " + PodName(path);
      return false;
    }
    const size_t chunks = (size_ + kChunk - 1) / kChunk;
    if (16 + 4 * chunks > size_) {
      error = PodName(path.filename()) + ": not a POD LZX archive";
      return false;
    }
    start_.assign(1, 0);
    for (size_t i = 0; i < chunks; ++i) {
      sizes_.push_back(Be32(data_ + 16 + 4 * i));
      start_.push_back(start_.back() + sizes_.back());
    }
    // The index: file count at 0x58, table offset at 0x108; 28-byte entries, then the names up to
    // the end (tools/pzx.py).
    Cache cache;
    std::vector<uint8_t> head;
    if (!Read(0, 0x10C, head, cache)) {
      error = PodName(path.filename()) + ": header unreadable";
      return false;
    }
    const uint32_t count = Le32(head.data() + 0x58), table = Le32(head.data() + 0x108);
    const uint64_t total = start_.back();
    if (table >= total || uint64_t(count) * 0x1C > total - table) {
      error = PodName(path.filename()) + ": index outside the archive";
      return false;
    }
    std::vector<uint8_t> index;
    if (!Read(table, total - table, index, cache)) {
      error = PodName(path.filename()) + ": index unreadable";
      return false;
    }
    const size_t names = size_t(count) * 0x1C;
    for (uint32_t i = 0; i < count; ++i) {
      const uint8_t* e = index.data() + i * 0x1C;
      const uint32_t name_offset = Le32(e);
      Entry entry;
      entry.size = Le32(e + 4);
      entry.offset = Le32(e + 8);
      if (names + name_offset < index.size()) {
        const char* s = reinterpret_cast<const char*>(index.data() + names + name_offset);
        entry.name.assign(s, strnlen(s, index.size() - names - name_offset));
      }
      entries_.push_back(std::move(entry));
    }
    return true;
  }

  const std::vector<Entry>& Entries() const { return entries_; }

  bool Read(uint64_t offset, uint64_t size, std::vector<uint8_t>& out, Cache& cache) const {
    out.resize(size_t(size));
    uint64_t done = 0;
    while (done < size) {
      const uint64_t at = offset + done;
      const size_t i = size_t(std::upper_bound(start_.begin(), start_.end(), at) - start_.begin()) - 1;
      if (i >= sizes_.size()) return false;
      if (cache.index != i) {
        cache.index = SIZE_MAX;
        cache.data.assign(sizes_[i], 0);
        const size_t base = i ? i * kChunk : 16 + 4 * sizes_.size();
        const size_t end = std::min(size_, (i + 1) * kChunk);
        if (!DecodeXmemChunk(data_ + base, end - base, cache.data.data(), cache.data.size())) return false;
        cache.index = i;
      }
      const uint64_t in_chunk = at - start_[i];
      const uint64_t n = std::min<uint64_t>(size - done, sizes_[i] - in_chunk);
      std::memcpy(out.data() + done, cache.data.data() + in_chunk, size_t(n));
      done += n;
    }
    return true;
  }

 private:
  static constexpr size_t kChunk = 0x20000;
  HANDLE file_ = INVALID_HANDLE_VALUE, mapping_ = nullptr;
  const uint8_t* data_ = nullptr;
  size_t size_ = 0;
  std::vector<uint32_t> sizes_;
  std::vector<uint64_t> start_;  // unpacked offset of each chunk (+ the total)
  std::vector<Entry> entries_;
};

}  // namespace launcher
