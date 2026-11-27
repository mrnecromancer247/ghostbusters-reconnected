// gbmp_launcher - building the native renderer's shader cache (see shader_cache.h).

#include "shader_cache.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <memory>
#include <sstream>
#include <string_view>
#include <unordered_set>
#include <vector>

extern "C" {
#include "lzx.h"
#include "mspack.h"
void lzxd_xmem_set_no_odd_pad(int on);  // tools/nr/podx/lzxd_xmem.c
}

namespace launcher {

namespace {

// The archives that hold shader containers (materials, packages of characters and objects, map
// sets): tools/nr/build_shader_cache.ps1's list.
const char* const kPods[] = {"MP_XB2PKGART", "MP_XB2SET", "MP_XB2PKG", "XB2PKGART"};
constexpr const char* kStampHeader = "gbmp shader cache stamp 1";

fs::path CompilerDir(const fs::path& exe_dir) { return exe_dir / "shadercompiler"; }
fs::path CacheFile(const fs::path& exe_dir) { return exe_dir / "cache" / "gbmp_shaders.bin"; }
fs::path StampFile(const fs::path& exe_dir) { return exe_dir / "cache" / "gbmp_shaders.stamp"; }

std::string Narrow(const fs::path& p) {
  const auto u = p.u8string();
  return std::string(u.begin(), u.end());
}

// One line per input: name, size, last write time. Empty when an input is missing.
std::string StampText(const fs::path& exe_dir, const fs::path& game_root, std::string& missing) {
  std::vector<fs::path> inputs = {game_root / "default.xex"};
  for (const char* pod : kPods) inputs.push_back(game_root / (std::string(pod) + ".PODLZX"));
  inputs.push_back(CompilerDir(exe_dir) / "XenosRecomp.exe");
  inputs.push_back(CompilerDir(exe_dir) / "shader_common.h");
  std::string text = std::string(kStampHeader) + "\n";
  for (const auto& p : inputs) {
    std::error_code ec;
    const auto size = fs::file_size(p, ec);
    if (ec) {
      missing = Narrow(p);
      return {};
    }
    const auto time = fs::last_write_time(p, ec).time_since_epoch().count();
    text += std::format("{} {} {}\n", Narrow(p.filename()), size, time);
  }
  return text;
}

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t Be16(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }
uint32_t Le32(const uint8_t* p) { return uint32_t(p[3]) << 24 | uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]; }

// ---- LZX (libmspack) over memory: as tools/nr/podx/podx.cpp ----

struct MemFile {
  const uint8_t* in = nullptr;
  uint8_t* out = nullptr;
  size_t size = 0, pos = 0;
};
int MemRead(mspack_file* f, void* buf, int bytes) {
  auto* m = reinterpret_cast<MemFile*>(f);
  const size_t n = std::min<size_t>(size_t(bytes), m->size - m->pos);
  std::memcpy(buf, m->in + m->pos, n);
  m->pos += n;
  return int(n);
}
int MemWrite(mspack_file* f, void* buf, int bytes) {
  auto* m = reinterpret_cast<MemFile*>(f);
  const size_t n = std::min<size_t>(size_t(bytes), m->size - m->pos);
  std::memcpy(m->out + m->pos, buf, n);
  m->pos += n;
  return int(n);
}
void* MemAlloc(mspack_system*, size_t bytes) { return std::calloc(bytes, 1); }
void MemFree(void* p) { std::free(p); }
void MemCopy(void* src, void* dst, size_t n) { std::memmove(dst, src, n); }

// One 128 KB chunk of a .PODLZX: XMemCompress frames (a u16 compressed size, or 0xFF + u16 output
// size + u16 compressed size) whose bytes together are one LZX bitstream.
bool DecodeChunk(const uint8_t* data, size_t avail, uint8_t* out, size_t out_size) {
  std::vector<uint8_t> stream;
  stream.reserve(avail + 64);
  size_t pos = 0, produced = 0;
  while (produced < out_size) {
    if (pos + 2 > avail) return false;
    uint32_t frame_out = 0x8000, frame_in;
    if (data[pos] == 0xFF) {
      if (pos + 5 > avail) return false;
      frame_out = Be16(data + pos + 1);
      frame_in = Be16(data + pos + 3);
      pos += 5;
    } else {
      frame_in = Be16(data + pos);
      pos += 2;
    }
    if (frame_in == 0 || pos + frame_in > avail) return false;
    stream.insert(stream.end(), data + pos, data + pos + frame_in);
    pos += frame_in;
    produced += frame_out;
  }
  stream.insert(stream.end(), 64, 0);  // (the decoder reads ahead)
  mspack_system sys{};
  sys.read = MemRead;
  sys.write = MemWrite;
  sys.alloc = MemAlloc;
  sys.free = MemFree;
  sys.copy = MemCopy;
  MemFile src{stream.data(), nullptr, stream.size(), 0};
  MemFile dst{nullptr, out, out_size, 0};
  lzxd_stream* lzx = lzxd_init(&sys, reinterpret_cast<mspack_file*>(&src), reinterpret_cast<mspack_file*>(&dst), 17,
                               0, 0x8000, off_t(out_size), 0);
  if (!lzx) return false;
  const int r = lzxd_decompress(lzx, off_t(out_size));
  lzxd_free(lzx);
  return r == 0;
}

// A .PODLZX archive, memory-mapped; files read by their offset in the unpacked archive.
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

  bool Open(const fs::path& path, std::string& error) {
    file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                        FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    LARGE_INTEGER size{};
    if (file_ == INVALID_HANDLE_VALUE || !GetFileSizeEx(file_, &size) || size.QuadPart < 16) {
      error = "cannot open " + Narrow(path);
      return false;
    }
    size_ = size_t(size.QuadPart);
    mapping_ = CreateFileMappingW(file_, nullptr, PAGE_READONLY, 0, 0, nullptr);
    data_ = mapping_ ? static_cast<const uint8_t*>(MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    if (!data_) {
      error = "cannot map " + Narrow(path);
      return false;
    }
    const size_t chunks = (size_ + kChunk - 1) / kChunk;
    if (16 + 4 * chunks > size_) {
      error = Narrow(path.filename()) + ": not a POD LZX archive";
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
      error = Narrow(path.filename()) + ": header unreadable";
      return false;
    }
    const uint32_t count = Le32(head.data() + 0x58), table = Le32(head.data() + 0x108);
    const uint64_t total = start_.back();
    if (table >= total || uint64_t(count) * 0x1C > total - table) {
      error = Narrow(path.filename()) + ": index outside the archive";
      return false;
    }
    std::vector<uint8_t> index;
    if (!Read(table, total - table, index, cache)) {
      error = Narrow(path.filename()) + ": index unreadable";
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
        lzxd_xmem_set_no_odd_pad(0);
        if (!DecodeChunk(data_ + base, end - base, cache.data.data(), cache.data.size())) {
          // Some chunks were written without the pad byte after odd-length uncompressed blocks.
          lzxd_xmem_set_no_odd_pad(1);
          cache.data.assign(sizes_[i], 0);
          const bool ok = DecodeChunk(data_ + base, end - base, cache.data.data(), cache.data.size());
          lzxd_xmem_set_no_odd_pad(0);
          if (!ok) return false;
        }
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

// Shader containers in a file (tools/nr/mtb_shaders.py: check / scan): at 4-aligned offsets, first
// word 0x102A11xx, sizes and offsets that XenosRecomp can read. Each distinct one is written once.
class ContainerSink {
 public:
  explicit ContainerSink(fs::path dir) : dir_(std::move(dir)) {}

  void Scan(const uint8_t* b, size_t n) {
    for (size_t i = 0; i + 36 <= n; i += 4) {
      if (b[i] != 0x10 || b[i + 1] != 0x2A || b[i + 2] != 0x11) continue;
      const bool vs = b[i + 3] & 1;
      const uint32_t vsize = Be32(b + i + 4), psize = Be32(b + i + 8);
      const uint32_t ctab = Be32(b + i + 16), dtab = Be32(b + i + 20), soff = Be32(b + i + 24);
      if (vsize < 36 || vsize > 0x100000 || psize > 0x100000 || psize == 0) continue;
      if (i + vsize + psize > n) continue;
      if ((ctab && !(ctab >= 36 && ctab < vsize)) || (dtab && !(dtab >= 36 && dtab < vsize))) continue;
      if (!soff || soff < 36 || soff + 24 > vsize) continue;
      const uint32_t poff = Be32(b + i + soff), size = Be32(b + i + soff + 4);
      if (size == 0 || uint64_t(poff) + size > psize || size % 12) continue;
      const std::string_view data(reinterpret_cast<const char*>(b + i), vsize + psize);
      const uint64_t key = std::hash<std::string_view>{}(data) ^ (uint64_t(data.size()) << 40);
      {
        std::lock_guard lock(mutex_);
        ++found_;
        if (!seen_.insert(key).second) continue;
      }
      std::ofstream(dir_ / std::format("{:016x}.{}", key, vs ? "vs" : "ps"), std::ios::binary)
          .write(data.data(), std::streamsize(data.size()));
      ++written_;
    }
  }
  size_t Written() const { return written_; }
  size_t Found() const { return found_; }

 private:
  fs::path dir_;
  std::mutex mutex_;
  std::unordered_set<uint64_t> seen_;
  size_t found_ = 0;
  std::atomic<size_t> written_{0};
};

bool WantedFile(const std::string& name) {
  const auto dot = name.rfind('.');
  if (dot == std::string::npos) return false;
  std::string ext = name.substr(dot);
  for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
  return ext == ".mtb" || ext == ".pkg" || ext == ".bst";
}

}  // namespace

ShaderCacheInfo CheckShaderCache(const fs::path& exe_dir, const fs::path& game_root) {
  ShaderCacheInfo info;
  info.file = CacheFile(exe_dir);
  std::error_code ec;
  info.compiler = fs::exists(CompilerDir(exe_dir) / "XenosRecomp.exe", ec);
  std::ifstream f(info.file, std::ios::binary);
  info.exists = bool(f);
  char head[12] = {};
  if (f.read(head, sizeof(head)) && std::memcmp(head, "GBSC", 4) == 0) {
    info.valid = true;
    std::memcpy(&info.shaders, head + 8, 4);
  }
  std::ifstream s(StampFile(exe_dir));
  if (!s) return info;
  info.stamped = true;
  std::stringstream saved;
  saved << s.rdbuf();
  std::string missing;
  const std::string now = StampText(exe_dir, game_root, missing);
  if (now.empty()) {
    // The compiler or a game file is missing: keep the cache usable (it was built from them).
    return info;
  }
  if (saved.str() != now) {
    info.stale = true;
    // The first input that differs.
    std::istringstream a(saved.str()), b(now);
    std::string la, lb;
    while (std::getline(b, lb)) {
      if (!std::getline(a, la) || la != lb) {
        info.stale_reason = lb.substr(0, lb.find(' '));
        break;
      }
    }
  }
  return info;
}

ShaderCacheBuilder::~ShaderCacheBuilder() {
  Cancel();
  if (thread_.joinable()) thread_.join();
}

void ShaderCacheBuilder::Start(const fs::path& exe_dir, const fs::path& game_root) {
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
  thread_ = std::thread(&ShaderCacheBuilder::Run, this, exe_dir, game_root);
}

void ShaderCacheBuilder::Cancel() {
  cancel_ = true;
  std::lock_guard lock(mutex_);
  if (process_) TerminateProcess(process_, 1);
}

bool ShaderCacheBuilder::TakeFinished() {
  return finished_.exchange(false);
}

std::string ShaderCacheBuilder::Error() const {
  std::lock_guard lock(mutex_);
  return error_;
}

std::string ShaderCacheBuilder::Stage(float& fraction) const {
  fraction = fraction_;
  std::lock_guard lock(mutex_);
  return stage_;
}

void ShaderCacheBuilder::SetStage(std::string text) {
  std::lock_guard lock(mutex_);
  stage_ = std::move(text);
}

void ShaderCacheBuilder::Fail(std::string error) {
  std::lock_guard lock(mutex_);
  error_ = cancel_ ? "cancelled" : std::move(error);
}

void ShaderCacheBuilder::Run(fs::path exe_dir, fs::path game_root) {
  constexpr float kExtractShare = 0.35f;  // of the progress bar (the rest: translation)
  std::error_code ec;
  wchar_t temp[MAX_PATH] = {};
  GetTempPathW(MAX_PATH, temp);
  const fs::path work = fs::path(temp) / std::format(L"gbmp_shaders_{}", GetCurrentProcessId());
  const fs::path containers = work / "containers";
  fs::remove_all(work, ec);
  fs::create_directories(containers, ec);
  const fs::path compiler = CompilerDir(exe_dir);
  const fs::path out = exe_dir / "cache" / "gbmp_shaders.new.bin";  // (XenosRecomp: a ".bin" path = binary cache)

  auto finish = [&](bool ok) {
    fs::remove_all(work, ec);
    if (!ok) fs::remove(out, ec);
    succeeded_ = ok;
    running_ = false;
    finished_ = true;
  };

  std::string missing;
  const std::string stamp = StampText(exe_dir, game_root, missing);
  if (stamp.empty()) {
    Fail("missing: " + missing);
    return finish(false);
  }

  // 1. Containers from default.xex and the archives.
  SetStage("Reading the game's archives");
  ContainerSink sink(containers);
  {
    std::ifstream x(game_root / "default.xex", std::ios::binary);
    std::vector<char> xex((std::istreambuf_iterator<char>(x)), std::istreambuf_iterator<char>());
    sink.Scan(reinterpret_cast<const uint8_t*>(xex.data()), xex.size());
  }
  struct Batch {
    const Pod* pod;
    const std::vector<Pod::Entry>* list;
    size_t first, last;  // entries [first, last) of the sorted list
    uint64_t bytes;
  };
  std::vector<std::unique_ptr<Pod>> pods;
  std::vector<std::vector<Pod::Entry>> lists;
  std::vector<Batch> batches;
  uint64_t total = 0;
  for (const char* name : kPods) {
    auto pod = std::make_unique<Pod>();
    std::string error;
    if (!pod->Open(game_root / (std::string(name) + ".PODLZX"), error)) {
      Fail(error);
      return finish(false);
    }
    std::vector<Pod::Entry> list;
    for (const auto& e : pod->Entries())
      if (WantedFile(e.name) && e.size) list.push_back(e);
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.offset < b.offset; });
    lists.push_back(std::move(list));
    pods.push_back(std::move(pod));
  }
  // Batches of neighbouring files (~16 MB unpacked), so each thread decodes runs of chunks.
  for (size_t p = 0; p < pods.size(); ++p) {
    const auto& list = lists[p];
    for (size_t i = 0; i < list.size();) {
      Batch b{pods[p].get(), &list, i, i, 0};
      while (b.last < list.size() && (b.bytes < (16u << 20) || b.last == b.first)) b.bytes += list[b.last++].size;
      total += b.bytes;
      batches.push_back(b);
      i = b.last;
    }
  }
  std::atomic<size_t> next{0};
  std::atomic<uint64_t> done{0};
  std::atomic<bool> read_failed{false};
  std::mutex fail_mutex;
  std::string fail_text;
  const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
  std::vector<std::thread> pool;
  for (unsigned t = 0; t < threads; ++t) {
    pool.emplace_back([&] {
      Pod::Cache cache;
      std::vector<uint8_t> file;
      for (size_t i; !cancel_ && !read_failed && (i = next++) < batches.size();) {
        const Batch& b = batches[i];
        const auto& list = *b.list;
        for (size_t k = b.first; k < b.last && !cancel_; ++k) {
          if (!b.pod->Read(list[k].offset, list[k].size, file, cache)) {
            std::lock_guard lock(fail_mutex);
            fail_text = "cannot unpack " + list[k].name;
            read_failed = true;
            break;
          }
          sink.Scan(file.data(), file.size());
          done += list[k].size;
          fraction_ = kExtractShare * float(double(done) / double(std::max<uint64_t>(total, 1)));
        }
      }
    });
  }
  for (auto& t : pool) t.join();
  pods.clear();
  if (cancel_ || read_failed) {
    Fail(fail_text);
    return finish(false);
  }
  if (sink.Written() < 1000) {
    Fail(std::format("only {} shader containers found in the game files", sink.Written()));
    return finish(false);
  }

  // 2. XenosRecomp: "Recompiling shaders... <percent>%" lines on its output.
  SetStage(std::format("Translating {} shaders", sink.Written()));
  fraction_ = kExtractShare;
  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  HANDLE read_pipe = nullptr, write_pipe = nullptr;
  CreatePipe(&read_pipe, &write_pipe, &sa, 0);
  SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOW si{sizeof(si)};
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = write_pipe;
  si.hStdError = write_pipe;
  si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  auto quote = [](const fs::path& p) { return L"\"" + p.wstring() + L"\""; };
  std::wstring cmd = quote(compiler / "XenosRecomp.exe") + L" " + quote(containers) + L" " + quote(out) + L" " +
                     quote(compiler / "shader_common.h");
  // A job object: closing the launcher ends the compiler too.
  HANDLE job = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
  limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof(limit));
  PROCESS_INFORMATION pi{};
  fs::create_directories(out.parent_path(), ec);
  if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                      CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS, nullptr,
                      compiler.c_str(), &si, &pi)) {
    CloseHandle(read_pipe);
    CloseHandle(write_pipe);
    if (job) CloseHandle(job);
    Fail(std::format("cannot start {} (error {})", Narrow(compiler / "XenosRecomp.exe"), GetLastError()));
    return finish(false);
  }
  if (job) AssignProcessToJobObject(job, pi.hProcess);
  ResumeThread(pi.hThread);
  CloseHandle(pi.hThread);
  CloseHandle(write_pipe);
  {
    std::lock_guard lock(mutex_);
    process_ = pi.hProcess;
  }
  if (cancel_) TerminateProcess(pi.hProcess, 1);
  std::string line, last_lines;
  char buffer[4096];
  DWORD n = 0;
  while (ReadFile(read_pipe, buffer, sizeof(buffer), &n, nullptr) && n) {
    for (DWORD k = 0; k < n; ++k) {
      if (buffer[k] == '\r') continue;
      if (buffer[k] != '\n') {
        line += buffer[k];
        continue;
      }
      const auto at = line.find("Recompiling shaders... ");
      if (at != std::string::npos) {
        const float percent = float(std::atof(line.c_str() + at + 23));
        fraction_ = kExtractShare + (1 - kExtractShare) * 0.97f * std::clamp(percent / 100.0f, 0.0f, 1.0f);
      } else if (!line.empty()) {
        if (line.find("cache") != std::string::npos) SetStage("Writing the shader cache");
        last_lines = (last_lines.size() > 600 ? last_lines.substr(last_lines.size() - 600) : last_lines) + line + "\n";
      }
      line.clear();
    }
  }
  CloseHandle(read_pipe);
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  {
    std::lock_guard lock(mutex_);
    process_ = nullptr;
  }
  CloseHandle(pi.hProcess);
  if (job) CloseHandle(job);
  if (cancel_ || code != 0 || !fs::exists(out, ec)) {
    Fail(std::format("XenosRecomp failed (exit code {}): {}", code, last_lines));
    return finish(false);
  }
  // 3. Into place, with the stamp of what it was built from.
  fs::rename(out, CacheFile(exe_dir), ec);
  if (ec) {
    Fail("cannot replace " + Narrow(CacheFile(exe_dir)) + ": " + ec.message() + " (is the game running?)");
    return finish(false);
  }
  std::ofstream(StampFile(exe_dir), std::ios::trunc) << stamp;
  fraction_ = 1;
  SetStage(std::format("Done: {} shaders", sink.Written()));
  finish(true);
}

}  // namespace launcher
