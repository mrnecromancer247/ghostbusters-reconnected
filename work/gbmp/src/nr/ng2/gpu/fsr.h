// gbmp: AMD FSR 3.1 upscaling / anti-aliasing for the native renderer, through AMD's ffx-api
// (deps/FidelityFX-SDK, MIT: amd_fidelityfx_loader_vk.dll + amd_fidelityfx_upscaler_vk.dll next to the
// executable). video.cpp decides what goes in (the scene's colour, depth, motion vectors, jitter); this
// file only talks to the API, on the render thread, with the frame's real Vulkan command list.
#pragma once

#include <cstdint>

namespace plume {
struct RenderDevice;
struct RenderCommandList;
struct RenderTexture;
}  // namespace plume

namespace gbmp::fsr {

struct Inputs {
  // All at render resolution but the output; textures in SHADER_READ but reactive and output (GENERAL).
  const plume::RenderTexture* color = nullptr;     // the scene with its effects (HDR)
  const plume::RenderTexture* opaque = nullptr;    // the scene before its effects (optional: reactive mask)
  const plume::RenderTexture* depth = nullptr;     // R32_FLOAT, reversed (near 1, far 0)
  const plume::RenderTexture* motion = nullptr;    // R16G16_FLOAT, previous minus current, in pixels
  const plume::RenderTexture* reactive = nullptr;  // R8_UNORM, made here from opaque and color
  // How the reactive mask is made: 0 none, 1 soft (tonemapped difference, history kept where little changed),
  // 2 full (any change over 0.2 marked 0.9: little history there).
  int reactiveMode = 1;
  // The characters' mask (optional, R8_UNORM, SHADER_READ): FSR's transparency-and-composition mask, or its
  // reactive mask in place of the one made from opaque (charactersReactive); DLSS's bias-current-colour mask.
  const plume::RenderTexture* characters = nullptr;
  bool charactersReactive = false;
  const plume::RenderTexture* output = nullptr;    // display resolution, same format as color
  uint32_t renderWidth = 0, renderHeight = 0;
  uint32_t outputWidth = 0, outputHeight = 0;
  float jitterX = 0, jitterY = 0;  // pixels, as applied to the draws
  float frameMs = 16.7f;
  bool reset = false;
  float sharpness = 0;  // 0: no RCAS pass
  float cameraNear = 0.25f, cameraFar = 2500.0f, fovY = 1.0f;
  bool depthInverted = true;  // (test: FFX_UPSCALE_ENABLE_DEPTH_INVERTED; a change makes the context again)
  bool fsr4 = true;  // the newest FSR the GPU runs (4 on Radeon RX 6000 and later, else 3.1); false: FSR 3.1
  bool debugView = false;  // (test: FSR's own debug view in the output; the context has checking on then)
  bool debugRed = false;   // (test: the output cleared to red after FSR, to see whether it is what is shown)
};

// The DLLs, loaded once (false and logged when missing).
bool Available();
// Records the upscale into list (a plume Vulkan command list, render pass ended here). False on failure.
bool Dispatch(plume::RenderDevice* device, plume::RenderCommandList* list, const Inputs& in);

// The FSR version the context runs ("4.1.2", "3.1.6"; empty before the first dispatch), for the F8 menu.
const char* ProviderName();
// FSR 4 offered by the library for this GPU (its version list, asked once by the F8 menu), logged.
bool Fsr4Supported(plume::RenderDevice* device);
// The context, after the GPU is idle (device teardown).
void Shutdown(plume::RenderDevice* device);

// The jitter for frame index (pixels, -0.5..0.5): Halton(2, 3) over phases, as ffx-api's own query.
void Jitter(uint64_t index, uint32_t renderWidth, uint32_t outputWidth, float& x, float& y);

}  // namespace gbmp::fsr
