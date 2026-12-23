// gbmp - FPS stage 2: rendering decoupled from the 30 Hz simulation.
//
// The match runs CGame::loop (sub_823AA9D8). One iteration: processKeys, CGameMP::simulate (vtable
// +140), create display list (sub_823A6280), streaming, scorch textures, render + post + 2D + HUD +
// engine Flip (sub_823A63B8 -> sub_826E4598 -> sub_826F17E0), end of frame (sub_82609F60: input,
// frame counters), dynamic render packet reset, ... and last CGame::computeTime (vtable +180,
// sub_823A10D8), which measures dt for the next iteration. The rate came only from the engine Flip:
// it waits until two vblanks passed since the previous flip (vblank counter [0x845DDE9C], skipped
// when the byte [0x845DDDA0] is set). The SDK raises vblanks every 1 ms with gpu.vsync=false, so the
// whole game, simulation included, ran uncapped.
//
// With gbmp.decouple:
//  - CGame::computeTime called from CGame::loop (lr = 0x823AAE70) is the simulation clock: it waits
//    for the next tick of a fixed 2186/65536 s clock (29.98 Hz), drawing render-only frames until
//    then at gbmp.render_fps, and runs the original with the engine's own fixed-step flag
//    (CGameBase +0x1D90B) set for the call: dt = 2186 / 65536 s every tick, whatever the real time.
//    The flag's own value is put back, so the game's use of it is untouched.
//  - A render-only frame calls only the drawing part of the loop iteration - create display list
//    (sub_823A6280), render (sub_823A63B8) and the end-of-frame Flip callback - with the
//    iteration's game object. COverlay_process (sub_8240C4D0, HUD timers by dt) is skipped in it. No input,
//    simulation, streaming, scorch processing, end-of-frame counters or render packet reset. The
//    engine RNG ([0x838E3BBC]) is put back after it.
//  - The engine Flip never waits for vblanks: the skip byte is set for the call. Flips of the match
//    loop are paced by the clock above; every other flip (menus, loading) waits for the next step of
//    a 29.98 Hz host clock, as the two vblanks did. Vsync stays the SDK presenter's (gpu.vsync).
//
// gbmp.decouple_check = N logs N memory comparisons around two render-only frames: guest memory is
// copied, a background sample is taken with the main thread idle, two render-only frames are drawn
// and words that changed in both frames (not in the background sample) are listed: state the drawing
// keeps changing. gbmp.frame_log prints pacing statistics once per second.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_achievements.h"
#include "gbmp_dlc.h"
#include "gbmp_frame.h"
#include "gbmp_settings.h"
#include "nr/nr.h"

#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <bitset>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gbmp::frame {

using rex::u32;
using rex::u64;
using rex::u8;

// ---- guest addresses (ghost_360_MP v2, see reports/fps.md) ----
constexpr u32 kLoopComputeTimeReturn = 0x823AAE70;  // lr of the vtable +180 call in CGame::loop
constexpr u32 kFixedStepFlagOffset = 0x1D90B;       // CGameBase byte: dt = 2186 when set
constexpr u32 kFlipSkipVblankWait = 0x845DDDA0;     // engine Flip: skip the two-vblank wait
constexpr u32 kEngineRngState = 0x838E3BBC;         // LCG state used by game code
constexpr double kTickSeconds = 2186.0 / 65536.0;   // the engine's fixed step (29.98 Hz)
constexpr int kMaxTicksBehind = 4;                   // further behind: restart the clock
std::atomic<bool> g_native_hz_loop{false};          // gbmp.native_hz: in the match loop

u32 Rd32(const u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}
void Wr32(u8* base, u32 a, u32 v) {
  v = _byteswap_ulong(v);
  std::memcpy(base + a, &v, 4);
}

// ---- host clock ----
double Now() {
  static const double inv = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return 1.0 / static_cast<double>(f.QuadPart);
  }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return static_cast<double>(c.QuadPart) * inv;
}

void WaitUntil(double t) {
  thread_local HANDLE timer =
      CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  for (;;) {
    const double rem = t - Now();
    if (rem <= 0) return;
    if (rem > 0.0015 && timer) {
      LARGE_INTEGER due;
      due.QuadPart = -static_cast<LONGLONG>((rem - 0.001) * 1e7);
      SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
      WaitForSingleObject(timer, INFINITE);
    } else if (rem > 0.0002) {
      Sleep(0);
    } else {
      YieldProcessor();
    }
  }
}

// ---- state (guest main thread only, except the atomics) ----
thread_local bool t_render_only = false;  // inside a render-only frame
thread_local bool t_loop_mode = false;    // flips belong to the decoupled match loop
u64 g_tick_count = 0;                     // simulation ticks of the decoupled loop so far

struct Pacer {
  bool started = false;
  double next_tick = 0;      // when the coming simulation tick is due
  double last_tick = 0;      // when the last tick started
  double pass_avg = 0.004;   // render-only frame duration estimate
  double other_flip_target = 0;  // 29.98 Hz clock for flips outside the match loop
};
Pacer g_pacer;

struct Stats {
  double window_start = 0;
  u64 flips = 0, render_only = 0, ticks = 0, restarts = 0;
  double last_flip = 0, frame_sum = 0, frame_max = 0, pass_sum = 0, tick_late_max = 0;
  u64 frames = 0;
};
Stats g_stats;
std::atomic<u64> g_out_packets{0}, g_out_packets_render_only{0};
int g_checks_left = -1;
double g_next_check = 0;

bool InRenderOnlyPass() {
  return t_render_only;
}
void NoteOutboundPacket() {
  g_out_packets.fetch_add(1, std::memory_order_relaxed);
  if (t_render_only) g_out_packets_render_only.fetch_add(1, std::memory_order_relaxed);
}
double Alpha() {
  if (!t_loop_mode || !g_pacer.started) return 1.0;
  return std::clamp((Now() - g_pacer.last_tick) / kTickSeconds, 0.0, 1.0);
}
u64 TickCount() {
  return g_tick_count;
}
bool InMatchLoop() {
  return t_loop_mode;
}
std::atomic<bool> g_in_game_loop{false};  // inside CGame::loop (the match), any thread reads it
bool InGameLoop() {
  return g_in_game_loop.load(std::memory_order_relaxed);
}

bool Decouple() {
  static const bool on = Settings().decouple.Get();
  return on;
}

// ---- render-only frame ----
constexpr u32 kFrameEndFlipEnabled = 0x84476760;  // non-zero: end of frame calls the callback below
constexpr u32 kFrameEndFlipCallback = 0x8449E084;  // = engine Flip sub_826F17E0 in a match
constexpr u32 kEngineFlip = 0x826F17E0;

// The drawing part of one loop iteration. The present happens at the end of the iteration
// (sub_82609F60, which also polls input and counts frames): only its Flip callback is called here.
void DrawFrame(PPCContext& ctx, u8* base, u32 game) {
  ctx.r3.u64 = game;
  sub_823A6280(ctx, base);  // create display list
  ctx.r3.u64 = game;
  sub_823A63B8(ctx, base);  // render display list, post FX, 2D, HUD
  if (Rd32(base, kFrameEndFlipEnabled) != 0 && Rd32(base, kFrameEndFlipCallback) == kEngineFlip) {
    sub_826F17E0(ctx, base);  // engine Flip (present)
  }
}

void RenderOnlyPass(PPCContext& ctx, u8* base, u32 game) {
  const PPCContext saved = ctx;
  const u32 rng = Rd32(base, kEngineRngState);
  const double t0 = Now();
  t_render_only = true;
  DrawFrame(ctx, base, game);
  t_render_only = false;
  Wr32(base, kEngineRngState, rng);
  ctx = saved;
  const double dt = Now() - t0;
  // Decides whether another frame still fits before the tick (a frame that does not fit would delay
  // the tick). A slow outlier cannot lock frames out: the estimate decays while none fits (Pace).
  g_pacer.pass_avg = g_pacer.pass_avg * 0.75 + dt * 0.25;
  ++g_stats.render_only;
  g_stats.pass_sum += dt;
}

// ---- memory comparison (gbmp.decouple_check) ----
struct Snapshot {
  struct Region {
    u32 addr;
    std::vector<u8> data;
  };
  std::vector<Region> regions;
  size_t bytes = 0;
};

Snapshot TakeSnapshot(u8* base) {
  Snapshot s;
  u64 a = 0x10000;
  while (a < 0xC0000000ull) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(base + a, &mbi, sizeof(mbi))) break;
    const u64 start = static_cast<u64>(static_cast<u8*>(mbi.BaseAddress) - base);
    const u64 end = std::min<u64>(start + mbi.RegionSize, 0xC0000000ull);
    const bool readable = mbi.State == MEM_COMMIT &&
                          !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && mbi.Protect != 0;
    if (readable && end > a) {
      Snapshot::Region r;
      r.addr = static_cast<u32>(a);
      r.data.assign(base + a, base + end);
      s.bytes += r.data.size();
      s.regions.push_back(std::move(r));
    }
    a = end > a ? end : a + 0x1000;
  }
  return s;
}

using PageMask = std::bitset<1024>;  // one bit per word of a 4 KB page

// Words that differ between the snapshot and live memory, per page.
std::unordered_map<u32, PageMask> Diff(const Snapshot& s, const u8* base) {
  std::unordered_map<u32, PageMask> out;
  for (const auto& r : s.regions) {
    for (size_t off = 0; off + 4096 <= r.data.size(); off += 4096) {
      const u8* old = r.data.data() + off;
      const u8* cur = base + r.addr + off;
      if (std::memcmp(old, cur, 4096) == 0) continue;
      PageMask m;
      for (u32 w = 0; w < 1024; ++w)
        if (std::memcmp(old + 4 * w, cur + 4 * w, 4) != 0) m.set(w);
      out.emplace(static_cast<u32>(r.addr + off), m);
    }
  }
  return out;
}

const char* Bucket(u32 a) {
  if (a >= 0x82000000 && a < 0x82C00000) return "image";
  if (a >= 0x82C00000 && a < 0x90000000) return "image-bss/data";
  if (a >= 0xA0000000) return "physical";
  if (a >= 0x40000000 && a < 0x80000000) return "virtual-heap";
  return "other";
}

void MemoryCheck(PPCContext& ctx, u8* base, u32 game) {
  const double t0 = Now();
  Snapshot s0 = TakeSnapshot(base);
  // Background: what other threads change while the main thread draws nothing.
  WaitUntil(Now() + std::max(0.004, g_pacer.pass_avg) * 2);
  auto background = Diff(s0, base);
  for (auto& [page, mask] : background) {  // refresh those pages so s0 is current
    (void)mask;
    for (auto& r : s0.regions)
      if (page >= r.addr && page + 4096 <= r.addr + r.data.size())
        std::memcpy(r.data.data() + (page - r.addr), base + page, 4096);
  }
  const u32 rng0 = Rd32(base, kEngineRngState);
  // Frame 1 (RNG restore off for this comparison: it must show whether drawing uses it).
  const PPCContext saved = ctx;
  t_render_only = true;
  DrawFrame(ctx, base, game);
  ctx = saved;
  const u32 rng1 = Rd32(base, kEngineRngState);
  auto d1 = Diff(s0, base);
  // Copy of the changed pages after frame 1.
  std::unordered_map<u32, std::vector<u8>> s1;
  for (auto& [page, mask] : d1) s1[page].assign(base + page, base + page + 4096);
  DrawFrame(ctx, base, game);
  ctx = saved;
  t_render_only = false;
  const u32 rng2 = Rd32(base, kEngineRngState);
  auto d2 = Diff(s0, base);
  Wr32(base, kEngineRngState, rng0);

  // Changing in both frames: s0 != s1 && s1 != s2, or s0 == s1 && s2 != s1 (changed by frame 2 only).
  struct Run {
    u32 addr, words;
    u32 v0, v1, v2;
  };
  std::vector<Run> runs;
  std::map<std::string, std::pair<u64, u64>> per_bucket;  // changing words, idempotent words
  std::vector<u32> pages;
  for (auto& [page, mask] : d2) pages.push_back(page);
  for (auto& [page, mask] : d1)
    if (!d2.count(page)) pages.push_back(page);
  std::sort(pages.begin(), pages.end());
  pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
  auto old_word = [&](u32 a) -> u32 {
    for (auto& r : s0.regions)
      if (a >= r.addr && a + 4 <= r.addr + r.data.size()) {
        u32 v;
        std::memcpy(&v, r.data.data() + (a - r.addr), 4);
        return _byteswap_ulong(v);
      }
    return 0;
  };
  for (u32 page : pages) {
    const PageMask bg = background.count(page) ? background[page] : PageMask{};
    const PageMask m1 = d1.count(page) ? d1[page] : PageMask{};
    const auto it1 = s1.find(page);
    for (u32 w = 0; w < 1024; ++w) {
      if (bg.test(w)) continue;
      const u32 a = page + 4 * w;
      const u32 v2 = Rd32(base, a);
      const u32 v0 = old_word(a);
      const u32 v1 = it1 != s1.end() ? _byteswap_ulong(*reinterpret_cast<const u32*>(it1->second.data() + 4 * w))
                                     : v0;
      const bool changing = (m1.test(w) && v1 != v2) || (!m1.test(w) && v2 != v1);
      if (!m1.test(w) && !changing) continue;
      auto& pb = per_bucket[Bucket(a)];
      if (!changing) {
        ++pb.second;
        continue;
      }
      ++pb.first;
      if (!runs.empty() && a - (runs.back().addr + 4 * runs.back().words) <= 12) {
        runs.back().words = (a - runs.back().addr) / 4 + 1;
      } else {
        runs.push_back({a, 1, v0, v1, v2});
      }
    }
  }
  REXLOG_INFO("gbmp-frame-check: snapshot {} MB in {} regions, background pages {}, {:.0f} ms; "
              "RNG {:08X} -> {:08X} -> {:08X}",
              s0.bytes >> 20, s0.regions.size(), background.size(), (Now() - t0) * 1000, rng0, rng1, rng2);
  for (auto& [b, c] : per_bucket)
    REXLOG_INFO("gbmp-frame-check: {:<15} changing words {}, rewritten unchanged {}", b, c.first, c.second);
  int shown = 0;
  for (const Run& r : runs) {
    if (std::strcmp(Bucket(r.addr), "physical") == 0 && shown > 200) continue;
    REXLOG_INFO("gbmp-frame-check: changing {:08X} +{:<5} {:<15} {:08X} -> {:08X} -> {:08X}", r.addr,
                r.words * 4, Bucket(r.addr), r.v0, r.v1, r.v2);
    if (++shown >= 400) break;
  }
  REXLOG_INFO("gbmp-frame-check: {} changing runs ({} shown)", runs.size(), shown);
}

// ---- main thread frame state, readable from other threads (start trace) ----
std::atomic<int> g_flip_kind{0};  // 0 none yet, 1 menu/other flip, 2 match tick frame, 3 render-only, 4 native
std::atomic<double> g_flip_time{0};
std::atomic<bool> g_main_loop_mode{false};

// Title memory (runtime.title_memory_mb: 0 = no cap in gbmp, main.cpp): a client once ran out of the
// old 480 MiB budget and crashed in the Net-Z allocator sub_824C8A80 on a null malloc. Read once every
// 5 s (at a flip; the flip time NoteFlipKind already took): the current use and the highest seen.
void LogTitleMemory(double now) {
  static double next = 0;
  static u32 all_peak = 0;
  if (now < next) return;
  next = now + 5.0;
  auto* state = rex::kernel::ThreadState::Get();  // (a guest thread: the flip)
  auto* space = state ? state->GetAddressSpace() : nullptr;
  if (!space) return;
  const u32 pages = space->GetTitlePages();
  all_peak = std::max(all_peak, pages);
  REXLOG_INFO("gbmp-mem: title memory {:.1f} MiB, highest {:.1f}, budget {:.0f} MiB (0 = no cap)", pages / 256.0,
              all_peak / 256.0, space->GetBudgetPages() / 256.0);
}

void NoteFlipKind(int kind) {
  g_flip_kind.store(kind, std::memory_order_relaxed);
  g_flip_time.store(Now(), std::memory_order_relaxed);
  g_main_loop_mode.store(t_loop_mode, std::memory_order_relaxed);
}

std::string DescribeMainFrame() {
  static const char* kinds[] = {"no flip yet", "menu/other flip (29.98 Hz host clock)", "match loop: tick frame",
                                "match loop: render-only frame", "title's own pacing (decouple off)"};
  const int k = g_flip_kind.load(std::memory_order_relaxed);
  const double t = g_flip_time.load(std::memory_order_relaxed);
  return std::format("last flip: {}, {:.0f} ms ago; match loop {}", kinds[k < 0 || k > 4 ? 0 : k],
                     t > 0 ? (Now() - t) * 1000 : -1.0, g_main_loop_mode.load() ? "yes" : "no");
}

// ---- statistics ----
void NoteFlip() {
  const double now = Now();
  Stats& s = g_stats;
  if (s.window_start == 0) s.window_start = now;
  ++s.flips;
  if (s.last_flip != 0) {
    const double ft = now - s.last_flip;
    s.frame_sum += ft;
    s.frame_max = std::max(s.frame_max, ft);
    ++s.frames;
  }
  s.last_flip = now;
  const double el = now - s.window_start;
  if (el < 1.0) return;
  if (Settings().frame_log.Get()) {
    REXLOG_INFO("gbmp-frame: draw {:.1f} fps ({} render-only), sim {:.2f} ticks/s, frame ms avg {:.2f} max {:.2f}, "
                "render-only ms avg {:.2f}, tick late max {:.2f} ms, clock restarts {}, packets out {} "
                "(from render-only frames {}), render_fps {}",
                s.flips / el, s.render_only, s.ticks / el, s.frames ? s.frame_sum / s.frames * 1000 : 0,
                s.frame_max * 1000, s.render_only ? s.pass_sum / s.render_only * 1000 : 0,
                s.tick_late_max * 1000, s.restarts, g_out_packets.exchange(0),
                g_out_packets_render_only.load(), Settings().render_fps.Get());
  }
  const u64 restarts = s.restarts;
  s = Stats{};
  s.window_start = now;
  s.last_flip = now;
  s.restarts = restarts;
}

// ---- the simulation clock: render-only frames until the next tick is due ----
// ---- vsync: the guest vblank counter ticks at the title's refresh (60 Hz) with gpu.vsync and every
// 1 ms without. With vsync a frame's present waits for a vblank, so frames are locked to vblanks:
// a tick every second vblank (the console's rate), one render-only frame on the vblank between. ----
constexpr u32 kVblankCounter = 0x845DDE9C;

bool VsyncMode(const u8* base) {
  static int mode = -1;  // -1 measuring, 0 off, 1 on
  static double t0 = 0;
  static u32 c0 = 0;
  if (mode >= 0) return mode == 1;
  const double now = Now();
  const u32 c = Rd32(base, kVblankCounter);
  if (t0 == 0) {
    t0 = now;
    c0 = c;
    return false;
  }
  if (now - t0 < 0.5) return false;
  const double rate = (c - c0) / (now - t0);
  mode = rate < 200 ? 1 : 0;
  REXLOG_INFO("gbmp-frame: guest vblanks {:.0f}/s: {}", rate,
              mode ? "vsync - frames locked to vblanks (tick every 2nd, a render-only frame between)"
                   : "no vsync - frames paced by the host clock");
  return mode == 1;
}

void WaitVblank(const u8* base, u32 target) {
  for (int i = 0; i < 200 && static_cast<int32_t>(Rd32(base, kVblankCounter) - target) < 0; ++i)
    WaitUntil(Now() + 0.0005);
}

void PaceVsync(PPCContext& ctx, u8* base, u32 game) {
  Pacer& p = g_pacer;
  static u32 tick_vbl = 0;
  u32 c = Rd32(base, kVblankCounter);
  if (!p.started || static_cast<int32_t>(c - tick_vbl) > 2 * kMaxTicksBehind) {
    if (p.started) ++g_stats.restarts;
    p.started = true;
    tick_vbl = c;
  }
  // The vblank between two ticks: one render-only frame, if it is not already past.
  if (static_cast<int32_t>(c - (tick_vbl + 1)) <= 0) {
    WaitVblank(base, tick_vbl + 1);
    RenderOnlyPass(ctx, base, game);
  }
  WaitVblank(base, tick_vbl + 2);
  c = Rd32(base, kVblankCounter);
  tick_vbl = static_cast<int32_t>(c - (tick_vbl + 2)) > 2 ? c : tick_vbl + 2;
  const double now = Now();
  p.last_tick = now;
  p.next_tick = now + kTickSeconds;
  ++g_stats.ticks;
  ++g_tick_count;
}

void Pace(PPCContext& ctx, u8* base, u32 game) {
  if (VsyncMode(base)) {
    PaceVsync(ctx, base, game);
    return;
  }
  Pacer& p = g_pacer;
  double now = Now();
  if (!p.started) {
    p.started = true;
    p.next_tick = now;
    p.last_tick = now;
  }
  p.next_tick += kTickSeconds;
  if (now > p.next_tick + kMaxTicksBehind * kTickSeconds) {
    p.next_tick = now;  // far behind (loading, a hitch): start over instead of catching up
    ++g_stats.restarts;
  }
  const int fps = Settings().render_fps.Get();
  const double interval = fps > 0 ? 1.0 / fps : 0.0;
  if (fps > 0 && interval >= kTickSeconds * 0.98) {
    // Not faster than the simulation: one frame per tick, as without decoupling.
    WaitUntil(p.next_tick);
    now = Now();
    g_stats.tick_late_max = std::max(g_stats.tick_late_max, now - p.next_tick);
    p.last_tick = now;
    ++g_stats.ticks;
    ++g_tick_count;
    return;
  }
  int k = 1;
  for (;;) {
    now = Now();
    if (now >= p.next_tick) break;
    double slot = p.last_tick + k * interval;
    while (slot < now - interval * 0.5 && interval > 0) slot = p.last_tick + (++k) * interval;
    if (interval <= 0 || slot < now) slot = now;
    // A frame that would end after the tick is due is not started.
    if (slot + p.pass_avg > p.next_tick) {
      p.pass_avg *= 0.95;  // decays while no frame fits, so a stale estimate cannot lock frames out
      WaitUntil(p.next_tick);
      break;
    }
    WaitUntil(slot);
    ++k;
    if (g_checks_left > 0 && slot >= g_next_check) {
      --g_checks_left;
      g_next_check = Now() + 5.0;
      MemoryCheck(ctx, base, game);
      continue;
    }
    RenderOnlyPass(ctx, base, game);
  }
  now = Now();
  g_stats.tick_late_max = std::max(g_stats.tick_late_max, now - p.next_tick);
  p.last_tick = now;
  ++g_stats.ticks;
  ++g_tick_count;
}

}  // namespace gbmp::frame

using namespace gbmp::frame;

// CGame::loop: flips after it returns are no longer the match loop's.
REX_HOOK_RAW(sub_823AA9D8) {
  if (gbmp::Settings().start_trace.Get()) REXLOG_INFO("gbmp-start: CGame::loop enter; {}", DescribeMainFrame());
  g_in_game_loop.store(true, std::memory_order_relaxed);
  __imp__sub_823AA9D8(ctx, base);
  g_in_game_loop.store(false, std::memory_order_relaxed);
  if (gbmp::Settings().start_trace.Get()) REXLOG_INFO("gbmp-start: CGame::loop exit; {}", DescribeMainFrame());
  t_loop_mode = false;
  g_pacer.started = false;
  g_native_hz_loop = false;
}

// CGame::computeTime (vtable +180): the simulation clock and the engine's fixed step.
// gbmp.native_hz (experiment, without decouple): the engine's own frame rate lock, as the PC version's
// "Lock to 30Hz / 60Hz" menu item sets it: CGame+0x26520 (float, Hz) is passed to computeFrameTime
// (sub_826343E8), which waits for 1/Hz and gives the simulation the real elapsed time as dt; the flag
// CGame+0x26524 enables that call. The engine Flip's two-vblank wait is skipped in the match loop.
constexpr u32 kGameHzOffset = 0x26520;
constexpr u32 kGameHzEnableOffset = 0x26524;
// The physics object ([0x82AC650C]) steps once per frame by 1 / its rate (float at +2432, set by
// sub_8269CF70; read by the physics job sub_8269FD78), whatever the game's dt. startProcessing
// (sub_826A0340) queues two such jobs a frame: 2 x 1/60 = the console's 1/30 per frame. At native_hz
// the rate is 2 x native_hz so the two steps cover one frame.
constexpr u32 kPhysicsPtr = 0x82AC650C;
constexpr u32 kPhysicsHzOffset = 2432;
// gbmp.measure: once a second in the match loop, the game clock ([0x844777E4], += dt) against the
// host clock, and the speed of the camera (view [0x83785B3C] +4, horizontal x/z) in units a second.
constexpr u32 kGameTime = 0x844777E4;
constexpr u32 kViewPtr = 0x83785B3C;
float RdF32(const u8* base, u32 a) {
  const u32 v = Rd32(base, a);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
std::atomic<double> g_physics_time{0.0};
std::atomic<u32> g_physics_steps{0};
void Measure(const u8* base) {
  if (!gbmp::Settings().measure.Get()) return;
  static double t0 = 0, dist = 0, peak = 0;
  static float g0 = 0, px = 0, pz = 0;
  static double last = 0;
  static int frames = 0;
  static bool have_pos = false;
  const double now = Now();
  const float g = RdF32(base, kGameTime);
  const u32 view = Rd32(base, kViewPtr);
  if (view) {
    const float x = RdF32(base, view + 4), z = RdF32(base, view + 12);
    if (have_pos) {
      const double d = std::sqrt(double(x - px) * (x - px) + double(z - pz) * (z - pz));
      if (d < 50.0) {
        dist += d;
        if (now > last) peak = std::max(peak, d / (now - last));
      }
    }
    px = x;
    pz = z;
    have_pos = true;
  }
  last = now;
  frames++;
  if (t0 == 0) {
    t0 = now;
    g0 = g;
    return;
  }
  if (now - t0 >= 1.0) {
    REXLOG_INFO("gbmp-measure: {:.3f} s: game clock +{:.3f} s ({:.4f} x real), {} frames, camera moved {:.2f} "
                "units ({:.2f} units/s, peak {:.2f}), physics {:.3f} x real, {} steps",
                now - t0, g - g0, (g - g0) / (now - t0), frames, dist, dist / (now - t0), peak,
                g_physics_time.exchange(0.0) / (now - t0), g_physics_steps.exchange(0));
    t0 = now;
    g0 = g;
    dist = peak = 0;
    frames = 0;
  }
}

// gbmp.native_hz_vblank: at native_hz 30 or less, with the native renderer, each frame's picture is
// presented twice (FIFO: two refreshes each, the game held to the monitor's pace). The engine's own wait
// (1 / Hz on a timer) drifted against the monitor: frames were shown 1 or 3 refreshes instead of 2 now and
// then (even 30 fps on the counter, uneven on screen; a wait for the monitor's refresh by the display
// clock did not help: 66% even against 70%). The engine's wait is shortened (1.25 x the rate) so the
// presents decide; the physics rate stays 2 x native_hz and dt is the real time, so the game's speed and
// the network don't change.
bool VblankLock(int native_hz) {
  const bool on = native_hz > 0 && native_hz <= 30 && gbmp::Settings().native_hz_vblank.Get();
  return gbmp::nr::PresentTwice(on) && on;
}

// Test aid GBMP_PACE_TEST="<Hz>:<seconds>,...": in a match the engine's frame wait uses these rates in turn (a
// single one: always), to bring about, on a display at exactly 60 Hz, the drift a 59.97 or 60.03 Hz display has
// against the wait (reports/match_2026-12-20.md). The physics rate stays 2 x native_hz. 0 = the usual rate.
float PaceTestHz() {
  struct Step {
    float hz;
    double seconds;
  };
  static const std::vector<Step> steps = [] {
    std::vector<Step> out;
    const char* v = std::getenv("GBMP_PACE_TEST");
    while (v && *v) {
      char* end = nullptr;
      Step step{std::strtof(v, &end), 100.0};
      if (end == v) break;
      if (*end == ':') step.seconds = std::strtod(end + 1, &end);
      if (step.hz >= 35.0f && step.hz <= 70.0f && step.seconds >= 1.0) out.push_back(step);
      v = *end == ',' ? end + 1 : "";
    }
    return out;
  }();
  if (steps.empty()) return 0.0f;
  static size_t at = 0;
  static double left = steps[0].seconds, last = 0;
  static bool logged = false;
  const double now = Now();
  if (last > 0 && now - last < 1.0) left -= now - last;  // (time in the match loop only)
  last = now;
  if (left <= 0) {
    at = (at + 1) % steps.size();
    left = steps[at].seconds;
    logged = logged && steps.size() == 1;
  }
  if (!logged) {
    logged = true;
    REXLOG_INFO("gbmp-pace: step {} of {}: frame wait {:.3f} Hz for {:.0f} s", at + 1, steps.size(), steps[at].hz,
                steps[at].seconds);
  }
  return steps[at].hz;
}

// gbmp.physics_real_time: the two physics steps of a frame (1 / rate each) were always 1 / native_hz together,
// so at 45 fps physics ran at 75% of real time (the console did the same below 30 fps). With it the rate is
// 2 / dt, no lower than the console's 60 (30 fps). The code that turns a movement into a velocity reads the
// same field (sub_8269D770, sub_8269D778). Test aid GBMP_PHYS_AB=<seconds>: on and off in turn.
bool PhysicsRealTime(int native_hz) {
  static const double ab = [] {
    const char* v = std::getenv("GBMP_PHYS_AB");
    return v ? std::strtod(v, nullptr) : 0.0;
  }();
  bool on = native_hz > 30 && gbmp::Settings().physics_real_time.Get();
  if (on && ab >= 1.0) on = static_cast<u64>(Now() / ab) % 2 == 0;
  static int logged = -1;
  if (logged != on) {
    logged = on;
    REXLOG_INFO("gbmp-frame: physics steps {}", on ? "by the frame's real time" : "fixed");
  }
  return on;
}

// gbmp.measure: the physics clock: 1 / rate of every step job (sub_8269FD78(physics, job)), on a worker.
REX_HOOK_RAW(sub_8269FD78) {
  if (gbmp::Settings().measure.Get()) {
    const float rate = RdF32(base, ctx.r3.u32 + kPhysicsHzOffset);
    if (rate > 0.0f) {
      g_physics_time.fetch_add(1.0 / rate);
      g_physics_steps.fetch_add(1);
    }
  }
  __imp__sub_8269FD78(ctx, base);
}

REX_HOOK_RAW(sub_823A10D8) {
  if (static_cast<u32>(ctx.lr) == kLoopComputeTimeReturn) Measure(base);
  const int native_hz = gbmp::Settings().native_hz.Get();
  if (!Decouple() && native_hz > 0 && static_cast<u32>(ctx.lr) == kLoopComputeTimeReturn) {
    const u32 game = ctx.r3.u32;
    static bool logged = false;
    if (!logged) {
      logged = true;
      u32 hzbits = Rd32(base, game + kGameHzOffset);
      float hz;
      std::memcpy(&hz, &hzbits, 4);
      REXLOG_INFO("gbmp-frame: native_hz: game {:08X} hz {} enable {} fixed {} -> {}", game, hz,
                  base[game + kGameHzEnableOffset], base[game + kFixedStepFlagOffset], native_hz);
    }
    const float hz = static_cast<float>(native_hz);
    // (presented twice: the engine waits a little less, the presents decide)
    const float test_hz = PaceTestHz();
    const float wait_hz = VblankLock(native_hz) ? hz * 1.25f : test_hz > 0 ? test_hz : hz;
    u32 bits;
    std::memcpy(&bits, &wait_hz, 4);
    Wr32(base, game + kGameHzOffset, bits);
    const float phys_hz = 2.0f * hz;
    std::memcpy(&bits, &phys_hz, 4);
    // (gbmp.physics_real_time sets it after the call, from the frame's dt)
    if (const u32 phys = PhysicsRealTime(native_hz) ? 0 : Rd32(base, kPhysicsPtr)) {
      const u32 old = Rd32(base, phys + kPhysicsHzOffset);
      if (old != bits) {
        float f;
        std::memcpy(&f, &old, 4);
        REXLOG_INFO("gbmp-frame: native_hz: physics {:08X} rate {} -> {}", phys, f, phys_hz);
        Wr32(base, phys + kPhysicsHzOffset, bits);
      }
    }
    base[game + kGameHzEnableOffset] = 1;
    g_native_hz_loop = true;
    __imp__sub_823A10D8(ctx, base);
    {  // the dt the simulation gets (CGame+416, also passed to particles and effects), once a second
      static double next = 0, sum = 0, mx = 0;
      static int n = 0;
      const u32 dbits = Rd32(base, game + 416);
      float dt;
      std::memcpy(&dt, &dbits, 4);
      if (PhysicsRealTime(native_hz) && dt > 0.0f) {
        if (const u32 phys = Rd32(base, kPhysicsPtr)) {
          const float rate = std::clamp(2.0f / dt, 60.0f, std::max(60.0f, 2.0f * native_hz));
          u32 rate_bits;
          std::memcpy(&rate_bits, &rate, 4);
          Wr32(base, phys + kPhysicsHzOffset, rate_bits);
        }
      }
      sum += dt;
      mx = std::max(mx, static_cast<double>(dt));
      n++;
      const double now = Now();
      if (now >= next) {
        if (next > 0)
          REXLOG_INFO("gbmp-frame: native_hz: dt avg {:.5f} max {:.5f} over {} frames", sum / n, mx, n);
        next = now + 1.0;
        sum = mx = 0;
        n = 0;
      }
    }
    return;
  }
  if (!Decouple() || static_cast<u32>(ctx.lr) != kLoopComputeTimeReturn) {
    t_loop_mode = false;
    __imp__sub_823A10D8(ctx, base);
    return;
  }
  if (g_checks_left < 0) {
    g_checks_left = gbmp::Settings().decouple_check.Get();
    g_next_check = Now() + 10.0;
  }
  t_loop_mode = true;
  const u32 game = ctx.r3.u32;
  const PPCContext entry = ctx;
  Pace(ctx, base, game);
  ctx = entry;
  u8* fixed = base + game + kFixedStepFlagOffset;
  const u8 old = *fixed;
  *fixed = 1;
  __imp__sub_823A10D8(ctx, base);
  *fixed = old;
}

// Engine Flip: no vblank wait; flips outside the match loop keep the console's 30 Hz on a host clock.
REX_HOOK_RAW(sub_826F17E0) {
  NoteFlipKind(!Decouple() ? 4 : t_render_only ? 3 : t_loop_mode ? 2 : 1);
  LogTitleMemory(g_flip_time.load(std::memory_order_relaxed));
  gbmp::CheckMasterAchievement();
  gbmp::RecheckPickupAchievement(ctx, base);
  gbmp::dlc::ApplyOptions(base);
  if (!Decouple()) {
    if (g_native_hz_loop) {
      u8* skip = base + kFlipSkipVblankWait;
      const u8 old = *skip;
      *skip = 1;
      __imp__sub_826F17E0(ctx, base);
      *skip = old;
      NoteFlip();
      return;
    }
    __imp__sub_826F17E0(ctx, base);
    return;
  }
  if (!t_loop_mode) {
    Pacer& p = g_pacer;
    const double now = Now();
    p.other_flip_target += kTickSeconds;
    if (p.other_flip_target < now - kTickSeconds) p.other_flip_target = now;
    WaitUntil(p.other_flip_target);
  }
  u8* skip = base + kFlipSkipVblankWait;
  const u8 old = *skip;
  *skip = 1;
  __imp__sub_826F17E0(ctx, base);
  *skip = old;
  NoteFlip();
}


// gbmp.swap_at_once: D3D's swap interrupt callback (sub_829015C8(r3 = front buffer | interval in bits 8-11 |
// immediate threshold in bits 0-7)). The console's D3D queues the swap for the vertical blank `interval` after
// the last swap's (device +16556 / +16548; sub_829014B0 releases it), and the engine's next Flip waits for that
// frame's fence. The guest's blanks are 60 Hz whatever the V-Sync of the F8 menu, so a frame a little late
// always took 33 ms, with V-Sync Off too (the engine's dt only 16.7, 33 or 50 ms, 2026-12-23). Interval 0 is
// the console's own "present immediately". The engine's 60 Hz lock (computeFrameTime) still holds the rate;
// menus and loading keep their two blanks. Runs on the interrupt's thread.
// Test aid GBMP_SWAP_AB=<seconds>: on and off in turn.
REX_HOOK_RAW(sub_829015C8) {
  static const double ab = [] {
    const char* v = std::getenv("GBMP_SWAP_AB");
    return v ? std::strtod(v, nullptr) : 0.0;
  }();
  bool on = g_native_hz_loop && gbmp::Settings().native_hz.Get() > 30 && gbmp::Settings().swap_at_once.Get() &&
            gbmp::nr::LateFramesAtOnce();
  if (on && ab >= 1.0) on = static_cast<u64>(Now() / ab) % 2 == 0;
  static std::atomic<int> logged{-1};
  if (logged.exchange(on) != static_cast<int>(on)) {
    REXLOG_INFO("gbmp-frame: late frames {}", on ? "swapped at once" : "wait for the console's vertical blank");
  }
  if (on) ctx.r3.u64 = ctx.r3.u32 & ~0xF00u;
  __imp__sub_829015C8(ctx, base);
}

// gbmp.frame_wait_sleep: CGameBase::computeFrameTime (sub_826343E8(r3 game, f1 Hz)) holds the frame rate
// by polling xb2int_getTime (sub_82757DA8, QPC in 1/1179648 s ticks) in a busy loop until
// 1179648 / Hz ticks (float [0x820D5E54] / Hz, truncated) have passed since the last frame ([r3+412]).
// That kept one core at full load for the rest of every frame (a quarter of the main thread at 60 fps).
// Here the thread sleeps on a high-resolution waitable timer until shortly before that moment; the
// title's own loop then waits out the rest, so dt and the frame rate stay the title's.
constexpr u32 kFrameWaitTicksConst = 0x820D5E54;
constexpr u32 kFrameTimeLastOffset = 412;
constexpr double kGetTimeTicksPerSecond = 1179648.0;
constexpr double kFrameWaitMargin = 0.0008;  // seconds left to the title's loop (timer wake-up lateness)
void SleepBeforeFrameWait(PPCContext& ctx, u8* base) {
  thread_local HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                      TIMER_ALL_ACCESS);
  const double hz = ctx.f1.f64;
  if (!timer || !(hz > 0.0)) return;
  const int32_t wait = static_cast<int32_t>(RdF32(base, kFrameWaitTicksConst) / static_cast<float>(hz));
  const u32 game = ctx.r3.u32;
  const auto r3 = ctx.r3;
  const auto f1 = ctx.f1;
  const auto lr = ctx.lr;
  for (;;) {
    sub_82757DA8(ctx, base);
    // (the clock is 32-bit and wraps about every 30 minutes: wrapping subtraction, as the title's subf)
    const int32_t elapsed = static_cast<int32_t>(ctx.r3.u32 - Rd32(base, game + kFrameTimeLastOffset));
    const double left = (wait - elapsed) / kGetTimeTicksPerSecond - kFrameWaitMargin;
    if (elapsed < 0 || left <= 0.0) break;
    LARGE_INTEGER due;
    due.QuadPart = -static_cast<LONGLONG>(left * 1e7);  // relative, 100 ns units
    if (due.QuadPart == 0 || !SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) break;
    WaitForSingleObject(timer, INFINITE);
  }
  ctx.r3 = r3;
  ctx.f1 = f1;
  ctx.lr = lr;
}

REX_HOOK_RAW(sub_826343E8) {
  if (gbmp::Settings().frame_wait_sleep.Get()) SleepBeforeFrameWait(ctx, base);
  __imp__sub_826343E8(ctx, base);
}


// gbmp.native_hz diagnostics: the physics step (sub_8269FB58(physics, f1 dt, r5 substeps): runs r5
// substeps of dt / r5). Logged once per second: calls, dt and substeps seen, the caller.
REX_HOOK_RAW(sub_8269FB58) {
  if (gbmp::Settings().native_hz.Get() > 0) {
    static double next = 0;
    static int calls = 0;
    static double dt_sum = 0;
    static int steps_sum = 0;
    calls++;
    dt_sum += ctx.f1.f64;
    steps_sum += static_cast<int>(ctx.r5.s32);
    const double now = Now();
    if (now >= next) {
      if (next > 0)
        REXLOG_INFO("gbmp-frame: physics step: {} calls/s, dt avg {:.5f}, substeps avg {:.2f}, lr {:08X}", calls,
                    dt_sum / calls, static_cast<double>(steps_sum) / calls, static_cast<u32>(ctx.lr));
      next = now + 1.0;
      calls = 0;
      dt_sum = 0;
      steps_sum = 0;
    }
  }
  __imp__sub_8269FB58(ctx, base);
}


// gbmp.native_hz: the engine's frame counters ([0x84475050]: AI "seen in the last 15 frames",
// visibility stamps, script wasVisible; [0x8434FB7C]: texture streaming) are incremented in the end of
// frame (sub_82609F60). In the match loop they keep counting at 30 a second (an increment kept only
// when the 30 Hz phase wraps), as on the console.
constexpr u32 kFrameCounter = 0x84475050;
constexpr u32 kStreamCounter = 0x8434FB7C;
REX_HOOK_RAW(sub_82609F60) {
  const int native_hz = gbmp::Settings().native_hz.Get();
  if (!g_native_hz_loop || native_hz <= 30 || !gbmp::Settings().native_hz_counters.Get()) {
    __imp__sub_82609F60(ctx, base);
    return;
  }
  const u32 c0 = Rd32(base, kFrameCounter), s0 = Rd32(base, kStreamCounter);
  __imp__sub_82609F60(ctx, base);
  static double phase = 0;
  phase += 30.0 / native_hz;
  if (phase >= 1.0) {
    phase -= 1.0;
    return;  // this frame's increments stay
  }
  if (Rd32(base, kFrameCounter) == c0 + 1) Wr32(base, kFrameCounter, c0);
  if (Rd32(base, kStreamCounter) == s0 + 1) Wr32(base, kStreamCounter, s0);
}

// COverlay_process(dt) (HUD timers and fades, called while the display list is built with the game's
// dt): only on simulation ticks, or every extra frame advanced the HUD by another dt.
REX_HOOK_RAW(sub_8240C4D0) {
  if (t_render_only) return;
  __imp__sub_8240C4D0(ctx, base);
}
