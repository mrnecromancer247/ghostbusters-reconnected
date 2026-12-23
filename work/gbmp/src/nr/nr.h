// gbmp - native renderer (stage 1): what the D3D hooks call.
//
// The hooks live in gbmp_d3dtrace.cpp (one REX_HOOK_RAW per guest function: they also feed the trace).
// With gbmp.nr_window set they hand each call, after the original ran, to ng2recomp's renderer
// (nr/ng2/gpu/video.cpp, GPL-3.0-or-later, (c) gamboozino and contributors), which draws into a
// comparison window beside the emulated one. Arguments as ng2recomp's d3d_hooks.cpp passes them.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace gbmp::nr {

// An achievement toast (toast_bitmap.cpp draws it; video.cpp queues and shows it). Two looks, after
// gbmp.buttons: Xbox 360 = the SDK's slide toast (a bar rising at the bottom centre), PlayStation = a PS3
// trophy notification (top right, fades in and out, bronze trophy, its own sound).
struct ToastText {
  std::string label, description;  // UTF-8
  std::string icon_path;           // PNG, empty: none
  uint32_t gamerscore = 0;
  bool playstation = false;
  bool platinum = false;  // achievement 141 (all the others): a platinum trophy in the PS3 look, "mythic" in the Xbox 360 one
};
constexpr float kToastSeconds = 5.0f;  // each toast in all
constexpr float kToastRestAge = 2.0f;  // an age at which the picture is at rest
// One frame of the toast at a toast age (scale 1 = 720p), straight-alpha RGBA.
bool RenderToastBitmap(const ToastText& toast, float scale, float age, std::vector<uint8_t>& rgba, uint32_t& width,
                       uint32_t& height);
// Whether the picture changes at this age (drawn again every frame then; otherwise the rest picture).
bool ToastAnimating(const ToastText& toast, float age);
// Where the picture is at an age in a swap chain of that size; false: not on screen.
bool PlaceToast(const ToastText& toast, float age, uint32_t swapWidth, uint32_t swapHeight, uint32_t width,
                uint32_t height, int32_t& x, int32_t& y);
// The unlock sound of the toast's look (ui.achievement_sound*), played on a sound thread of its own.
void PlayToastSound(const ToastText& toast);
// At the start, off the presenting thread: the audio device opened and GDI+ with its fonts set up, so the
// first toast does not stall the game.
void PrewarmToasts();
// video.cpp: shown one after another, 1 s (Xbox 360 look) or 3 s (PS3) after the unlock.
void PushAchievementToast(ToastText toast);

// The guest memory base (a hook's `base`), before any other call.
void SetGuestBase(uint8_t* base);

// gbmp.nr_window: the native renderer and its comparison window are on.
bool Enabled();
// The native renderer shows achievement toasts from now on (its watcher is registered at its first frame).
bool ToastsReady();

constexpr uint32_t kMaxClearRects = 64;  // (ng2::video::kMaxClearRects)

void OnSwap(uint32_t device, uint32_t frontBuffer);
void OnDraw(uint32_t device, uint32_t primitive, uint32_t startVertex, uint32_t count, bool indexed,
            uint32_t startIndex);
void OnBeginVertices(uint32_t device, uint32_t primitive, uint32_t vertexCount, uint32_t stride, uint32_t vertexData);
void OnBeginIndexedVertices(uint32_t device, uint32_t primitive, uint32_t baseVertex, uint32_t vertexCount,
                            uint32_t indexCount, bool wideIndices, uint32_t stride, uint32_t indexData,
                            uint32_t vertexData);
void OnClear(uint32_t device, uint32_t rectCount, const int32_t (*rects)[4], uint32_t flags, uint32_t color, float z,
             uint32_t stencil);
void OnResolve(uint32_t device, uint32_t flags, uint32_t sourceRect, uint32_t destTexture, uint32_t destPoint,
               uint32_t clearColor, float clearZ, uint32_t clearStencil);
// Predicated tiling: the tile rects' extent from BeginTiling, 0 x 0 after EndTiling.
void OnTilingExtent(uint32_t width, uint32_t height);
// Shader constants written into the command buffer (filled after the call; read at the next draw).
void OnInlineShaderConstants(uint32_t first, uint32_t count, uint32_t address);
// A draw call's D3D constant flush: the VS / PS float constant dirty masks (device+0 / +8) before the call;
// those blocks are sent again from the device's copy, over earlier inline loads.
void OnConstantFlush(uint32_t device, uint64_t vsMask, uint64_t psMask);
// A shader object: container = its contiguous container in guest memory (hash 0: computed), or the
// object's header copy with the hash of header + microcode given.
void OnShader(uint32_t object, uint32_t container, bool pixel, uint64_t hash);
// Each frame's picture presented twice (the frame limit 30, gbmp_frame.cpp); false when the native
// renderer isn't drawing.
bool PresentTwice(bool on);
// V-Sync Off, Adaptive or Mailbox: a late frame isn't to wait for a refresh (gbmp_frame.cpp's swap hook). False
// with V-Sync On or when the native renderer isn't drawing.
bool LateFramesAtOnce();
// F8 (gbmp_hotkeys): the native renderer's ambient occlusion menu open / closed.
void ToggleAoMenu();
// The F8 menu is open (it takes the arrows, Enter, Space and the mouse; gbmp_keyboard leaves them).
bool AoMenuOpen();
// XXH3 of a container given as its two parts (the cache's key).
uint64_t ContainerHash(const uint8_t* header, uint32_t headerSize, const uint8_t* code, uint32_t codeSize);

// The draw worker (ng2/gpu/video.cpp, NG2_DRAW_WORKER=1), guest_alloc.cpp: guest memory (0: none)
// and the command stream gate (the command processor runs the commands of a kick once the worker
// has drawn the calls recorded before it).
uint32_t AllocGuestPhysical(uint32_t size);
uint32_t AllocGuestSystem(uint32_t size);
void SetCommandStreamGate(uint64_t (*tag)(), void (*wait)(uint64_t));

}  // namespace gbmp::nr
