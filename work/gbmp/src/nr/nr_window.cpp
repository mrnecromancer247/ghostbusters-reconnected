// gbmp - native renderer, stage 1a: the comparison window and the shader cache.
//
// With gbmp.nr_window the game keeps drawing through the SDK's Xenos emulation (its own window) and the
// native renderer opens a second window ("gbmp native") with a Vulkan device of its own through plume
// (gamboozino's ng2 fork of renderbag/plume, MIT). For now each guest Swap clears that window and presents
// it (the draw path comes in stage 1b); the structure follows ng2recomp's src/gpu/video.cpp
// (GPL-3.0-or-later, (c) gamboozino and contributors): device, one direct queue, a command list, fence and
// acquire semaphore per frame slot, the swapchain on a plain Win32 window.
//
// The shader cache (gbmp.nr_shader_cache, built on the player's machine by XenosRecomp from the game's own
// files: tools/nr/build_shader_cache.ps1) is loaded at start; every shader the game sets is looked up by
// the XXH3 of its container, and the ones missing are logged once each.

#include "nr.h"

#include "../gbmp_settings.h"

#include <rex/logging/log_category.h>

#include <plume_render_interface.h>

#define XXH_INLINE_ALL
#include <xxhash.h>

#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace plume {
std::unique_ptr<RenderInterface> CreateVulkanInterface();
}

namespace gbmp::nr {
namespace {

using namespace plume;

// ---- shader cache -----------------------------------------------------------------------------------------

#pragma pack(push, 1)
struct CacheHeader {
  char magic[4];
  uint32_t version, count, entrySize;
  uint64_t spirvSize, packedSize;
};
struct CacheEntry {  // ShaderCacheEntry's fields (XenosRecomp, deps_changes/xenosrecomp/0001)
  uint64_t hash;
  uint32_t dxilOffset, dxilSize, spirvOffset, spirvSize, specConstantsMask;
  uint32_t vertexFetchMask[3];
  uint64_t floatConstantMask[4];
  uint32_t textureSlotMask, barycentricOffset, barycentricSize;
};
#pragma pack(pop)
static_assert(sizeof(CacheEntry) == 84);

std::unordered_map<uint64_t, CacheEntry> g_cache;
std::vector<uint8_t> g_packedSpirv;  // zstd; decompressed when the draw path needs it (stage 1b)
std::mutex g_shaderMutex;
std::unordered_set<uint64_t> g_seen;
uint64_t g_found = 0, g_missing = 0;

std::filesystem::path ExeDir() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return std::filesystem::path(path).parent_path();
}

void LoadShaderCache() {
  std::filesystem::path path = gbmp::Settings().nr_shader_cache.Get();
  if (path.empty()) path = ExeDir() / "cache" / "gbmp_shaders.bin";
  FILE* f = _wfopen(path.c_str(), L"rb");
  if (!f) {
    REXLOG_WARN("gbmp-nr: no shader cache at {} (build it with tools/nr/build_shader_cache.ps1)", path.string());
    return;
  }
  CacheHeader h{};
  bool ok = std::fread(&h, sizeof(h), 1, f) == 1 && std::memcmp(h.magic, "GBSC", 4) == 0 && h.version == 1 &&
            h.entrySize == sizeof(CacheEntry);
  if (ok) {
    std::vector<CacheEntry> entries(h.count);
    ok = std::fread(entries.data(), sizeof(CacheEntry), h.count, f) == h.count;
    g_packedSpirv.resize(h.packedSize);
    ok = ok && std::fread(g_packedSpirv.data(), 1, h.packedSize, f) == h.packedSize;
    for (const CacheEntry& e : entries) g_cache.emplace(e.hash, e);
  }
  std::fclose(f);
  if (!ok) {
    REXLOG_WARN("gbmp-nr: {} is not a shader cache of this version", path.string());
    g_cache.clear();
    return;
  }
  REXLOG_INFO("gbmp-nr: shader cache {}: {} shaders, SPIR-V {:.1f} MB ({:.1f} MB packed)", path.string(),
              g_cache.size(), h.spirvSize / 1048576.0, h.packedSize / 1048576.0);
}

// ---- window and device ------------------------------------------------------------------------------------

constexpr uint32_t kFrames = 2;
constexpr uint32_t kSwapImages = 3;

HWND g_hwnd = nullptr;
std::unique_ptr<RenderInterface> g_interface;
std::unique_ptr<RenderDevice> g_device;
std::unique_ptr<RenderCommandQueue> g_queue;
std::unique_ptr<RenderSwapChain> g_swapChain;
std::unique_ptr<RenderCommandList> g_lists[kFrames];
std::unique_ptr<RenderCommandFence> g_fences[kFrames];
std::unique_ptr<RenderCommandSemaphore> g_acquire[kFrames];
std::unique_ptr<RenderCommandSemaphore> g_drawn[kFrames];
std::vector<std::unique_ptr<RenderFramebuffer>> g_framebuffers;
bool g_fenceUsed[kFrames] = {};

std::mutex g_frameMutex;
std::condition_variable g_frameCv;
uint64_t g_framesQueued = 0;
std::atomic<bool> g_ready{false};

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_CLOSE) {
    ShowWindow(hwnd, SW_MINIMIZE);  // (the game window owns the process: this one only hides)
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

bool CreateDeviceAndSwapChain() {
  g_interface = CreateVulkanInterface();
  if (!g_interface) {
    REXLOG_ERROR("gbmp-nr: Vulkan is not available");
    return false;
  }
  g_device = g_interface->createDevice();
  if (!g_device) {
    REXLOG_ERROR("gbmp-nr: no usable Vulkan device");
    return false;
  }
  REXLOG_INFO("gbmp-nr: Vulkan device '{}'", g_device->getDescription().name);
  g_queue = g_device->createCommandQueue(RenderCommandListType::DIRECT);
  for (uint32_t i = 0; i < kFrames; i++) {
    g_lists[i] = g_queue->createCommandList();
    g_fences[i] = g_device->createCommandFence();
    g_acquire[i] = g_device->createCommandSemaphore();
    g_drawn[i] = g_device->createCommandSemaphore();
  }
  g_swapChain = g_queue->createSwapChain(g_hwnd, kSwapImages, RenderFormat::B8G8R8A8_UNORM, 1);
  if (!g_swapChain || g_swapChain->getTextureCount() == 0) {
    REXLOG_ERROR("gbmp-nr: cannot create the swapchain");
    return false;
  }
  g_swapChain->setVsyncEnabled(false);  // (the comparison window must never hold up the game)
  return true;
}

RenderFramebuffer* FramebufferFor(uint32_t index) {
  if (g_framebuffers.size() != g_swapChain->getTextureCount()) {
    g_framebuffers.clear();
    g_framebuffers.resize(g_swapChain->getTextureCount());
  }
  if (!g_framebuffers[index]) {
    const RenderTexture* color = g_swapChain->getTexture(index);
    g_framebuffers[index] = g_device->createFramebuffer(RenderFramebufferDesc(&color, 1));
  }
  return g_framebuffers[index].get();
}

void DrawFrame(uint64_t frame) {
  const uint32_t slot = frame % kFrames;
  if (g_fenceUsed[slot]) g_queue->waitForCommandFence(g_fences[slot].get());
  g_fenceUsed[slot] = false;
  if (g_swapChain->needsResize()) {
    g_framebuffers.clear();
    if (!g_swapChain->resize()) return;
  }
  uint32_t image = 0;
  if (!g_swapChain->acquireTexture(g_acquire[slot].get(), &image)) {
    g_framebuffers.clear();
    g_swapChain->resize();
    return;
  }
  RenderTexture* target = g_swapChain->getTexture(image);
  RenderCommandList* list = g_lists[slot].get();
  list->begin();
  RenderTextureBarrier toColor(target, RenderTextureLayout::COLOR_WRITE);
  list->barriers(RenderBarrierStage::GRAPHICS, nullptr, 0, &toColor, 1);
  list->setFramebuffer(FramebufferFor(image));
  // Stage 1a: a slowly cycling colour shows the window follows the guest's frames.
  const float t = static_cast<float>(frame % 120) / 120.0f;
  list->clearColor(0, RenderColor(0.1f, 0.1f + 0.3f * t, 0.2f, 1.0f));
  list->setFramebuffer(nullptr);
  RenderTextureBarrier toPresent(target, RenderTextureLayout::PRESENT);
  list->barriers(RenderBarrierStage::NONE, nullptr, 0, &toPresent, 1);
  list->end();
  const RenderCommandList* lists[] = {list};
  RenderCommandSemaphore* wait[] = {g_acquire[slot].get()};
  RenderCommandSemaphore* signal[] = {g_drawn[slot].get()};
  g_queue->executeCommandLists(lists, 1, wait, 1, signal, 1, g_fences[slot].get());
  g_fenceUsed[slot] = true;
  g_swapChain->present(image, signal, 1);
}

void RenderThread() {
  SetThreadDescription(GetCurrentThread(), L"gbmp native renderer");
  WNDCLASSW wc{};
  wc.lpfnWndProc = WindowProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"gbmp_native";
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  RegisterClassW(&wc);
  RECT r{0, 0, 640, 360};  // (beside the game window run_gbmp.ps1 puts at 40,40)
  AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
  g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"gbmp native (stage 1)", WS_OVERLAPPEDWINDOW, 1330, 40,
                           r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, nullptr);
  ShowWindow(g_hwnd, SW_SHOWNOACTIVATE);
  if (!CreateDeviceAndSwapChain()) return;
  g_ready = true;
  uint64_t drawn = 0;
  for (;;) {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    std::unique_lock lock(g_frameMutex);
    g_frameCv.wait_for(lock, std::chrono::milliseconds(16), [&] { return g_framesQueued != drawn; });
    if (g_framesQueued == drawn) continue;
    drawn = g_framesQueued;  // (frames that came while one was drawn are skipped)
    lock.unlock();
    DrawFrame(drawn);
  }
}

std::once_flag g_start;

void Start() {
  std::call_once(g_start, [] {
    LoadShaderCache();
    std::thread(RenderThread).detach();
  });
}

}  // namespace

bool Enabled() {
  return gbmp::Settings().nr_window.Get();
}

void OnSwap(uint32_t frontBuffer) {
  (void)frontBuffer;
  if (!Enabled()) return;
  Start();
  {
    std::lock_guard lock(g_frameMutex);
    ++g_framesQueued;
  }
  g_frameCv.notify_one();
  static uint64_t swaps = 0;
  if (++swaps % 300 == 0) {
    std::lock_guard lock(g_shaderMutex);
    REXLOG_INFO("gbmp-nr: {} frames; shaders seen {} (in cache {}, missing {})", swaps, g_found + g_missing,
                g_found, g_missing);
  }
}

void OnShaderSeen(bool pixel, const uint8_t* header, uint32_t headerSize, const uint8_t* code, uint32_t codeSize) {
  if (!Enabled()) return;
  Start();
  std::vector<uint8_t> container(headerSize + codeSize);
  std::memcpy(container.data(), header, headerSize);
  std::memcpy(container.data() + headerSize, code, codeSize);
  const uint64_t hash = XXH3_64bits(container.data(), container.size());
  std::lock_guard lock(g_shaderMutex);
  if (!g_seen.insert(hash).second) return;
  if (g_cache.count(hash)) {
    ++g_found;
  } else {
    ++g_missing;
    REXLOG_WARN("gbmp-nr: {} shader {:016X} ({} bytes) not in the shader cache", pixel ? "pixel" : "vertex", hash,
                container.size());
  }
}

}  // namespace gbmp::nr
