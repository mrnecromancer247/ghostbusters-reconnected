// gbmp - diagnostics for the match start (gbmp.start_trace): why a host or a client sometimes stays
// behind when the lobby starts the match.
//
// The start runs as Net-Z jobs (NetZXStartGameJob and others). A job's step changes through
// sub_82554880(job, {step function, 0, step name}) (job +72 / +80 hold the current step), and a step
// that has to wait asks to be run again later through sub_82531298(job, ms) (job +28 = 1,
// +32 = delay). XSessionStart is called by NetZXStartGameJob::StepStartXBLSession (sub_825E2298).
// Logged (gbmp-start lines): every step change with the job, the thread and the main thread's
// frame state at that moment; retries of the current step (1st, 10th, 50th, then every 100th); the
// pre-match wait loop (sub_823B5D28, loops until the session state reaches 9) and CGame::loop
// (sub_823AA9D8), entry and exit.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_frame.h"
#include "gbmp_settings.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>

namespace gbmp::starttrace {
namespace {

using rex::u32;
using rex::u8;

bool On() {
  static const bool on = Settings().start_trace.Get();
  return on;
}

u32 Rd32(const u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}

std::string GuestString(const u8* base, u32 a) {
  if (a < 0x82000000 || a >= 0x90000000) return std::format("<{:08X}>", a);
  std::string s;
  for (u32 i = 0; i < 96; ++i) {
    const char c = static_cast<char>(base[a + i]);
    if (!c) break;
    s.push_back(c >= 32 && c < 127 ? c : '?');
  }
  return s;
}

std::mutex g_mutex;
std::unordered_map<u32, u32> g_retries;  // job -> retries of its current step

}  // namespace
}  // namespace gbmp::starttrace

using namespace gbmp::starttrace;

// Job step change: (job, {function, 0, name}).
REX_HOOK_RAW(sub_82554880) {
  if (On()) {
    const u32 job = ctx.r3.u32;
    const u32 desc = ctx.r4.u32;
    const u32 fn = Rd32(base, desc);
    const std::string name = GuestString(base, Rd32(base, desc + 8));
    const std::string prev = GuestString(base, Rd32(base, job + 80));
    u32 retried;
    {
      std::lock_guard lock(g_mutex);
      retried = g_retries[job];
      g_retries[job] = 0;
    }
    REXLOG_INFO("gbmp-start: job {:08X} step {} -> {} (sub_{:08X}); previous step retried {} times; lr {:08X}; {}",
                job, prev, name, fn, retried, static_cast<u32>(ctx.lr), gbmp::frame::DescribeMainFrame());
  }
  __imp__sub_82554880(ctx, base);
}

// Job: run the current step again after r4 ms.
REX_HOOK_RAW(sub_82531298) {
  if (On()) {
    const u32 job = ctx.r3.u32;
    u32 n;
    {
      std::lock_guard lock(g_mutex);
      n = ++g_retries[job];
    }
    if (n == 1 || n == 10 || n == 50 || n % 100 == 0) {
      REXLOG_INFO("gbmp-start: job {:08X} step {} waits ({} ms), retry {}; lr {:08X}; {}", job,
                  GuestString(base, Rd32(base, job + 80)), ctx.r4.u32, n, static_cast<u32>(ctx.lr),
                  gbmp::frame::DescribeMainFrame());
    }
  }
  __imp__sub_82531298(ctx, base);
}

// Pre-match wait loop (computeTime + Net-Z update + sleep until the session state reaches 9).
REX_HOOK_RAW(sub_823B5D28) {
  if (On()) REXLOG_INFO("gbmp-start: pre-match wait loop enter; {}", gbmp::frame::DescribeMainFrame());
  __imp__sub_823B5D28(ctx, base);
  if (On()) REXLOG_INFO("gbmp-start: pre-match wait loop exit; {}", gbmp::frame::DescribeMainFrame());
}
