// gbmp: NVIDIA DLSS through the DLSS plugin (see dlss.h). GPL-3.0-or-later like the rest of src/nr. No NVIDIA
// code here: gbmp_dlss.dll (src/nr/dlss_plugin, MIT, built apart and linked with NVIDIA's NGX library) is loaded
// from next to the executable when it is there (the launcher downloads it with NVIDIA's nvngx_dlss.dll), and
// called through its C interface with plain Vulkan handles. Without it the F8 menu's DLAA types are grey.
#include "dlss.h"

#include <rex/logging/log_category.h>

#include <plume_render_interface.h>
#include <plume_vulkan.h>

#include "plume_dlss/render/plume_dlss.h"
#include "../../dlss_plugin/gbmp_dlss_plugin.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace gbmp::dlss {
namespace {

// The plugin's functions (all null: no plugin, or one of another GBMP_DLSS_ABI).
struct Plugin {
  GbmpDlssRequiredExtensionsFn requiredExtensions = nullptr;
  GbmpDlssInitFn init = nullptr;
  GbmpDlssEvaluateFn evaluate = nullptr;
  GbmpDlssShutdownFn shutdown = nullptr;
};
const Plugin& LoadPlugin() {
  static const Plugin plugin = [] {
    Plugin p;
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::filesystem::path path = std::filesystem::path(exe).parent_path() / L"gbmp_dlss.dll";
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
      REXLOG_INFO("video: DLSS off: no gbmp_dlss.dll (the launcher downloads it)");
      return p;
    }
    HMODULE module = LoadLibraryW(path.c_str());
    if (!module) {
      REXLOG_WARN("video: DLSS off: gbmp_dlss.dll not loaded (error {})", GetLastError());
      return p;
    }
    auto abi = reinterpret_cast<GbmpDlssAbiFn>(GetProcAddress(module, "gbmp_dlss_abi"));
    if (!abi || abi() != GBMP_DLSS_ABI) {
      REXLOG_WARN("video: DLSS off: gbmp_dlss.dll of another version ({}, {} wanted)", abi ? abi() : -1,
                  GBMP_DLSS_ABI);
      return p;
    }
    p.requiredExtensions = reinterpret_cast<GbmpDlssRequiredExtensionsFn>(
        GetProcAddress(module, "gbmp_dlss_required_extensions"));
    p.init = reinterpret_cast<GbmpDlssInitFn>(GetProcAddress(module, "gbmp_dlss_init"));
    p.evaluate = reinterpret_cast<GbmpDlssEvaluateFn>(GetProcAddress(module, "gbmp_dlss_evaluate"));
    p.shutdown = reinterpret_cast<GbmpDlssShutdownFn>(GetProcAddress(module, "gbmp_dlss_shutdown"));
    if (!p.requiredExtensions || !p.init || !p.evaluate || !p.shutdown) {
      REXLOG_WARN("video: DLSS off: gbmp_dlss.dll lacks a function");
      return Plugin{};
    }
    REXLOG_INFO("video: DLSS plugin gbmp_dlss.dll loaded");
    return p;
  }();
  return plugin;
}

std::unordered_set<std::string> RequiredExtensions(int32_t device) {
  std::unordered_set<std::string> names;
  const Plugin& plugin = LoadPlugin();
  const char* const* list = nullptr;
  uint32_t count = 0;
  if (plugin.requiredExtensions && plugin.requiredExtensions(device, &list, &count)) {
    for (uint32_t i = 0; i < count; i++) names.insert(list[i]);
  }
  return names;
}

}  // namespace
}  // namespace gbmp::dlss

namespace plume::DLSS {

std::unordered_set<std::string> getRequiredInstanceExtensionsVulkan() {
  return gbmp::dlss::RequiredExtensions(0);
}

std::unordered_set<std::string> getRequiredDeviceExtensionsVulkan(VulkanDevice*) {
  return gbmp::dlss::RequiredExtensions(1);
}

}  // namespace plume::DLSS

namespace gbmp::dlss {
namespace {

std::once_flag g_initOnce;
bool g_available = false;
std::chrono::steady_clock::time_point g_lastDispatch;

// Image views the plugin reads through, made each dispatch and destroyed some frames later (the images may
// change).
constexpr uint32_t kViewSlots = 4;
std::array<std::vector<VkImageView>, kViewSlots> g_views;
uint64_t g_dispatches = 0;

void FullBarrier(VkCommandBuffer cb) {
  VkMemoryBarrier barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0,
                       nullptr, 0, nullptr);
}

void PluginLog(int level, const char* text) {
  if (level >= 2) {
    REXLOG_ERROR("video: {}", text);
  } else if (level == 1) {
    REXLOG_WARN("video: {}", text);
  } else {
    REXLOG_INFO("video: {}", text);
  }
}

void Init(plume::RenderDevice* device) {
  const Plugin& plugin = LoadPlugin();
  if (!plugin.init) {
    return;
  }
  auto* vk = static_cast<plume::VulkanDevice*>(device);
  std::error_code ec;
  std::filesystem::path dataPath = std::filesystem::temp_directory_path(ec) / "gbmp_ngx";
  std::filesystem::create_directories(dataPath, ec);
  if (!plugin.init(vk->renderInterface->instance, vk->physicalDevice, vk->vk, vkGetInstanceProcAddr,
                   vkGetDeviceProcAddr, dataPath.wstring().c_str(), PluginLog)) {
    return;
  }
  g_available = true;
  REXLOG_INFO("video: DLSS available (NGX on {})", vk->description.name);
}

// (test: dlss_test.txt next to the executable, "hdr autoexposure motion reset", 0 / 1 each, read every second)
int g_testHdr = 1, g_testAutoExposure = 1, g_testMotion = 1, g_testReset = 0, g_testShot = 0;
std::atomic<bool> g_testShotWanted{false};
void ReadTestFile() {
  static uint32_t calls = 0;
  if (calls++ % 60) return;
  FILE* f = std::fopen("dlss_test.txt", "r");
  if (!f) return;
  int h = 1, a = 1, m = 1, r = 0, shot = 0;
  const int got = std::fscanf(f, "%d %d %d %d %d", &h, &a, &m, &r, &shot);
  if (got >= 5 && shot != g_testShot) {
    g_testShot = shot;
    g_testShotWanted = true;
  }
  if (got >= 1 &&
      (h != g_testHdr || a != g_testAutoExposure || m != g_testMotion || r != g_testReset)) {
    REXLOG_INFO("video: DLSS test: hdr {} autoexposure {} motion {} reset {}", h, a, m, r);
    g_testHdr = h, g_testAutoExposure = a, g_testMotion = m, g_testReset = r;
  }
  std::fclose(f);
}

// The model's preset letter: E (CNN) or K (transformer), the F8 menu's DLAA E / DLAA K; K until chosen, or
// GBMP_DLSS_PRESET's (test, any letter).
std::atomic<char> g_preset{0};
char g_featurePreset = 0;
char CurrentPreset() {
  char p = g_preset.load();
  if (!p) {
    const char* v = std::getenv("GBMP_DLSS_PRESET");
    p = v && *v >= 'A' && *v <= 'O' ? *v : 'K';
    g_preset = p;
  }
  return p;
}

GbmpDlssImage Image(VkDevice device, const plume::RenderTexture* texture, std::vector<VkImageView>& views) {
  auto* vk = static_cast<const plume::VulkanTexture*>(texture);
  VkImageViewCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  info.image = vk->vk;
  info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  info.format = vk->imageFormat;
  info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  VkImageView view = VK_NULL_HANDLE;
  vkCreateImageView(device, &info, nullptr, &view);
  views.push_back(view);
  return {view, vk->vk, vk->imageFormat, uint32_t(vk->desc.width), uint32_t(vk->desc.height)};
}

}  // namespace

bool TakeTestShot() { return g_testShotWanted.exchange(false); }

char PresetLetter() { return CurrentPreset(); }
void SetPreset(char letter) {
  if (letter != CurrentPreset()) {
    g_preset = letter;
    REXLOG_INFO("video: DLSS preset {} asked for", letter);
  }
}

bool Available(plume::RenderDevice* device) {
  std::call_once(g_initOnce, [device] { Init(device); });
  return g_available;
}

bool Dispatch(plume::RenderDevice* device, plume::RenderCommandList* list, const fsr::Inputs& in) {
  if (!Available(device) || !in.color || !in.depth || !in.motion || !in.output) {
    return false;
  }
  ReadTestFile();
  auto* commandList = static_cast<plume::VulkanCommandList*>(list);
  commandList->endActiveRenderPass();
  VkCommandBuffer cb = commandList->vk;
  VkDevice vkDevice = static_cast<plume::VulkanDevice*>(device)->vk;
  FullBarrier(cb);

  std::vector<VkImageView>& views = g_views[g_dispatches++ % kViewSlots];
  for (VkImageView view : views) vkDestroyImageView(vkDevice, view, nullptr);
  views.clear();
  GbmpDlssEval eval = {};
  eval.color = Image(vkDevice, in.color, views);
  eval.depth = Image(vkDevice, in.depth, views);
  eval.motion = Image(vkDevice, in.motion, views);
  eval.output = Image(vkDevice, in.output, views);
  if (in.characters) eval.characters = Image(vkDevice, in.characters, views);
  eval.renderWidth = in.renderWidth, eval.renderHeight = in.renderHeight;
  eval.outputWidth = in.outputWidth, eval.outputHeight = in.outputHeight;
  eval.jitterX = in.jitterX, eval.jitterY = in.jitterY;
  eval.frameMs = in.frameMs;
  eval.motionScale = g_testMotion ? 1.0f : 0.0f;
  // History from before a pause (another upscaler ran meanwhile) is stale: start again.
  const auto now = std::chrono::steady_clock::now();
  const bool resumed = now - g_lastDispatch > std::chrono::milliseconds(100);
  g_lastDispatch = now;
  eval.reset = in.reset || resumed || g_testReset ? 1 : 0;
  eval.hdr = g_testHdr, eval.autoExposure = g_testAutoExposure, eval.depthInverted = in.depthInverted ? 1 : 0;
  eval.preset = CurrentPreset();
  const bool ok = LoadPlugin().evaluate(cb, &eval) != 0;
  FullBarrier(cb);
  return ok;
}

void Shutdown(plume::RenderDevice* device) {
  const Plugin& plugin = LoadPlugin();
  if (!plugin.shutdown) {
    return;
  }
  auto* vk = static_cast<plume::VulkanDevice*>(device);
  vkDeviceWaitIdle(vk->vk);
  plugin.shutdown(vk->vk);
  for (auto& slot : g_views) {
    for (VkImageView view : slot) vkDestroyImageView(vk->vk, view, nullptr);
    slot.clear();
  }
  g_available = false;
}

}  // namespace gbmp::dlss
