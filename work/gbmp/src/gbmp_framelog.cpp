// gbmp - frame timing log (gbmp.frame_log): measures, changes nothing.
//
// The engine Flip (sub_826F17E0) ends every drawn frame: it waits for the GPU fence of the previous
// frame, waits until two guest vblanks passed since the previous flip (counter [0x845DDE9C]) and
// hands the frame to the D3D swap. The hook only timestamps it. Per second: frames, interval
// average / max and a histogram, guest vblanks between flips, time spent inside the Flip. Every
// interval over 40 ms is logged on its own line with the time of day (a stutter as the title sees it).
// If these stay at 33.3 ms / 2 vblanks while the picture stutters, the unevenness is in the
// presentation to the display, not in the title's frame pacing.
//
// With gpu.pacing_log set, the Flip (begin / end) and CGame::simulate (begin / end) also go to the
// SDK's pacing event log, and gbmp.pacing_ab switches settings in turn to compare pacing modes in
// one run (tools/pacing.py reads the log).

#include "generated/default/gbmp_funcs.h"
#include "gbmp_framelog.h"
#include "gbmp_settings.h"

#include <rex/frame_pacing.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>
#include <rex/settings_registry.h>

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

using rex::u32;
using rex::u64;
using rex::u8;

constexpr u32 kVblankCounter = 0x845DDE9C;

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

u32 Rd32(const u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}

struct Window {
  double start = 0;
  u64 frames = 0;
  double sum = 0, max = 0, flip_max = 0, flip_sum = 0;
  u64 hist[6] = {};   // <30, 30-36, 36-45, 45-60, 60-100, >=100 ms
  u64 vbl[5] = {};    // vblanks between flips: <=1, 2, 3, 4, >=5
  u64 stutters = 0;
};

Window g_w;
double g_last_flip = 0;
u32 g_last_vbl = 0;

}  // namespace

namespace gbmp::framelog {
void MaybeStartPacingAB();
}

namespace {

// late_frame_start: the title's loop reads the pad and simulates right after the Flip returns,
// then waits in the next Flip until two guest vblanks have passed (~26 of 33 ms in a match). The
// wait below moves that idle time in front of the frame instead. Work = Flip return -> next Flip
// call; the delay keeps the slowest work of the last 60 frames plus a margin before the due time.
struct LateStart {
  double last_flip_end = 0;
  double last_delay = 0;
  double work[60] = {};
  unsigned n = 0;
};
LateStart g_late;

void NoteWork(double flip_begin) {
  if (g_late.last_flip_end == 0) return;
  const double work = (flip_begin - g_late.last_flip_end) * 1000.0 - g_late.last_delay;
  g_late.work[g_late.n++ % 60] = work;
}

void LateFrameStart(double flip_end, double interval_ms) {
  g_late.last_flip_end = flip_end;
  g_late.last_delay = 0;
  if (!gbmp::Settings().late_frame_start.Get() || g_late.n < 60) return;
  double slowest = 0;
  for (double w : g_late.work) slowest = std::max(slowest, w);
  const double delay = interval_ms - slowest - gbmp::Settings().late_frame_margin_ms.Get();
  if (delay < 1.0) return;
  const double target = flip_end + std::min(delay, interval_ms * 0.75) / 1000.0;
  // Coarse sleep, then a short spin to the target.
  while (Now() < target - 0.0015) Sleep(1);
  while (Now() < target) YieldProcessor();
  g_late.last_delay = (Now() - flip_end) * 1000.0;
  rex::pacing::Record(rex::pacing::Event::kTitleUser, static_cast<u64>(g_late.last_delay * 1000.0));
}

}  // namespace

// fps-wip: the engine Flip (sub_826F17E0) and CGame::simulate (sub_823A7370) are driven by gbmp_frame.cpp
// (simulation decoupled from rendering), which has its own frame log (gbmp.frame_log, gbmp-frame lines). The
// main branch's Flip hook here (frame timing, late frame start) is left out on this branch; pacing_ab stays.

namespace gbmp::framelog {
namespace {

std::vector<std::string> Split(const std::string& text, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t end = text.find(sep, start);
    std::string part = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (!part.empty()) out.push_back(part);
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return out;
}

void RunPacingAB(rex::SettingsRegistry* registry, std::vector<std::string> modes, int seconds) {
  for (size_t i = 0;; i = (i + 1) % modes.size()) {
    for (const std::string& pair : Split(modes[i], ',')) {
      const size_t eq = pair.find('=');
      if (eq == std::string::npos) continue;
      auto result = registry->SetText(pair.substr(0, eq), pair.substr(eq + 1));
      if (!result) REXLOG_WARN("gbmp-pacing: {} failed", pair);
    }
    const std::string note = "mode " + std::to_string(i) + " " + modes[i];
    rex::pacing::Note(note);
    REXLOG_INFO("gbmp-pacing: {}", note);
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
  }
}

rex::SettingsRegistry* g_registry = nullptr;

}  // namespace

// The registry is kept at configure time; the thread starts at the first Flip, once the command
// line has been applied to the settings.
void StartPacingAB(rex::SettingsRegistry& registry) {
  g_registry = &registry;
}

void MaybeStartPacingAB() {
  static bool started = false;
  if (started || !g_registry) return;
  started = true;
  const std::string spec = gbmp::Settings().pacing_ab.Get();
  if (spec.empty()) return;
  rex::SettingsRegistry& registry = *g_registry;
  std::vector<std::string> modes = Split(spec, ';');
  if (modes.empty()) return;
  std::thread(RunPacingAB, &registry, std::move(modes), gbmp::Settings().pacing_ab_seconds.Get()).detach();
}

}  // namespace gbmp::framelog
