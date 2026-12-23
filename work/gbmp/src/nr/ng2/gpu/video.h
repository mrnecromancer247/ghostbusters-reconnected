// ng2 - Ninja Gaiden II static recompilation
//
// Native renderer: the game's D3D calls are hooked and drawn with Vulkan
// through plume, after Unleashed Recompiled's gpu/video.cpp. It draws by
// default; with NG2_RENDERER=xenos ReXGlue's xenos plugin emulates the GPU.

#pragma once

#include <string>
#include <filesystem>
#include <functional>

#include <cstdint>

namespace rex::ui {
class WindowedAppContext;
}

namespace ng2::video {

// True unless NG2_RENDERER=xenos: no GPU plugin, this renderer draws.
bool IsNativeRenderer();

// gbmp: the window CreateHostDevice presents to (HWND), set before it.
void SetTargetWindow(void* window);
// gbmp: the area BeginTiling's tile rects cover (0, 0 at EndTiling): targets bound meanwhile get it.
void SetTilingExtent(uint32_t width, uint32_t height);
// gbmp: primary mode: resolves the CPU reads are written back to guest memory (off beside the emulation).
void SetWritesGuestMemory(bool on);
// gbmp: part of the Vulkan device's name to use (gbmp.nr_gpu), before CreateHostDevice.
void SetPreferredDevice(const std::string& name);
// gbmp: pipelines made at the draw that needs them (gbmp.nr_sync_pipelines) instead of in the background.
void SetSyncPipelines(bool on);
// gbmp: the draw worker (gbmp.nr_draw_worker; env NG2_DRAW_WORKER=0/1 overrides), before any call is drawn.
void SetDrawWorker(bool on);
// gbmp: ng2recomp's frame interpolation (gbmp.nr_interpolation): 0 off, 1 a picture each refresh,
// 2 each second refresh, 3 one picture between the game's frames.
void SetInterpolation(int32_t mode);
// gbmp: screen-space ambient occlusion (gbmp.nr_ao, nr_ao_strength): quality 0 off, 1 low, 2 medium,
// 3 high; strength 0-1.
void SetAmbientOcclusion(int32_t quality, double strength);
// gbmp: CAS sharpening (on, sharpness 0-1), FXAA (0 off, 1 low, 2 medium, 3 high) and MSAA (0 off, 2, 4,
// 8) at the start (gbmp.nr_cas, nr_cas_sharpness, nr_fxaa, nr_msaa).
void SetPostEffects(bool cas, double sharpness, int32_t fxaa, int32_t smaa, int32_t msaa);
// gbmp: AMD FSR 3.1 upscaling / temporal anti-aliasing of the scene (gbmp.nr_fsr; the F8 menu changes it), its
// mode (0 native, 1 Quality, 2 Balanced, 3 Performance, 4 Ultra Performance: gbmp.nr_fsr_mode) and its own
// sharpening 0-1 (gbmp.nr_fsr_sharpness, 0 none; below 0: not given, each type keeps its own default).
void SetFsr(bool on, int32_t mode, double sharpness);
// gbmp: the FPS counter in the top-right corner shown (gbmp.nr_fps; the F8 menu changes it).
void SetFpsCounter(bool shown);
// gbmp: the F8 menu's choices kept in this file: read now over the values set above (but not the groups
// in keep: given on the command line), written whenever the menu changes something.
enum : uint32_t { kKeepAo = 1, kKeepCas = 2, kKeepMsaa = 4, kKeepFps = 8, kKeepFxaa = 16, kKeepFrameLimit = 32,
               kKeepSmaa = 64, kKeepScale = 128, kKeepAspect = 256, kKeepFsr = 512, kKeepPresentMode = 1024 };
void UseGraphicsFile(const std::filesystem::path& path, uint32_t keep);
// gbmp: V-Sync at the start (gbmp.nr_present_mode; the F8 menu changes it): 0 off, 1 FIFO, 2 Mailbox, 3 Adaptive.
void SetPresentMode(int32_t mode);
// gbmp: each frame's picture presented twice (FIFO: every frame two refreshes, the game held to the
// monitor's pace): the frame limit 30.
void SetPresentTwice(bool on);
bool LateFramesAtOnce();  // gbmp: presenting, and not with V-Sync On
// gbmp: the frame limit at the start (30 or 60) and what applies a new one (the F8 menu, the saved file).
void SetFrameLimit(int32_t fps, std::function<void(int32_t)> apply);
// gbmp: F8, the graphics menu (AO, CAS, FXAA, MSAA, frame limit, FPS counter) open / closed.
void ToggleAoMenu();
bool AoMenuOpen();
// gbmp: only every n-th frame shown (the others drawn, not presented). 1 = all.
void SetShowEvery(int32_t n);
// gbmp: internal resolution (gbmp.nr_render_scale): render targets at this many times the game's size.
void SetRenderScale(double scale);
// gbmp: shader constants written into the command buffer (sub_8290BB48): registers first..first+count-1
// (256 and up: pixel shader), their data at address once the game has filled it (read at the next draw).
void OnInlineShaderConstants(uint32_t first, uint32_t count, uint32_t address);
// gbmp: a draw call's D3D constant flush: the VS / PS dirty masks (device+0 / +8) before the call.
void OnConstantFlush(uint32_t device, uint64_t vsMask, uint64_t psMask);

// Creates the Vulkan device and swapchain on the game window (Wayland or X11).
bool CreateHostDevice();

void DestroyHostDevice();
// Where the pipelines made are listed, to make them early next time.
void SetPipelineListPath(const std::filesystem::path& path);
// The game starting a frame (for NG2_LATENCY_LOG).
void MarkFrameStart();

// A full-screen movie's frame (Y, U, V planes, 4:2:0), shown instead of the
// game's picture while frames keep coming.
void ShowMovieFrame(const uint8_t* const planes[3], const uint32_t pitches[3], uint32_t width,
                    uint32_t height);
// The full-screen movie is still playing (no new frame this time): its last
// frame stays up.
void KeepMovieShown();

// Called from the D3D hooks on the game's D3D thread, after the original
// function ran (guest addresses; docs/d3d-map-*.md has the signatures).
// The most rects a Clear passes on (D3D's has no limit; more are dropped).
constexpr uint32_t kMaxClearRects = 64;
void OnClear(uint32_t device, uint32_t rectCount, const int32_t (*rects)[4], uint32_t flags,
             uint32_t color, float z, uint32_t stencil);
void OnResolve(uint32_t device, uint32_t flags, uint32_t sourceRect, uint32_t destTexture,
               uint32_t destPoint, uint32_t clearColor, float clearZ, uint32_t clearStencil);
void OnSwap(uint32_t device, uint32_t frontBuffer);
void OnCreateShader(uint32_t object, uint32_t container, bool pixel, uint64_t knownHash = 0);
void OnDraw(uint32_t device, uint32_t primitive, uint32_t startVertex, uint32_t count,
            bool indexed, uint32_t startIndex);
// Immediate-mode draws: the game writes the data into the returned memory
// after the call; the draw is recorded at the next hooked call.
void OnBeginVertices(uint32_t device, uint32_t primitive, uint32_t vertexCount, uint32_t stride,
                     uint32_t vertexData);
void OnBeginIndexedVertices(uint32_t device, uint32_t primitive, uint32_t baseVertex,
                            uint32_t vertexCount, uint32_t indexCount, bool wideIndices,
                            uint32_t stride, uint32_t indexData, uint32_t vertexData);

// The draw worker (NG2_DRAW_WORKER=1, video.cpp): the calls recorded so far
// (0 when it's off), and a wait until the worker has replayed that many. The
// GPU steps (native_gpu.cpp) run after the calls before them were drawn.
uint64_t RecordedCalls();

void WaitForRecordedCalls(uint64_t records);

// Under gamescope, where frames' times on screen are reported unevenly (video.cpp).
bool UnderGamescope();
// Under gamescope without VK_EXT_present_timing (Input Latency Low can't run).
bool GamescopeUntimed();
// Input Latency Low under gamescope with present timing: vblanks locked to the display, at 50%.
bool LowLocksVblanks();
// The game a frame ahead of the display and held up by it each frame: the vblank
// timer should skip a step (video.cpp, NoteFrameWait).
bool DrainRequested();
// The display's last refresh and period (steady_clock ns), from the
// presents reaching the screen; false unless steady and recent.
bool DisplayRefresh(int64_t* lastNs, int64_t* periodNs);
// gbmp: the same, also while the display clock isn't judged steady (0 / false when it reports nothing).
bool DisplayRefreshAny(int64_t* lastNs, int64_t* periodNs);
// With V-Sync FIFO, the display's queue has run dry: the last half second's
// swapchain acquires didn't block (native_gpu.cpp's timer refills it).
bool PresentQueueDrained();
// The app's window context, for the display queries that must run on its thread.
void SetAppContext(rex::ui::WindowedAppContext* context);
int64_t DisplayClockNow();
// NG2_LATENCY_LOG: the main thread read the pad; the render thread took the
// frame (the handoff).
void NoteInputRead();
void NoteFrameTaken();

// NG2_PROFILE: time the game's threads spend waiting, by kind: the main loop
// for the render thread to take a frame, the render thread for the next frame,
// its vblank limiter, and the D3D library's GPU fence waits (src/frame_wait.cpp).
enum class WaitKind { kHandoff, kFrame, kVblank, kFence, kCount };
void NoteWait(WaitKind kind, int64_t ns);
void TakeWaitTimes(int64_t* ns);  // ns[WaitKind::kCount], since the last call

// NG2_TRACE_STACKS=1: the guest call chain of the draw about to be made, for its trace line.
void NoteDrawStack(const std::string& stack);

// The FPS counter: pictures presented so far, and whether interpolation makes
// pictures between the game's frames (then the counter shows their rate).
uint64_t PicturesPresented();
bool InterpolationOn();

}  // namespace ng2::video
