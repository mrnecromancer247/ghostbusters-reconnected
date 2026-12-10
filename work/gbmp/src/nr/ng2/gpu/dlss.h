// gbmp: NVIDIA DLSS (super resolution / DLAA) for the native renderer, through NGX's Vulkan API
// (deps/DLSS, NVIDIA RTX SDKs license: nvsdk_ngx_d.lib linked, nvngx_dlss.dll next to the executable).
// The same inputs as FSR (fsr.h: video.cpp makes them); this file only talks to NGX, on the render thread,
// with the frame's real Vulkan command list.
#pragma once

#include "fsr.h"

namespace gbmp::dlss {

// NGX up on this device and DLSS offered (an RTX GPU, a driver new enough, the DLL found); once, logged.
bool Available(plume::RenderDevice* device);
// Records DLSS into list (render pass ended here). in.reactive, the camera values and sharpness are not used.
bool Dispatch(plume::RenderDevice* device, plume::RenderCommandList* list, const fsr::Inputs& in);
// The feature and NGX, after the GPU is idle (device teardown).
void Shutdown(plume::RenderDevice* device);
// (test: dlss_test.txt's fifth number changed: a screenshot of the game asked for)
bool TakeTestShot();

}  // namespace gbmp::dlss
