// gbmp: AMD FSR 3.1 through ffx-api (see fsr.h). GPL-3.0-or-later like the rest of src/nr; the API
// headers and the two DLLs are AMD's, MIT (deps/FidelityFX-SDK/docs/license.md).
#include "fsr.h"

#include <rex/logging/log_category.h>

#include <plume_render_interface.h>
#include <plume_vulkan.h>

#include <ffx_api.h>
#include <ffx_api_loader.h>
#include <ffx_upscale.h>
#include <vk/ffx_api_vk.h>

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <cstring>
#include <string>
#include <vector>

namespace gbmp::fsr {
namespace {

std::once_flag g_loadOnce;
bool g_loaded = false;
ffxFunctions g_ffx = {};
ffxContext g_context = nullptr;
uint32_t g_contextRender[2] = {}, g_contextOutput[2] = {};
bool g_failed = false;  // context creation failed: not tried again

void Message(uint32_t type, const wchar_t* message) {
  std::string text;
  for (const wchar_t* p = message; p && *p; p++) {
    text += *p < 128 ? char(*p) : '?';
  }
  if (type == FFX_API_MESSAGE_TYPE_ERROR) {
    REXLOG_ERROR("video: FSR: {}", text);
  } else {
    REXLOG_WARN("video: FSR: {}", text);
  }
}

void Load() {
  HMODULE module = LoadLibraryW(L"amd_fidelityfx_loader_vk.dll");
  if (!module) {
    REXLOG_WARN("video: FSR off: amd_fidelityfx_loader_vk.dll not found next to the executable");
    return;
  }
  // (ffx_api_loader.h's ffxLoadFunctions does this only where _WINDOWS is defined: MSBuild's, not ours)
  g_ffx.CreateContext = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(module, "ffxCreateContext"));
  g_ffx.DestroyContext = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(module, "ffxDestroyContext"));
  g_ffx.Configure = reinterpret_cast<PfnFfxConfigure>(GetProcAddress(module, "ffxConfigure"));
  g_ffx.Query = reinterpret_cast<PfnFfxQuery>(GetProcAddress(module, "ffxQuery"));
  g_ffx.Dispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(module, "ffxDispatch"));
  g_loaded = g_ffx.CreateContext && g_ffx.DestroyContext && g_ffx.Dispatch && g_ffx.Query;
  if (!g_loaded) {
    REXLOG_WARN("video: FSR off: amd_fidelityfx_loader_vk.dll lacks the ffx-api entry points");
  }
}

FfxApiResource Resource(const plume::RenderTexture* texture, uint32_t state, bool uav) {
  FfxApiResource r = {};
  if (!texture) {
    return r;
  }
  auto* vk = static_cast<const plume::VulkanTexture*>(texture);
  r.resource = vk->vk;
  r.state = state;
  r.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
  r.description.format = ffxApiGetSurfaceFormatVK(vk->imageFormat);
  r.description.width = vk->desc.width;
  r.description.height = vk->desc.height;
  r.description.depth = 1;
  r.description.mipCount = 1;
  r.description.flags = 0;
  r.description.usage = uav ? FFX_API_RESOURCE_USAGE_UAV : FFX_API_RESOURCE_USAGE_READ_ONLY;
  return r;
}

// Everything before (the game's draws, our motion pass) done before FSR's compute reads, and FSR's
// writes before what follows: plume's own barriers name graphics and copy stages only.
void FullBarrier(VkCommandBuffer cb) {
  VkMemoryBarrier barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &barrier, 0,
                       nullptr, 0, nullptr);
}

bool EnsureContext(plume::RenderDevice* device, const Inputs& in) {
  if (g_context && g_contextRender[0] == in.renderWidth && g_contextRender[1] == in.renderHeight &&
      g_contextOutput[0] == in.outputWidth && g_contextOutput[1] == in.outputHeight) {
    return true;
  }
  auto* vkDevice = static_cast<plume::VulkanDevice*>(device);
  if (g_context) {
    vkDeviceWaitIdle(vkDevice->vk);  // (its resources may be in frames still in flight)
    g_ffx.DestroyContext(&g_context, nullptr);
    g_context = nullptr;
  }
  if (g_failed) {
    return false;
  }
  // The upscaler's shaders take derivatives in compute (SPV_KHR_compute_shader_derivatives): a device
  // without the extension (Intel Iris Xe's Vulkan driver) crashes in the context's pipeline creation.
  {
    uint32_t count = 0;
    vkEnumerateDeviceExtensionProperties(vkDevice->physicalDevice, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateDeviceExtensionProperties(vkDevice->physicalDevice, nullptr, &count, extensions.data());
    bool derivatives = false;
    for (const VkExtensionProperties& e : extensions) {
      derivatives |= std::strcmp(e.extensionName, VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME) == 0 ||
                     std::strcmp(e.extensionName, VK_NV_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME) == 0;
    }
    if (!derivatives) {
      REXLOG_WARN("video: FSR off: the GPU's Vulkan driver lacks VK_KHR_compute_shader_derivatives");
      g_failed = true;
      return false;
    }
  }
  ffxCreateBackendVKDesc backend = {};
  backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
  backend.deviceContext.vkDevice = vkDevice->vk;
  backend.deviceContext.vkPhysicalDevice = vkDevice->physicalDevice;
  backend.deviceContext.vkDeviceProcAddr = vkGetDeviceProcAddr;
  ffxCreateContextDescUpscaleVersion version = {};
  version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
  version.version = FFX_UPSCALER_VERSION;
  version.header.pNext = &backend.header;
  ffxCreateContextDescUpscale desc = {};
  desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
  desc.header.pNext = &version.header;
  desc.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED |
               FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
  desc.maxRenderSize = {in.renderWidth, in.renderHeight};
  desc.maxUpscaleSize = {in.outputWidth, in.outputHeight};
  desc.fpMessage = Message;
  ffxReturnCode_t rc = g_ffx.CreateContext(&g_context, &desc.header, nullptr);
  if (rc != FFX_API_RETURN_OK || !g_context) {
    REXLOG_ERROR("video: FSR context {}x{} -> {}x{} not made (ffx-api error {}): FSR off", in.renderWidth,
                 in.renderHeight, in.outputWidth, in.outputHeight, rc);
    g_context = nullptr;
    g_failed = true;
    return false;
  }
  g_contextRender[0] = in.renderWidth, g_contextRender[1] = in.renderHeight;
  g_contextOutput[0] = in.outputWidth, g_contextOutput[1] = in.outputHeight;
  ffxQueryGetProviderVersion provider = {};
  provider.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
  g_ffx.Query(&g_context, &provider.header);
  REXLOG_INFO("video: FSR context {}x{} -> {}x{}, provider {}", in.renderWidth, in.renderHeight, in.outputWidth,
              in.outputHeight, provider.versionName ? provider.versionName : "?");
  return true;
}

float Halton(uint32_t index, uint32_t base) {
  float f = 1.0f, r = 0.0f;
  for (uint32_t i = index; i > 0; i /= base) {
    f /= float(base);
    r += f * float(i % base);
  }
  return r;
}

}  // namespace

bool Available() {
  std::call_once(g_loadOnce, Load);
  return g_loaded && !g_failed;
}

void Jitter(uint64_t index, uint32_t renderWidth, uint32_t outputWidth, float& x, float& y) {
  const float ratio = renderWidth ? float(outputWidth) / float(renderWidth) : 1.0f;
  const uint32_t phases = std::max(1u, uint32_t(std::ceil(8.0f * ratio * ratio)));
  const uint32_t i = uint32_t(index % phases) + 1;
  x = Halton(i, 2) - 0.5f;
  y = Halton(i, 3) - 0.5f;
}

bool Dispatch(plume::RenderDevice* device, plume::RenderCommandList* list, const Inputs& in) {
  if (!Available() || !in.color || !in.depth || !in.motion || !in.output || !EnsureContext(device, in)) {
    return false;
  }
  auto* commandList = static_cast<plume::VulkanCommandList*>(list);
  commandList->endActiveRenderPass();
  VkCommandBuffer cb = commandList->vk;
  FullBarrier(cb);

  const uint32_t read = FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ;
  const uint32_t uav = FFX_API_RESOURCE_STATE_UNORDERED_ACCESS;
  bool reactive = in.opaque && in.reactive && in.reactiveMode > 0;
  if (reactive) {
    ffxDispatchDescUpscaleGenerateReactiveMask mask = {};
    mask.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE_GENERATEREACTIVEMASK;
    mask.commandList = cb;
    mask.colorOpaqueOnly = Resource(in.opaque, read, false);
    mask.colorPreUpscale = Resource(in.color, read, false);
    mask.outReactive = Resource(in.reactive, uav, true);
    mask.renderSize = {in.renderWidth, in.renderHeight};
    mask.scale = 1.0f;
    mask.cutoffThreshold = 0.2f;
    mask.binaryValue = 0.9f;
    mask.flags = in.reactiveMode >= 2 ? 0
                                      : FFX_UPSCALE_AUTOREACTIVEFLAGS_APPLY_TONEMAP |
                                            FFX_UPSCALE_AUTOREACTIVEFLAGS_USE_COMPONENTS_MAX;
    if (g_ffx.Dispatch(&g_context, &mask.header) != FFX_API_RETURN_OK) {
      reactive = false;
    }
    FullBarrier(cb);
  }

  ffxDispatchDescUpscale d = {};
  d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
  d.commandList = cb;
  d.color = Resource(in.color, read, false);
  d.depth = Resource(in.depth, read, false);
  d.motionVectors = Resource(in.motion, read, false);
  if (reactive) {
    d.reactive = Resource(in.reactive, uav, false);
  }
  d.output = Resource(in.output, uav, true);
  d.jitterOffset = {in.jitterX, in.jitterY};
  d.motionVectorScale = {1.0f, 1.0f};
  d.renderSize = {in.renderWidth, in.renderHeight};
  d.upscaleSize = {in.outputWidth, in.outputHeight};
  d.enableSharpening = in.sharpness > 0.0f;
  d.sharpness = std::min(in.sharpness, 1.0f);
  d.frameTimeDelta = in.frameMs;
  d.preExposure = 1.0f;
  d.reset = in.reset;
  // (as the camera has them: FFX_UPSCALE_ENABLE_DEPTH_INVERTED tells the reversed depth)
  d.cameraNear = in.cameraNear;
  d.cameraFar = in.cameraFar;
  d.cameraFovAngleVertical = in.fovY;
  d.viewSpaceToMetersFactor = 1.0f;
  d.flags = 0;
  ffxReturnCode_t rc = g_ffx.Dispatch(&g_context, &d.header);
  FullBarrier(cb);
  if (rc != FFX_API_RETURN_OK) {
    static int logged = 0;
    if (logged++ < 5) {
      REXLOG_ERROR("video: FSR dispatch failed (ffx-api error {})", rc);
    }
    return false;
  }
  return true;
}

void Shutdown(plume::RenderDevice* device) {
  if (g_context) {
    vkDeviceWaitIdle(static_cast<plume::VulkanDevice*>(device)->vk);
    g_ffx.DestroyContext(&g_context, nullptr);
    g_context = nullptr;
  }
}

}  // namespace gbmp::fsr
