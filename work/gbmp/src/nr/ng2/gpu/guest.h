// ng2 - Ninja Gaiden II static recompilation
//
// Reading guest memory from the renderer: big-endian loads from virtual and
// physical addresses.

#pragma once

#include <cstdint>

#include <rex/memory/mapped_ptr.h>
#include <rex/types.h>

namespace ng2::guest {

// gbmp: the guest's virtual memory base, set by the D3D hooks (their `base`) before any call into the
// renderer; addresses map as the recompiled code maps them (rex::memory::GuestPtr: the 0xE0000000 heap's
// host offset included). Physical addresses are read through their 0xA0000000 view.
inline uint8_t* g_virtualBase = nullptr;

inline uint8_t* Virtual(uint32_t address) {
  return rex::memory::GuestPtr<uint8_t*>(g_virtualBase, address);
}

inline uint8_t* Physical(uint32_t address) {
  return Virtual(0xA0000000u | (address & 0x1FFFFFFF));
}

inline uint32_t Load32(uint32_t address) {
  return rex::byte_swap(*reinterpret_cast<const uint32_t*>(Virtual(address)));
}

inline uint16_t Load16(uint32_t address) {
  return rex::byte_swap(*reinterpret_cast<const uint16_t*>(Virtual(address)));
}

inline int32_t LoadS32(uint32_t address) {
  return int32_t(Load32(address));
}

inline float LoadFloat(uint32_t address) {
  uint32_t bits = Load32(address);
  float value;
  __builtin_memcpy(&value, &bits, sizeof(value));
  return value;
}

// D3D device fields. gbmp: our XDK 2.0.7978 device (reports/d3d_map.md) is NG2's (6683) up to about
// 11000 bytes and 12-16 bytes further on above; NG2's values in the comments.
namespace device {
constexpr uint32_t kDeclaration = 0x2E30;    // D3DVertexDeclaration* (NG2 0x2E24)
constexpr uint32_t kIndexBuffer = 0x309C;    // D3DIndexBuffer* (NG2 0x308C)
constexpr uint32_t kRenderTargets = 0x30A0;  // 4 x D3DSurface* (NG2 0x3090)
constexpr uint32_t kDepthStencil = 0x30B0;   // D3DSurface* (NG2 0x30A0)
constexpr uint32_t kStreamStrides = 0x30F8;  // bytes, one per stream (NG2 0x30E8)
constexpr uint32_t kPixelShader = 0x319C;    // (NG2 0x318C)
constexpr uint32_t kVertexShader = 0x31A0;   // (NG2 0x3190)
constexpr uint32_t kFrontFormat = 0x3528;    // front buffer D3DFORMAT (NG2 0x3518)
constexpr uint32_t kGamma = 0x3A9C;          // gamma table, 3 x 256 u16 (NG2 0x3A8C)
}  // namespace device

// A texture's GPUTEXTURE_FETCH_CONSTANT (6 dwords) sits at +28.
constexpr uint32_t kTextureFetchConstant = 28;

}  // namespace ng2::guest
