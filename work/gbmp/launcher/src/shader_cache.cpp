// gbmp_launcher - building the native renderer's shader cache (see shader_cache.h).

#include "shader_cache.h"

#include "pod.h"

#include "../../src/gbmp_version.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <memory>
#include <sstream>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace launcher {

namespace {

// Windows 11 puts a minimized program's work on efficiency cores at low clocks (EcoQoS power throttling):
// with the launcher minimized the shader build used only part of the CPU. Opting the process out (state
// mask 0 = never throttle execution speed) keeps it at full speed in the background.
void NoPowerThrottling(HANDLE process) {
  PROCESS_POWER_THROTTLING_STATE state{};
  state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
  state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
  state.StateMask = 0;
  SetProcessInformation(process, ProcessPowerThrottling, &state, sizeof(state));
}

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
  // From revision 2 on (revision 1 adds no line, so caches built before it stay valid).
  if (GBR_SHADER_CACHE_REVISION > 1) text += std::format("renderer_revision {}\n", GBR_SHADER_CACHE_REVISION);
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
  NoPowerThrottling(GetCurrentProcess());  // (the archive decoding threads below run in the launcher)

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
  const unsigned threads = std::clamp(std::thread::hardware_concurrency(), 1u, 32u);  // every core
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
                      CREATE_NO_WINDOW | CREATE_SUSPENDED | NORMAL_PRIORITY_CLASS, nullptr,
                      compiler.c_str(), &si, &pi)) {
    CloseHandle(read_pipe);
    CloseHandle(write_pipe);
    if (job) CloseHandle(job);
    Fail(std::format("cannot start {} (error {})", Narrow(compiler / "XenosRecomp.exe"), GetLastError()));
    return finish(false);
  }
  if (job) AssignProcessToJobObject(job, pi.hProcess);
  // Full speed also while the launcher is minimized: normal priority (was below normal) and no EcoQoS.
  NoPowerThrottling(pi.hProcess);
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
