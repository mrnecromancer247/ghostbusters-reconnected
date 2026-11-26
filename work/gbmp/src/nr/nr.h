// gbmp - native renderer (stage 1): the parts the D3D hooks call into.
//
// The hooks live in gbmp_d3dtrace.cpp (one REX_HOOK_RAW per guest function); with gbmp.nr_window set they
// also hand the calls to the native renderer, which draws in a window of its own beside the emulated one.
#pragma once

#include <cstdint>

namespace gbmp::nr {

// gbmp.nr_window: the native renderer's comparison window is on.
bool Enabled();

// The guest's D3D Swap: a frame is done (game thread).
void OnSwap(uint32_t frontBuffer);

// A shader object set on the device for the first time, with its container rebuilt from the XG object
// (header copy + microcode, as gbmp_d3dtrace reads it): looked up in the shader cache by its XXH3.
void OnShaderSeen(bool pixel, const uint8_t* header, uint32_t headerSize, const uint8_t* code, uint32_t codeSize);

}  // namespace gbmp::nr
