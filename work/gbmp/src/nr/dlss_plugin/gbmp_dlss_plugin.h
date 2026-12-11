// SPDX-License-Identifier: MIT
// gbmp: the DLSS plugin's interface (gbmp_dlss.dll). The game itself has no NVIDIA code: when gbmp_dlss.dll is
// next to it (the launcher downloads it, with NVIDIA's nvngx_dlss.dll), dlss.cpp loads it and calls these C
// functions with plain Vulkan handles. The plugin holds NVIDIA's NGX library (DLSS SDK, NVIDIA RTX SDKs
// license) and is built and shipped apart from the GPL-3 game. This header is MIT so both sides may use it.
#pragma once

#include <stdint.h>

#include <vulkan/vulkan.h>

#ifdef __cplusplus
extern "C" {
#endif

// Raised on any change below: a plugin of another version is not used.
#define GBMP_DLSS_ABI 1

// level: 0 info, 1 warning, 2 error.
typedef void (*GbmpDlssLog)(int level, const char* text);

// An image the game made (a view of its first mip and layer, colour aspect).
typedef struct GbmpDlssImage {
  VkImageView view;
  VkImage image;
  VkFormat format;
  uint32_t width, height;
} GbmpDlssImage;

typedef struct GbmpDlssEval {
  // color, depth, motion, characters in SHADER_READ_ONLY layout, output in GENERAL; characters.view null: none.
  GbmpDlssImage color, depth, motion, output, characters;
  uint32_t renderWidth, renderHeight, outputWidth, outputHeight;
  float jitterX, jitterY;  // pixels, as applied to the draws
  float frameMs;
  float motionScale;  // 1: motion as given (previous minus current, in render pixels)
  int32_t reset;
  int32_t hdr, autoExposure, depthInverted;  // the feature's flags (a change makes it again)
  char preset;  // the model's preset letter ('E', 'K'...: a change makes the feature again)
} GbmpDlssEval;

// GBMP_DLSS_ABI of the plugin.
typedef int32_t (*GbmpDlssAbiFn)(void);
// The Vulkan extensions NGX wants on the instance (device 0) or the device (device 1), before they are made.
typedef int32_t (*GbmpDlssRequiredExtensionsFn)(int32_t device, const char* const** names, uint32_t* count);
// NGX up on this device; 1: DLSS offered (an RTX GPU, a driver new enough, nvngx_dlss.dll found). Once.
typedef int32_t (*GbmpDlssInitFn)(VkInstance instance, VkPhysicalDevice physicalDevice, VkDevice device,
                                  PFN_vkGetInstanceProcAddr getInstanceProcAddr,
                                  PFN_vkGetDeviceProcAddr getDeviceProcAddr, const wchar_t* dataPath,
                                  GbmpDlssLog log);
// Records DLSS into cb (outside a render pass; the caller's barriers around it). 1: recorded.
typedef int32_t (*GbmpDlssEvaluateFn)(VkCommandBuffer cb, const GbmpDlssEval* eval);
// The feature and NGX, the GPU idle.
typedef void (*GbmpDlssShutdownFn)(VkDevice device);

#ifdef __cplusplus
}
#endif
