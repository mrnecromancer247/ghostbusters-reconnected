// gbmp: NVIDIA DLSS through NGX's Vulkan API (see dlss.h). GPL-3.0-or-later like the rest of src/nr; the NGX
// headers, nvsdk_ngx_d.lib and nvngx_dlss.dll are NVIDIA's (deps/DLSS/LICENSE.txt, NVIDIA RTX SDKs license).
#include "dlss.h"

#include <rex/logging/log_category.h>

#include <plume_render_interface.h>
#include <plume_vulkan.h>

#include "plume_dlss/render/plume_dlss.h"

#include <nvsdk_ngx_vk.h>
#include <nvsdk_ngx_helpers_vk.h>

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

namespace plume::DLSS {

std::unordered_set<std::string> getRequiredInstanceExtensionsVulkan() {
  std::unordered_set<std::string> names;
  unsigned int instanceCount = 0, deviceCount = 0;
  const char** instance = nullptr;
  const char** device = nullptr;
  if (NVSDK_NGX_SUCCEED(NVSDK_NGX_VULKAN_RequiredExtensions(&instanceCount, &instance, &deviceCount, &device))) {
    for (unsigned int i = 0; i < instanceCount; i++) names.insert(instance[i]);
  }
  return names;
}

std::unordered_set<std::string> getRequiredDeviceExtensionsVulkan(VulkanDevice*) {
  std::unordered_set<std::string> names;
  unsigned int instanceCount = 0, deviceCount = 0;
  const char** instance = nullptr;
  const char** device = nullptr;
  if (NVSDK_NGX_SUCCEED(NVSDK_NGX_VULKAN_RequiredExtensions(&instanceCount, &instance, &deviceCount, &device))) {
    for (unsigned int i = 0; i < deviceCount; i++) names.insert(device[i]);
  }
  return names;
}

}  // namespace plume::DLSS

namespace gbmp::dlss {
namespace {

// (NGX wants a project id when the application has no id from NVIDIA: any GUID of ours)
constexpr const char* kProjectId = "6a0f3e5c-9b1d-4c7e-8f2a-3d5b7c9e1f40";

std::once_flag g_initOnce;
bool g_available = false;
NVSDK_NGX_Parameter* g_params = nullptr;
NVSDK_NGX_Handle* g_feature = nullptr;
uint32_t g_featureSize[4] = {};
int g_featureFlags = 0;
bool g_failed = false;  // feature creation failed: not tried again
std::chrono::steady_clock::time_point g_lastDispatch;

// Image views NGX reads through, made each dispatch and destroyed some frames later (the images may change).
constexpr uint32_t kViewSlots = 4;
std::array<std::vector<VkImageView>, kViewSlots> g_views;
uint64_t g_dispatches = 0;

const char* ResultText(NVSDK_NGX_Result r) {
  return NVSDK_NGX_SUCCEED(r) ? "ok" : "failed";
}

void FullBarrier(VkCommandBuffer cb) {
  VkMemoryBarrier barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0,
                       nullptr, 0, nullptr);
}

void Init(plume::RenderDevice* device) {
  auto* vk = static_cast<plume::VulkanDevice*>(device);
  std::error_code ec;
  std::filesystem::path dataPath = std::filesystem::temp_directory_path(ec) / "gbmp_ngx";
  std::filesystem::create_directories(dataPath, ec);
  NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_Init_with_ProjectID(
      kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", dataPath.wstring().c_str(), vk->renderInterface->instance,
      vk->physicalDevice, vk->vk, vkGetInstanceProcAddr, vkGetDeviceProcAddr);
  if (NVSDK_NGX_FAILED(r)) {
    REXLOG_WARN("video: DLSS off: NGX init failed (0x{:08X}; not an NVIDIA GPU, or the driver too old)",
                uint32_t(r));
    return;
  }
  r = NVSDK_NGX_VULKAN_GetCapabilityParameters(&g_params);
  if (NVSDK_NGX_FAILED(r) || !g_params) {
    REXLOG_WARN("video: DLSS off: no NGX capability parameters (0x{:08X})", uint32_t(r));
    return;
  }
  int available = 0, needsDriver = 0;
  unsigned int major = 0, minor = 0;
  g_params->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);
  g_params->Get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needsDriver);
  g_params->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &major);
  g_params->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &minor);
  if (!available) {
    int initResult = 0;
    g_params->Get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &initResult);
    REXLOG_WARN("video: DLSS off: not offered here (init result 0x{:08X}, needs a newer driver {}: {}.{})",
                uint32_t(initResult), needsDriver, major, minor);
    return;
  }
  g_available = true;
  REXLOG_INFO("video: DLSS available (NGX on {})", vk->description.name);
}

NVSDK_NGX_PerfQuality_Value QualityFor(const fsr::Inputs& in) {
  const float ratio = float(in.outputWidth) / float(std::max(in.renderWidth, 1u));
  if (ratio < 1.01f) return NVSDK_NGX_PerfQuality_Value_DLAA;
  if (ratio < 1.55f) return NVSDK_NGX_PerfQuality_Value_MaxQuality;
  if (ratio < 2.05f) return NVSDK_NGX_PerfQuality_Value_MaxPerf;
  return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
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

bool EnsureFeature(plume::RenderDevice* device, VkCommandBuffer cb, const fsr::Inputs& in) {
  ReadTestFile();
  const int flags = (g_testHdr ? NVSDK_NGX_DLSS_Feature_Flags_IsHDR : 0) | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes |
                    (g_testAutoExposure ? NVSDK_NGX_DLSS_Feature_Flags_AutoExposure : 0) |
                    (in.depthInverted ? NVSDK_NGX_DLSS_Feature_Flags_DepthInverted : 0);
  if (g_feature && g_featureSize[0] == in.renderWidth && g_featureSize[1] == in.renderHeight &&
      g_featureSize[2] == in.outputWidth && g_featureSize[3] == in.outputHeight && g_featureFlags == flags) {
    return true;
  }
  if (g_feature) {
    vkDeviceWaitIdle(static_cast<plume::VulkanDevice*>(device)->vk);
    NVSDK_NGX_VULKAN_ReleaseFeature(g_feature);
    g_feature = nullptr;
  }
  if (g_failed) {
    return false;
  }
  // The model: DLSS 310 picks preset K (transformer) for DLAA / Quality / Balanced but M and L (the second
  // transformer generation, made for RTX 40/50's FP8) for Performance / Ultra Performance, two to three times the
  // cost on an RTX 30 (8 ms against 4 at 4K out on a 3070 Laptop): K for all here. GBMP_DLSS_PRESET=E..M: that one
  // for all (test).
  {
    unsigned int preset = NVSDK_NGX_DLSS_Hint_Render_Preset_K;
    if (const char* v = std::getenv("GBMP_DLSS_PRESET"); v && *v >= 'A' && *v <= 'O') {
      preset = unsigned(*v - 'A' + 1);
    }
    for (const char* name : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA,
                             NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
                             NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,
                             NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
                             NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance,
                             NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality}) {
      g_params->Set(name, preset);
    }
  }
  NVSDK_NGX_DLSS_Create_Params create = {};
  create.Feature.InWidth = in.renderWidth;
  create.Feature.InHeight = in.renderHeight;
  create.Feature.InTargetWidth = in.outputWidth;
  create.Feature.InTargetHeight = in.outputHeight;
  create.Feature.InPerfQualityValue = QualityFor(in);
  create.InFeatureCreateFlags = flags;
  NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSS_EXT(cb, 1, 1, &g_feature, g_params, &create);
  if (NVSDK_NGX_FAILED(r) || !g_feature) {
    g_failed = true;
    g_feature = nullptr;
    REXLOG_ERROR("video: DLSS feature {}x{} -> {}x{} not made (0x{:08X})", in.renderWidth, in.renderHeight,
                 in.outputWidth, in.outputHeight, uint32_t(r));
    return false;
  }
  g_featureSize[0] = in.renderWidth, g_featureSize[1] = in.renderHeight;
  g_featureSize[2] = in.outputWidth, g_featureSize[3] = in.outputHeight;
  g_featureFlags = flags;
  unsigned int preset = 0;
  g_params->Get(NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality, &preset);
  REXLOG_INFO("video: DLSS feature {}x{} -> {}x{} (quality value {}, preset {})", in.renderWidth, in.renderHeight,
              in.outputWidth, in.outputHeight, int(create.Feature.InPerfQualityValue), char('A' + preset - 1));
  FullBarrier(cb);
  return true;
}

NVSDK_NGX_Resource_VK Resource(VkDevice device, const plume::RenderTexture* texture, bool readWrite,
                               std::vector<VkImageView>& views) {
  auto* vk = static_cast<const plume::VulkanTexture*>(texture);
  VkImageViewCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  info.image = vk->vk;
  info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  info.format = vk->imageFormat;
  info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  VkImageView view = VK_NULL_HANDLE;
  vkCreateImageView(device, &info, nullptr, &view);
  views.push_back(view);
  return NVSDK_NGX_Create_ImageView_Resource_VK(view, vk->vk, info.subresourceRange, vk->imageFormat,
                                                uint32_t(vk->desc.width), uint32_t(vk->desc.height), readWrite);
}

}  // namespace

bool TakeTestShot() { return g_testShotWanted.exchange(false); }

bool Available(plume::RenderDevice* device) {
  std::call_once(g_initOnce, [device] { Init(device); });
  return g_available;
}

bool Dispatch(plume::RenderDevice* device, plume::RenderCommandList* list, const fsr::Inputs& in) {
  if (!Available(device) || !in.color || !in.depth || !in.motion || !in.output) {
    return false;
  }
  auto* commandList = static_cast<plume::VulkanCommandList*>(list);
  commandList->endActiveRenderPass();
  VkCommandBuffer cb = commandList->vk;
  VkDevice vkDevice = static_cast<plume::VulkanDevice*>(device)->vk;
  FullBarrier(cb);
  if (!EnsureFeature(device, cb, in)) {
    return false;
  }

  std::vector<VkImageView>& views = g_views[g_dispatches++ % kViewSlots];
  for (VkImageView view : views) vkDestroyImageView(vkDevice, view, nullptr);
  views.clear();
  NVSDK_NGX_Resource_VK color = Resource(vkDevice, in.color, false, views);
  NVSDK_NGX_Resource_VK depth = Resource(vkDevice, in.depth, false, views);
  NVSDK_NGX_Resource_VK motion = Resource(vkDevice, in.motion, false, views);
  NVSDK_NGX_Resource_VK output = Resource(vkDevice, in.output, true, views);

  NVSDK_NGX_VK_DLSS_Eval_Params eval = {};
  eval.Feature.pInColor = &color;
  eval.Feature.pInOutput = &output;
  eval.pInDepth = &depth;
  eval.pInMotionVectors = &motion;
  eval.InJitterOffsetX = in.jitterX;
  eval.InJitterOffsetY = in.jitterY;
  eval.InRenderSubrectDimensions = {in.renderWidth, in.renderHeight};
  // History from before a pause (another upscaler ran meanwhile) is stale: start again.
  const auto now = std::chrono::steady_clock::now();
  const bool resumed = now - g_lastDispatch > std::chrono::milliseconds(100);
  g_lastDispatch = now;
  eval.InReset = in.reset || resumed || g_testReset ? 1 : 0;
  eval.InMVScaleX = g_testMotion ? 1.0f : 0.0f;
  eval.InMVScaleY = g_testMotion ? 1.0f : 0.0f;
  eval.InPreExposure = 1.0f;
  eval.InExposureScale = 1.0f;
  eval.InFrameTimeDeltaInMsec = in.frameMs;
  NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSS_EXT(cb, g_feature, g_params, &eval);
  FullBarrier(cb);
  static uint32_t logged = 0;
  if (NVSDK_NGX_FAILED(r)) {
    if (logged++ < 5) REXLOG_ERROR("video: DLSS evaluate failed (0x{:08X})", uint32_t(r));
    return false;
  }
  return true;
}

void Shutdown(plume::RenderDevice* device) {
  if (!g_available && !g_params) {
    return;
  }
  auto* vk = static_cast<plume::VulkanDevice*>(device);
  vkDeviceWaitIdle(vk->vk);
  if (g_feature) {
    NVSDK_NGX_VULKAN_ReleaseFeature(g_feature);
    g_feature = nullptr;
  }
  for (auto& slot : g_views) {
    for (VkImageView view : slot) vkDestroyImageView(vk->vk, view, nullptr);
    slot.clear();
  }
  if (g_params) {
    NVSDK_NGX_VULKAN_DestroyParameters(g_params);
    g_params = nullptr;
  }
  NVSDK_NGX_VULKAN_Shutdown1(vk->vk);
  g_available = false;
}

}  // namespace gbmp::dlss
