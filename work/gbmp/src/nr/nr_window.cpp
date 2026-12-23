// gbmp - native renderer, stage 1: the comparison window and the glue to ng2recomp's renderer.
//
// With gbmp.nr_window the game keeps drawing through the SDK's Xenos emulation (its own window) and the
// native renderer (nr/ng2/gpu/video.cpp, ported from ng2recomp, GPL-3.0-or-later, (c) gamboozino and
// contributors) draws the same frames from the hooked D3D calls into a second window ("gbmp native"),
// with a Vulkan device of its own through plume. The shader cache (gbmp.nr_shader_cache) is the file
// built on the player's machine (tools/nr/build_shader_cache.ps1).

#include "nr.h"
#include "screenshot.h"

#include "../gbmp_names.h"
#include "../gbmp_settings.h"
#include "ng2/gpu/guest.h"
#include "ng2/gpu/shader_cache.h"
#include "ng2/gpu/video.h"

#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/xam/achievement_manager.h>
#include <rex/settings_registry.h>

#define XXH_INLINE_ALL
#include <xxhash.h>

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

namespace gbmp::nr {
namespace {

std::filesystem::path ExeDir() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return std::filesystem::path(path).parent_path();
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_CLOSE) {
    ShowWindow(hwnd, SW_MINIMIZE);  // (the game window owns the process: this one only hides)
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

std::atomic<int> g_state{0};  // 0 not started, 1 starting, 2 ready, 3 failed

// The window lives on a thread of its own (its messages pumped there); the renderer presents to it.
void WindowThread(std::atomic<HWND>* out) {
  SetThreadDescription(GetCurrentThread(), L"gbmp native window");
  WNDCLASSW wc{};
  wc.lpfnWndProc = WindowProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"gbmp_native";
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  RegisterClassW(&wc);
  RECT r{0, 0, 950, 534};  // (right of a 950x534 game window put at 0,40: run_gbmp.ps1 -X 0)
  AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
  HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Ghostbusters Reconnected - native renderer", WS_OVERLAPPEDWINDOW, 960, 40,
                              r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
  ShowWindow(hwnd, SW_SHOWNOACTIVATE);
  out->store(hwnd);
  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
}

// On the first hooked call (game thread): the shader cache, the window, the renderer's device.
bool Ready() {
  int state = g_state.load();
  if (state == 2) return true;
  if (state == 3) return false;
  int expected = 0;
  if (!g_state.compare_exchange_strong(expected, 1)) {
    while (g_state.load() == 1) std::this_thread::yield();
    return g_state.load() == 2;
  }
  std::filesystem::path cache = gbmp::Settings().nr_shader_cache.Get();
  if (cache.empty()) cache = ExeDir() / "cache" / "gbmp_shaders.bin";
  if (LoadShaderCacheFile(cache.string().c_str())) {
    REXLOG_INFO("gbmp-nr: shader cache {}: {} shaders, SPIR-V {:.1f} MB", cache.string(), g_shaderCacheEntryCount,
                g_spirvCacheDecompressedSize / 1048576.0);
  } else {
    REXLOG_WARN("gbmp-nr: no usable shader cache at {} (tools/nr/build_shader_cache.ps1): nothing will draw",
                cache.string());
  }
  if (gbmp::Settings().nr_primary.Get()) {
    // Primary: the game's own window (video.cpp finds the SDL window), and the resolves the CPU reads
    // written back to guest memory (the emulation, on the null driver, no longer does it).
    ng2::video::SetWritesGuestMemory(true);
    REXLOG_INFO("gbmp-nr: native renderer is the game's renderer (gpu.driver should be null)");
    // The SDK's overlays (F3 debug, ` console, F4 settings, F7 achievements) are drawn by its presenter,
    // which this renderer replaces: unseen, they could still take the keyboard (an open console). Unbound.
    for (const char* name : {"ui.bind.debug", "ui.bind.console", "ui.bind.settings", "ui.bind.achievements"}) {
      auto result = REX_SETTINGS().SetText(name, "");
      if (!result) REXLOG_WARN("gbmp-nr: {} not unbound: {}", name, result.error().message);
    }
  } else {
    static std::atomic<HWND> hwnd{nullptr};
    std::thread(WindowThread, &hwnd).detach();
    while (!hwnd.load()) std::this_thread::yield();
    ng2::video::SetTargetWindow(hwnd.load());
  }
  ng2::video::SetPipelineListPath(ExeDir() / "cache" / "gbmp_pipelines.bin");
  gbmp::nr::SetScreenshotDir(ExeDir() / "ScreenShots");  // F12
  ng2::video::SetPreferredDevice(gbmp::Settings().nr_gpu.Get());
  ng2::video::SetSyncPipelines(gbmp::Settings().nr_sync_pipelines.Get());
  ng2::video::SetDrawWorker(gbmp::Settings().nr_draw_worker.Get());
  ng2::video::SetInterpolation(gbmp::Settings().nr_interpolation.Get());
  ng2::video::SetShowEvery(gbmp::Settings().nr_show_every.Get());
  ng2::video::SetRenderScale(gbmp::Settings().nr_render_scale.Get());
  ng2::video::SetAmbientOcclusion(gbmp::Settings().nr_ao.Get(), gbmp::Settings().nr_ao_strength.Get());
  ng2::video::SetPostEffects(gbmp::Settings().nr_cas.Get(), gbmp::Settings().nr_cas_sharpness.Get(),
                             gbmp::Settings().nr_fxaa.Get(), gbmp::Settings().nr_smaa.Get(),
                             gbmp::Settings().nr_msaa.Get());
  // (the sharpness only when given: else each neural AA type keeps its own default, or the F8 menu's)
  ng2::video::SetFsr(gbmp::Settings().nr_fsr.Get(), gbmp::Settings().nr_fsr_mode.Get(),
                     gbmp::Settings().nr_fsr_sharpness.GetLayer() >= rex::SettingLayer::kEnvironment
                         ? gbmp::Settings().nr_fsr_sharpness.Get()
                         : -1.0);
  ng2::video::SetFpsCounter(gbmp::Settings().nr_fps.Get());
  ng2::video::SetPresentMode(gbmp::Settings().nr_present_mode.Get());
  {
    // The frame limit: the engine's own lock (gbmp.native_hz, read each frame) without decouple, the
    // render rate (gbmp.render_fps) with it.
    const bool decouple = gbmp::Settings().decouple.Get();
    const int now = decouple ? gbmp::Settings().render_fps.Get() : gbmp::Settings().native_hz.Get();
    ng2::video::SetFrameLimit(now > 0 && now <= 30 ? 30 : 60, [decouple](int32_t fps) {
      const char* name = decouple ? "gbmp.render_fps" : "gbmp.native_hz";
      auto result = REX_SETTINGS().SetText(name, std::to_string(fps));
      REXLOG_INFO("gbmp-nr: frame limit {} ({} {})", fps, name, result ? "set" : "refused");
    });
  }
  {
    // The F8 menu's saved choices, except for what the command line (or the environment) gave.
    auto given = [](const auto& setting) { return setting.GetLayer() >= rex::SettingLayer::kEnvironment; };
    const auto& s = gbmp::Settings();
    uint32_t keep = 0;
    if (given(s.nr_ao) || given(s.nr_ao_strength)) keep |= ng2::video::kKeepAo;
    if (given(s.nr_cas) || given(s.nr_cas_sharpness)) keep |= ng2::video::kKeepCas;
    if (given(s.nr_msaa)) keep |= ng2::video::kKeepMsaa;
    if (given(s.nr_fxaa)) keep |= ng2::video::kKeepFxaa;
    if (given(s.nr_smaa)) keep |= ng2::video::kKeepSmaa;
    if (given(s.nr_fsr) || given(s.nr_fsr_mode) || given(s.nr_fsr_sharpness)) keep |= ng2::video::kKeepFsr;
    if (given(s.nr_fps)) keep |= ng2::video::kKeepFps;
    if (given(s.nr_present_mode)) keep |= ng2::video::kKeepPresentMode;
    if (given(s.nr_render_scale)) keep |= ng2::video::kKeepScale;
    if (given(s.aspect)) keep |= ng2::video::kKeepAspect;
    if (given(s.native_hz) || given(s.render_fps)) keep |= ng2::video::kKeepFrameLimit;
    ng2::video::UseGraphicsFile(ExeDir() / gbmp::names::kGraphicsFile, keep);
  }
  const bool ok = ng2::video::CreateHostDevice();
  if (!ok) REXLOG_ERROR("gbmp-nr: the native renderer could not start; the comparison window stays empty");
  g_state = ok ? 2 : 3;
  return ok;
}

}  // namespace

void SetGuestBase(uint8_t* base) {
  ng2::guest::g_virtualBase = base;
}

bool Enabled() {
  static const bool on = gbmp::Settings().nr_window.Get() || gbmp::Settings().nr_primary.Get();
  return on;
}

bool LateFramesAtOnce() {
  return ng2::video::LateFramesAtOnce();
}

bool PresentTwice(bool on) {
  if (g_state.load() != 2) {
    return false;
  }
  ng2::video::SetPresentTwice(on);
  return true;
}

void ToggleAoMenu() {
  ng2::video::ToggleAoMenu();
}

bool AoMenuOpen() {
  return ng2::video::AoMenuOpen();
}

uint64_t ContainerHash(const uint8_t* header, uint32_t headerSize, const uint8_t* code, uint32_t codeSize) {
  thread_local std::vector<uint8_t> buffer;
  buffer.resize(size_t(headerSize) + codeSize);
  std::memcpy(buffer.data(), header, headerSize);
  std::memcpy(buffer.data() + headerSize, code, codeSize);
  return XXH3_64bits(buffer.data(), buffer.size());
}

// Achievement unlocks shown by the native renderer (the SDK's toast is drawn by its presenter, which
// the null driver does not run). Registered at the first frame, when the runtime is there.
static std::atomic<bool> g_toasts_ready{false};

bool ToastsReady() {
  return g_toasts_ready.load(std::memory_order_relaxed);
}

static void WatchAchievements() {
  static std::atomic<bool> done{false};
  if (done.load(std::memory_order_relaxed)) return;
  rex::kernel::TitleRuntime* runtime = REX_RUNTIME();
  if (!runtime || done.exchange(true)) return;
  // Never destroyed: a static guard ran at process exit, after the runtime had destroyed the achievement
  // manager, and erased from its freed callback map (rexxam.dll access violation on every game close).
  static rex::ScopeGuard* guard = new rex::ScopeGuard(runtime->GetAchievementManager().RegisterNotificationCallback(
      [](const rex::xam::AchievementEvent& event) {
        ToastText toast;
        toast.label = event.achievement.label;
        toast.description = event.achievement.description;
        toast.icon_path = event.achievement.icon_path;
        toast.gamerscore = event.achievement.gamerscore;
        toast.playstation = gbmp::Settings().buttons.Get() == "playstation";
        toast.platinum = event.achievement.id == 141;  // gbmp_achievements.h
        REXLOG_INFO("gbmp-nr: achievement toast {:08X} '{}'", event.achievement.id, toast.label);
        PushAchievementToast(std::move(toast));
      }));
  (void)guard;
  PrewarmToasts();  // audio device + GDI+ now, off the presenting thread
  g_toasts_ready.store(true, std::memory_order_relaxed);
  // Diagnostics: GBMP_TEST_TOAST=N shows the first N achievements' toasts now (nothing is unlocked).
  if (const char* test = std::getenv("GBMP_TEST_TOAST"); test && *test) {
    const auto list = runtime->GetAchievementManager().ListAchievements();
    const size_t count = std::min(list.size(), size_t(std::max(0, std::atoi(test))));
    for (size_t i = 0; i < count; i++) {
      ToastText toast;
      toast.label = list[i].label;
      toast.description = list[i].description;
      toast.icon_path = list[i].icon_path;
      toast.gamerscore = list[i].gamerscore;
      toast.playstation = gbmp::Settings().buttons.Get() == "playstation";
      PushAchievementToast(std::move(toast));
    }
  }
}

void OnSwap(uint32_t device, uint32_t frontBuffer) {
  if (Enabled() && Ready()) {
    WatchAchievements();
    ng2::video::OnSwap(device, frontBuffer);
  }
}

void OnDraw(uint32_t device, uint32_t primitive, uint32_t startVertex, uint32_t count, bool indexed,
            uint32_t startIndex) {
  if (Enabled() && Ready()) ng2::video::OnDraw(device, primitive, startVertex, count, indexed, startIndex);
}

void OnBeginVertices(uint32_t device, uint32_t primitive, uint32_t vertexCount, uint32_t stride, uint32_t vertexData) {
  if (Enabled() && Ready()) ng2::video::OnBeginVertices(device, primitive, vertexCount, stride, vertexData);
}

void OnBeginIndexedVertices(uint32_t device, uint32_t primitive, uint32_t baseVertex, uint32_t vertexCount,
                            uint32_t indexCount, bool wideIndices, uint32_t stride, uint32_t indexData,
                            uint32_t vertexData) {
  if (Enabled() && Ready()) {
    ng2::video::OnBeginIndexedVertices(device, primitive, baseVertex, vertexCount, indexCount, wideIndices, stride,
                                       indexData, vertexData);
  }
}

void OnClear(uint32_t device, uint32_t rectCount, const int32_t (*rects)[4], uint32_t flags, uint32_t color, float z,
             uint32_t stencil) {
  if (Enabled() && Ready()) ng2::video::OnClear(device, rectCount, rects, flags, color, z, stencil);
}

void OnResolve(uint32_t device, uint32_t flags, uint32_t sourceRect, uint32_t destTexture, uint32_t destPoint,
               uint32_t clearColor, float clearZ, uint32_t clearStencil) {
  if (Enabled() && Ready()) {
    ng2::video::OnResolve(device, flags, sourceRect, destTexture, destPoint, clearColor, clearZ, clearStencil);
  }
}

void OnTilingExtent(uint32_t width, uint32_t height) {
  if (Enabled() && Ready()) ng2::video::SetTilingExtent(width, height);
}

void OnInlineShaderConstants(uint32_t first, uint32_t count, uint32_t address) {
  if (Enabled() && Ready()) ng2::video::OnInlineShaderConstants(first, count, address);
}

void OnConstantFlush(uint32_t device, uint64_t vsMask, uint64_t psMask) {
  if (Enabled() && Ready()) ng2::video::OnConstantFlush(device, vsMask, psMask);
}

void OnShader(uint32_t object, uint32_t container, bool pixel, uint64_t hash) {
  if (Enabled() && Ready()) ng2::video::OnCreateShader(object, container, pixel, hash);
}

}  // namespace gbmp::nr
