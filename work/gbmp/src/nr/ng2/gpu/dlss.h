// gbmp: NVIDIA DLSS (super resolution / DLAA) for the native renderer, through the DLSS plugin gbmp_dlss.dll
// (src/nr/dlss_plugin: NVIDIA's NGX library is there, none in the game itself; no plugin, no DLSS).
// The same inputs as FSR (fsr.h: video.cpp makes them); on the render thread, with the frame's real Vulkan
// command list.
#pragma once

#include "fsr.h"

namespace gbmp::dlss {

// The plugin there, NGX up on this device and DLSS offered (an RTX GPU, a driver new enough, nvngx_dlss.dll
// found); once, logged.
bool Available(plume::RenderDevice* device);
// Records DLSS into list (render pass ended here). in.reactive, the camera values and sharpness are not used.
bool Dispatch(plume::RenderDevice* device, plume::RenderCommandList* list, const fsr::Inputs& in);
// The feature and NGX, after the GPU is idle (device teardown).
void Shutdown(plume::RenderDevice* device);
// (test: dlss_test.txt's fifth number changed: a screenshot of the game asked for)
bool TakeTestShot();
// The DLAA model's preset letter (E or K: the F8 menu's DLAA E / DLAA K); a new one remakes the feature.
char PresetLetter();
void SetPreset(char letter);

}  // namespace gbmp::dlss
