// SPDX-License-Identifier: MIT
// gbmp: the DLSS plugin (gbmp_dlss.dll, see gbmp_dlss_plugin.h): NVIDIA's NGX through its Vulkan API. Built
// apart from the GPL-3 game and linked with NVIDIA's nvsdk_ngx_d.lib (DLSS SDK, NVIDIA RTX SDKs license,
// deps/DLSS/LICENSE.txt); nvngx_dlss.dll is NVIDIA's, next to the game.
#include "gbmp_dlss_plugin.h"

#include <nvsdk_ngx_helpers_vk.h>
#include <nvsdk_ngx_vk.h>

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <initializer_list>

#define GBMP_DLSS_EXPORT extern "C" __declspec(dllexport)

namespace {

// (NGX wants a project id when the application has no id from NVIDIA: any GUID of ours)
constexpr const char* kProjectId = "6a0f3e5c-9b1d-4c7e-8f2a-3d5b7c9e1f40";

GbmpDlssLog g_log = nullptr;
NVSDK_NGX_Parameter* g_params = nullptr;
NVSDK_NGX_Handle* g_feature = nullptr;
bool g_available = false;
bool g_ngxUp = false;  // (NGX initialised: shut down at the end)
bool g_failed = false;  // feature creation failed: not tried again
uint32_t g_featureSize[4] = {};
int g_featureFlags = 0;
char g_featurePreset = 0;
VkDevice g_device = VK_NULL_HANDLE;
PFN_vkDeviceWaitIdle g_deviceWaitIdle = nullptr;
PFN_vkCmdPipelineBarrier g_cmdPipelineBarrier = nullptr;

void Log(int level, const char* format, ...) {
  if (!g_log) return;
  char text[512];
  va_list args;
  va_start(args, format);
  std::vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  g_log(level, text);
}

void FullBarrier(VkCommandBuffer cb) {
  VkMemoryBarrier barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
  g_cmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0,
                       nullptr, 0, nullptr);
}

NVSDK_NGX_PerfQuality_Value QualityFor(const GbmpDlssEval& e) {
  const float ratio = float(e.outputWidth) / float(e.renderWidth ? e.renderWidth : 1);
  if (ratio < 1.01f) return NVSDK_NGX_PerfQuality_Value_DLAA;
  if (ratio < 1.55f) return NVSDK_NGX_PerfQuality_Value_MaxQuality;
  if (ratio < 2.05f) return NVSDK_NGX_PerfQuality_Value_MaxPerf;
  return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
}

bool EnsureFeature(VkCommandBuffer cb, const GbmpDlssEval& e) {
  const int flags = (e.hdr ? NVSDK_NGX_DLSS_Feature_Flags_IsHDR : 0) | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes |
                    (e.autoExposure ? NVSDK_NGX_DLSS_Feature_Flags_AutoExposure : 0) |
                    (e.depthInverted ? NVSDK_NGX_DLSS_Feature_Flags_DepthInverted : 0);
  if (g_feature && g_featureSize[0] == e.renderWidth && g_featureSize[1] == e.renderHeight &&
      g_featureSize[2] == e.outputWidth && g_featureSize[3] == e.outputHeight && g_featureFlags == flags &&
      g_featurePreset == e.preset) {
    return true;
  }
  if (g_feature) {
    g_deviceWaitIdle(g_device);
    NVSDK_NGX_VULKAN_ReleaseFeature(g_feature);
    g_feature = nullptr;
  }
  if (g_failed) {
    return false;
  }
  // The model, the same for every quality mode: DLSS 310 would pick M / L (made for RTX 40/50's FP8) for
  // Performance / Ultra Performance, two to three times the cost on an RTX 30.
  g_featurePreset = e.preset >= 'A' && e.preset <= 'O' ? e.preset : 'K';
  const unsigned int preset = unsigned(g_featurePreset - 'A' + 1);
  for (const char* name : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA,
                           NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
                           NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced,
                           NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
                           NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance,
                           NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality}) {
    g_params->Set(name, preset);
  }
  NVSDK_NGX_DLSS_Create_Params create = {};
  create.Feature.InWidth = e.renderWidth;
  create.Feature.InHeight = e.renderHeight;
  create.Feature.InTargetWidth = e.outputWidth;
  create.Feature.InTargetHeight = e.outputHeight;
  create.Feature.InPerfQualityValue = QualityFor(e);
  create.InFeatureCreateFlags = flags;
  NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSS_EXT(cb, 1, 1, &g_feature, g_params, &create);
  if (NVSDK_NGX_FAILED(r) || !g_feature) {
    g_failed = true;
    g_feature = nullptr;
    Log(2, "DLSS feature %ux%u -> %ux%u not made (0x%08X)", e.renderWidth, e.renderHeight, e.outputWidth,
        e.outputHeight, unsigned(r));
    return false;
  }
  g_featureSize[0] = e.renderWidth, g_featureSize[1] = e.renderHeight;
  g_featureSize[2] = e.outputWidth, g_featureSize[3] = e.outputHeight;
  g_featureFlags = flags;
  unsigned int chosen = 0;
  g_params->Get(NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality, &chosen);
  Log(0, "DLSS feature %ux%u -> %ux%u (quality value %d, preset %c)", e.renderWidth, e.renderHeight,
      e.outputWidth, e.outputHeight, int(create.Feature.InPerfQualityValue), char('A' + chosen - 1));
  FullBarrier(cb);
  return true;
}

NVSDK_NGX_Resource_VK Resource(const GbmpDlssImage& image, bool readWrite) {
  const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  return NVSDK_NGX_Create_ImageView_Resource_VK(image.view, image.image, range, image.format, image.width,
                                                image.height, readWrite);
}

}  // namespace

GBMP_DLSS_EXPORT int32_t gbmp_dlss_abi(void) { return GBMP_DLSS_ABI; }

GBMP_DLSS_EXPORT int32_t gbmp_dlss_required_extensions(int32_t device, const char* const** names,
                                                       uint32_t* count) {
  unsigned int instanceCount = 0, deviceCount = 0;
  const char** instance = nullptr;
  const char** deviceNames = nullptr;
  *names = nullptr, *count = 0;
  if (NVSDK_NGX_FAILED(NVSDK_NGX_VULKAN_RequiredExtensions(&instanceCount, &instance, &deviceCount, &deviceNames))) {
    return 0;
  }
  *names = device ? deviceNames : instance;
  *count = device ? deviceCount : instanceCount;
  return 1;
}

GBMP_DLSS_EXPORT int32_t gbmp_dlss_init(VkInstance instance, VkPhysicalDevice physicalDevice, VkDevice device,
                                        PFN_vkGetInstanceProcAddr getInstanceProcAddr,
                                        PFN_vkGetDeviceProcAddr getDeviceProcAddr, const wchar_t* dataPath,
                                        GbmpDlssLog log) {
  g_log = log;
  g_device = device;
  g_deviceWaitIdle = reinterpret_cast<PFN_vkDeviceWaitIdle>(getDeviceProcAddr(device, "vkDeviceWaitIdle"));
  g_cmdPipelineBarrier =
      reinterpret_cast<PFN_vkCmdPipelineBarrier>(getDeviceProcAddr(device, "vkCmdPipelineBarrier"));
  if (!g_deviceWaitIdle || !g_cmdPipelineBarrier) {
    return 0;
  }
  NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_Init_with_ProjectID(kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0",
                                                            dataPath, instance, physicalDevice, device,
                                                            getInstanceProcAddr, getDeviceProcAddr);
  if (NVSDK_NGX_FAILED(r)) {
    Log(1, "DLSS off: NGX init failed (0x%08X; not an NVIDIA GPU, or the driver too old)", unsigned(r));
    return 0;
  }
  g_ngxUp = true;
  r = NVSDK_NGX_VULKAN_GetCapabilityParameters(&g_params);
  if (NVSDK_NGX_FAILED(r) || !g_params) {
    Log(1, "DLSS off: no NGX capability parameters (0x%08X)", unsigned(r));
    return 0;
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
    Log(1, "DLSS off: not offered here (init result 0x%08X, needs a newer driver %d: %u.%u)", unsigned(initResult),
        needsDriver, major, minor);
    return 0;
  }
  g_available = true;
  return 1;
}

GBMP_DLSS_EXPORT int32_t gbmp_dlss_evaluate(VkCommandBuffer cb, const GbmpDlssEval* e) {
  if (!g_available || !EnsureFeature(cb, *e)) {
    return 0;
  }
  NVSDK_NGX_Resource_VK color = Resource(e->color, false);
  NVSDK_NGX_Resource_VK depth = Resource(e->depth, false);
  NVSDK_NGX_Resource_VK motion = Resource(e->motion, false);
  NVSDK_NGX_Resource_VK output = Resource(e->output, true);
  NVSDK_NGX_Resource_VK characters{};
  if (e->characters.view) characters = Resource(e->characters, false);
  NVSDK_NGX_VK_DLSS_Eval_Params eval = {};
  eval.Feature.pInColor = &color;
  eval.Feature.pInOutput = &output;
  eval.pInDepth = &depth;
  eval.pInMotionVectors = &motion;
  if (e->characters.view) eval.pInBiasCurrentColorMask = &characters;
  eval.InJitterOffsetX = e->jitterX;
  eval.InJitterOffsetY = e->jitterY;
  eval.InRenderSubrectDimensions = {e->renderWidth, e->renderHeight};
  eval.InReset = e->reset ? 1 : 0;
  eval.InMVScaleX = e->motionScale;
  eval.InMVScaleY = e->motionScale;
  eval.InPreExposure = 1.0f;
  eval.InExposureScale = 1.0f;
  eval.InFrameTimeDeltaInMsec = e->frameMs;
  NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSS_EXT(cb, g_feature, g_params, &eval);
  static unsigned logged = 0;
  if (NVSDK_NGX_FAILED(r)) {
    if (logged++ < 5) Log(2, "DLSS evaluate failed (0x%08X)", unsigned(r));
    return 0;
  }
  return 1;
}

GBMP_DLSS_EXPORT void gbmp_dlss_shutdown(VkDevice device) {
  if (g_feature) {
    NVSDK_NGX_VULKAN_ReleaseFeature(g_feature);
    g_feature = nullptr;
  }
  if (g_params) {
    NVSDK_NGX_VULKAN_DestroyParameters(g_params);
    g_params = nullptr;
  }
  if (g_ngxUp) {
    NVSDK_NGX_VULKAN_Shutdown1(device);
  }
  g_ngxUp = false;
  g_available = false;
}
