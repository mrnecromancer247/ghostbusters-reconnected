// gbmp - title memory trace (included at the end of gbmp_trace.cpp), on with the environment variable
// GBMP_MEMTRACE=1. Looks for what makes a client's title memory grow in a match (~0.4 MiB a minute;
// it ran out of the 480 MiB budget after ~10 min, gbmp_frame.cpp gbmp-mem lines).
// The kernel calls the title gets memory with (NtAllocateVirtualMemory / NtFreeVirtualMemory,
// MmAllocatePhysicalMemoryEx / MmFreePhysicalMemory, ExAllocatePool / ExFreePool, XamAlloc / XamFree)
// are recorded with the guest call chain (lr, then the saved lr of each stack frame: [back chain - 8]).
// Every 30 s: the live bytes per call chain and their change since the previous report (the chains
// that changed), with the SDK's title page count to compare. Each call is logged too while
// GBMP_MEMTRACE=2.

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>

#include <array>
#include <map>
#include <tuple>
#include <unordered_map>

namespace gbmp::memtrace {
namespace {

using rex::u32;
using rex::u64;
using rex::u8;

int Level() {
  static const int level = [] {
    const char* v = std::getenv("GBMP_MEMTRACE");
    return v && v[0] >= '1' && v[0] <= '9' ? v[0] - '0' : 0;
  }();
  return level;
}

constexpr int kDepth = 8;
struct Chain {
  std::array<u32, kDepth> lr{};
  const char* kind = "";
  bool operator<(const Chain& o) const {
    if (kind != o.kind) return std::strcmp(kind, o.kind) < 0;
    return lr < o.lr;
  }
};

struct Block {
  u32 size;
  Chain chain;
};

std::mutex g_mutex;
std::map<std::pair<const char*, u32>, Block> g_blocks;  // (kind, address) -> block
std::map<Chain, int64_t> g_live, g_reported;               // chain -> live bytes
double g_last_report = 0;
u32 g_last_pages = 0;

double Now() {
  static LARGE_INTEGER f = [] {
    LARGE_INTEGER q;
    QueryPerformanceFrequency(&q);
    return q;
  }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return static_cast<double>(c.QuadPart) / static_cast<double>(f.QuadPart);
}

u32 TitlePages() {
  auto* state = rex::kernel::ThreadState::Get();
  auto* space = state ? state->GetAddressSpace() : nullptr;
  return space ? space->GetTitlePages() : 0;
}

Chain Walk(PPCContext& ctx, u8* base, const char* kind) {
  Chain c;
  c.kind = kind;
  c.lr[0] = static_cast<u32>(ctx.lr);
  u32 sp = ctx.r1.u32;
  for (int i = 1; i < kDepth; ++i) {
    const u32 back = gbmp::trace::Rd32(base, sp);
    if (back <= sp || back - sp > 0x100000) break;
    c.lr[i] = gbmp::trace::Rd32(base, back - 8);
    sp = back;
  }
  return c;
}

std::string Describe(const Chain& c) {
  std::string s = c.kind;
  for (u32 lr : c.lr) {
    if (!lr) break;
    s += std::format(" {:08X}", lr);
  }
  return s;
}

void Report(double now) {  // (g_mutex held)
  const u32 pages = TitlePages();
  std::vector<std::pair<int64_t, const Chain*>> changed;
  int64_t total = 0, delta_all = 0;
  for (auto& [chain, live] : g_live) {
    total += live;
    const int64_t d = live - g_reported[chain];
    if (d != 0) {
      changed.push_back({d, &chain});
      delta_all += d;
    }
  }
  std::sort(changed.begin(), changed.end(), [](auto& a, auto& b) { return std::abs(a.first) > std::abs(b.first); });
  REXLOG_INFO("gbmp-memtrace: report: traced live {:.1f} MiB ({:+.1f} KiB in {:.0f} s), title {:.1f} MiB ({:+.1f} KiB), "
              "{} chains changed",
              total / 1048576.0, delta_all / 1024.0, now - g_last_report, pages / 256.0,
              (static_cast<int64_t>(pages) - g_last_pages) * 4.0, changed.size());
  for (size_t i = 0; i < changed.size() && i < 12; ++i)
    REXLOG_INFO("gbmp-memtrace:   {:+.1f} KiB (live {:.1f} KiB) {}", changed[i].first / 1024.0,
                g_live[*changed[i].second] / 1024.0, Describe(*changed[i].second));
  g_reported = g_live;
  g_last_report = now;
  g_last_pages = pages;
}

void Note(PPCContext& ctx, u8* base, const char* kind, u32 address, int64_t size, const Chain* known) {
  std::lock_guard lock(g_mutex);
  const double now = Now();
  if (g_last_report == 0) {
    g_last_report = now;
    g_last_pages = TitlePages();
  }
  if (size > 0) {
    const Chain chain = Walk(ctx, base, kind);
    auto& b = g_blocks[{kind, address}];
    if (b.size) g_live[b.chain] -= b.size;  // (re-committed: counted again)
    b = {static_cast<u32>(size), chain};
    g_live[chain] += size;
    if (Level() >= 2)
      REXLOG_INFO("gbmp-memtrace: + {} at {:08X}: {}", size, address, Describe(chain));
  } else {
    auto it = g_blocks.find({kind, address});
    if (it != g_blocks.end()) {
      const u32 freed = size < 0 ? static_cast<u32>(std::min<int64_t>(-size, it->second.size)) : it->second.size;
      g_live[it->second.chain] -= freed;
      if (Level() >= 2)
        REXLOG_INFO("gbmp-memtrace: - {} at {:08X}: {}", freed, address, Describe(it->second.chain));
      if (freed >= it->second.size) g_blocks.erase(it);
      else it->second.size -= freed;
    }
  }
  (void)known;
  if (now - g_last_report >= 30.0) Report(now);
}

// ---- heap blocks (RtlAllocateHeap / RtlFreeHeap / RtlReAllocateHeap of the title's heaps) ----
// Live bytes per call chain; every 60 s the chains whose live bytes grew most since the first report
// (the baseline, taken once the match is running) and since the previous one.
std::mutex g_heap_mutex;
std::unordered_map<u32, Block> g_heap_blocks;
std::map<Chain, int64_t> g_heap_live, g_heap_prev, g_heap_base;
double g_heap_last = 0;
int g_heap_reports = 0;

void HeapReport(double now) {  // (g_heap_mutex held)
  ++g_heap_reports;
  if (g_heap_reports == 1) g_heap_base = g_heap_live;
  std::vector<std::tuple<int64_t, int64_t, const Chain*>> rows;  // since base, since previous
  int64_t total = 0, grown = 0;
  for (auto& [chain, live] : g_heap_live) {
    total += live;
    auto b = g_heap_base.find(chain);
    auto p = g_heap_prev.find(chain);
    const int64_t since_base = live - (b != g_heap_base.end() ? b->second : 0);
    const int64_t since_prev = live - (p != g_heap_prev.end() ? p->second : 0);
    grown += since_base;
    if (since_base != 0 || since_prev != 0) rows.push_back({since_base, since_prev, &chain});
  }
  std::sort(rows.begin(), rows.end(), [](auto& a, auto& b) { return std::get<0>(a) > std::get<0>(b); });
  REXLOG_INFO("gbmp-memtrace: heap report {}: live {:.1f} MiB in {} blocks, {:+.1f} KiB since the first report",
              g_heap_reports, total / 1048576.0, g_heap_blocks.size(), grown / 1024.0);
  for (size_t i = 0; i < rows.size() && i < 15; ++i) {
    auto& [b, p, c] = rows[i];
    if (b <= 0) break;
    REXLOG_INFO("gbmp-memtrace:   heap {:+.1f} KiB since first, {:+.1f} KiB since last (live {:.1f} KiB) {}",
                b / 1024.0, p / 1024.0, g_heap_live[*c] / 1024.0, Describe(*c));
  }
  g_heap_prev = g_heap_live;
  g_heap_last = now;
}

void HeapAlloc_(const Chain& chain, u32 address, u32 size) {
  std::lock_guard lock(g_heap_mutex);
  auto& b = g_heap_blocks[address];
  if (b.size) g_heap_live[b.chain] -= b.size;
  b = {size, chain};
  g_heap_live[chain] += size;
  const double now = Now();
  if (g_heap_last == 0) g_heap_last = now;
  if (now - g_heap_last >= 60.0) HeapReport(now);
}

void HeapFree_(u32 address) {
  std::lock_guard lock(g_heap_mutex);
  auto it = g_heap_blocks.find(address);
  if (it == g_heap_blocks.end()) return;
  g_heap_live[it->second.chain] -= it->second.size;
  g_heap_blocks.erase(it);
}

}  // namespace
}  // namespace gbmp::memtrace

// RtlAllocateHeap(heap, flags, size) -> address
REX_HOOK_RAW(sub_824C3928) {
  if (!gbmp::memtrace::Level()) return __imp__sub_824C3928(ctx, base);
  const rex::u32 size = ctx.r5.u32;
  const auto chain = gbmp::memtrace::Walk(ctx, base, "heap");  // (at entry: lr = the caller)
  __imp__sub_824C3928(ctx, base);
  if (ctx.r3.u32) gbmp::memtrace::HeapAlloc_(chain, ctx.r3.u32, size);
}

// RtlFreeHeap(heap, flags, address)
REX_HOOK_RAW(sub_824C4BD0) {
  const rex::u32 address = ctx.r5.u32;
  __imp__sub_824C4BD0(ctx, base);
  if (gbmp::memtrace::Level() && address) gbmp::memtrace::HeapFree_(address);
}

// RtlReAllocateHeap(heap, flags, address, size) -> address
REX_HOOK_RAW(sub_824C5190) {
  if (!gbmp::memtrace::Level()) return __imp__sub_824C5190(ctx, base);
  const rex::u32 address = ctx.r5.u32, size = ctx.r6.u32;
  const auto chain = gbmp::memtrace::Walk(ctx, base, "heap");
  __imp__sub_824C5190(ctx, base);
  if (ctx.r3.u32) {
    if (address) gbmp::memtrace::HeapFree_(address);
    gbmp::memtrace::HeapAlloc_(chain, ctx.r3.u32, size);
  }
}

// NtAllocateVirtualMemory(base_addr_ptr, region_size_ptr, alloc_type, protect, debug)
REX_HOOK_RAW(__imp__NtAllocateVirtualMemory) {
  GBMP_ORIGINAL(__imp__NtAllocateVirtualMemory);
  if (!gbmp::memtrace::Level()) return call_original();
  const u32 addr_ptr = ctx.r3.u32, size_ptr = ctx.r4.u32, type = ctx.r5.u32;
  call_original();
  if (ctx.r3.u32 == 0 && (type & 0x1000))  // MEM_COMMIT
    gbmp::memtrace::Note(ctx, base, "virt", Rd32(base, addr_ptr), Rd32(base, size_ptr), nullptr);
}

// NtFreeVirtualMemory(base_addr_ptr, region_size_ptr, free_type, debug)
REX_HOOK_RAW(__imp__NtFreeVirtualMemory) {
  GBMP_ORIGINAL(__imp__NtFreeVirtualMemory);
  if (!gbmp::memtrace::Level()) return call_original();
  const u32 addr_ptr = ctx.r3.u32, size_ptr = ctx.r4.u32, type = ctx.r5.u32;
  const u32 address = Rd32(base, addr_ptr), size = Rd32(base, size_ptr);
  call_original();
  if (ctx.r3.u32 == 0)  // release: all of it; decommit: the size given
    gbmp::memtrace::Note(ctx, base, "virt", address, (type & 0x8000) || !size ? 0 : -int64_t{size}, nullptr);
}

// MmAllocatePhysicalMemoryEx(flags, size, protect, min, max, alignment) -> address
REX_HOOK_RAW(__imp__MmAllocatePhysicalMemoryEx) {
  GBMP_ORIGINAL(__imp__MmAllocatePhysicalMemoryEx);
  if (!gbmp::memtrace::Level()) return call_original();
  const u32 size = ctx.r4.u32;
  call_original();
  if (ctx.r3.u32) gbmp::memtrace::Note(ctx, base, "phys", ctx.r3.u32, size, nullptr);
}

// MmFreePhysicalMemory(type, address)
REX_HOOK_RAW(__imp__MmFreePhysicalMemory) {
  GBMP_ORIGINAL(__imp__MmFreePhysicalMemory);
  if (!gbmp::memtrace::Level()) return call_original();
  const u32 address = ctx.r4.u32;
  call_original();
  gbmp::memtrace::Note(ctx, base, "phys", address, 0, nullptr);
}

// ExAllocatePool(size) -> address
REX_HOOK_RAW(__imp__ExAllocatePool) {
  GBMP_ORIGINAL(__imp__ExAllocatePool);
  if (!gbmp::memtrace::Level()) return call_original();
  const u32 size = ctx.r3.u32;
  call_original();
  if (ctx.r3.u32) gbmp::memtrace::Note(ctx, base, "pool", ctx.r3.u32, size, nullptr);
}

// ExFreePool(address)
REX_HOOK_RAW(__imp__ExFreePool) {
  GBMP_ORIGINAL(__imp__ExFreePool);
  if (!gbmp::memtrace::Level()) return call_original();
  const u32 address = ctx.r3.u32;
  call_original();
  gbmp::memtrace::Note(ctx, base, "pool", address, 0, nullptr);
}

// XamAlloc(flags, size, out_ptr) -> status
REX_HOOK_RAW(__imp__XamAlloc) {
  GBMP_ORIGINAL(__imp__XamAlloc);
  if (!gbmp::memtrace::Level()) return call_original();
  const u32 size = ctx.r4.u32, out = ctx.r5.u32;
  call_original();
  if (ctx.r3.u32 == 0 && out) gbmp::memtrace::Note(ctx, base, "xam", Rd32(base, out), size, nullptr);
}

// XamFree(address)
REX_HOOK_RAW(__imp__XamFree) {
  GBMP_ORIGINAL(__imp__XamFree);
  if (!gbmp::memtrace::Level()) return call_original();
  const u32 address = ctx.r3.u32;
  call_original();
  gbmp::memtrace::Note(ctx, base, "xam", address, 0, nullptr);
}
