// ng2 - Ninja Gaiden II static recompilation
//
// Native renderer: Vulkan through plume (Unleashed Recompiled's RHI), driven
// by hooks on the game's D3D calls (d3d_hooks.cpp). The game's D3D library
// keeps running (its GPU side done at its calls by native_gpu.cpp, no GPU
// emulation); at each hooked call this file reads the device and does the
// host-side work.
//
// Commands are recorded on the game's D3D thread as the calls happen and
// submitted at Swap. Render targets are host textures keyed by their EDRAM
// placement; resolves copy them into host textures keyed by the destination
// guest address, which is also how Swap finds the front buffer.

#include "video.h"
#include "../aspect.h"
namespace ng2 {
bool Base720p();  // base_resolution.cpp
}  // namespace ng2
namespace gbmp::aspect {  // gbmp_aspect.cpp: where the world-to-screen hooks placed labels
bool NearPoint(float x0, float x1, float y0, float y1);
void NextFrame();
void LogPoints();
int Mode();  // 0 16:9, 1 21:9, 2 32:9, 3 window
void SetPictureWide(bool wide);  // (the camera follows the picture)
void SetMode(int mode);
}  // namespace gbmp::aspect
#include "../movie/movie.h"
#include "prompts.h"
#include "win_display.h"
#include "../../nr.h"  // gbmp: the draw worker's guest memory (guest_alloc.cpp)
#include "../../screenshot.h"  // gbmp: F12 screenshots
#include "../../peck_badge.h"  // gbmp: Peck's name badge
#include "../../../gbmp_transport.h"  // gbmp: peer round trips under the FPS counter

#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <functional>
#include <filesystem>
#include <future>
#include <thread>
#if defined(__linux__)
#include <pthread.h>
#endif
#include <cstdlib>
#include <cstring>
#include <memory>
#include <map>
#include <tuple>
#include <set>
#include <mutex>
#include <array>
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif
#include <optional>
#include <unordered_set>
#include <algorithm>
#include <bitset>
#include <cstddef>
#include <unordered_map>
#include <vector>

#include <SDL3/SDL.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif
#if defined(__linux__)
#include <unistd.h>
#endif

#include "../ng2_compat.h"  // gbmp: our SDK in place of ng2recomp's fork

#define XXH_INLINE_ALL
#include <xxhash.h>
#include <zstd.h>

#include <plume_render_interface.h>
#include <plume_vulkan.h>  // (the textures' layouts plume keeps: frame interpolation's pictures)
#include <smolv.h>

#include "guest.h"
#include "interp.h"
#include "menu_label.h"
#include "shader_cache.h"
#include "fsr.h"  // gbmp: AMD FSR 3.1
#include "dlss.h"  // gbmp: NVIDIA DLSS
// gbmp: SMAA's precomputed textures (deps/smaa/Textures, MIT)
#include <AreaTex.h>
#include <SearchTex.h>


extern const uint8_t g_fullscreen_vs[];
extern const size_t g_fullscreen_vs_size;
extern const uint8_t g_present_ps[];
extern const size_t g_present_ps_size;
extern const uint8_t g_rect_list_gs[];
extern const size_t g_rect_list_gs_size;
extern const uint8_t g_copy_ps[];
extern const size_t g_copy_ps_size;
extern const uint8_t g_copy_7e3_ps[];
extern const size_t g_copy_7e3_ps_size;
extern const uint8_t g_copy_7e3_ms_ps[];
extern const size_t g_copy_7e3_ms_ps_size;
extern const uint8_t g_scale_ps[];
extern const size_t g_scale_ps_size;
extern const uint8_t g_stretch_ps[];
extern const size_t g_stretch_ps_size;
extern const uint8_t g_depth_copy_ps[];
extern const size_t g_depth_copy_ps_size;
extern const uint8_t g_depth_copy_ms_ps[];
extern const size_t g_depth_copy_ms_ps_size;
extern const uint8_t g_debug_ps[];
extern const size_t g_debug_ps_size;
extern const uint8_t g_ao_debug_ps[];  // gbmp: ambient occlusion
extern const size_t g_ao_debug_ps_size;
extern const uint8_t g_ao_ps[];
extern const size_t g_ao_ps_size;
extern const uint8_t g_fsr_motion_ps[];  // gbmp: FSR
extern const size_t g_fsr_motion_ps_size;
extern const uint8_t g_fsr_object_ps[];
extern const size_t g_fsr_object_ps_size;
extern const uint8_t g_fsr_effects_ps[];
extern const size_t g_fsr_effects_ps_size;
extern const uint8_t g_ao_apply_ps[];
extern const size_t g_ao_apply_ps_size;
extern const uint8_t g_cas_ps[];
extern const size_t g_cas_ps_size;
extern const uint8_t g_fxaa_ps[];
extern const size_t g_fxaa_ps_size;
extern const uint8_t g_smaa_edge_ps[];
extern const size_t g_smaa_edge_ps_size;
extern const uint8_t g_smaa_weight_low_ps[];
extern const size_t g_smaa_weight_low_ps_size;
extern const uint8_t g_smaa_weight_medium_ps[];
extern const size_t g_smaa_weight_medium_ps_size;
extern const uint8_t g_smaa_weight_high_ps[];
extern const size_t g_smaa_weight_high_ps_size;
extern const uint8_t g_smaa_blend_ps[];
extern const size_t g_smaa_blend_ps_size;

REXCVAR_DEFINE_DOUBLE(render_scale, 1.0, "Video",
                      "Internal resolution: render targets at this many times the game's size "
                      "each way (1, 1.5, 2-8; 1.5 is 1920x1080 with base_resolution_720p)")
    .range(1, 8);
REXCVAR_DEFINE_BOOL(vsync, true, "Video",
                    "Wait for the display's refresh to present (older setting: present_mode "
                    "takes over once set)");
REXCVAR_DEFINE_INT32(present_mode, 1, "Video",
                     "How frames are shown: 0 off (no V-Sync, may tear), 1 FIFO (V-Sync), "
                     "2 mailbox (V-Sync, newest frame), 3 adaptive (V-Sync unless late)")
    .range(0, 3);
REXCVAR_DEFINE_BOOL(async_pipelines, true, "Video",
                    "Make render pipelines on background threads: a new object or effect can "
                    "appear a frame or two late instead of the game stalling");
REXCVAR_DEFINE_BOOL(log_hitches, false, "Video",
                    "Log each frame that takes over 25 ms, with what the renderer spent it on");
REXCVAR_DEFINE_INT32(antialiasing, 2, "Video",
                     "MSAA samples for the render targets the game multisamples (its main "
                     "picture): 0 off, 2 as the game, 4 or 8")
    .range(0, 8);
REXCVAR_DEFINE_BOOL(cutout_msaa, true, "Video",
                    "With MSAA: cut-out textures (fences, foliage) tested per sample, their "
                    "edges smoothed like geometry's, instead of each pixel all in or out");
REXCVAR_DEFINE_INT32(bloom, 2, "Video", "The game's bloom: 0 off, 1 reduced (half), 2 on")
    .range(0, 2);
REXCVAR_DEFINE_BOOL(half_pixel_offset, true, "Video",
                    "Shift drawing by half a pixel where the game uses D3D's pixel centers, "
                    "as the console does");
// Graphics' Texture LOD Bias: the game's own mip bias (-1.5 on most textures),
// or 0 or -1 for every texture (less shimmer at higher render scales).
REXCVAR_DEFINE_BOOL(smooth_normal_maps, false, "Video",
                    "Normal maps filtered between their mips too (trilinear)");
REXCVAR_DEFINE_INT32(texture_lod_bias, 0, "Extras",  // (its old page: the saved settings keep it)
                     "0: the game's, 1: 0, 2: -1");
// Input Latency: Low waits, before drawing a frame, until the last one is
// on screen (VK_KHR_present_wait), so no finished frame queues for the
// display (FIFO's three images let two): about one or two refreshes less
// between a press and its picture, with less slack for a slow frame.
REXCVAR_DEFINE_INT32(input_latency, 0, "Video", "0: standard, 1: low (needs VK_KHR_present_wait)");
// Frame Interpolation: pictures made between the game's frames (its draws
// again, part of the way from the last frame's), one for each refresh of the
// display, or each second one; switched live. NG2_INTERP=1/0 overrides.
REXCVAR_DEFINE_INT32(frame_interpolation, 0, "Video",
                     "0: off, 1: a picture each refresh, 2: each second refresh (each one at 120 Hz and "
                     "below), 3: 2x (one picture between the game's frames); for displays above 60 Hz");
// gbmp: 8x by default (the emulated renderer's gpu.anisotropic_override gives 4x). The game asks
// for none; without it a chain-link fence seen at a slant (the rooftops' fence over the stairs) took
// small mips whose averaged alpha fell under its 0.97 alpha test, and vanished a few metres away.
REXCVAR_DEFINE_INT32(anisotropic_filtering, 4, "Video",
                     "Anisotropic filtering for mipmapped textures: -1 as the game asks, "
                     "0 off, 1-5 for 1x, 2x, 4x, 8x, 16x")
    .range(-1, 5);

namespace plume {
std::unique_ptr<RenderInterface> CreateVulkanInterface();
}

using namespace plume;
namespace xenos = rex::graphics::xenos;
namespace reg = rex::graphics::reg;

namespace ng2::video {

void RequestDisplayRate();  // (the display clock, below)
// The game's vblank count (0x84C55B50, its time) at each present: frames that
// saw none or two and more, for the display log line (frames shown evenly can
// still move unevenly when the game's ticks per frame vary).
std::atomic<uint32_t> g_framesNoTick{0}, g_framesManyTicks{0};
// Pictures presented, the game's frames and interpolation's between them
// (the FPS counter's rate with interpolation on).
std::atomic<uint64_t> g_picturesPresented{0};
uint64_t PicturesPresented() {
  return g_picturesPresented.load(std::memory_order_relaxed);
}
bool InterpolationOn() {
  return InterpEnabled();
}

namespace {

// Frame slots: the game is at most this many frames ahead of the GPU. Two;
// three with NG2_INTERP (FrameSlots): the pictures between are made after the
// frame and drawn before it, so with two the game waited for the build and
// three draws of the scene (in a crowd, 25 ms frames); a third lets each go
// on at once (the game, the build, the GPU), each within a frame.
constexpr size_t NUM_FRAMES = 3;
uint32_t FrameSlots() {
  return InterpEnabled() ? 3u : 2u;
}
constexpr RenderFormat BACKBUFFER_FORMAT = RenderFormat::B8G8R8A8_UNORM;
// Bindless heaps, laid out as the translated shaders expect (docs/shaders.md).
constexpr uint32_t TEXTURE_DESCRIPTOR_COUNT = 65536;
constexpr uint32_t SAMPLER_DESCRIPTOR_COUNT = 1024;
constexpr uint32_t PUSH_CONSTANT_SIZE = 24;  // three buffer addresses

// Descriptor slots 0-2 hold the blank 2D, 3D and cube textures.
enum : uint32_t {
  DESCRIPTOR_NULL_2D,
  DESCRIPTOR_NULL_3D,
  DESCRIPTOR_NULL_CUBE,
  DESCRIPTOR_FIRST_FREE,
};
enum : uint32_t { SAMPLER_LINEAR_CLAMP, SAMPLER_FIRST_FREE };

// A host texture with the layout it was last transitioned to.
// The title menu's RECOMP SETTINGS label (menu_label.cpp) and the menu
// atlas's palette this frame, which it's drawn with.
uint32_t g_menuLabelBase = 0;
uint32_t g_menuAtlasPalette = 0;
uint64_t g_menuAtlasPaletteFrame = ~0ull;

struct HostTexture {
  std::unique_ptr<RenderTexture> texture;
  RenderTextureLayout layout = RenderTextureLayout::UNKNOWN;
  RenderFormat format = RenderFormat::UNKNOWN;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t levels = 0;  // gbmp: mip levels (cube textures, to update one in place)
  RenderSampleCounts samples = RenderSampleCount::COUNT_1;
  std::unique_ptr<RenderTextureView> view;  // for the texture heap
  uint32_t descriptor = 0;                    // in the texture heap, 0 = none
  bool float7e3 = false;  // a color target last bound as 2_10_10_10_FLOAT
  // Host pixels per guest pixel, in halves (render targets, resolves): 2 is
  // 1x, 3 is 1.5x. A guest coordinate is HostCoord(x, halfScale) host pixels.
  // Texture descriptors carry halfScale - 2 above bit 20 (0: 1x, as an
  // ordinary texture's, which carries nothing there).
  uint32_t halfScale = 2;
  bool prompts = false;   // the button atlas or its palette (prompts.cpp)
  uint32_t guestMsaa = 0;  // gbmp: a render target's guest MSAA (0 none, 1 2x, 2 4x)
  // gbmp: the jumpsuit colour mask (gb2patch below): its copy cut for the GB2 shoulder patch, and the
  // patch's generation it was made with.
  bool gbMask = false;
  uint32_t gbGeneration = 0;
  std::unique_ptr<HostTexture> gbFixed;
  // gbmp: a resolve texture's last frame resolved at its own scale (GetResolveDestination keeps a larger
  // scale only while that is recent).
  uint64_t ownScaleFrame = 0;
};

struct DescriptorAllocator {
  uint32_t next = DESCRIPTOR_FIRST_FREE;
  std::vector<uint32_t> freed;
  uint32_t Allocate() {
    if (!freed.empty()) {
      uint32_t index = freed.back();
      freed.pop_back();
      return index;
    }
    return next < TEXTURE_DESCRIPTOR_COUNT ? next++ : 0;
  }
  void Free(uint32_t index) {
    if (index >= DESCRIPTOR_FIRST_FREE) {
      freed.push_back(index);
    }
  }
};

std::recursive_mutex g_mutex;

std::unique_ptr<RenderInterface> g_interface;
std::unique_ptr<RenderDevice> g_device;
std::unique_ptr<RenderCommandQueue> g_queue;
std::unique_ptr<RenderCommandList> g_commandLists[NUM_FRAMES];
// The frame's prologue: a command list of its own, submitted just before the
// frame's (on its own: PrologueMode), holding the guest memory copies that
// can run first (see RecordGuestMemoryCopy). Recorded by the thread that records the frame's
// draws, with its own pool; open from its first copy to the frame's submit.
std::unique_ptr<RenderCommandList> g_prologueLists[NUM_FRAMES];
bool g_prologueOpen[NUM_FRAMES] = {};
std::unique_ptr<RenderCommandFence> g_commandFences[NUM_FRAMES];
std::unique_ptr<RenderCommandSemaphore> g_acquireSemaphores[NUM_FRAMES];
// One per swapchain image: a present can still hold its semaphore when the
// next frame in flight starts.
std::vector<std::unique_ptr<RenderCommandSemaphore>> g_renderSemaphores;
bool g_commandListPending[NUM_FRAMES];
std::unique_ptr<RenderSwapChain> g_swapChain;

// NG2_LATENCY_LOG=1, from the pad to the screen: the time each frame read
// the pad (the main thread's input update), carried to the frame's present
// (the frame the render thread took, at the main thread's handoff) and to
// the refresh it reached the screen at (the display clock), each 10 s.
std::atomic<int64_t> g_inputNs{0}, g_handedInputNs{0};
struct TaggedPresent {
  uint64_t id = 0;
  int64_t inputNs = 0, presentNs = 0;
};
std::mutex g_taggedMutex;
TaggedPresent g_tagged[64];

int64_t SteadyNs();
// (NG2_LATENCY_LOG) which: 0 the frame's first picture, 1 its own (the last)
void NotePadToPresent(int64_t ns, int which) {
  static std::mutex mutex;
  static double sum[2] = {}, worst[2] = {};
  static uint64_t count[2] = {};
  static int64_t logAt = 0;
  std::lock_guard lock(mutex);
  double ms = double(ns) / 1e6;
  sum[which] += ms, worst[which] = std::max(worst[which], ms), count[which]++;
  int64_t now = SteadyNs();
  if (!logAt) {
    logAt = now;
  }
  if (now - logAt > 10'000'000'000) {
    REXLOG_INFO("latency pad to present: first picture {:.1f} ms (worst {:.1f}), the frame's own "
                "{:.1f} ms (worst {:.1f}); {} frames",
                count[0] ? sum[0] / double(count[0]) : 0.0, worst[0],
                count[1] ? sum[1] / double(count[1]) : 0.0, worst[1], count[1]);
    sum[0] = sum[1] = worst[0] = worst[1] = 0, count[0] = count[1] = 0, logAt = now;
  }
}

int64_t SteadyNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

std::vector<std::unique_ptr<RenderFramebuffer>> g_swapChainFramebuffers;
bool g_swapChainValid = false;
uint32_t g_frame = 0;
// Frames that stayed an extra refresh on the display in the last whole second
// (the display clock's thread; read by the Input Latency Low wait).
std::atomic<int> g_repeatsLastSecond{0};  // frames that stayed an extra refresh, the last whole second
std::atomic<int> g_lowRelaxations{0};     // times Input Latency Low queued a frame (its log line)
// Swapchain acquires in a row that didn't block (under 1.5 ms): with FIFO
// they block once the display's queue is full, so a long run means the
// queue has run dry and every frame reaches the screen as soon as it's
// ready, with the game thread's jitter (#36: choppy after a hitch until a
// V-Sync change). PresentQueueDrained reads it.
std::atomic<int> g_acquireFreeRun{0};
int64_t g_blockedNs = 0;  // (render thread) the frame's acquire wait, until its present adds its own
bool g_recording = false;

std::unique_ptr<RenderDescriptorSet> g_textureDescriptorSet;
std::unique_ptr<RenderDescriptorSet> g_samplerDescriptorSet;
std::unique_ptr<RenderPipelineLayout> g_pipelineLayout;
std::unique_ptr<RenderSampler> g_linearClampSampler;
HostTexture g_nullTextures[DESCRIPTOR_FIRST_FREE];
bool g_nullTexturesReady = false;  // cleared and in SHADER_READ (the first frame's list)
std::unique_ptr<RenderTextureView> g_nullTextureViews[DESCRIPTOR_FIRST_FREE];
DescriptorAllocator g_descriptors;

std::unique_ptr<RenderShader> g_fullscreenShader;
std::unique_ptr<RenderShader> g_presentShader;
std::unique_ptr<RenderPipeline> g_presentPipeline;
std::unique_ptr<RenderShader> g_rectListShader;
std::unique_ptr<RenderShader> g_copyShader;
std::unique_ptr<RenderShader> g_copy7e3Shader;
std::unique_ptr<RenderShader> g_copy7e3MsShader;
std::unique_ptr<RenderShader> g_scaleShader;
std::unique_ptr<RenderShader> g_stretchShader;  // gbmp: StretchCopy
std::unique_ptr<RenderShader> g_debugShader;
std::unique_ptr<RenderShader> g_aoDebugShader;  // gbmp: ambient occlusion (RunAmbientOcclusion)
std::unique_ptr<RenderShader> g_aoShader;
std::unique_ptr<RenderShader> g_aoApplyShader;
std::unique_ptr<RenderShader> g_depthCopyShader;
std::unique_ptr<RenderShader> g_depthCopyMsShader;
// Copy pipelines by pixel shader and destination format.
std::unordered_map<uint64_t, std::unique_ptr<RenderPipeline>> g_copyPipelines;
// Single-sample copies of MSAA render targets, for converting resolves.
std::unordered_map<const void*, std::unique_ptr<HostTexture>> g_resolveTemps;

// NG2_PROFILE=1: time spent per renderer stage, logged once a second.
// NG2_PROFILE=2 also times each draw on the GPU, logged by shader pair.
// wait: for the GPU (a frame's fence, the swapchain image), mostly inside the other stages.
// gbmp: record: the draw worker's recording of a call, on the game's thread.
enum class Stage { kDraw, kSync, kTexture, kPipeline, kResolve, kPresent, kWait, kRecord, kCount };
constexpr const char* kStageNames[] = {"draw", "sync", "texture", "pipeline", "resolve",
                                       "present", "wait", "record"};
struct Profile {
  bool enabled = [] {
    const char* v = std::getenv("NG2_PROFILE");
    return v && (v[0] == '1' || v[0] == '2');
  }();
  bool perDraw = [] {
    const char* v = std::getenv("NG2_PROFILE");
    return v && v[0] == '2';
  }();
  uint64_t nanoseconds[size_t(Stage::kCount)] = {};
  uint64_t comparedBytes = 0, uploadedBytes = 0, frames = 0;
  // (the end of frame's second look at the frame's ranges; bytes compared by
  // ranges unchanged for over a second but checked every frame)
  uint64_t finishNs = 0, finishBytes = 0, quietBytes = 0;
  uint64_t textureLookups = 0, hashedBytes = 0, texturesMade = 0, textureMadeBytes = 0;
  // GPU time (timestamps): whole frames, their resolves and their present pass.
  uint64_t gpuNs = 0, gpuResolveNs = 0, gpuPresentNs = 0, gpuFrames = 0;
  uint64_t barriers = 0, passes = 0;  // recorded (the CPU's count), and passes started
  uint64_t prologueCopies = 0, inOrderCopies = 0;  // guest memory copies, by where they go
  // GPU time by render pass target ("1120x584 fmt 3 x2, 2 colors, depth"): from a
  // pass's start mark to the next mark.
  std::map<std::string, uint64_t> gpuPassNs;
  // With NG2_PROFILE=2, GPU time by shader pair (vertex, pixel): from a draw's
  // mark to the next mark, and the number of draws.
  std::map<std::pair<uint64_t, uint64_t>, std::pair<uint64_t, uint64_t>> gpuDrawNs;
  std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
} g_profile;

// With NG2_PROFILE=1: GPU timestamps in each frame's command list, read once
// its slot comes round again (its fence passed). Marks: the frame's start,
// each resolve's start and end, the present pass's start, the frame's end.
enum class GpuMark : uint8_t {
  kFrameStart, kResolveStart, kResolveEnd, kPresentStart, kFrameEnd, kPass, kDraw, kDrawEnd
};
uint32_t GpuMarkCapacity() {
  return g_profile.perDraw ? 8192 : 512;
}
struct GpuTiming {
  std::unique_ptr<RenderQueryPool> pool;
  uint32_t count = 0;  // marks written this frame
  std::vector<GpuMark> kinds;
  std::vector<std::string> passLabels;  // per kPass mark, in order
  std::vector<std::pair<uint64_t, uint64_t>> drawShaders;  // per kDraw mark, in order
};
GpuTiming g_gpuTiming[NUM_FRAMES];

// log_hitches (or NG2_HITCHES=1): a frame that took over 25 ms, and well
// over the one before, is logged with what the renderer spent its time on
// and what it had to make.
struct FrameStats {
  bool enabled = false;
  uint64_t nanoseconds[size_t(Stage::kCount)] = {};
  uint32_t pipelines = 0, shaders = 0, textures = 0;
  uint64_t pipelineNs = 0, shaderNs = 0, textureNs = 0, textureBytes = 0;
  std::chrono::steady_clock::time_point lastSwap;
  double lastMs = 0.0;
} g_frameStats;

bool Timing() {
  return g_profile.enabled || g_frameStats.enabled;
}

// The timers' clock: the CPU's time stamp counter where there is one (a
// clock_gettime is tens of ns, and the stages are timed thousands of times a
// frame), converted at a rate measured once against steady_clock.
uint64_t TimerTicks() {
#if defined(__x86_64__) || defined(_M_X64)
  return __rdtsc();
#else
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                      std::chrono::steady_clock::now().time_since_epoch())
                      .count());
#endif
}
uint64_t TicksToNs(uint64_t ticks) {
#if defined(__x86_64__) || defined(_M_X64)
  static const double nsPerTick = [] {
    auto t0 = std::chrono::steady_clock::now();
    uint64_t c0 = __rdtsc();
    while (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(2)) {
    }
    auto t1 = std::chrono::steady_clock::now();
    uint64_t c1 = __rdtsc();
    return double(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count()) /
           double(c1 - c0);
  }();
  return uint64_t(double(ticks) * nsPerTick);
#else
  return ticks;
#endif
}

// Times one thing made during the frame (a pipeline, shader or texture).
class MakeTimer {
 public:
  MakeTimer(uint32_t& count, uint64_t& ns) : count_(count), ns_(ns) {
    if (g_frameStats.enabled) {
      start_ = TimerTicks();
    }
  }
  ~MakeTimer() {
    if (g_frameStats.enabled) {
      count_++;
      ns_ += TicksToNs(TimerTicks() - start_);
    }
  }

 private:
  uint32_t& count_;
  uint64_t& ns_;
  uint64_t start_ = 0;
};

class StageTimer {
 public:
  explicit StageTimer(Stage stage) : stage_(stage) {
    if (Timing()) {
      start_ = TimerTicks();
    }
  }
  ~StageTimer() {
    if (Timing()) {
      uint64_t ns = TicksToNs(TimerTicks() - start_);
      if (g_profile.enabled) {
        g_profile.nanoseconds[size_t(stage_)] += ns;
      }
      g_frameStats.nanoseconds[size_t(stage_)] += ns;
    }
  }

 private:
  Stage stage_;
  uint64_t start_ = 0;
};

// NG2_PRESENT_GAPS=1: the time between presents, each second: the median,
// the shortest and longest, and how many were over 20 ms or under 13 ms (at
// 60 fps an even game presents every 16.7 ms; frame pacing shows up here).
void ReportPresentGaps(std::chrono::steady_clock::time_point now) {
  static const bool enabled = [] {
    const char* v = std::getenv("NG2_PRESENT_GAPS");
    return v && v[0] == '1';
  }();
  if (!enabled) {
    return;
  }
  static std::chrono::steady_clock::time_point last, start;
  static std::vector<double> gaps;
  if (last != std::chrono::steady_clock::time_point()) {
    gaps.push_back(std::chrono::duration<double, std::milli>(now - last).count());
  } else {
    start = now;
  }
  last = now;
  if (now - start < std::chrono::seconds(1) || gaps.empty()) {
    return;
  }
  std::sort(gaps.begin(), gaps.end());
  size_t over = std::count_if(gaps.begin(), gaps.end(), [](double g) { return g > 20.0; });
  size_t under = std::count_if(gaps.begin(), gaps.end(), [](double g) { return g < 13.0; });
  REXLOG_INFO("video: present gaps ms: {} median {:.2f} min {:.2f} max {:.2f}, {} over 20, {} under 13",
              gaps.size(), gaps[gaps.size() / 2], gaps.front(), gaps.back(), over, under);
  gaps.clear();
  start = now;
}

void ReportHitch() {
  g_frameStats.enabled = REXCVAR_GET(log_hitches) || [] {
    const char* v = std::getenv("NG2_HITCHES");
    return v && v[0] == '1';
  }();
  auto now = std::chrono::steady_clock::now();
  auto& f = g_frameStats;
  if (f.enabled && f.lastSwap != std::chrono::steady_clock::time_point()) {
    double ms = std::chrono::duration<double, std::milli>(now - f.lastSwap).count();
    // Over 25 ms and well over the frame before (cutscenes run at 30 fps).
    if (ms > 25.0 && ms > 1.6 * f.lastMs) {
      // Sync, texture and pipeline time is spent inside draws.
      double renderer = (f.nanoseconds[size_t(Stage::kDraw)] +
                         f.nanoseconds[size_t(Stage::kResolve)] +
                         f.nanoseconds[size_t(Stage::kPresent)]) / 1e6;
      std::string stages;
      for (size_t i = 0; i < size_t(Stage::kCount); i++) {
        stages += fmt::format(" {} {:.1f}", kStageNames[i], f.nanoseconds[i] / 1e6);
      }
      REXLOG_INFO("video: hitch {:.1f} ms (renderer {:.1f}:{}); made {} pipelines {:.1f} ms, "
                  "{} shaders {:.1f} ms, {} textures {:.1f} ms {:.1f} MB",
                  ms, renderer, stages, f.pipelines, f.pipelineNs / 1e6, f.shaders,
                  f.shaderNs / 1e6, f.textures, f.textureNs / 1e6, f.textureBytes / 1048576.0);
    }
  }
  bool enabled = f.enabled;
  double lastMs = f.lastSwap != std::chrono::steady_clock::time_point()
                      ? std::chrono::duration<double, std::milli>(now - f.lastSwap).count()
                      : 0.0;
  f = FrameStats{};
  f.enabled = enabled;
  f.lastSwap = now;
  f.lastMs = lastMs;
}

// NG2_LATENCY_LOG=1: from the game starting a frame (it reads the pad then)
// to that frame's present call, averaged and worst over each second.
std::atomic<int64_t> g_frameStartNs{0};
void ReportLatency() {
  static const bool enabled = [] {
    const char* v = std::getenv("NG2_LATENCY_LOG");
    return v && v[0] == '1';
  }();
  int64_t start = g_frameStartNs.exchange(0);
  if (!enabled || !start) {
    return;
  }
  static double sum = 0.0, worst = 0.0;
  static uint32_t count = 0;
  static auto last = std::chrono::steady_clock::now();
  auto now = std::chrono::steady_clock::now();
  double ms = (now.time_since_epoch().count() - start) / 1e6;
  sum += ms, worst = std::max(worst, ms), count++;
  if (now - last >= std::chrono::seconds(1)) {
    REXLOG_INFO("latency frame start to present: avg {:.2f} ms, worst {:.2f} ms ({} frames)",
                sum / count, worst, count);
    sum = worst = 0.0, count = 0, last = now;
  }
}

// With NG2_PROFILE, every 5 s: the busiest threads' CPU time (ms of each
// second; Linux from /proc, Windows from GetThreadTimes), so a slow machine's
// log tells which thread limits the frame rate. "(renderer)" is the game's
// render thread, which runs the renderer's hooks (the Vulkan side is on
// "Render Commands").
void ReportThreads() {
#if defined(__linux__) || defined(_WIN32)
  // Each thread's CPU time in ms since it started, by thread id, with its name.
  struct Sample {
    double ms;
    std::string name;
  };
  static std::unordered_map<uint32_t, double> last;
  static auto lastTime = std::chrono::steady_clock::now();
  auto now = std::chrono::steady_clock::now();
  double seconds = std::chrono::duration<double>(now - lastTime).count();
  if (seconds < 5.0) {
    return;
  }
  lastTime = now;
  std::unordered_map<uint32_t, Sample> samples;
#if defined(__linux__)
  static const uint32_t self = uint32_t(gettid());
  static const double msPerTick = 1000.0 / double(sysconf(_SC_CLK_TCK));
  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator("/proc/self/task", error)) {
    uint32_t tid = uint32_t(std::atoi(entry.path().filename().c_str()));
    FILE* f = std::fopen((entry.path() / "stat").c_str(), "r");
    if (!f) {
      continue;
    }
    char text[512] = {};
    size_t n = std::fread(text, 1, sizeof(text) - 1, f);
    std::fclose(f);
    text[n] = 0;
    const char* open = std::strchr(text, '(');
    const char* close = std::strrchr(text, ')');
    if (!open || !close) {
      continue;
    }
    // After the name: state (field 3) ... utime (14), stime (15).
    unsigned long long utime = 0, stime = 0;
    if (std::sscanf(close + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &utime,
                    &stime) != 2) {
      continue;
    }
    samples[tid] = {double(utime + stime) * msPerTick, std::string(open + 1, close)};
  }
#else
  static const uint32_t self = uint32_t(GetCurrentThreadId());
  // (Windows 10 1607 and later, and Wine; looked up so older systems still start)
  using GetDescription = HRESULT(WINAPI*)(HANDLE, PWSTR*);
  static const auto getDescription = reinterpret_cast<GetDescription>(reinterpret_cast<void*>(
      GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription")));
  const DWORD process = GetCurrentProcessId();
  HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snapshot == INVALID_HANDLE_VALUE) {
    return;
  }
  THREADENTRY32 entry{};
  entry.dwSize = sizeof(entry);
  for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
    if (entry.th32OwnerProcessID != process) {
      continue;
    }
    HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
    if (!thread) {
      continue;
    }
    FILETIME created, exited, kernel, user;
    if (GetThreadTimes(thread, &created, &exited, &kernel, &user)) {
      auto ticks = [](const FILETIME& t) {  // 100 ns units
        return (uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime;
      };
      std::string name;
      PWSTR wide = nullptr;
      if (getDescription && SUCCEEDED(getDescription(thread, &wide)) && wide) {
        int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
        if (bytes > 1) {
          name.resize(size_t(bytes - 1));
          WideCharToMultiByte(CP_UTF8, 0, wide, -1, name.data(), bytes, nullptr, nullptr);
        }
        LocalFree(wide);
      }
      if (name.empty()) {
        name = fmt::format("thread {}", entry.th32ThreadID);
      }
      samples[entry.th32ThreadID] = {double(ticks(kernel) + ticks(user)) / 1e4, std::move(name)};
    }
    CloseHandle(thread);
  }
  CloseHandle(snapshot);
#endif
  std::vector<std::pair<double, std::string>> busy;
  std::unordered_map<uint32_t, double> current;
  for (auto& [tid, sample] : samples) {
    current[tid] = sample.ms;
    auto it = last.find(tid);
    if (it == last.end() || sample.ms < it->second) {  // new, or a reused thread id
      continue;
    }
    double ms = (sample.ms - it->second) / seconds;
    if (ms >= 10.0) {
      busy.emplace_back(ms, tid == self ? sample.name + " (renderer)" : sample.name);
    }
  }
  last = std::move(current);
  std::sort(busy.begin(), busy.end(), std::greater<>());
  std::string line;
  for (size_t i = 0; i < busy.size() && i < 8; i++) {
    line += fmt::format("{}{} {:.0f}", i ? ", " : " ", busy[i].second, busy[i].first);
  }
  if (!line.empty()) {
    REXLOG_INFO("threads, ms of CPU each second:{}", line);
  }
#endif
}

// With NG2_PROFILE, every 5 s: where the game's threads block in the kernel
// (sleeps, events, semaphores, critical sections), by thread and by the game
// code that waits (the address of its call). The game's threads wait for each
// other there, so a frame that is slow while no thread is busy shows up here.
namespace kernel_waits {
struct Entry {
  const char* name;
  uint32_t call;
  int64_t ns;
  uint32_t count;
};
// A critical section waited for: who held it as the wait began, and where.
struct Held {
  uint32_t holder;  // (its handle: the thread names end with it, "(F8000080)"; 0 unknown)
  uint32_t holderCall, cs;
  int64_t ns;
  uint32_t count;
};
struct Buffer {
  std::mutex mutex;
  uint32_t tid = 0;
  std::unordered_map<uint64_t, Entry> entries;
  std::map<std::tuple<uint32_t, uint32_t, uint32_t>, Held> held;  // (holder, its call, lock)
};
std::mutex g_mutex;
std::vector<std::shared_ptr<Buffer>> g_buffers;

// A thread's name by id, looked up when reported (a new thread starts with
// its creator's name and the game names it after).
std::string ThreadName(uint32_t tid) {
  std::string name;
#if defined(_WIN32)
  using GetDescription = HRESULT(WINAPI*)(HANDLE, PWSTR*);
  static const auto getDescription = reinterpret_cast<GetDescription>(reinterpret_cast<void*>(
      GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription")));
  HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, DWORD(tid));
  if (thread) {
    PWSTR wide = nullptr;
    if (getDescription && SUCCEEDED(getDescription(thread, &wide)) && wide) {
      int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
      if (bytes > 1) {
        name.resize(size_t(bytes - 1));
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, name.data(), bytes, nullptr, nullptr);
      }
      LocalFree(wide);
    }
    CloseHandle(thread);
  }
#else
  if (FILE* f = std::fopen(fmt::format("/proc/self/task/{}/comm", tid).c_str(), "r")) {
    char text[64] = {};
    if (std::fgets(text, sizeof(text), f)) {
      name = text;
      while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) {
        name.pop_back();
      }
    }
    std::fclose(f);
  }
#endif
  return name.empty() ? fmt::format("thread {}", tid) : name;
}

uint32_t CurrentThreadId() {
#if defined(_WIN32)
  return uint32_t(GetCurrentThreadId());
#else
  return uint32_t(gettid());
#endif
}

Buffer& Mine() {
  thread_local std::shared_ptr<Buffer> mine;
  if (!mine) {
    mine = std::make_shared<Buffer>();
    mine->tid = CurrentThreadId();
    std::lock_guard lock(g_mutex);
    g_buffers.push_back(mine);
  }
  return *mine;
}

void ObserveLock(uint32_t holderHandle, uint32_t holderLr, uint32_t cs, int64_t ns) {
  Buffer& mine = Mine();
  uint32_t call = holderLr ? holderLr - 4 : 0;
  std::lock_guard lock(mine.mutex);
  auto& held = mine.held[{holderHandle, call, cs}];
  held.holder = holderHandle, held.holderCall = call, held.cs = cs, held.ns += ns, held.count++;
}

void Observe(const char* name, uint32_t lr, uint32_t, int64_t ns) {
  Buffer& buffer = Mine();
  auto* mine = &buffer;
  std::lock_guard lock(mine->mutex);
  uint32_t call = lr - 4;
  auto& entry = mine->entries[(uint64_t(call) << 32) ^ uint64_t(uintptr_t(name))];
  entry.name = name, entry.call = call, entry.ns += ns, entry.count++;
}

void Report() {
  static bool started = false;
  static auto last = std::chrono::steady_clock::now();
  if (!started) {
    started = true;
    const char* off = std::getenv("NG2_PROFILE_KERNEL");  // (0: not timed)
    if (!off || std::strcmp(off, "0") != 0) {
      rex::SetWaitObserver(&Observe);
      rex::SetLockObserver(&ObserveLock);
    }
    return;
  }
  auto now = std::chrono::steady_clock::now();
  double seconds = std::chrono::duration<double>(now - last).count();
  if (seconds < 5.0) {
    return;
  }
  last = now;
  const uint32_t self = CurrentThreadId();
  struct Row {
    double ms;
    std::string text;
  };
  std::vector<Row> rows, heldRows;
  std::lock_guard lock(g_mutex);
  for (auto& buffer : g_buffers) {
    std::lock_guard bufferLock(buffer->mutex);
    if (buffer->entries.empty() && buffer->held.empty()) {
      continue;
    }
    std::string thread = ThreadName(buffer->tid);
    if (buffer->tid == self) {
      thread += " (renderer)";
    }
    for (auto& [key, entry] : buffer->entries) {
      double ms = entry.ns / 1e6 / seconds;
      if (ms >= 2.0) {
        const char* name = entry.name;
        if (std::strncmp(name, "__imp__", 7) == 0) {
          name += 7;
        }
        rows.push_back({ms, fmt::format("{}: {} at {:08X} {:.0f} ({:.0f} a second)", thread, name,
                                        entry.call, ms, entry.count / seconds)});
      }
    }
    buffer->entries.clear();
    for (auto& [key, held] : buffer->held) {
      double ms = held.ns / 1e6 / seconds;
      if (ms >= 2.0) {
        heldRows.push_back({ms, held.holder ? fmt::format("{} for {:08X} (its last call at {:08X}; lock {:08X}) {:.0f} ({:.0f} a second)",
                                                         thread, held.holder, held.holderCall, held.cs, ms,
                                                         held.count / seconds)
                                             : fmt::format("{} for a thread that had let go (lock {:08X}) {:.0f} ({:.0f} a second)",
                                                         thread, held.cs, ms, held.count / seconds)});
      }
    }
    buffer->held.clear();
  }
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.ms > b.ms; });
  std::string line;
  for (size_t i = 0; i < rows.size() && i < 24; i++) {
    line += fmt::format("{}{}", i ? "; " : " ", rows[i].text);
  }
  if (!line.empty()) {
    REXLOG_INFO("kernel waits, ms each second:{}", line);
  }
  // (critical sections: the waiting thread, the one that held it and its last call)
  std::sort(heldRows.begin(), heldRows.end(), [](const Row& a, const Row& b) { return a.ms > b.ms; });
  line.clear();
  for (size_t i = 0; i < heldRows.size() && i < 12; i++) {
    line += fmt::format("{}{}", i ? "; " : " ", heldRows[i].text);
  }
  if (!line.empty()) {
    REXLOG_INFO("locks waited for, ms each second:{}", line);
  }
}
}  // namespace kernel_waits

void ReportProfile() {
  ReportHitch();
  if (g_profile.enabled) {
    ReportThreads();
    kernel_waits::Report();
  }
  // (the game's own waits, ms each second: where a thread that isn't busy is)
  static auto lastWaits = std::chrono::steady_clock::now();
  if (g_profile.enabled && std::chrono::steady_clock::now() - lastWaits >= std::chrono::seconds(1)) {
    double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - lastWaits).count();
    lastWaits = std::chrono::steady_clock::now();
    int64_t waits[int(WaitKind::kCount)];
    TakeWaitTimes(waits);
    REXLOG_INFO("waits, ms each second: main loop for the render thread {:.0f}, render thread for a frame "
                "{:.0f}, vblank limiter {:.0f}, GPU fences {:.0f}",
                waits[0] / 1e6 / seconds, waits[1] / 1e6 / seconds, waits[2] / 1e6 / seconds,
                waits[3] / 1e6 / seconds);
  }
  g_profile.frames++;
  auto now = std::chrono::steady_clock::now();
  if (!g_profile.enabled || now - g_profile.last < std::chrono::seconds(1)) {
    return;
  }
  std::string line;
  for (size_t i = 0; i < size_t(Stage::kCount); i++) {
    line += fmt::format(" {} {:.1f}", kStageNames[i], g_profile.nanoseconds[i] / 1e6);
  }
  REXLOG_INFO("video: {} frames, ms:{}; compared {:.1f} MB ({:.1f} MB quiet for 1 s), "
              "end of frame {:.1f} MB in {:.1f} ms, uploaded {:.1f} MB; textures {} "
              "looked up, {:.1f} MB hashed, {} made {:.1f} MB",
              g_profile.frames, line, g_profile.comparedBytes / 1048576.0,
              g_profile.quietBytes / 1048576.0, g_profile.finishBytes / 1048576.0,
              g_profile.finishNs / 1e6,
              g_profile.uploadedBytes / 1048576.0, g_profile.textureLookups,
              g_profile.hashedBytes / 1048576.0, g_profile.texturesMade,
              g_profile.textureMadeBytes / 1048576.0);
  if (g_profile.gpuFrames) {
    double frames = double(g_profile.gpuFrames);
    REXLOG_INFO("video: GPU {:.2f} ms a frame: resolves {:.2f}, present {:.2f} ({} frames timed); "
                "{:.0f} passes, {:.0f} barriers a frame",
                g_profile.gpuNs / 1e6 / frames, g_profile.gpuResolveNs / 1e6 / frames,
                g_profile.gpuPresentNs / 1e6 / frames, g_profile.gpuFrames,
                g_profile.passes / double(std::max<uint64_t>(g_profile.frames, 1)),
                g_profile.barriers / double(std::max<uint64_t>(g_profile.frames, 1)));
    REXLOG_INFO("video: guest memory copies a frame: {:.1f} in the prologue, {:.1f} in order",
                g_profile.prologueCopies / double(std::max<uint64_t>(g_profile.frames, 1)),
                g_profile.inOrderCopies / double(std::max<uint64_t>(g_profile.frames, 1)));
    std::vector<std::pair<uint64_t, std::string>> passes;
    for (auto& [label, ns] : g_profile.gpuPassNs) {
      passes.emplace_back(ns, label);
    }
    std::sort(passes.rbegin(), passes.rend());
    std::string top;
    for (size_t i = 0; i < passes.size() && i < 6; i++) {
      top += fmt::format("{}{} {:.2f}", i ? "; " : "", passes[i].second, passes[i].first / 1e6 / frames);
    }
    REXLOG_INFO("video: GPU ms a frame by pass target: {}", top);
    if (!g_profile.gpuDrawNs.empty()) {
      std::vector<std::pair<uint64_t, std::pair<uint64_t, uint64_t>>> pairs;
      for (auto& [shaders, timed] : g_profile.gpuDrawNs) {
        pairs.emplace_back(timed.first, shaders);
      }
      std::sort(pairs.rbegin(), pairs.rend());
      std::string draws;
      // (NG2_PROFILE_TOP=<n>: that many pairs instead of 8)
      static const size_t top = [] {
        const char* v = std::getenv("NG2_PROFILE_TOP");
        return v ? size_t(std::max(1, std::atoi(v))) : size_t(8);
      }();
      for (size_t i = 0; i < pairs.size() && i < top; i++) {
        auto [vs, ps] = pairs[i].second;
        draws += fmt::format("{}vs {:016X} ps {:016X} {:.2f} ({:.0f} draws)", i ? "; " : "", vs, ps,
                             pairs[i].first / 1e6 / frames,
                             g_profile.gpuDrawNs[pairs[i].second].second / frames);
      }
      REXLOG_INFO("video: GPU ms a frame by shaders: {}", draws);
    }
  }
  g_profile = Profile{};
  g_profile.last = now;
}

// Guest physical memory as the GPU sees it (512 MB): vertex data read by the
// shaders and memory export targets, addressed like the console.
constexpr uint64_t GUEST_MEMORY_SIZE = 512ull << 20;
std::unique_ptr<RenderBuffer> g_guestMemory;
uint64_t g_guestMemoryAddress = 0;
// What g_guestMemory holds, byte for byte, as of the uploads recorded so far
// (calloc: untouched pages cost nothing). Ranges compare the guest's memory
// with it rather than with their own last contents: draws with different
// ranges over the same memory (a ring buffer reused with other sizes)
// overwrite each other's uploads.
uint8_t* g_guestMemoryShadow = nullptr;

// Ranges synced: the frame they were last checked in and the frame they last
// changed in. A range that hasn't changed for a frame is checked once a
// frame; one that has (a dynamic buffer the game fills in batches, which no
// GPU ever stalls here) is checked on every draw, and so is one caught
// written between its draws (dynamic) until it stays unchanged for 8 frames.
//
// Some buffers are written after the draw that reads them: the game's jobs
// fill bone matrices while the render thread goes on, since the console's
// GPU reads them only after the frame is kicked off. A range found changed
// at the end of a frame it was drawn in becomes late: its copy is still
// recorded at its first draw in a frame, but filled from guest memory just
// before the frame is submitted.
//
// Bone palettes (fetch slot 94) are late from their first draw: they rotate
// through three buffers, and a buffer the jobs fill only after the frame's
// draws looked unchanged at its draws, was never caught being written after
// them, and its draws used the bones of three frames before (Ryu's eyelids
// in cutscenes; how far the jobs get depends on CPU timing).
struct GuestMemoryRange {
  uint64_t checkedFrame = ~0ull;
  uint64_t changedFrame = 0;
  uint64_t lateFrame = ~0ull;  // frame its late copy was recorded in
  bool late = false;
  // Found written between its draws while checked once a frame: checked at every draw until
  // it stays unchanged for a while.
  bool dynamic = false;
  uint8_t finishTurn = 0;  // (FinishGuestMemory's 1 in 8)
};
std::unordered_map<uint64_t, GuestMemoryRange> g_guestMemoryRanges;
constexpr uint64_t kRangeStableFrames = 600;
constexpr uint64_t kRangeRecheckFrames = 4;
struct FrameRange {
  uint32_t address, size;
  GuestMemoryRange* range;
  uint8_t* lateCopy;  // upload memory to fill, if late
};
// Ranges drawn with this frame, each once.
std::vector<FrameRange> g_frameRanges;

// Per-frame upload memory for constants and copies.
constexpr uint64_t UPLOAD_CHUNK_SIZE = 32ull << 20;
struct UploadChunk {
  std::unique_ptr<RenderBuffer> buffer;
  uint64_t size = 0;
  uint8_t* data = nullptr;
  uint64_t address = 0;
};
struct UploadAllocator {
  std::vector<UploadChunk> chunks;
  size_t chunk = 0;
  uint64_t offset = 0;
  bool host = false;  // in system memory (see g_copyUploads)
  void Reset() {
    chunk = 0;
    offset = 0;
  }
};
UploadAllocator g_uploads[NUM_FRAMES];
// What the GPU only copies from (guest memory, late copies, texture levels,
// movie frames), in system memory: an upload buffer the shaders read goes to
// VRAM through the PCIe BAR, where the CPU writes slowly on a narrow link
// (#78: an RX 6500 XT, PCIe x4, spent 400 ms a second at the end of the frame
// filling the late copies; on an R7 240 at PCIe 3.0 x2, 85 ms -> 5 ms). The
// constants and indices the shaders read stay in VRAM: the GPU would read them
// over the link at every draw.
UploadAllocator g_copyUploads[NUM_FRAMES];
// The pictures between's constants and bones, made on their own thread while
// the game goes on (NG2_INTERP): reset with the frame's.
UploadAllocator g_interpUploads[NUM_FRAMES];
struct Upload {
  RenderBuffer* buffer;
  uint64_t offset;
  uint8_t* data;
  uint64_t address;
};

// Shaders created by the game, by guest object.
struct GuestShader {
  uint32_t container = 0;
  const ShaderCacheEntry* entry = nullptr;
  // Vertex shaders: usage and usage index of each declared element slot.
  std::vector<std::pair<uint8_t, uint8_t>> elements;
  // Pixel shaders: color outputs written (bit n = oCn).
  uint32_t colorOutputs = 0;
  // Pixel shaders: the sampler slots of their normal maps (bit n = slot n),
  // by the names in the container's constant table.
  uint32_t normalMapSlots = 0;
};
std::unordered_map<uint32_t, std::unique_ptr<GuestShader>> g_guestShaders;
GuestShader* IdentifyShaderObject(uint32_t object, bool pixel);  // gbmp (defined below)
std::unique_ptr<uint8_t[]> g_spirvCache;
// Host shaders by cache entry: they live as long as the device, so pipelines
// can refer to them.
std::unordered_map<const ShaderCacheEntry*, std::unique_ptr<RenderShader>> g_hostShaders;

std::unordered_map<uint64_t, std::unique_ptr<RenderPipeline>> g_pipelines;

// Guest textures by fetch constant, with the hash of their memory when last
// uploaded: checked once a frame, or every kTextureRecheckFrames frames it is
// drawn with once unchanged for kTextureStableFrames (hashing every bound
// texture each frame was ~40% of the draw stage). A texture rewritten in place
// after that shows up to that many frames late.
constexpr uint64_t kTextureStableFrames = 120;
constexpr uint64_t kTextureRecheckFrames = 8;
struct CachedTexture {
  std::unique_ptr<HostTexture> host;
  uint64_t contentHash = 0;
  uint64_t checkedFrame = ~0ull;
  uint64_t changedFrame = 0;
};
std::unordered_map<uint64_t, CachedTexture> g_textures;
// A guest coordinate (pixel edge) at a target's scale, in host pixels: at a
// half scale, odd ones land on a host pixel's centre, which the rasterizer
// gives to the shape starting there (top-left rule): rounded down, the same
// for every edge (sizes, rects, scissors), so they agree with what draws
// cover and rects that meet in guest pixels still meet.
uint32_t HostCoord(uint32_t guest, uint32_t halfScale) {
  return guest * halfScale / 2;
}
int32_t HostCoord(int32_t guest, uint32_t halfScale) {
  return guest >= 0 ? int32_t(uint32_t(guest) * halfScale / 2)
                    : -int32_t((uint32_t(-guest) * halfScale + 1) / 2);
}
float ScaleOf(uint32_t halfScale) {
  return float(halfScale) * 0.5f;
}
// render_scale in halves: the nearest of Render Scale's choices (1, 1.5,
// then whole numbers to 8; a tie the smaller), as its menu row shows it.
uint32_t RenderScaleHalves() {
  double v = REXCVAR_GET(render_scale);
  static constexpr uint32_t kChoices[] = {2, 3, 4, 6, 8, 10, 12, 14, 16};
  uint32_t best = kChoices[0];
  for (uint32_t c : kChoices) {
    if (std::abs(c * 0.5 - v) < std::abs(best * 0.5 - v)) {
      best = c;
    }
  }
  return best;
}

// Host textures replaced while a frame may still use them: freed once that
// frame's fence has passed.
std::vector<std::unique_ptr<HostTexture>> g_garbage[NUM_FRAMES];
uint64_t g_frameCount = 0;
// Render scale: render targets and the textures resolved from them have this
// many host pixels per guest pixel each way (render_scale, applied between
// frames by ApplyRenderScale).
uint32_t g_resolutionScale = 2;  // in halves (render_scale x 2)
// The game's final 1280x720 picture (its 3D scene scaled up, the post effects'
// last pass and the HUD) at no more than the window shows: the scale that
// covers the window (Present: g_windowScale), up to the render scale. At 3x on
// a 1080p screen it was 3840x2160, drawn and copied out to be shrunk to
// 1920x1080 (#139: ~1.5 ms a frame on a laptop RTX 4050); at 2x, 2560x1440.
// NG2_FINAL_FULL_SCALE=1: at the render scale, as before.
uint32_t g_finalScale = 2;  // in halves
std::atomic<uint32_t> g_windowScale{0};  // in halves; 0: no window size yet
// gbmp: the 3D scene's colour + depth targets (1280x736, the tiled area of a 1280x720 frame) at this
// scale: the render scale, or below it with FSR upscaling (FsrSceneScaleFor, ApplyRenderScale).
uint32_t g_sceneScale = 2;  // in halves
bool SceneTarget(uint32_t width, uint32_t height) {
  return width == 1280 && height == 736;
}
bool FinalTarget(uint32_t width, uint32_t height) {
  return width == 1280 && height == 720;
}
uint32_t FinalScaleFor(uint32_t scale) {
  // (base_resolution_720p: the 3D scene is 1280x720 too, at the render scale)
  static const bool full = [] {
    const char* v = std::getenv("NG2_FINAL_FULL_SCALE");
    return (v && *v == '1') || ::ng2::Base720p();
  }();
  uint32_t window = g_windowScale.load(std::memory_order_relaxed);
  return full || window == 0 ? scale : std::min(scale, window);
}
// MSAA samples for the targets the game multisamples (antialiasing, applied
// with the render scale).
uint32_t g_antialiasing = 2;
// The setting, stepped down to what the device multisamples for the color
// and depth formats the game's multisampled targets use.
uint32_t AntialiasingSetting() {
  int32_t setting = REXCVAR_GET(antialiasing);
  uint32_t samples = setting >= 8 ? 8 : setting >= 4 ? 4 : setting >= 2 ? 2 : 0;
  if (!g_device) {
    return samples;
  }
  for (; samples > 2; samples /= 2) {
    bool supported = true;
    for (RenderFormat format :
         {RenderFormat::R8G8B8A8_UNORM, RenderFormat::R16G16B16A16_FLOAT,
          RenderFormat::D32_FLOAT_S8_UINT}) {
      supported &= (g_device->getSampleCountsSupported(format) & samples) != 0;
    }
    if (supported) {
      break;
    }
  }
  return samples;
}
// The Options header picture's guest address, and how much wider ours is
// than the game's (1: the game's is shown).
struct MenuHeader {
  uint32_t base = ~0u;
  float widthScale = 1.0f;
} g_menuHeader;
// The in-game list's header picture's guest address (ours is drawn at the
// game's width).
uint32_t g_inGameHeaderBase = ~0u;
// The display gamma table (UpdateGammaTable).
std::unique_ptr<HostTexture> g_gammaTable;
uint64_t g_gammaTableHash = 0;
std::vector<uint16_t> g_gammaCpu;  // gbmp: the table as uploaded (3 x 256), for screenshots; empty = none

// NG2_DEBUG_HIGHLIGHT=<vs hash>: that vertex shader's draws in magenta.
// =cycle:<seconds>: from that long after the first draw, each vertex shader
// seen in turn for 2 s (logged), to find which draws are which.
// =all: every skinned vertex shader in its own color (DebugColor, logged).
// =rigid: the unskinned ones, small draws only. =<hash>,<hash>...: those, a
// color each.
bool Highlighted(uint64_t vertexShader) {
  static const char* spec = std::getenv("NG2_DEBUG_HIGHLIGHT");
  if (!spec) {
    return false;
  }
  if (std::strcmp(spec, "all") == 0 || std::strcmp(spec, "rigid") == 0) {
    return true;
  }
  static const bool cycle = std::strncmp(spec, "cycle:", 6) == 0;
  if (!cycle && std::strchr(spec, ',')) {  // <hash>,<hash>...: any of them
    return std::strstr(spec, fmt::format("{:016X}", vertexShader).c_str()) != nullptr;
  }
  if (!cycle) {
    static const uint64_t hash = std::strtoull(spec, nullptr, 16);
    return vertexShader == hash;
  }
  static const auto start = std::chrono::steady_clock::now();
  static const double begin = std::strtod(spec + 6, nullptr);
  double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  if (elapsed < begin) {
    return false;
  }
  static std::vector<uint64_t> seen;
  if (std::find(seen.begin(), seen.end(), vertexShader) == seen.end()) {
    seen.push_back(vertexShader);
  }
  size_t index = size_t((elapsed - begin) / 2.0) % seen.size();
  static size_t logged = ~size_t(0);
  if (index != logged) {
    logged = index;
    REXLOG_INFO("video: highlighting vs {:016X} ({} of {})", seen[index], index, seen.size());
  }
  return vertexShader == seen[index];
}

// The highlight color for a vertex shader: magenta, or with
// NG2_DEBUG_HIGHLIGHT=all, rigid or a list one from its hash, logged the first time.
void DebugColor(uint64_t vertexShader, float color[4]) {
  static const char* spec = std::getenv("NG2_DEBUG_HIGHLIGHT");
  if (!spec || (std::strcmp(spec, "all") != 0 && std::strcmp(spec, "rigid") != 0 &&
                !std::strchr(spec, ','))) {
    color[0] = 1.0f, color[1] = 0.0f, color[2] = 1.0f, color[3] = 1.0f;
    return;
  }
  uint64_t mixed = XXH3_64bits(&vertexShader, sizeof(vertexShader));
  uint32_t rgb[3] = {uint32_t(mixed & 0xFF), uint32_t((mixed >> 8) & 0xFF),
                     uint32_t((mixed >> 16) & 0xFF)};
  static std::unordered_set<uint64_t> logged;
  if (logged.insert(vertexShader).second) {
    REXLOG_INFO("video: vs {:016X} color {} {} {}", vertexShader, rgb[0], rgb[1], rgb[2]);
  }
  for (int i = 0; i < 3; i++) {
    color[i] = float(rgb[i]) / 255.0f;
  }
  color[3] = 1.0f;
}

// F7: the next frames' draws (NG2_TRACE_FRAMES, 60 by default) into
// ~/ng2-trace-<n>/draws.txt, with a small picture every 10 frames, for bug
// reports. The key is seen on SDL's event thread; the trace starts at the
// next present. gbmp: only with NG2_TRACE=1 (a player's F7 wrote ~350 MB with
// a memory dump and froze the game for a moment).
std::atomic<bool> g_traceRequest{false};
std::atomic<bool> g_interpShotRequest{false};  // F8 (NG2_INTERP_SHOTS): take the pictures now
FILE* g_traceFile = nullptr;
std::string g_traceDir;
int64_t g_traceFrames = 0, g_traceLeft = 0;
// F7's first frame: each draw's vertex shader constants (256 x 16 bytes, as
// the guest has them: big-endian), in draw order, beside its draw lines.
FILE* g_traceConstants = nullptr;
// NG2_TRACE_ALL_CONSTANTS=1: every traced frame's, and the pixel shader
// constants (224 x 16 bytes) into ps-constants-<n>.bin too.
FILE* g_tracePsConstants = nullptr;
bool TraceAllConstants() {
  static const bool all = [] {
    const char* v = std::getenv("NG2_TRACE_ALL_CONSTANTS");
    return v && *v == '1';
  }();
  return all;
}
thread_local std::string g_drawStack;  // NG2_TRACE_STACKS: the last draw's guest call chain

std::atomic<bool> g_screenshotRequest{false};  // gbmp: F12

bool SDLCALL WatchTraceKey(void*, SDL_Event* event) {
  if (event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_F12 && !event->key.repeat) {
    g_screenshotRequest = true;
  }
  if (event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_F8 && !event->key.repeat) {
    g_interpShotRequest = true;
  }
  static const bool traceKey = [] {
    const char* on = std::getenv("NG2_TRACE");
    return on && *on && *on != '0';
  }();
  if (traceKey && event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_F7 && !event->key.repeat) {
    g_traceRequest = true;
  }
  return true;
}

// A line of a trace: into F7's file while it records, else the log.
template <typename... Args>
void TraceLog(fmt::format_string<Args...> format, Args&&... args) {
  if (g_traceFile) {
    fmt::print(g_traceFile, format, std::forward<Args>(args)...);
    std::fputc('\n', g_traceFile);
  } else {
    REXLOG_INFO("{}", fmt::format(format, std::forward<Args>(args)...));
  }
}

// NG2_TRACE_FRAME=<n>: log what frame n draws; t<seconds>: the first frame
// that starts that long after the first draw. A +<count> suffix traces that
// many frames from there.
// NG2_TRACE_PICTURES_ONLY=1: F7 takes the pictures alone, no draws or memory (a
// trace's own slowness can hide what it's after).
bool TracePicturesOnly() {
  static const bool only = [] {
    const char* v = std::getenv("NG2_TRACE_PICTURES_ONLY");
    return v && *v && *v != '0';
  }();
  return only;
}

bool Tracing() {
  if (g_traceFile) {
    return !TracePicturesOnly();
  }
  static const char* spec = std::getenv("NG2_TRACE_FRAME");
  static const bool byTime = spec && spec[0] == 't';
  static int64_t frame = spec && !byTime ? std::strtoll(spec, nullptr, 10) : -1ll;
  static const int64_t count = [] {
    const char* plus = spec ? std::strchr(spec, '+') : nullptr;
    return plus ? std::max<int64_t>(std::strtoll(plus + 1, nullptr, 10), 1) : 1;
  }();
  if (byTime && frame < 0) {
    static const auto start = std::chrono::steady_clock::now();
    if (std::chrono::steady_clock::now() - start >=
        std::chrono::duration<double>(std::strtod(spec + 1, nullptr))) {
      frame = int64_t(g_frameCount) + 1;
    }
  }
  return frame >= 0 && int64_t(g_frameCount) >= frame && int64_t(g_frameCount) < frame + count;
}

std::unordered_map<uint64_t, std::pair<uint32_t, std::unique_ptr<RenderSampler>>> g_samplers;
uint32_t g_nextSampler = SAMPLER_FIRST_FREE;

// Render targets by EDRAM placement and shape.
struct SurfaceKey {
  uint32_t edramBase;
  uint32_t format;  // host RenderFormat, or 0x100 for depth
  uint32_t width;
  uint32_t height;
  uint32_t msaa;
  bool operator==(const SurfaceKey&) const = default;
};
struct SurfaceKeyHash {
  size_t operator()(const SurfaceKey& k) const {
    return (size_t(k.edramBase) * 0x9E3779B1u) ^ (size_t(k.format) << 20) ^
           (size_t(k.width) << 40) ^ (size_t(k.height) << 8) ^ k.msaa;
  }
};
std::unordered_map<SurfaceKey, std::unique_ptr<HostTexture>, SurfaceKeyHash> g_surfaces;

// Textures written by resolves, by guest physical base address and shape
// (ResolvedKey): different shapes can share an address, e.g. two shadow map
// sizes resolved to the same memory in one frame.
std::unordered_map<uint64_t, std::unique_ptr<HostTexture>> g_resolvedTextures;
// gbmp: resolves at a lower scale than their destination's, before being stretched into it
// (RunResolve), by format and host size.
std::unordered_map<uint64_t, std::unique_ptr<HostTexture>> g_resolveScratch;
// The latest resolve to each address, for a texture that views it with
// another shape or format.
std::unordered_map<uint32_t, HostTexture*> g_lastResolve;
// Resolves don't write guest memory, so the memory a resolve targets keeps
// its old bytes. When the CPU later writes there (a texture loaded into memory
// that was once a render target), the resolved textures for that address are
// stale and the guest texture is read instead.
struct ResolvedMemory {
  uint32_t size = 0;
  uint64_t hash = 0;
  uint64_t checkedFrame = ~0ull;
  uint64_t resolvedFrame = 0;  // gbmp: the latest resolve's frame (for the log of old reads)
  bool stale = false;
};
std::unordered_map<uint32_t, ResolvedMemory> g_resolvedMemory;

// Framebuffers by attachment.
struct FramebufferKey {
  const HostTexture* colors[4] = {};
  const HostTexture* depth = nullptr;
  bool operator==(const FramebufferKey&) const = default;
};
struct FramebufferKeyHash {
  size_t operator()(const FramebufferKey& k) const {
    return XXH3_64bits(&k, sizeof(k));
  }
};
std::unordered_map<FramebufferKey, std::unique_ptr<RenderFramebuffer>, FramebufferKeyHash>
    g_framebuffers;

// The framebuffer last set on the command list (plume resumes it after
// barriers and copies end the render pass).
const RenderFramebuffer* g_boundFramebuffer = nullptr;

// Drops cached framebuffers that use a texture about to be freed.
void ForgetTexture(const HostTexture* texture) {
  // (the last resolve to an address, if it's this one: it's being freed)
  for (auto it = g_lastResolve.begin(); it != g_lastResolve.end();) {
    it = it->second == texture ? g_lastResolve.erase(it) : std::next(it);
  }
  for (auto it = g_framebuffers.begin(); it != g_framebuffers.end();) {
    const auto& key = it->first;
    if (std::find(std::begin(key.colors), std::end(key.colors), texture) != std::end(key.colors) ||
        key.depth == texture) {
      if (g_boundFramebuffer == it->second.get()) {
        g_boundFramebuffer = nullptr;
      }
      it = g_framebuffers.erase(it);
    } else {
      ++it;
    }
  }
}


// Formats ---------------------------------------------------------------------

RenderFormat ColorTargetFormat(uint32_t format) {
  switch (xenos::ColorRenderTargetFormat(format)) {
    case xenos::ColorRenderTargetFormat::k_8_8_8_8:
    case xenos::ColorRenderTargetFormat::k_8_8_8_8_GAMMA:
      return RenderFormat::R8G8B8A8_UNORM;
    case xenos::ColorRenderTargetFormat::k_2_10_10_10:
    case xenos::ColorRenderTargetFormat::k_2_10_10_10_AS_10_10_10_10:
      return RenderFormat::R16G16B16A16_UNORM;
    case xenos::ColorRenderTargetFormat::k_2_10_10_10_FLOAT:
    case xenos::ColorRenderTargetFormat::k_2_10_10_10_FLOAT_AS_16_16_16_16:
    case xenos::ColorRenderTargetFormat::k_16_16_16_16_FLOAT:
      return RenderFormat::R16G16B16A16_FLOAT;
    case xenos::ColorRenderTargetFormat::k_16_16:
      return RenderFormat::R16G16_SNORM;
    case xenos::ColorRenderTargetFormat::k_16_16_16_16:
      return RenderFormat::R16G16B16A16_SNORM;
    case xenos::ColorRenderTargetFormat::k_16_16_FLOAT:
      return RenderFormat::R16G16_FLOAT;
    case xenos::ColorRenderTargetFormat::k_32_FLOAT:
      return RenderFormat::R32_FLOAT;
    case xenos::ColorRenderTargetFormat::k_32_32_FLOAT:
      return RenderFormat::R32G32_FLOAT;
  }
  return RenderFormat::R8G8B8A8_UNORM;
}

// Test switches for #2 (AMD's Windows driver: the draws that sample the
// shadow map, a 16_16 resolve, cost 2-4 ms each there).
// NG2_TEST_SHADOW_FORMAT=float: 16_16 resolves kept as R16G16_FLOAT (the same
// range, less precision) instead of R16G16_SNORM. NG2_TEST_NO_BORDER=1: clamp
// to border samples as clamp to edge.
bool TestSwitch(const char* name, const char* value) {
  const char* v = std::getenv(name);
  bool on = v && std::strcmp(v, value) == 0;
  if (on) {
    REXLOG_INFO("video: test switch {}={}", name, value);
  }
  return on;
}
bool TestShadowFloat() {
  static const bool on = TestSwitch("NG2_TEST_SHADOW_FORMAT", "float");
  return on;
}
bool TestNoBorder() {
  static const bool on = TestSwitch("NG2_TEST_NO_BORDER", "1");
  return on;
}

// Even presents (#36, #46). gbmp: off, NG2_TEST_EVEN_PRESENT=1 turns them on:
// they are for Ninja Gaiden 2's frames in pairs (below), which this game, with
// its own 60 Hz lock, does not make (2026-12-23: without them no gap under 7 ms
// in 232 s, under 10 ms in 3 of them). A present that would follow the last by less than 90% of a
// refresh waits until then. With a frame's work near a
// refresh the game hands frames over in pairs (3 then 33 ms apart); this
// spreads them out so the display's queue doesn't run dry between them, at up
// to a frame of latency while it happens. The last part of the wait spins
// (Windows' sleeps are whole milliseconds).
void EvenOutPresent() {
  static const bool on = TestSwitch("NG2_TEST_EVEN_PRESENT", "1");
  // (with V-Sync on: FIFO or Mailbox; off, the game runs uncapped and this
  // would cap it near the refresh rate. gbmp: not in Adaptive, which is there
  // to show a late frame at once)
  int32_t mode = REXCVAR_GET(present_mode);
  if (!on || !REXCVAR_GET(vsync) || (mode != 1 && mode != 2)) {
    return;
  }
  static int64_t last = 0;
  int64_t refresh = 0, period = 16'666'667;
  int64_t measured = 0;
  if (DisplayRefresh(&refresh, &measured) && measured > 4'000'000 && measured < 50'000'000) {
    // (a frame's: the whole refreshes nearest 60 Hz, 2 on a 120 Hz panel)
    period = measured * std::clamp<int64_t>((16'666'667 + measured / 2) / measured, 1, 4);
  }
  int64_t now = SteadyNs();
  int64_t until = last + period * 9 / 10;
  if (last && now < until) {
#if defined(_WIN32)
    constexpr int64_t kSpin = 1'500'000;
#else
    constexpr int64_t kSpin = 300'000;
#endif
    if (until - now > kSpin) {
      std::this_thread::sleep_for(std::chrono::nanoseconds(until - now - kSpin));
    }
    while (SteadyNs() < until) {
      std::this_thread::yield();
    }
  }
  last = SteadyNs();
}

// gbmp: V-Sync Adaptive where the driver lets each present choose its mode (plume setPresentModeSwitch; NVIDIA).
// Vulkan's own (FIFO relaxed) still held late frames to the next refresh on Windows (33 ms frames, 2026-12-23). A
// FIFO swapchain; a present is Immediate when its frame is late (over 21 ms after the last) or the game runs below
// 60 (the last eight frames over 17.5 ms apart on average), until it is back at 60 for half a second. Not at the 30
// fps of menus and films (over 28 ms on average), which FIFO shows evenly.
std::atomic<bool> g_adaptiveSwitch{false};
bool AdaptiveShowsAtOnce() {
  static int64_t last = 0, logAt = 0;
  static double gaps[8] = {};
  static uint32_t next = 0, onTime = 0, shown = 0, frames = 0;
  static bool below = false;
  const int64_t now = SteadyNs();
  const double gap = last ? std::min(double(now - last) / 1e6, 100.0) : 16.7;
  last = now;
  double before = 0;
  for (double g : gaps) before += g / 8;
  gaps[next++ % 8] = gap;
  double average = 0;
  for (double g : gaps) average += g / 8;
  if (average > 17.5 && average < 28.0) {
    below = true;
    onTime = 0;
  } else if (average >= 28.0 || ++onTime >= 30) {
    below = false;
  }
  const bool atOnce = below || (gap > 21.0 && before < 28.0);
  frames++;
  shown += atOnce;
  if (now - logAt >= 1'000'000'000) {
    if (shown) {
      REXLOG_INFO("video: V-Sync adaptive: {} of {} frames shown at once", shown, frames);
    }
    logAt = now;
    shown = frames = 0;
  }
  return atOnce;
}

// Host format for a resolve destination (a guest texture written by the GPU).
RenderFormat ResolveTextureFormat(xenos::TextureFormat format) {
  switch (format) {
    case xenos::TextureFormat::k_8_8_8_8:
    case xenos::TextureFormat::k_8_8_8_8_A:
    case xenos::TextureFormat::k_8_8_8_8_AS_16_16_16_16:
      return RenderFormat::R8G8B8A8_UNORM;
    case xenos::TextureFormat::k_2_10_10_10:
    // (the lens flare's sun test resolves its 1x1 counts into these: without
    // a host texture they were dropped and the flare read stale memory, #95)
    case xenos::TextureFormat::k_2_10_10_10_AS_16_16_16_16:
    case xenos::TextureFormat::k_16_16_16_16:
      return RenderFormat::R16G16B16A16_UNORM;
    case xenos::TextureFormat::k_16_16_16_16_FLOAT:
    case xenos::TextureFormat::k_16_16_16_16_EXPAND:
      return RenderFormat::R16G16B16A16_FLOAT;
    case xenos::TextureFormat::k_16_16:
      return TestShadowFloat() ? RenderFormat::R16G16_FLOAT : RenderFormat::R16G16_SNORM;
    case xenos::TextureFormat::k_16_16_FLOAT:
    case xenos::TextureFormat::k_16_16_EXPAND:
      return RenderFormat::R16G16_FLOAT;
    case xenos::TextureFormat::k_32_FLOAT:
    case xenos::TextureFormat::k_24_8:
    case xenos::TextureFormat::k_24_8_FLOAT:
      return RenderFormat::R32_FLOAT;
    case xenos::TextureFormat::k_32_32_FLOAT:
      return RenderFormat::R32G32_FLOAT;
    case xenos::TextureFormat::k_5_6_5:
      // (the game over screen keeps the last picture of play in one, #88:
      // without a host texture its resolves were lost and it read black)
      return RenderFormat::B5G6R5_UNORM;
    case xenos::TextureFormat::k_8:
      // (Ninja Cinema's Classic Film Filter keeps the last picture in one and
      // shows it on the frames it doesn't draw the scene: without a host
      // texture those frames were black, #123)
      return RenderFormat::R8_UNORM;
    default:
      return RenderFormat::UNKNOWN;
  }
}

// A guest target's sample count on the host: the antialiasing setting's for
// targets the game multisamples (at least the game's), none for the others.
RenderSampleCounts SampleCount(uint32_t msaa) {
  if ((msaa != 1 && msaa != 2) || g_antialiasing < 2) {
    return RenderSampleCount::COUNT_1;
  }
  uint32_t samples = std::max(g_antialiasing, msaa == 1 ? 2u : 4u);
  return samples >= 8   ? RenderSampleCount::COUNT_8
         : samples >= 4 ? RenderSampleCount::COUNT_4
                        : RenderSampleCount::COUNT_2;
}

// Render thread -----------------------------------------------------------------
//
// The game's render thread calls the hooks, which read guest memory (device
// state, constants, vertex and index data, textures) into upload memory
// there: the guest changes it right after. What goes to Vulkan (commands,
// descriptor writes, submits and presents) is queued instead, in order, and
// a thread of ours does it (NG2_RENDER_THREAD=0: at once, as before). The
// game thread stays at most a frame ahead: before it reuses a frame's upload
// memory it waits for that frame's submit and fence; only it waits on fences
// (plume's wait resets them). Anything that needs the GPU idle drains the
// queue first (Flush).

bool RenderThreadEnabled() {
  static const bool enabled = [] {
    const char* v = std::getenv("NG2_RENDER_THREAD");
    return !(v && v[0] == '0');
  }();
  return enabled;
}

// The render thread's current command list (the frame's, from its begin).
RenderCommandList* g_threadList = nullptr;

// Queued work: each a callable stored in a chunked arena (no allocation per
// item), run with the frame's real command list.
class OpArena {
 public:
  using Run = void (*)(void* op, RenderCommandList* list);
  using Destroy = void (*)(void* op);
  struct Header {
    Run run;
    Destroy destroy;
    uint32_t size;  // header and op, aligned
  };

  template <typename F>
  void Push(F&& f) {
    using T = std::decay_t<F>;
    constexpr uint32_t kAlign = 16;
    constexpr uint32_t size = (kHeaderSize + uint32_t(sizeof(T)) + kAlign - 1) & ~(kAlign - 1);
    static_assert(alignof(T) <= kAlign);
    uint8_t* at = Reserve(size);
    auto* header = reinterpret_cast<Header*>(at);
    header->run = [](void* op, RenderCommandList* list) { (*static_cast<T*>(op))(list); };
    header->destroy = [](void* op) { static_cast<T*>(op)->~T(); };
    header->size = size;
    new (at + kHeaderSize) T(std::forward<F>(f));
    count_++;
  }

  // Runs every op in order, then forgets them (the chunks are kept).
  void RunAll() {
    for (size_t c = 0; c < chunks_.size(); c++) {
      Chunk& chunk = chunks_[c];
      for (size_t at = 0; at < chunk.used;) {
        auto* header = reinterpret_cast<Header*>(chunk.data.get() + at);
        void* op = chunk.data.get() + at + kHeaderSize;
        header->run(op, g_threadList);
        header->destroy(op);
        at += header->size;
      }
      chunk.used = 0;
    }
    current_ = 0;
    count_ = 0;
  }

  // Runs every op in order and keeps them (a frame's log, run again).
  void RunKeep(RenderCommandList* list) {
    for (size_t c = 0; c < chunks_.size(); c++) {
      Chunk& chunk = chunks_[c];
      for (size_t at = 0; at < chunk.used;) {
        auto* header = reinterpret_cast<Header*>(chunk.data.get() + at);
        header->run(chunk.data.get() + at + kHeaderSize, list);
        at += header->size;
      }
    }
  }

  // Forgets every op without running it.
  void Clear() {
    for (size_t c = 0; c < chunks_.size(); c++) {
      Chunk& chunk = chunks_[c];
      for (size_t at = 0; at < chunk.used;) {
        auto* header = reinterpret_cast<Header*>(chunk.data.get() + at);
        header->destroy(chunk.data.get() + at + kHeaderSize);
        at += header->size;
      }
      chunk.used = 0;
    }
    current_ = 0;
    count_ = 0;
  }

  size_t count() const { return count_; }

 private:
  static constexpr uint32_t kHeaderSize = (sizeof(Header) + 15) & ~15u;
  static constexpr size_t kChunkSize = 256 << 10;
  struct Chunk {
    std::unique_ptr<uint8_t[]> data;
    size_t used = 0;
  };

  uint8_t* Reserve(uint32_t size) {
    while (current_ < chunks_.size() && chunks_[current_].used + size > kChunkSize) {
      current_++;
    }
    if (current_ == chunks_.size()) {
      Chunk chunk;
      chunk.data.reset(new uint8_t[kChunkSize]);  // (new is 16-byte aligned on x64)
      chunks_.push_back(std::move(chunk));
    }
    Chunk& chunk = chunks_[current_];
    uint8_t* at = chunk.data.get() + chunk.used;
    chunk.used += size;
    return at;
  }

  std::vector<Chunk> chunks_;
  size_t current_ = 0;
  size_t count_ = 0;
};

// Frame interpolation (NG2_INTERP=1, with the render thread): each frame's
// commands are kept (g_frameLogs, per frame slot) and run again at its
// present with each draw's vertex constants part of the way from the last
// frame's, for pictures between the two (interp.cpp).
OpArena g_frameLogs[NUM_FRAMES];
bool g_logOps = false;     // game thread: commands are being kept
int32_t g_drawTag = -1;    // game thread: the draw whose push constants come next
// Render thread: while a log runs again, each tagged draw's push constants.
thread_local const std::vector<std::array<uint64_t, 3>>* g_replayConstants = nullptr;
// Bone palettes (fetch slot 94, in guest memory): the copy that fills one is
// tagged with its index in the frame, and filled from elsewhere when the log
// runs again (g_replayCopies, by palette; ref null = as it was).
int32_t g_copyTag = -1;
thread_local const std::vector<RenderBufferReference>* g_replayCopies = nullptr;
// Draws that export to memory (memexport) aren't run again for the pictures:
// what they write is the frame's, once (g_drawMemExport: the next draw is one).
bool g_drawMemExport = false;

// What a frame carries from the last one in textures: a resolved texture
// read in the frame before anything is resolved to it (the eye's adaptation
// to the brightness, afterimages and glows mixed with the last frame's).
// Each picture between runs the whole frame again, so each would move that
// state on once more (the effect sped up, and the next frame starting from a
// picture's state instead of the last frame's): it's saved before the
// pictures and put back after each one (SaveCarried, RestoreCarried).
std::unordered_map<HostTexture*, bool> g_carriedTouch;  // game thread: the frame's first use, true if read
void NoteCarriedRead(HostTexture* texture) {
  if (g_logOps) {
    g_carriedTouch.emplace(texture, true);
  }
}
void NoteCarriedWrite(HostTexture* texture) {
  if (g_logOps) {
    g_carriedTouch.emplace(texture, false);
  }
}
struct CarriedTexture {
  HostTexture* texture;  // (freed frames later, through g_garbage)
  RenderTextureLayout layout;  // its layout at the frame's end, as the frame left it
};
// The frame's carried textures, and the touches forgotten for the next.
std::vector<CarriedTexture> TakeCarried() {
  std::vector<CarriedTexture> carried;
  for (auto [texture, read] : g_carriedTouch) {
    if (read && texture->texture && texture->samples == RenderSampleCount::COUNT_1) {
      carried.push_back({texture, texture->layout});
    }
  }
  g_carriedTouch.clear();
  // Each count once (it can flip between two every frame: #153's log had
  // 30 lines a second).
  static std::bitset<64> logged;
  size_t count = std::min<size_t>(carried.size(), 63);
  if (!logged[count]) {
    logged[count] = true;
    std::string list;
    for (auto& c : carried) {
      list += fmt::format(" {}x{}", c.texture->width, c.texture->height);
    }
    REXLOG_INFO("video: interp: {} textures carried from frame to frame:{}", carried.size(), list);
  }
  return carried;
}
// Render thread: each carried texture's saved copy, kept while it's carried
// (one no longer used goes after a few frames: the GPU may still read it).
struct CarriedCopy {
  std::unique_ptr<RenderTexture> texture;
  uint32_t width = 0, height = 0;
  RenderFormat format = RenderFormat::UNKNOWN;
  uint64_t usedFrame = 0;
};
std::unordered_map<const HostTexture*, CarriedCopy> g_carriedCopies;
std::vector<std::pair<uint64_t, std::unique_ptr<RenderTexture>>> g_carriedRetired;
uint64_t g_carriedFrame = 0;
RenderTexture* CarriedCopyOf(const HostTexture& texture) {
  auto& copy = g_carriedCopies[&texture];
  if (copy.texture && (copy.width != texture.width || copy.height != texture.height ||
                       copy.format != texture.format)) {
    g_carriedRetired.emplace_back(g_carriedFrame, std::move(copy.texture));
  }
  if (!copy.texture) {
    copy.texture = g_device->createTexture(RenderTextureDesc::Texture2D(
        texture.width, texture.height, 1, texture.format, RenderTextureFlag::RENDER_TARGET));
    copy.width = texture.width, copy.height = texture.height, copy.format = texture.format;
  }
  copy.usedFrame = g_carriedFrame;
  return copy.texture.get();
}
// Before the first picture: each carried texture copied aside.
void SaveCarried(RenderCommandList* l, const std::vector<CarriedTexture>& carried) {
  g_carriedFrame++;
  for (auto& c : carried) {
    RenderTexture* copy = CarriedCopyOf(*c.texture);
    if (!copy) {
      continue;
    }
    l->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
                RenderTextureBarrier(c.texture->texture.get(), RenderTextureLayout::COPY_SOURCE));
    l->barriers(RenderBarrierStage::COPY, RenderTextureBarrier(copy, RenderTextureLayout::COPY_DEST));
    l->copyTextureRegion(RenderTextureCopyLocation::Subresource(copy),
                         RenderTextureCopyLocation::Subresource(c.texture->texture.get()));
    if (c.layout != RenderTextureLayout::UNKNOWN) {
      l->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
                  RenderTextureBarrier(c.texture->texture.get(), c.layout));
    }
  }
  // Copies of textures no longer carried, and replaced ones, freed a few frames on.
  for (auto it = g_carriedCopies.begin(); it != g_carriedCopies.end();) {
    if (g_carriedFrame - it->second.usedFrame > 8) {
      g_carriedRetired.emplace_back(g_carriedFrame, std::move(it->second.texture));
      it = g_carriedCopies.erase(it);
    } else {
      ++it;
    }
  }
  std::erase_if(g_carriedRetired, [](auto& retired) { return g_carriedFrame - retired.first > 8; });
}
// After each picture: the carried textures as the last frame left them.
void RestoreCarried(RenderCommandList* l, const std::vector<CarriedTexture>& carried) {
  for (auto& c : carried) {
    auto it = g_carriedCopies.find(c.texture);
    if (it == g_carriedCopies.end() || !it->second.texture) {
      continue;
    }
    RenderTexture* copy = it->second.texture.get();
    l->barriers(RenderBarrierStage::COPY, RenderTextureBarrier(copy, RenderTextureLayout::COPY_SOURCE));
    l->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
                RenderTextureBarrier(c.texture->texture.get(), RenderTextureLayout::COPY_DEST));
    l->copyTextureRegion(RenderTextureCopyLocation::Subresource(c.texture->texture.get()),
                         RenderTextureCopyLocation::Subresource(copy));
    l->barriers(RenderBarrierStage::COPY, RenderTextureBarrier(copy, RenderTextureLayout::COPY_DEST));
    if (c.layout != RenderTextureLayout::UNKNOWN) {
      l->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
                  RenderTextureBarrier(c.texture->texture.get(), c.layout));
    }
  }
}

// The textures' layouts around the pictures. plume keeps a texture's layout
// on the object, as last recorded; the pictures run the frame's commands
// again, which were recorded for the layouts the frame found, but are
// recorded after the frame's own commands (and each after the one before),
// so plume would take those commands' last layouts for where a picture
// starts (a texture made this frame: as if loaded already). Each texture's
// layout as the frame found it is noted (game thread, in Transition, while
// the frame's commands are kept); each picture is recorded from those, and
// ends by putting the textures back to them, so the next picture and the
// frame's own commands start from them.
using TextureLayouts = std::vector<std::pair<HostTexture*, RenderTextureLayout>>;
std::unordered_map<HostTexture*, RenderTextureLayout> g_frameStartLayouts;
void NoteStartLayout(HostTexture& texture) {
  if (g_logOps) {
    g_frameStartLayouts.emplace(&texture, texture.layout);
  }
}
struct PictureLayouts {
  TextureLayouts start;  // as the frame found them
  TextureLayouts end;    // as a picture's commands (and the frame's) leave them
  // The frame's (game thread), and the notes forgotten for the next.
  void Take() {
    start.assign(g_frameStartLayouts.begin(), g_frameStartLayouts.end());
    g_frameStartLayouts.clear();
  }
  static void Track(const TextureLayouts& layouts) {  // (plume's idea of them)
    for (auto [texture, layout] : layouts) {
      if (texture->texture) {
        static_cast<plume::VulkanTexture*>(texture->texture.get())->textureLayout = layout;
      }
    }
  }
  // Before a picture's commands are recorded.
  void BeforeRecord() const { Track(start); }
  // After the first picture's: where they leave each texture.
  void NoteEnd() {
    end = start;
    for (auto& [texture, layout] : end) {
      if (texture->texture) {
        layout = static_cast<plume::VulkanTexture*>(texture->texture.get())->textureLayout;
      }
    }
  }
  // Before a picture's submit (its blit and the rest recorded then), and
  // after the pictures (for the frame's present and the next frame).
  void AtEnd() const { Track(end); }
  // Barriers back to where the frame started.
  void BackToStart(RenderCommandList* l) const {
    for (auto [texture, layout] : start) {
      auto* vk = texture->texture ? static_cast<plume::VulkanTexture*>(texture->texture.get()) : nullptr;
      if (vk && layout != RenderTextureLayout::UNKNOWN && vk->textureLayout != layout) {
        l->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
                    RenderTextureBarrier(texture->texture.get(), layout));
      }
    }
  }
};

// NG2_PROFILE: how long the Render Commands thread ran batches (ns), and of
// that in the presents (ns, by part), logged once a second by the presents.
std::atomic<int64_t> g_renderBusyNs{0};
class RenderThread {
 public:
  // At exit without DestroyHostDevice: let the thread go (joining could wait
  // on the driver; a joinable std::thread would terminate the process).
  ~RenderThread() {
    if (thread_.joinable()) {
      {
        std::lock_guard lock(mutex_);
        stop_ = true;
      }
      cv_.notify_one();
      thread_.detach();
    }
  }

  // On the game thread (under g_mutex): queued, sent on in batches.
  template <typename F>
  void Push(F&& f) {
    if (!batch_) {
      batch_ = TakeBatch();
    }
    batch_->Push(std::forward<F>(f));
    if (batch_->count() >= kBatchOps) {
      Send();
    }
  }

  // The queued work so far to the thread.
  void Send() {
    if (!batch_ || batch_->count() == 0) {
      return;
    }
    {
      std::lock_guard lock(mutex_);
      if (stop_) {
        batch_.reset();  // after Stop: nothing runs it any more
        return;
      }
      queue_.push_back(std::move(batch_));
      if (!thread_.joinable()) {
        thread_ = std::thread([this] { Main(); });
      }
    }
    cv_.notify_one();
  }

  // Until everything queued has been done.
  void Flush() {
    Send();
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [&] { return queue_.empty() && !busy_; });
  }

  void Stop() {
    Flush();
    {
      std::lock_guard lock(mutex_);
      stop_ = true;
    }
    cv_.notify_one();
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  // Frames submitted by the thread (the game thread's frame count after each).
  std::atomic<uint64_t> submitted{0};
  std::mutex submitMutex;
  std::condition_variable submitCv;

 private:
  static constexpr size_t kBatchOps = 256;

  std::unique_ptr<OpArena> TakeBatch() {
    std::lock_guard lock(mutex_);
    if (!free_.empty()) {
      auto batch = std::move(free_.back());
      free_.pop_back();
      return batch;
    }
    return std::make_unique<OpArena>();
  }

  void Main() {
#if defined(__linux__)
    pthread_setname_np(pthread_self(), "Render Commands");
#endif
    while (true) {
      std::unique_ptr<OpArena> batch;
      {
        std::unique_lock lock(mutex_);
        cv_.wait(lock, [&] { return !queue_.empty() || stop_; });
        if (queue_.empty()) {
          return;
        }
        batch = std::move(queue_.front());
        queue_.pop_front();
        busy_ = true;
      }
      // (timed for NG2_PROFILE's log only)
      const bool timed = g_profile.enabled;
      auto runStart = timed ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
      batch->RunAll();
      if (timed) {
        g_renderBusyNs += std::chrono::duration_cast<std::chrono::nanoseconds>(
                              std::chrono::steady_clock::now() - runStart).count();
      }
      {
        std::lock_guard lock(mutex_);
        free_.push_back(std::move(batch));
        busy_ = false;
        if (queue_.empty()) {
          idle_.notify_all();
        }
      }
    }
  }

  std::unique_ptr<OpArena> batch_;
  std::mutex mutex_;
  std::condition_variable cv_, idle_;
  std::deque<std::unique_ptr<OpArena>> queue_;
  std::vector<std::unique_ptr<OpArena>> free_;
  bool busy_ = false, stop_ = false;
  std::thread thread_;
};
RenderThread g_renderThread;

// Frames handed to the thread (game thread) and their submits (the thread):
// a frame's slot is reused once its submit is in and its fence has passed.
uint64_t g_framesQueued = 0;
uint64_t g_submitTicket[NUM_FRAMES] = {};
// The thread found the swapchain out of date: the game thread rebuilds it
// with the GPU idle, at its next frame.
std::atomic<bool> g_resizeRequested{false};

void FrameSubmitted() {
  {
    std::lock_guard lock(g_renderThread.submitMutex);
    g_renderThread.submitted.fetch_add(1, std::memory_order_release);
  }
  g_renderThread.submitCv.notify_all();
}

// The command list the hooks record into: every call is queued for the
// thread, its arguments copied.
class QueuedCommandList final : public RenderCommandList {
 public:
  template <typename F>
  void Op(F&& f) {
    if (g_logOps) {
      g_frameLogs[g_frame].Push(f);  // (a copy, run again for the pictures between: NG2_INTERP)
    }
    g_renderThread.Push(std::forward<F>(f));
  }

  void begin() override {}
  void end() override {}
  void barriers(RenderBarrierStages stages, const RenderBufferBarrier* bufferBarriers,
                uint32_t bufferCount, const RenderTextureBarrier* textureBarriers,
                uint32_t textureCount) override {
    std::vector<RenderBufferBarrier> buffers(bufferBarriers, bufferBarriers + bufferCount);
    std::vector<RenderTextureBarrier> textures(textureBarriers, textureBarriers + textureCount);
    Op([stages, buffers = std::move(buffers), textures = std::move(textures)](RenderCommandList* l) {
      l->barriers(stages, buffers.data(), uint32_t(buffers.size()), textures.data(),
                  uint32_t(textures.size()));
    });
  }
  void drawInstanced(uint32_t a, uint32_t b, uint32_t c, uint32_t d) override {
    bool once = g_logOps && g_drawMemExport;  // (not in the pictures: g_replayConstants set)
    Op([=](RenderCommandList* l) {
      if (!(once && g_replayConstants)) {
        l->drawInstanced(a, b, c, d);
      }
    });
  }
  void drawIndexedInstanced(uint32_t a, uint32_t b, uint32_t c, int32_t d, uint32_t e) override {
    bool once = g_logOps && g_drawMemExport;
    Op([=](RenderCommandList* l) {
      if (!(once && g_replayConstants)) {
        l->drawIndexedInstanced(a, b, c, d, e);
      }
    });
  }
  void setPipeline(const RenderPipeline* p) override {
    Op([=](RenderCommandList* l) { l->setPipeline(p); });
  }
  void setBlendConstants(const float constants[4]) override {
    std::array<float, 4> c = {constants[0], constants[1], constants[2], constants[3]};
    Op([=](RenderCommandList* l) { l->setBlendConstants(c.data()); });
  }
  void setGraphicsPipelineLayout(const RenderPipelineLayout* p) override {
    Op([=](RenderCommandList* l) { l->setGraphicsPipelineLayout(p); });
  }
  void setGraphicsPushConstants(uint32_t range, const void* data, uint32_t offset,
                                uint32_t size) override {
    std::array<uint8_t, PUSH_CONSTANT_SIZE> bytes{};
    size = uint32_t(std::min<size_t>(size ? size : PUSH_CONSTANT_SIZE, bytes.size()));
    std::memcpy(bytes.data(), data, size);
    if (g_logOps && g_drawTag >= 0) {
      // A draw's: its constants are replaced when the log runs again.
      int32_t tag = g_drawTag;
      g_frameLogs[g_frame].Push([=](RenderCommandList* l) {
        if (g_replayConstants && size_t(tag) < g_replayConstants->size()) {
          l->setGraphicsPushConstants(range, (*g_replayConstants)[tag].data(), offset, size);
        } else {
          l->setGraphicsPushConstants(range, bytes.data(), offset, size);
        }
      });
      g_renderThread.Push(
          [=](RenderCommandList* l) { l->setGraphicsPushConstants(range, bytes.data(), offset, size); });
      return;
    }
    Op([=](RenderCommandList* l) { l->setGraphicsPushConstants(range, bytes.data(), offset, size); });
  }
  void setGraphicsDescriptorSet(RenderDescriptorSet* set, uint32_t index) override {
    Op([=](RenderCommandList* l) { l->setGraphicsDescriptorSet(set, index); });
  }
  void setIndexBuffer(const RenderIndexBufferView* view) override {
    std::optional<RenderIndexBufferView> copy;
    if (view) {
      copy = *view;
    }
    Op([=](RenderCommandList* l) { l->setIndexBuffer(copy ? &*copy : nullptr); });
  }
  void setViewports(const RenderViewport* viewports, uint32_t count) override {
    std::array<RenderViewport, 8> copy{};
    count = std::min<uint32_t>(count, 8);
    std::copy_n(viewports, count, copy.begin());
    Op([=](RenderCommandList* l) { l->setViewports(copy.data(), count); });
  }
  void setScissors(const RenderRect* rects, uint32_t count) override {
    std::array<RenderRect, 8> copy{};
    count = std::min<uint32_t>(count, 8);
    std::copy_n(rects, count, copy.begin());
    Op([=](RenderCommandList* l) { l->setScissors(copy.data(), count); });
  }
  void setFramebuffer(const RenderFramebuffer* framebuffer) override {
    Op([=](RenderCommandList* l) { l->setFramebuffer(framebuffer); });
  }
  void clearColor(uint32_t attachment, RenderColor color, const RenderRect* rects,
                  uint32_t count) override {
    std::vector<RenderRect> copy(rects, rects + (rects ? count : 0));
    Op([=, copy = std::move(copy)](RenderCommandList* l) {
      l->clearColor(attachment, color, copy.empty() ? nullptr : copy.data(), uint32_t(copy.size()));
    });
  }
  void clearDepthStencil(bool depth, bool stencil, float depthValue, uint32_t stencilValue,
                         const RenderRect* rects, uint32_t count) override {
    std::vector<RenderRect> copy(rects, rects + (rects ? count : 0));
    Op([=, copy = std::move(copy)](RenderCommandList* l) {
      l->clearDepthStencil(depth, stencil, depthValue, stencilValue,
                           copy.empty() ? nullptr : copy.data(), uint32_t(copy.size()));
    });
  }
  void copyBufferRegion(RenderBufferReference dst, RenderBufferReference src, uint64_t size) override {
    if (g_logOps && g_copyTag >= 0) {
      int32_t tag = g_copyTag;
      g_frameLogs[g_frame].Push([=](RenderCommandList* l) {
        if (g_replayCopies && size_t(tag) < g_replayCopies->size() && (*g_replayCopies)[tag].ref) {
          l->copyBufferRegion(dst, (*g_replayCopies)[tag], size);
        } else {
          l->copyBufferRegion(dst, src, size);
        }
      });
      g_renderThread.Push([=](RenderCommandList* l) { l->copyBufferRegion(dst, src, size); });
      return;
    }
    Op([=](RenderCommandList* l) { l->copyBufferRegion(dst, src, size); });
  }
  void copyTextureRegion(const RenderTextureCopyLocation& dst, const RenderTextureCopyLocation& src,
                         uint32_t x, uint32_t y, uint32_t z, const RenderBox* box) override {
    std::optional<RenderBox> boxCopy;
    if (box) {
      boxCopy = *box;
    }
    Op([=](RenderCommandList* l) { l->copyTextureRegion(dst, src, x, y, z, boxCopy ? &*boxCopy : nullptr); });
  }
  void resolveTextureRegion(const RenderTexture* dst, uint32_t x, uint32_t y,
                            const RenderTexture* src, const RenderRect* rect,
                            RenderResolveMode mode) override {
    std::optional<RenderRect> rectCopy;
    if (rect) {
      rectCopy = *rect;
    }
    Op([=](RenderCommandList* l) {
      l->resolveTextureRegion(dst, x, y, src, rectCopy ? &*rectCopy : nullptr, mode);
    });
  }

  // Not used by the renderer.
  [[noreturn]] static void Unused(const char* name) {
    REXLOG_ERROR("video: {} isn't queued for the render thread", name);
    std::abort();
  }
  void dispatch(uint32_t, uint32_t, uint32_t) override { Unused("dispatch"); }
  void traceRays(uint32_t, uint32_t, uint32_t, RenderBufferReference,
                 const RenderShaderBindingGroupsInfo&) override { Unused("traceRays"); }
  void setComputePipelineLayout(const RenderPipelineLayout*) override { Unused("setComputePipelineLayout"); }
  void setComputePushConstants(uint32_t, const void*, uint32_t, uint32_t) override { Unused("setComputePushConstants"); }
  void setComputeDescriptorSet(RenderDescriptorSet*, uint32_t) override { Unused("setComputeDescriptorSet"); }
  void setGraphicsRootDescriptor(RenderBufferReference, uint32_t) override { Unused("setGraphicsRootDescriptor"); }
  void setRaytracingPipelineLayout(const RenderPipelineLayout*) override { Unused("setRaytracingPipelineLayout"); }
  void setRaytracingPushConstants(uint32_t, const void*, uint32_t, uint32_t) override { Unused("setRaytracingPushConstants"); }
  void setRaytracingDescriptorSet(RenderDescriptorSet*, uint32_t) override { Unused("setRaytracingDescriptorSet"); }
  void setVertexBuffers(uint32_t, const RenderVertexBufferView*, uint32_t, const RenderInputSlot*) override { Unused("setVertexBuffers"); }
  void setDepthBias(float, float, float) override { Unused("setDepthBias"); }
  void copyBuffer(const RenderBuffer*, const RenderBuffer*) override { Unused("copyBuffer"); }
  void copyTexture(const RenderTexture*, const RenderTexture*) override { Unused("copyTexture"); }
  void resolveTexture(const RenderTexture*, const RenderTexture*) override { Unused("resolveTexture"); }
  void buildBottomLevelAS(const RenderAccelerationStructure*, RenderBufferReference,
                          const RenderBottomLevelASBuildInfo&) override { Unused("buildBottomLevelAS"); }
  void buildTopLevelAS(const RenderAccelerationStructure*, RenderBufferReference, RenderBufferReference,
                       const RenderTopLevelASBuildInfo&) override { Unused("buildTopLevelAS"); }
  void discardTexture(const RenderTexture*) override { Unused("discardTexture"); }
  // (not kept for interpolation: a query written twice)
  void resetQueryPool(const RenderQueryPool* pool, uint32_t first, uint32_t count) override {
    g_renderThread.Push([=](RenderCommandList* l) { l->resetQueryPool(pool, first, count); });
  }
  void writeTimestamp(const RenderQueryPool* pool, uint32_t index) override {
    g_renderThread.Push([=](RenderCommandList* l) { l->writeTimestamp(pool, index); });
  }
};
QueuedCommandList g_queuedCommandList;

// Work that isn't a command (descriptor writes, the frame's begin and
// submit): queued with the rest, or done at once without the thread.
template <typename F>
void OnRenderThread(F&& f) {
  if (RenderThreadEnabled()) {
    g_renderThread.Push(std::forward<F>(f));
  } else {
    RenderCommandList* list = g_commandLists[g_frame].get();
    f(list);
  }
}

// A texture heap descriptor written in order with the commands that use it.
void WriteTextureDescriptor(uint32_t index, RenderTexture* texture, RenderTextureView* view) {
  OnRenderThread([=](RenderCommandList*) {
    g_textureDescriptorSet->setTexture(index, texture, RenderTextureLayout::SHADER_READ, view);
  });
}

// Frame -----------------------------------------------------------------------

// Under gamescope with the display holding a screen image longer than usual
// (the Quick Access Menu open over the game), the game gets a frame ahead of
// the display and then waits for it every frame: that wait beats against the
// game's own 60 Hz clock and the frames come in pairs, 6 then 28 ms apart.
// After 20 frames in a row each held up over 4 ms here, the vblank timer
// skips a step (DrainRequested, native_gpu.cpp): one frame stays up two
// refreshes and the queue is a frame shorter.
std::atomic<bool> g_drainRequest{false};
void NoteFrameWait(int64_t ns) {
  static uint32_t held = 0;
  held = ns > 4'000'000 ? held + 1 : 0;
  if (held >= 20) {
    held = 0;
    g_drainRequest.store(true, std::memory_order_relaxed);
  }
}

void ApplyResolveReadbacks(uint32_t frame);
bool ResolveReadbacksQueued(uint32_t frame);

// noteWait: under gamescope, the wait counts toward a drain request
// (NoteFrameWait). Not the read-back wait at the end of Present: earlier in
// the frame, it is longer in a GPU-heavy scene without the game being ahead.
// gbmp: SetPresentTwice (the frame limit 30): each frame's picture presented a second time, from a list of
// its own (its fence waited for before the slot's next use), so FIFO shows every frame exactly two refreshes
// and holds the game to the monitor's pace (a "swap interval" of 2).
std::atomic<bool> g_presentTwice{false};
std::atomic<bool> g_lateFramesAtOnce{false};  // gbmp: LateFramesAtOnce (the mode of the last present)
std::unique_ptr<RenderCommandList> g_repeatLists[NUM_FRAMES];
std::unique_ptr<RenderCommandFence> g_repeatFences[NUM_FRAMES];
std::unique_ptr<RenderCommandSemaphore> g_repeatAcquire[NUM_FRAMES];
bool g_repeatPending[NUM_FRAMES] = {};

void WaitForFrame(uint32_t frame, bool noteWait = true) {
  if (g_commandListPending[frame]) {
    StageTimer timer(Stage::kWait);
    int64_t waitStart = SteadyNs();
    if (RenderThreadEnabled()) {
      // Its submit first (only then has the fence been handed to the GPU).
      g_renderThread.Send();
      std::unique_lock lock(g_renderThread.submitMutex);
      g_renderThread.submitCv.wait(lock, [&] {
        return g_renderThread.submitted.load(std::memory_order_acquire) >= g_submitTicket[frame];
      });
    }
    g_queue->waitForCommandFence(g_commandFences[frame].get());
    if (g_repeatPending[frame] && g_repeatFences[frame]) {  // gbmp: its repeated picture's list too
      g_queue->waitForCommandFence(g_repeatFences[frame].get());
      g_repeatPending[frame] = false;
    }
    g_commandListPending[frame] = false;
    ApplyResolveReadbacks(frame);
    if (UnderGamescope() && noteWait) {
      NoteFrameWait(SteadyNs() - waitStart);
    }
  }
}

// NG2_INTERP: a frame's pictures are presented one at a time, a part of
// the frame interval apart, by a thread of their own (presents queued
// together may be shown as one, the newest, as Windows does), while the
// render thread goes on with the next frame.
// NG2_INTERP: long waits for a swapchain image, logged.
void NoteAcquire(int64_t ns) {
  static int64_t total = 0, longest = 0;
  static uint32_t count = 0, slow = 0;
  total += ns;
  longest = std::max(longest, ns);
  slow += ns > 4000000;
  if (++count == 1800) {
    REXLOG_INFO("video: interp: acquires {:.2f} ms each, max {:.1f}, {} over 4 ms; {} images",
                double(total) / 1800e6, double(longest) / 1e6, slow, g_swapChain->getTextureCount());
    total = longest = 0;
    count = slow = 0;
  }
}

// A picture's drawing's fence, waited for once after each submit (plume's
// wait resets it): by the presenter before presenting the picture, or by the
// render thread before the picture's list and fence are used again, three
// frames on (in exclusive full screen the presenter doesn't wait, and a
// fence submitted again while still signaled is invalid).
struct PictureFence {
  std::unique_ptr<RenderCommandFence> fence;
  std::atomic<int> state{0};  // 0: nothing to wait for, 1: submitted, 2: being waited for
  void Submitted() {
    state = 1;
  }
  void Wait() {
    int expected = 1;
    if (state.compare_exchange_strong(expected, 2)) {
      g_queue->waitForCommandFence(fence.get());
      state = 0;
      state.notify_all();
      return;
    }
    while (expected == 2) {  // (the other thread's wait: until it's done)
      state.wait(2);
      expected = state.load();
    }
  }
};

// Each frame slot's pictures between: their acquire semaphores, lists and
// fences (the render thread's; released in DestroyHostDevice, before the
// device).
std::unique_ptr<RenderCommandSemaphore> g_interpAcquire[NUM_FRAMES][kInterpMaxPictures - 1];
std::unique_ptr<RenderCommandList> g_interpLists[NUM_FRAMES][kInterpMaxPictures - 1];
PictureFence g_interpFences[NUM_FRAMES][kInterpMaxPictures - 1];

// Since when the render thread waits in an acquire for an image (frame
// interpolation's; 0: it doesn't). An image can be one that only a present
// still waiting for its time gives back: past kAcquireStallNs the presenter
// shows what waits at once (Presenter::Main), till the acquire returns.
std::atomic<int64_t> g_acquireWaitingNs{0};
constexpr int64_t kAcquireStallNs = 4'000'000;
bool AcquireStalled() {
  int64_t since = g_acquireWaitingNs.load(std::memory_order_relaxed);
  return since && SteadyNs() - since > kAcquireStallNs;
}

class Presenter {
 public:
  struct Item {
    uint32_t index;
    RenderCommandSemaphore* semaphore;
    int64_t atNs;
    uint64_t frame;                     // the game's frame it shows
    PictureFence* done = nullptr;        // its drawing's (a picture between)
    int64_t inputNs = 0;                 // the frame's pad read (NG2_LATENCY_LOG)
    uint8_t order = 0;                   // 1: the frame's first picture, 2: its own, 3: both
    bool timed = false;                  // a slow screen's: by the clock always
  };

  ~Presenter() {
    Stop();
  }

  // The thread stopped and joined (DestroyHostDevice, after WaitForGPU: nothing
  // queued is left); a later Push starts it again.
  void Stop() {
    if (thread_.joinable()) {
      {
        std::lock_guard lock(mutex_);
        stop_ = true;
      }
      cv_.notify_all();
      idle_.notify_all();
      thread_.join();
      std::lock_guard lock(mutex_);
      stop_ = false;
      queue_.clear();
      busy_ = 0;
      busyTimed_ = false;
      lastId_ = 0;
    }
  }

  void Push(const Item& item) {
    {
      std::lock_guard lock(mutex_);
      queue_.push_back(item);
      if (!thread_.joinable()) {
        thread_ = std::thread([this] { Main(); });
      }
    }
    cv_.notify_all();
  }

  // The pictures waiting for their time (a slow screen's) presented at once,
  // and waited for: before a frame's drawing that acquires images (in
  // exclusive full screen an image is freed only by a later present, which
  // queued behind that drawing's wait would never come: the GPU stood 12 s).
  void Hurry() {
    {
      std::lock_guard lock(mutex_);
      bool timed = busyTimed_;
      for (auto& queued : queue_) {
        timed |= queued.timed;
      }
      if (!timed) {
        return;  // (none waits for its time)
      }
      for (auto& queued : queue_) {
        queued.atNs = 0;
      }
      hurry_ = true;
    }
    WaitFor(0);
    hurry_ = false;
  }

  // Pictures handed over and not yet presented.
  size_t Pending() {
    std::lock_guard lock(mutex_);
    return queue_.size() + busy_;
  }

  // Until at most `left` pictures wait.
  void WaitFor(size_t left) {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [&] { return queue_.size() + busy_ <= left || stop_; });
  }

  std::atomic<bool> failed{false};  // a present found the swapchain out of date
  std::atomic<uint64_t> presented{0};
  std::atomic<int64_t> presentNs{0}, presentMaxNs{0};

 private:
  void Main() {
    while (true) {
      Item item;
      {
        std::unique_lock lock(mutex_);
        cv_.wait(lock, [&] { return !queue_.empty() || stop_; });
        if (stop_) {
          return;
        }
        item = queue_.front();
        queue_.pop_front();
        busy_ = 1;
        busyTimed_ = item.timed;
        // Behind (a later frame waits): shown at once, to catch up (the
        // screen keeps the newest of them). Not one with its time on the
        // display's grid: the last frame's last picture still waits for its
        // refresh when the next frame's come, and shown at once it came a
        // refresh or two early, then a gap (a stutter in a turn).
        if (!item.timed && !queue_.empty() && queue_.back().frame > item.frame) {
          item.atNs = 0;
        }
      }
      // Presented once drawn: a present ahead of its picture's drawing is
      // shown when that ends, with the next one if it ends with it.
      // (Not while the swapchain holds the display, exclusive full screen:
      // there a drawing can wait for its image, freed by a later present, and
      // the display flips one a refresh itself. Asked for and not held, or
      // lost to an overlay, it's composed as in a window, and paced so.)
      const bool exclusive = g_swapChain->isFullScreenExclusive();
      if (item.done && !exclusive) {
        item.done->Wait();
      }
      // Exclusive full screen: the display flips one picture a refresh from
      // its queue itself, so each goes at once (a timer that let the queue
      // run dry showed a picture two or three refreshes, a double to the
      // eye in a turn).
      if (exclusive && !item.timed) {
        item.atNs = 0;
      }
#if defined(_WIN32)
      // Sleeps of a millisecond (the system timer at 1 ms: timeBeginPeriod)
      // to near the time, the rest spun. (Waiting for the display's vblank,
      // D3DKMT or DwmFlush, stalled the game in full screen.)
      static const bool period = [] {
        HMODULE winmm = LoadLibraryA("winmm.dll");
        using PeriodFn = UINT(WINAPI*)(UINT);
        auto begin = winmm ? reinterpret_cast<PeriodFn>(GetProcAddress(winmm, "timeBeginPeriod")) : nullptr;
        return begin && begin(1) == 0;
      }();
      (void)period;
      while (!hurry_.load() && !AcquireStalled() && item.atNs - SteadyNs() > 2000000) {
        Sleep(1);
      }
#endif
      bool stalled = false;
      for (int64_t now = SteadyNs(); now < item.atNs && !hurry_.load(); now = SteadyNs()) {
        if (AcquireStalled()) {
          stalled = true;  // (the render thread waits for an image this one may hold)
          break;
        }
        if (item.atNs - now > 2000000) {
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } else {
          std::this_thread::yield();
        }
      }
      if (stalled) {
        static uint32_t stalls = 0;
        if (++stalls <= 10 || stalls % 1000 == 0) {
          REXLOG_INFO("video: interp: an acquire waited over {} ms for an image: the picture waiting shown "
                      "{:.1f} ms early ({} times)",
                      kAcquireStallNs / 1'000'000, double(item.atNs - SteadyNs()) / 1e6, stalls);
        }
      }
      // The last present shown first (one at a refresh). Where the presents
      // aren't reported shown (a hidden or minimised window: each wait ran
      // its 30 ms, the pictures behind it holding the game back), not
      // waited for, and tried again after 5 s.
      if (item.atNs && lastId_ && !stalled && SteadyNs() >= shownPausedUntil_) {
        int64_t until = SteadyNs() + 30000000;
        bool shown = false;
        // (a hurry ends it, but under gamescope, where every frame hurries)
        const bool hurryEnds = !UnderGamescope();
        while (!(shown = g_swapChain->pollPresent(lastId_) != 0) && SteadyNs() < until &&
               !(hurryEnds && hurry_.load()) && !AcquireStalled()) {
#if defined(_WIN32)
          Sleep(0);
#else
          std::this_thread::yield();
#endif
        }
        if (shown || SteadyNs() < until) {
          shownTimeouts_ = 0;  // (shown, or let go for a hurry: not a timeout)
        } else if (++shownTimeouts_ >= 3) {
          shownTimeouts_ = 0;
          shownPausedUntil_ = SteadyNs() + 5'000'000'000;
          static bool logged = false;
          if (!logged) {
            logged = true;
            REXLOG_WARN("video: interp: presents aren't reported shown (a hidden window?): not waited for, "
                        "5 s at a time while they aren't");
          }
        }
      }
      int64_t presentStart = SteadyNs();
      if (!g_swapChain->present(item.index, &item.semaphore, 1)) {
        failed = true;
      } else {
        g_picturesPresented.fetch_add(1, std::memory_order_relaxed);
      }
      lastId_ = g_swapChain->getPresentId();
      if (item.inputNs) {
        if (item.order & 1) {
          NotePadToPresent(SteadyNs() - item.inputNs, 0);
          if (lastId_) {
            std::lock_guard lock(g_taggedMutex);
            g_tagged[lastId_ % 64] = {lastId_, item.inputNs, SteadyNs()};
          }
        }
        if (item.order & 2) {
          NotePadToPresent(SteadyNs() - item.inputNs, 1);
        }
      }
      if (item.timed) {
        static int64_t lastNs = 0, lateSum = 0, lateMax = 0, gapMin = INT64_MAX, gapMax = 0;
        static uint32_t count = 0, gaps = 0, short4 = 0, long15 = 0;
        // (one hurried out, its time dropped: not late, counted apart; its
        // time 0 made the average hours late)
        static uint32_t hurried = 0;
        int64_t late = item.atNs ? presentStart - item.atNs : 0;
        if (item.atNs) {
          g_interpLateNs.store(std::max<int64_t>(late, 0), std::memory_order_relaxed);
        }
        hurried += item.atNs == 0;
        lateSum += late, lateMax = std::max(lateMax, late);
        if (lastNs && presentStart - lastNs < 100'000'000) {
          int64_t gap = presentStart - lastNs;
          gapMin = std::min(gapMin, gap), gapMax = std::max(gapMax, gap);
          short4 += gap < 4'000'000, long15 += gap > 15'000'000;
          gaps++;
        }
        lastNs = presentStart;
        if (++count == 120) {
          REXLOG_INFO("video: interp: slow screen presents: {:.2f} ms late on average (max {:.1f}); "
                      "{:.1f} to {:.1f} ms apart, {} under 4 ms, {} over 15 ms of {}; {} hurried out",
                      double(lateSum) / 120e6, double(lateMax) / 1e6, double(gapMin) / 1e6, double(gapMax) / 1e6,
                      short4, long15, gaps, hurried);
          lateSum = lateMax = gapMax = 0, gapMin = INT64_MAX;
          count = gaps = short4 = long15 = hurried = 0;
        }
      }
      int64_t took = SteadyNs() - presentStart;
      presentNs += took;
      presentMaxNs = std::max<int64_t>(presentMaxNs, took);
      presented++;
      {
        std::lock_guard lock(mutex_);
        busy_ = 0;
        busyTimed_ = false;
      }
      idle_.notify_all();
    }
  }

  std::mutex mutex_;
  std::condition_variable cv_, idle_;
  std::deque<Item> queue_;
  size_t busy_ = 0;
  std::atomic<bool> hurry_{false};
  bool busyTimed_ = false;  // the picture being presented is a timed one (mutex_)
  uint32_t shownTimeouts_ = 0;     // waits for the last present shown that ran out, in a row (the thread's)
  int64_t shownPausedUntil_ = 0;   // those waits left out till then (the thread's)
  bool stop_ = false;
  uint64_t lastId_ = 0;  // the last present's (presenter thread)
  std::thread thread_;
};
Presenter g_presenter;

void WaitForGPU() {
  if (RenderThreadEnabled()) {
    g_renderThread.Flush();
  }
  g_presenter.WaitFor(0);
  for (uint32_t i = 0; i < NUM_FRAMES; i++) {
    WaitForFrame(i);
  }
}

RenderCommandList* CommandList();
void PrepareNullTextures();

// GPU timing (NG2_PROFILE): a mark's index in this frame's pool, or none.
uint32_t AllocGpuMark(GpuMark kind) {
  GpuTiming& t = g_gpuTiming[g_frame];
  // (the last two kept for the frame's present and end marks)
  uint32_t capacity = GpuMarkCapacity();
  uint32_t limit = kind == GpuMark::kPresentStart || kind == GpuMark::kFrameEnd ? capacity
                                                                                  : capacity - 2;
  if (!g_profile.enabled || !t.pool || t.count >= limit) {
    static bool logged = false;
    if (g_profile.perDraw && t.pool && !logged) {
      logged = true;
      REXLOG_WARN("video: over {} GPU timestamps in a frame: the rest of it isn't timed by draw",
                  limit);
    }
    return UINT32_MAX;
  }
  t.kinds.push_back(kind);
  return t.count++;
}
void WriteGpuMark(RenderCommandList* list, uint32_t frame, uint32_t index) {
  if (index != UINT32_MAX) {
    list->writeTimestamp(g_gpuTiming[frame].pool.get(), index);
  }
}
void MarkGpu(GpuMark kind) {
  uint32_t index = AllocGpuMark(kind);
  if (index != UINT32_MAX) {
    WriteGpuMark(CommandList(), g_frame, index);
  }
}

// The slot's last frame's marks (its fence passed), into the profile.
void ReadGpuTiming(uint32_t frame) {
  GpuTiming& t = g_gpuTiming[frame];
  if (!t.pool || t.count < 2) {
    t.count = 0;
    t.kinds.clear();
    return;
  }
  t.pool->queryResults(t.count);  // (the written ones: the rest would fail the read)
  const uint64_t* ns = t.pool->getResults();
  uint64_t start = ns[0], resolveStart = 0, presentStart = 0, resolves = 0;
  size_t pass = 0, draw = 0;
  uint64_t* passNs = nullptr;  // the pass the marks are in (its draws' marks included)
  for (uint32_t i = 0; i < t.count; i++) {
    uint64_t next = i + 1 < t.count ? ns[i + 1] : ns[i];
    uint64_t span = next > ns[i] ? next - ns[i] : 0;
    GpuMark kind = t.kinds[i];
    if (kind == GpuMark::kPass) {
      passNs = pass < t.passLabels.size() ? &g_profile.gpuPassNs[t.passLabels[pass++]] : nullptr;
    } else if (kind != GpuMark::kDraw && kind != GpuMark::kDrawEnd) {
      passNs = nullptr;
    }
    if (passNs) {
      *passNs += span;
    }
    // A draw's own time: its mark to the mark after it (kDrawEnd).
    if (t.kinds[i] == GpuMark::kDraw && draw < t.drawShaders.size()) {
      auto& [drawNs, draws] = g_profile.gpuDrawNs[t.drawShaders[draw++]];
      drawNs += span;
      draws++;
    }
    switch (t.kinds[i]) {
      case GpuMark::kResolveStart: resolveStart = ns[i]; break;
      case GpuMark::kResolveEnd: resolves += ns[i] - resolveStart; break;
      case GpuMark::kPresentStart: presentStart = ns[i]; break;
      case GpuMark::kFrameEnd:
        g_profile.gpuNs += ns[i] - start;
        g_profile.gpuPresentNs += presentStart ? ns[i] - presentStart : 0;
        g_profile.gpuResolveNs += resolves;
        g_profile.gpuFrames++;
        break;
      default: break;
    }
  }
  t.count = 0;
  t.kinds.clear();
  t.passLabels.clear();
  t.drawShaders.clear();
}

// The frame's pool reset and its start marked (once recording).
void BeginGpuTiming(uint32_t frame) {
  if (!g_profile.enabled) {
    return;
  }
  GpuTiming& t = g_gpuTiming[frame];
  if (!t.pool) {
    t.pool = g_device->createQueryPool(GpuMarkCapacity());
  }
  CommandList()->resetQueryPool(t.pool.get(), 0, GpuMarkCapacity());
  MarkGpu(GpuMark::kFrameStart);
}

// The frame's start (its slot's GPU work waited for, its upload memory and
// freed textures reset) before anything is allocated or freed in it: a draw
// first after a present would otherwise put a texture the previous frame
// still uses in this slot's list, freed at once by the start that follows.
void BeginFrame() {
  if (!g_recording) {
    CommandList();
  }
}

void SwitchInterp();
namespace gb2patch {
void Forget(const HostTexture& texture);
}

// What a frame slot's last frame left, its drawing done: its uploads, the
// textures freed during it, its log (its present, which ran the log again,
// has been submitted).
void ReclaimSlot(uint32_t slot) {
  g_uploads[slot].Reset();
  g_copyUploads[slot].Reset();
  g_interpUploads[slot].Reset();
  for (auto& texture : g_garbage[slot]) {
    gb2patch::Forget(*texture);
    g_descriptors.Free(texture->descriptor);
    if (texture->gbFixed) {
      g_descriptors.Free(texture->gbFixed->descriptor);
    }
    ForgetTexture(texture.get());
  }
  g_garbage[slot].clear();
  g_frameLogs[slot].Clear();
}

// The images a frame may hold at once (its pictures and its own) before any
// is presented: an acquire is only sure to return while no more than the
// count less the surface's minimum are held (gamescope: 3 of 8 the minimum).
uint32_t SpareImages() {
  uint32_t count = g_swapChain->getTextureCount();
  uint32_t least = g_swapChain->getMinTextureCount();
  return count >= least ? count - least + 1 : 0;
}

// The most pictures a frame, its own counted: what the swapchain's images
// leave (after each resize, which may change their count).
// gbmp: the swapchain's size beside the window's client area, its monitor and DPI, logged when it changes
// (a 1440p player saw the F8 menu and the FPS counter partly off the screen: which of them was bigger).
#if defined(_WIN32)
HWND g_logWindow = nullptr;
#endif
void LogSwapChainSize() {
  if (!g_swapChain) return;
  static uint32_t loggedW = 0, loggedH = 0;
  const uint32_t w = g_swapChain->getWidth(), h = g_swapChain->getHeight();
  if (w == loggedW && h == loggedH) return;
  loggedW = w;
  loggedH = h;
#if defined(_WIN32)
  RECT client = {};
  MONITORINFO monitor = {sizeof(MONITORINFO)};
  if (g_logWindow) GetClientRect(g_logWindow, &client);
  HMONITOR m = g_logWindow ? MonitorFromWindow(g_logWindow, MONITOR_DEFAULTTONEAREST) : nullptr;
  if (m) GetMonitorInfoW(m, &monitor);
  REXLOG_INFO("video: swapchain {}x{}, window client {}x{}, monitor {}x{}, DPI {} (awareness {})", w, h,
              client.right - client.left, client.bottom - client.top, monitor.rcMonitor.right - monitor.rcMonitor.left,
              monitor.rcMonitor.bottom - monitor.rcMonitor.top, g_logWindow ? GetDpiForWindow(g_logWindow) : 0,
              int(GetAwarenessFromDpiAwarenessContext(GetThreadDpiAwarenessContext())));
#else
  REXLOG_INFO("video: swapchain {}x{}", w, h);
#endif
}

void SetInterpPictureCap() {
  g_interpPictureCap = std::max(1u, std::min(kInterpMaxPictures, SpareImages()));
}

// Exclusive full screen (the swapchain takes the display, its presents
// flipped by it instead of composed by DWM, which spoils the pictures'
// pacing): only for frame interpolation, in Window Mode Fullscreen
// (fullscreen and exclusive_fullscreen). NG2_EXCLUSIVE (0, 1, 2: left to the
// driver) over it. Decided again between frames: the menu changes both.
int ExclusiveMode() {
#if defined(_WIN32)
  static const char* forced = std::getenv("NG2_EXCLUSIVE");
  if (forced && forced[0]) {
    return std::clamp(std::atoi(forced), 0, 2);
  }
  return InterpEnabled() && rex::cvar::Query<bool>("fullscreen") &&
                 rex::cvar::Query<bool>("exclusive_fullscreen")
             ? 1
             : 0;
#else
  return 0;
#endif
}
int g_exclusiveMode = 0;  // the swapchain's (game thread)
// The swapchain's mode set to ExclusiveMode's; true if it changed (made
// again at the next resize).
bool UpdateExclusiveMode() {
  int mode = ExclusiveMode();
  if (!g_swapChain || mode == g_exclusiveMode) {
    return false;
  }
  REXLOG_INFO("video: exclusive full screen {}", mode ? "asked for" : "off");
  g_exclusiveMode = mode;
  g_swapChain->setFullScreenExclusive(mode);
  return true;
}

RenderCommandList* CommandList() {
  if (!g_recording) {
    SwitchInterp();
    if (UpdateExclusiveMode()) {
      g_resizeRequested = true;  // (Borderless from Fullscreen: no resize of its own)
    }
    if (g_resizeRequested.load()) {
      WaitForGPU();  // (queued presents may raise it again: cleared after)
      g_resizeRequested.store(false);
      g_swapChainFramebuffers.clear();
      g_swapChainValid = g_swapChain->resize();
      SetInterpPictureCap();
      LogSwapChainSize();
    }
    WaitForFrame(g_frame);
    ReadGpuTiming(g_frame);
    g_boundFramebuffer = nullptr;
    ReclaimSlot(g_frame);
    g_logOps = InterpEnabled();
    uint32_t frame = g_frame;
    if (RenderThreadEnabled()) {
      g_renderThread.Push([frame](RenderCommandList*) {
        g_threadList = g_commandLists[frame].get();
        g_threadList->begin();
      });
    } else {
      g_commandLists[g_frame]->begin();
    }
    g_recording = true;
    BeginGpuTiming(g_frame);
    PrepareNullTextures();
  }
  return RenderThreadEnabled() ? static_cast<RenderCommandList*>(&g_queuedCommandList)
                               : g_commandLists[g_frame].get();
}

void Transition(HostTexture& texture, RenderTextureLayout layout) {
  NoteStartLayout(texture);
  // A copy or resolve into a texture that was the last one's destination too
  // still needs a barrier: without it the earlier write (often the previous
  // frame's, a resolve redone each frame) can land after this one, and the
  // texture holds an old picture for that frame (flicker where the GPU runs
  // frames overlapped; the synchronization validation's write-after-write).
  bool rewrite = texture.layout == layout && (layout == RenderTextureLayout::COPY_DEST ||
                                              layout == RenderTextureLayout::RESOLVE_DEST);
  if (texture.layout != layout || rewrite) {
    g_profile.barriers++;
    CommandList()->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
                            RenderTextureBarrier(texture.texture.get(), layout));
    texture.layout = layout;
  }
}

void SetDescriptor(HostTexture& texture) {
  if (texture.descriptor == 0) {
    texture.descriptor = g_descriptors.Allocate();
  }
  if (texture.descriptor != 0) {
    if (!texture.view) {
      RenderTextureViewDesc viewDesc;
      viewDesc.format = texture.format;
      viewDesc.dimension = RenderTextureViewDimension::TEXTURE_2D;
      viewDesc.mipLevels = 1;
      texture.view = texture.texture->createTextureView(viewDesc);
    }
    WriteTextureDescriptor(texture.descriptor, texture.texture.get(), texture.view.get());
  }
}

// Render targets --------------------------------------------------------------

// The host texture for a guest D3DSurface (render target or depth/stencil),
// created on first use.
uint32_t g_tilingWidth = 0, g_tilingHeight = 0;  // gbmp: SetTilingExtent (game thread)
std::string g_preferredDevice;  // gbmp: SetPreferredDevice
extern bool g_writesGuestMemory;  // gbmp: SetWritesGuestMemory

// gbmp: the light atlas (2048x512, see GetSurface) and NG2_SCALE_LIGHT_ATLAS.
bool LightAtlasKey(uint32_t width, uint32_t height) {
  return width == 2048 && height == 512;
}
int LightAtlasMode() {  // 0: 1x, 1: scaled, 2: blink
  static const int mode = [] {
    const char* v = std::getenv("NG2_SCALE_LIGHT_ATLAS");
    if (!v) return 0;
    if (std::strcmp(v, "blink") == 0) return 2;
    return *v == '1' ? 1 : 0;
  }();
  return mode;
}
std::atomic<int> g_lightAtlasBlinkScaled{0};  // (blink) 1 while scaled, shown by the FPS counter
bool LightAtlasScaled() {
  const int mode = LightAtlasMode();
  return mode == 1 || (mode == 2 && g_lightAtlasBlinkScaled.load() != 0);
}

HostTexture* GetSurface(uint32_t surface, bool depth) {
  if (!surface) {
    return nullptr;
  }
  // Texture-level surfaces (Common bit 30) aren't EDRAM targets.
  if (guest::Load32(surface) & 0x40000000) {
    return nullptr;
  }
  uint32_t info = guest::Load32(surface + 28);
  uint32_t dims = guest::Load32(surface + 36);
  SurfaceKey key;
  key.edramBase = info & 0xFFF;
  // By host format: guest formats that share a host one (2_10_10_10_FLOAT and
  // its AS_16_16_16_16 view, the two depth formats) are the same EDRAM data
  // drawn and resolved through either.
  uint32_t guestFormat = (info >> 16) & (depth ? 1 : 0xF);
  key.format = depth ? 0x100 : uint32_t(ColorTargetFormat(guestFormat));
  key.width = ((dims >> 18) & 0x3FFF) + 1;
  key.height = ((dims >> 3) & 0x7FFF) + 1;
  key.msaa = guest::Load16(surface + 24) & 3;
  // gbmp: predicated tiling (BeginTiling ... EndTiling). The game's surfaces are one tile's size (640x736
  // with 2x MSAA for a 1280x720 frame in two tiles) and the GPU replays the frame's draws once per tile.
  // Here each draw is seen once, so the targets bound meanwhile get the whole tiled area, the draws land
  // where the screen has them, and EndTiling's per-tile resolves copy their own rects (as pgr4-native).
  if (g_tilingWidth && g_tilingHeight) {
    key.width = std::max(key.width, g_tilingWidth);
    key.height = std::max(key.height, g_tilingHeight);
  }
  if (key.width > 4096 || key.height > 4096) {
    // No target is near this big: a surface read wrong (one would lose the GPU).
    static uint32_t logged = 0;
    if (logged++ < 4) {
      REXLOG_WARN("video: ignored a {} target {}x{} (surface {:#x})", depth ? "depth" : "color",
                  key.width, key.height, surface);
    }
    return nullptr;
  }

  auto& slot = g_surfaces[key];
  if (!slot) {
    auto host = std::make_unique<HostTexture>();
    // Small targets at 1x whatever the render scale: they hold counts or
    // blurred copies, not pictures. The lens flare's sun test (#95) adds a
    // point per texel of its 80x45 test into 1x1 targets and the next pass
    // reads their texel back: scaled, a point lit one of the N x N host pixels
    // (at an even scale the one before the centre) and the read took another,
    // so the sun counted as hidden and the flare never showed above 1x. The
    // bloom chain (280x146, 282x148, 186x97, 186x146, then 64x64 down to 1x1)
    // samples with offsets made for its guest size: scaled, its taps landed
    // on a grid (#118). Xenia Edge's draw_resolution_scale_threshold keeps targets
    // up to 320 wide at 1x for the same reason; the height limit leaves the
    // tall 280x584 and 320x720 ones scaled. The game's own 256x128 pass with
    // depth has a 256x128 depth target, so both stay at the same scale.
    // Except the 256x128 pass (#136): the water's reflection, which the
    // water samples point by point. At 1x under a scaled picture its texels
    // were several pixels wide and snapped from frame to frame as the camera
    // turned: patches of the reflection flickered (blocks popping in a slow
    // pan at Chapter 5's canal 0.26%, scaled 0.02%). Its depth target is
    // 256x128 too, so both stay at the same scale. NG2_SCALE_REFLECTION=0:
    // at 1x again.
    static const bool scaleReflection = [] {
      const char* v = std::getenv("NG2_SCALE_REFLECTION");
      return !(v && *v == '0');
    }();
    // gbmp: the 2048x512 pass with depth (four 512x512 tiles, a 5_6_5 texture the scene's light passes
    // read) at 1x too: when a dynamic light shows up the game fills it with ~230 full-target draws a frame,
    // which at 2x (4096x1024) took 50-140 ms frames on an RTX 3070 Laptop (2026-12-03, NG2_PROFILE=2:
    // vs 0AAD1F1F23559CFF / ps DA2AC9E97895E5D9). NG2_SCALE_LIGHT_ATLAS=1: scaled again, =blink: 1x and
    // scaled by turns, a second each (BlinkLightAtlas), to compare the two in one recording.
    const bool lightAtlas = !LightAtlasScaled() && LightAtlasKey(key.width, key.height);
    // (base_resolution_720p: its bloom chain is 320x180 and 322x182, up to 400)
    const uint32_t small = ::ng2::Base720p() ? 400 : 320;
    host->halfScale = lightAtlas || (key.width <= small && key.height <= small &&
                                     !(scaleReflection && key.width == 256 && key.height == 128))
                      ? 2
                  : FinalTarget(key.width, key.height) ? g_finalScale
                  : SceneTarget(key.width, key.height) ? g_sceneScale
                                                       : g_resolutionScale;
    host->width = HostCoord(key.width, host->halfScale);
    host->height = HostCoord(key.height, host->halfScale);
    host->samples = SampleCount(key.msaa);
    host->format = depth ? RenderFormat::D32_FLOAT_S8_UINT : ColorTargetFormat(guestFormat);
    RenderTextureDesc desc = RenderTextureDesc::Texture2D(
        host->width, host->height, 1, host->format,
        depth ? RenderTextureFlag::DEPTH_TARGET : RenderTextureFlag::RENDER_TARGET);
    desc.multisampling.sampleCount = host->samples;
    host->texture = g_device->createTexture(desc);
    if (!host->texture) {
      // Out of video memory, most likely at a high render scale. (No empty
      // entry left: the render scale's rebuild walks them. Logged once per
      // size and scale: each draw asks again.)
      static std::set<uint64_t> failed;
      static uint32_t failedScale = 0;
      if (failedScale != host->halfScale) {
        failed.clear(), failedScale = host->halfScale;
      }
      if (failed.insert(uint64_t(host->width) << 32 | host->height).second) {
        REXLOG_ERROR("video: no {}x{} render target", host->width, host->height);
      }
      g_surfaces.erase(key);
      return nullptr;
    }
    REXLOG_INFO("video: {} target {}x{} edram {:#x} format {} msaa {} (scale {})",
                depth ? "depth" : "color", key.width, key.height, key.edramBase, guestFormat,
                key.msaa, ScaleOf(host->halfScale));
    slot = std::move(host);
  }
  // 2_10_10_10_FLOAT and its 16_16_16_16 view hold 7e3 color (ResolveByDraw).
  slot->float7e3 = !depth && (guestFormat == 3 || guestFormat == 12);
  slot->guestMsaa = key.msaa;
  return slot.get();
}

// Binds colors[0..colorCount) (no gaps) and depth.
void BindFramebuffer(HostTexture* const* colors, uint32_t colorCount, HostTexture* depth) {
  FramebufferKey key;
  for (uint32_t i = 0; i < colorCount; i++) {
    key.colors[i] = colors[i];
  }
  key.depth = depth;
  auto& framebuffer = g_framebuffers[key];
  if (!framebuffer) {
    const RenderTexture* attachments[4] = {};
    for (uint32_t i = 0; i < colorCount; i++) {
      attachments[i] = colors[i]->texture.get();
    }
    RenderFramebufferDesc desc;
    desc.colorAttachments = colorCount ? attachments : nullptr;
    desc.colorAttachmentsCount = colorCount;
    desc.depthAttachment = depth ? depth->texture.get() : nullptr;
    framebuffer = g_device->createFramebuffer(desc);
  }
  for (uint32_t i = 0; i < colorCount; i++) {
    Transition(*colors[i], RenderTextureLayout::COLOR_WRITE);
  }
  if (depth) {
    Transition(*depth, RenderTextureLayout::DEPTH_WRITE);
  }
  if (g_boundFramebuffer != framebuffer.get()) {
    g_profile.passes++;
    if (uint32_t mark = AllocGpuMark(GpuMark::kPass); mark != UINT32_MAX) {
      const HostTexture* first = colorCount ? colors[0] : depth;
      g_gpuTiming[g_frame].passLabels.push_back(
          first ? fmt::format("{}x{} fmt {} x{}, {} colors{}", first->width, first->height,
                              int(first->format), int(first->samples), colorCount,
                              depth ? ", depth" : "")
                : std::string("none"));
      WriteGpuMark(CommandList(), g_frame, mark);
    }
    CommandList()->setFramebuffer(framebuffer.get());
    g_boundFramebuffer = framebuffer.get();
  }
}

void BindFramebuffer(HostTexture* color, HostTexture* depth) {
  BindFramebuffer(&color, color ? 1 : 0, depth);
}

uint64_t ResolvedKey(uint32_t address, const xenos::xe_gpu_texture_fetch_t& fetch) {
  uint32_t data[4] = {address, uint32_t(fetch.size_2d.width), uint32_t(fetch.size_2d.height),
                      uint32_t(ResolveTextureFormat(fetch.format))};
  return XXH3_64bits(data, sizeof(data));
}

// Host texture backing a guest texture written by resolves.
// scale: the source's, so the copy is pixel for pixel.
uint64_t ResolvedMemoryHash(uint32_t address, uint32_t size);
void StretchCopy(HostTexture& source, HostTexture& dest, const RenderRect& from, const RenderRect& to);

// gbmp: a resolve destination keeps its scale while it is one of the current ones and above the
// source's: the resolve is then stretched into it (RunResolve). The end-of-match screens resolve
// into one 1280x720 texture both from the final picture's targets (at the window's scale) and from
// the scene's (at the render scale): above 1080p on a 1080p screen the texture was made again
// twice a frame, each time holding only the last resolve's rect, and the scoreboard's captions
// read whatever the new memory held (garbled letters, 2026-12-04).
// Made again at another scale, it takes the old one's pixels stretched, not uninitialized memory.
// Only while the larger scale is in use (a resolve at it in the last 2 frames): the front buffer, resolved
// once from a scene-scale target while loading, stayed at the render scale for the whole match, and every
// frame the final picture (at the window's scale) was stretched up into it and down again on the screen
// (a softer, "lower resolution" picture until the render scale was changed, 2026-12-11).
HostTexture* GetResolveDestination(uint32_t address, const xenos::xe_gpu_texture_fetch_t& fetch,
                                   uint32_t scale) {  // (in halves)
  RenderFormat format = ResolveTextureFormat(fetch.format);
  if (format == RenderFormat::UNKNOWN) {
    return nullptr;
  }
  uint32_t width = fetch.size_2d.width + 1;
  uint32_t height = fetch.size_2d.height + 1;
  auto& slot = g_resolvedTextures[ResolvedKey(address, fetch)];
  std::unique_ptr<HostTexture> previous;
  if (slot && slot->halfScale != scale) {
    const uint32_t kept = slot->halfScale;
    const bool current = kept == 2 || kept == g_finalScale || kept == g_resolutionScale;
    const bool recent = g_frameCount - slot->ownScaleFrame <= 2;
    if (!(current && recent && kept > scale)) {
      previous = std::move(slot);  // resolved at another render scale: its pixels carried over below
    }
  }
  if (!slot) {
    auto host = std::make_unique<HostTexture>();
    host->halfScale = scale;
    host->width = HostCoord(width, scale);
    host->height = HostCoord(height, scale);
    host->format = format;
    host->texture = g_device->createTexture(RenderTextureDesc::Texture2D(
        host->width, host->height, 1, format, RenderTextureFlag::RENDER_TARGET));
    if (!host->texture) {
      // (once per size until the render scale changes: a failure each resolve
      // would flood the log and retry the allocation thousands of times)
      static std::set<uint64_t> failed;
      static uint32_t failedScale = 0;
      if (failedScale != scale) {
        failed.clear(), failedScale = scale;
      }
      if (failed.insert(uint64_t(host->width) << 32 | host->height).second) {
        REXLOG_ERROR("video: no {}x{} resolve texture", host->width, host->height);
      }
      g_resolvedTextures.erase(ResolvedKey(address, fetch));
      // The previous one (at another scale) is freed: not to be read as this
      // address's last resolve.
      g_lastResolve.erase(address);
      if (auto it = g_resolvedMemory.find(address); it != g_resolvedMemory.end()) {
        it->second.stale = true;
      }
      if (previous) {
        g_garbage[g_frame].push_back(std::move(previous));
      }
      return nullptr;
    }
    // Depth textures, and k_8's (#123), read their single channel
    // everywhere, as Xenos does.
    if (fetch.format == xenos::TextureFormat::k_24_8 ||
        fetch.format == xenos::TextureFormat::k_24_8_FLOAT || fetch.format == xenos::TextureFormat::k_8) {
      RenderTextureViewDesc viewDesc = RenderTextureViewDesc::Texture2D(format);
      viewDesc.mipLevels = 1;
      viewDesc.componentMapping = RenderComponentMapping(RenderSwizzle::R, RenderSwizzle::R,
                                                         RenderSwizzle::R, RenderSwizzle::R);
      host->view = host->texture->createTextureView(viewDesc);
    }
    SetDescriptor(*host);
    REXLOG_INFO("video: resolve texture {:#x} {}x{} format {}", address, width, height,
                uint32_t(fetch.format));
    if (previous) {
      if (previous->descriptor && host->descriptor) {
        StretchCopy(*previous, *host, RenderRect(0, 0, int32_t(previous->width), int32_t(previous->height)),
                    RenderRect(0, 0, int32_t(host->width), int32_t(host->height)));
      }
      g_garbage[g_frame].push_back(std::move(previous));
    }
    slot = std::move(host);
  }
  if (slot->halfScale == scale) {
    slot->ownScaleFrame = g_frameCount;
  }
  g_lastResolve[address] = slot.get();
  auto& memory = g_resolvedMemory[address];
  memory.size = uint32_t(std::min<uint64_t>(uint64_t(width) * height * RenderFormatSize(format),
                                            GUEST_MEMORY_SIZE - address));
  // gbmp: a mark at the start of the memory, so that the CPU loading anything there is seen even
  // when it loads the same bytes the memory held before (resolves don't write it): the results
  // screen's font, loaded again where a picture had been resolved since the last time, kept the
  // same bytes and its captions were drawn from that picture (broken letters, 2026-12-06).
  if (memory.size >= 16) {
    const uint32_t mark[4] = {0x474D524Bu, address, uint32_t(g_frameCount), ~address};
    std::memcpy(guest::Physical(address), mark, sizeof(mark));
  }
  memory.resolvedFrame = g_frameCount;
  memory.hash = ResolvedMemoryHash(address, memory.size);
  memory.checkedFrame = g_frameCount;
  memory.stale = false;
  return slot.get();
}

// A hash of the guest memory a resolve went to: whole when small, else its
// first and last 4 KB and 64 pieces spread over it. The CPU replaces such
// memory wholesale (a texture loaded where a picture was resolved), and the
// whole of it (MBs, ~20 resolves a frame, each checked once a frame) was most
// of the renderer's hashing.
uint64_t ResolvedMemoryHash(uint32_t address, uint32_t size) {
  const uint8_t* data = guest::Physical(address);
  constexpr uint32_t kWhole = 64 << 10, kEdge = 4096, kPieces = 64, kPiece = 256;
  if (size <= kWhole) {
    return XXH3_64bits(data, size);
  }
  XXH3_state_t state;
  XXH3_64bits_reset(&state);
  XXH3_64bits_update(&state, data, kEdge);
  uint32_t step = (size - 2 * kEdge) / kPieces;
  for (uint32_t i = 0; i < kPieces; i++) {
    XXH3_64bits_update(&state, data + kEdge + i * step, std::min(kPiece, step));
  }
  XXH3_64bits_update(&state, data + size - kEdge, kEdge);
  return XXH3_64bits_digest(&state);
}

// False once the CPU has overwritten the memory resolved to address.
bool ResolveCurrent(uint32_t address) {
  auto it = g_resolvedMemory.find(address);
  if (it == g_resolvedMemory.end()) {
    return true;
  }
  auto& memory = it->second;
  if (!memory.stale && memory.checkedFrame != g_frameCount) {
    memory.checkedFrame = g_frameCount;
    memory.stale = ResolvedMemoryHash(address, memory.size) != memory.hash;
    if (memory.stale && Tracing()) {
      TraceLog("video: resolve memory {:#x} overwritten", address);
    }
    // NG2_TEST_STALE_LOG=1: each copy judged overwritten (flicker test), a
    // count per address once a second.
    static const bool staleLog = [] {
      const char* v = std::getenv("NG2_TEST_STALE_LOG");
      return v && *v == '1';
    }();
    if (staleLog && memory.stale) {
      static std::map<uint32_t, int> counts;
      static int64_t lastNs = 0;
      counts[address]++;
      if (int64_t now = SteadyNs(); now - lastNs > 1'000'000'000) {
        lastNs = now;
        std::string text;
        for (auto& [a, n] : counts) text += fmt::format(" {:#x} x{} ({} bytes)", a, n, g_resolvedMemory[a].size);
        REXLOG_INFO("stale: resolved memory overwritten:{}", text);
        counts.clear();
      }
    }
  }
  // NG2_TEST_NO_STALE=1: the GPU's copy always (flicker test).
  static const bool noStale = [] {
    const char* v = std::getenv("NG2_TEST_NO_STALE");
    return v && *v == '1';
  }();
  if (noStale) {
    return true;
  }
  return !memory.stale;
}

// Texture objects keep CPU virtual addresses in their fetch constant; the
// device's fetch constants (SetTexture) hold physical ones. Same conversion
// as D3D's (docs/d3d-map-c.md).
uint32_t PhysicalAddress(uint32_t address) {
  return (address & 0x1FFFFFFF) + (address >= 0xE0000000 ? 0x1000 : 0);
}

xenos::xe_gpu_texture_fetch_t ReadTextureFetch(uint32_t texture) {
  xenos::xe_gpu_texture_fetch_t fetch;
  uint32_t* dwords = &fetch.dword_0;
  for (uint32_t i = 0; i < 6; i++) {
    dwords[i] = guest::Load32(texture + guest::kTextureFetchConstant + i * 4);
  }
  return fetch;
}



// Copies [x1, y1, x2, y2) of a render target to (dx, dy) in a resolve
// destination, converting the format with a draw.
// Copies a rect of a render target (color, or depth into R32_FLOAT) to a
// texture by drawing, converting formats.
void ResolveByDraw(HostTexture& source, HostTexture& dest, int32_t x1, int32_t y1, int32_t x2,
                   int32_t y2, uint32_t dx, uint32_t dy, bool depth = false) {
  HostTexture* readable = &source;
  bool multisampled = source.samples != RenderSampleCount::COUNT_1;
  RenderShader* shader = g_copyShader.get();
  if (depth) {
    shader = multisampled ? g_depthCopyMsShader.get() : g_depthCopyShader.get();
  } else if (source.float7e3) {
    // Each sample is rounded before averaging, so no hardware resolve.
    shader = multisampled ? g_copy7e3MsShader.get() : g_copy7e3Shader.get();
  } else if (multisampled) {
    auto& temp = g_resolveTemps[&source];
    if (!temp) {
      temp = std::make_unique<HostTexture>();
      temp->width = source.width;
      temp->height = source.height;
      temp->format = source.format;
      temp->texture = g_device->createTexture(RenderTextureDesc::Texture2D(
          source.width, source.height, 1, source.format, RenderTextureFlag::RENDER_TARGET));
      if (!temp->texture) {
        REXLOG_ERROR("video: no {}x{} resolve copy", source.width, source.height);
        g_resolveTemps.erase(&source);
        return;
      }
    }
    Transition(source, RenderTextureLayout::RESOLVE_SOURCE);
    Transition(*temp, RenderTextureLayout::RESOLVE_DEST);
    RenderRect rect(x1, y1, x2, y2);
    CommandList()->resolveTextureRegion(temp->texture.get(), x1, y1, source.texture.get(), &rect);
    readable = temp.get();
  }
  SetDescriptor(*readable);
  if (!readable->descriptor) {
    return;
  }
  Transition(*readable, RenderTextureLayout::SHADER_READ);

  auto& pipeline =
      g_copyPipelines[(uint64_t(reinterpret_cast<uintptr_t>(shader)) << 8) ^ uint64_t(dest.format)];
  if (!pipeline) {
    RenderGraphicsPipelineDesc desc;
    desc.pipelineLayout = g_pipelineLayout.get();
    desc.vertexShader = g_fullscreenShader.get();
    desc.pixelShader = shader;
    desc.renderTargetFormat[0] = dest.format;
    desc.renderTargetBlend[0] = RenderBlendDesc::Copy();
    desc.renderTargetCount = 1;
    pipeline = g_device->createGraphicsPipeline(desc);
  }

  BindFramebuffer(&dest, nullptr);
  auto* commandList = CommandList();
  RenderViewport viewport(float(dx), float(dy), float(x2 - x1), float(y2 - y1));
  RenderRect scissor(int32_t(dx), int32_t(dy), int32_t(dx) + (x2 - x1), int32_t(dy) + (y2 - y1));
  int32_t constants[3] = {int32_t(readable->descriptor), x1 - int32_t(dx), y1 - int32_t(dy)};
  commandList->setGraphicsPipelineLayout(g_pipelineLayout.get());
  commandList->setPipeline(pipeline.get());
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 0);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 1);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 2);
  commandList->setGraphicsDescriptorSet(g_samplerDescriptorSet.get(), 3);
  commandList->setGraphicsPushConstants(0, constants, 0, sizeof(constants));
  commandList->setViewports(&viewport, 1);
  commandList->setScissors(&scissor, 1);
  commandList->drawInstanced(3, 1, 0, 0);
}

// gbmp: the rect `from` of a single-sampled texture (host pixels) stretched onto `to` of a resolve
// destination, bilinear: a resolve texture's pixels carried between render scales.
void StretchCopy(HostTexture& source, HostTexture& dest, const RenderRect& from, const RenderRect& to) {
  if (!source.descriptor || to.right <= to.left || to.bottom <= to.top) {
    return;
  }
  auto& pipeline = g_copyPipelines[(uint64_t(reinterpret_cast<uintptr_t>(g_stretchShader.get())) << 8) ^
                                   uint64_t(dest.format)];
  if (!pipeline) {
    RenderGraphicsPipelineDesc desc;
    desc.pipelineLayout = g_pipelineLayout.get();
    desc.vertexShader = g_fullscreenShader.get();
    desc.pixelShader = g_stretchShader.get();
    desc.renderTargetFormat[0] = dest.format;
    desc.renderTargetBlend[0] = RenderBlendDesc::Copy();
    desc.renderTargetCount = 1;
    pipeline = g_device->createGraphicsPipeline(desc);
  }
  Transition(source, RenderTextureLayout::SHADER_READ);
  BindFramebuffer(&dest, nullptr);
  auto* commandList = CommandList();
  RenderViewport viewport(float(to.left), float(to.top), float(to.right - to.left), float(to.bottom - to.top));
  RenderRect scissor(to.left, to.top, to.right, to.bottom);
  struct {
    uint32_t texture, sampler;
    float u, v, width, height;
  } constants = {source.descriptor,
                 SAMPLER_LINEAR_CLAMP,
                 float(from.left) / float(source.width),
                 float(from.top) / float(source.height),
                 float(from.right - from.left) / float(source.width),
                 float(from.bottom - from.top) / float(source.height)};
  commandList->setGraphicsPipelineLayout(g_pipelineLayout.get());
  commandList->setPipeline(pipeline.get());
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 0);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 1);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 2);
  commandList->setGraphicsDescriptorSet(g_samplerDescriptorSet.get(), 3);
  commandList->setGraphicsPushConstants(0, &constants, 0, sizeof(constants));
  commandList->setViewports(&viewport, 1);
  commandList->setScissors(&scissor, 1);
  commandList->drawInstanced(3, 1, 0, 0);
}

// Uploads ----------------------------------------------------------------------

// How fast the CPU writes an upload buffer in VRAM and one in system memory,
// in GB/s, timed once at the first upload: on a narrow PCIe link (#78) writing
// VRAM through the BAR is slow, and the shader constants are better off in
// system memory. Best of a few passes over 16 MB, after one to fault it in.
struct UploadWriteRates {
  double vram = 0, host = 0;
};
UploadWriteRates MeasureUploadWrites() {
  constexpr uint64_t kSize = 16ull << 20;
  std::vector<uint8_t> source(kSize, 0x5A);
  auto measure = [&](bool preferHost) {
    auto desc = RenderBufferDesc::UploadBuffer(kSize, RenderBufferFlag::CONSTANT);
    desc.preferHost = preferHost;
    auto buffer = g_device->createBuffer(desc);
    auto* data = buffer ? static_cast<uint8_t*>(buffer->map()) : nullptr;
    if (!data) return 0.0;
    double best = 1e9;
    for (int pass = 0; pass < 5; pass++) {
      auto start = std::chrono::steady_clock::now();
      std::memcpy(data, source.data(), kSize);
      std::atomic_thread_fence(std::memory_order_seq_cst);
      double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      if (pass > 0) best = std::min(best, seconds);
    }
    buffer->unmap();
    return double(kSize) / best / 1e9;
  };
  UploadWriteRates rates{measure(false), measure(true)};
  REXLOG_INFO("video: upload writes {:.1f} GB/s to VRAM, {:.1f} GB/s to system memory", rates.vram,
              rates.host);
  return rates;
}

Upload AllocateFrom(UploadAllocator& allocator, uint64_t size, uint64_t alignment = 256) {
  allocator.offset = (allocator.offset + alignment - 1) & ~(alignment - 1);
  // Move on while the current chunk can't hold it (chunks can be bigger
  // than UPLOAD_CHUNK_SIZE for big uploads).
  while (allocator.chunk < allocator.chunks.size() &&
         allocator.offset + size > allocator.chunks[allocator.chunk].size) {
    allocator.chunk++;
    allocator.offset = 0;
  }
  if (allocator.chunk >= allocator.chunks.size()) {
    UploadChunk chunk;
    chunk.size = std::max(UPLOAD_CHUNK_SIZE, size);
    auto desc = RenderBufferDesc::UploadBuffer(
        chunk.size,
        RenderBufferFlag::CONSTANT | RenderBufferFlag::STORAGE | RenderBufferFlag::INDEX);
    // NG2_UPLOAD_HOST=1: all of them in system memory, =0: all in VRAM (overrides the timing).
    static const int kUploadHost = [] {
      const char* value = std::getenv("NG2_UPLOAD_HOST");
      return value && (*value == '0' || *value == '1') ? *value - '0' : -1;
    }();
    // The constants and indices too in system memory when writing VRAM is
    // under a quarter of the speed (narrow PCIe link): there the render thread
    // waits on the writes (#78's RX 6500 XT: draw 450 -> 125 ms a second), at a
    // cost in GPU time a GPU-bound card feels (an R7 240 at x2: 47.5 -> 42 fps).
    // Also under 8 GB/s, should system memory's rate come out of the CPU's
    // cache. Not timed when NG2_UPLOAD_HOST decides.
    static const bool kSlowVram = [] {
      if (kUploadHost >= 0) return false;
      UploadWriteRates rates = MeasureUploadWrites();
      bool slow = rates.vram > 0 && rates.vram < 8 && rates.vram * 4 < rates.host;
      if (slow) REXLOG_INFO("video: slow VRAM writes, constants in system memory");
      return slow;
    }();
    desc.preferHost = kUploadHost >= 0 ? kUploadHost == 1 : allocator.host || kSlowVram;
    chunk.buffer = g_device->createBuffer(desc);
    if (!chunk.buffer) {
      REXLOG_ERROR("video: out of upload memory ({} MB)", chunk.size >> 20);
      std::_Exit(1);
    }
    chunk.data = static_cast<uint8_t*>(chunk.buffer->map());
    chunk.address = chunk.buffer->getDeviceAddress();
    allocator.chunks.push_back(std::move(chunk));
    REXLOG_INFO("video: upload chunk {}{} ({} MB{})", allocator.chunks.size(),
                &allocator >= g_interpUploads && &allocator < g_interpUploads + NUM_FRAMES ? " (interpolation)" : "",
                allocator.chunks.back().size >> 20, desc.preferHost ? ", system memory" : "");
  }
  auto& chunk = allocator.chunks[allocator.chunk];
  Upload upload{chunk.buffer.get(), allocator.offset, chunk.data + allocator.offset,
                chunk.address + allocator.offset};
  allocator.offset += size;
  return upload;
}

Upload Allocate(uint64_t size, uint64_t alignment = 256) {
  return AllocateFrom(g_uploads[g_frame], size, alignment);
}

// For what the GPU only copies from (g_copyUploads).
Upload AllocateCopySource(uint64_t size, uint64_t alignment = 256) {
  auto& allocator = g_copyUploads[g_frame];
  allocator.host = true;
  return AllocateFrom(allocator, size, alignment);
}

// The blank textures behind unbound slots, cleared to 0 and moved to
// SHADER_READ once, in the first frame's list (#18): their descriptors say
// SHADER_READ, and they were sampled in their creation layout (undefined),
// which AMD and NVIDIA read as anything (the view's swizzle makes it 0) but
// Intel's compressed images need not.
void PrepareNullTextures() {
  if (g_nullTexturesReady) {
    return;
  }
  g_nullTexturesReady = true;
  Upload zeros = AllocateCopySource(256, 256);
  std::memset(zeros.data, 0, 256);
  for (uint32_t i = 0; i < DESCRIPTOR_FIRST_FREE; i++) {
    HostTexture& texture = g_nullTextures[i];
    if (!texture.texture) {
      continue;
    }
    Transition(texture, RenderTextureLayout::COPY_DEST);
    uint32_t layers = i == DESCRIPTOR_NULL_CUBE ? 6 : 1;
    for (uint32_t layer = 0; layer < layers; layer++) {
      CommandList()->copyTextureRegion(
          RenderTextureCopyLocation::Subresource(texture.texture.get(), 0, layer),
          RenderTextureCopyLocation::PlacedFootprint(zeros.buffer, RenderFormat::R8_UNORM, 1, 1, 1,
                                                     256, zeros.offset));
    }
    Transition(texture, RenderTextureLayout::SHADER_READ);
  }
}


// A copy into g_guestMemory. Recorded in the frame's command list it ends the
// render pass (Vulkan allows no copy inside one) and takes two barriers, and
// a frame makes dozens, which looked like the cost on AMD's Windows driver
// (#2; it wasn't, see below). So a copy whose bytes nothing drawn earlier in the
// frame has read goes to the frame's prologue instead, one list run before
// the frame's with one barrier at each end; only a copy over memory already
// read this frame (a range rewritten between its draws, a ring buffer wrapped
// within a frame) stays in order. The data is the same either way: it is
// copied into the upload at this point (or at the frame's end for the late
// ranges), and the prologue runs after the previous frame's commands.
// Off unless asked for (PrologueMode, set when the device is made): every copy
// stays in order, as in 0.5.4. On AMD's Windows driver (#2) it didn't change
// the main pass's cost (19 ms with it or without), and on the Steam Deck under
// gamescope it made frames come in pairs (6 then 28 ms apart).
// NG2_PROLOGUE=0, 1 or 2 picks it: 0 in order; 1 the prologue in the frame's
// submit; 2 the prologue submitted on its own just before the frame.
int g_prologueMode = 0;
int PrologueMode() {
  return g_prologueMode;
}
// A barrier's stages on g_guestMemory: as given without the prologue; with it
// both, GRAPHICS and COPY, since plume takes a barrier's source stages from
// the last one recorded on the buffer, and the two lists are recorded out of
// execution order (from two threads with the render thread).
RenderBarrierStages GuestMemoryStages(RenderBarrierStages stages) {
  return g_prologueMode ? RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY : stages;
}

void RecordGuestMemoryCopy(uint32_t address, const Upload& upload, uint32_t size, bool inOrder) {
  if (!inOrder) {
    auto* prologue = g_prologueLists[g_frame].get();
    if (!g_prologueOpen[g_frame]) {
      g_prologueOpen[g_frame] = true;
      prologue->begin();
      prologue->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
                         RenderBufferBarrier(g_guestMemory.get(), RenderBufferAccess::WRITE));
    }
    prologue->copyBufferRegion(RenderBufferReference(g_guestMemory.get(), address),
                               RenderBufferReference(upload.buffer, upload.offset), size);
    g_profile.prologueCopies++;
    return;
  }
  g_profile.inOrderCopies++;
  auto* commandList = CommandList();
  commandList->barriers(GuestMemoryStages(RenderBarrierStage::COPY),
                        RenderBufferBarrier(g_guestMemory.get(), RenderBufferAccess::WRITE));
  commandList->copyBufferRegion(RenderBufferReference(g_guestMemory.get(), address),
                                RenderBufferReference(upload.buffer, upload.offset), size);
  commandList->barriers(GuestMemoryStages(RenderBarrierStage::GRAPHICS),
                        RenderBufferBarrier(g_guestMemory.get(),
                                            RenderBufferAccess::READ | RenderBufferAccess::WRITE));
}

// What the frame's draws have read of guest memory so far (every range
// synced, copied or not), and whether one wrote it (memory export): a copy
// over any of it stays in order (RecordGuestMemoryCopy).
struct FrameRead {
  uint32_t address, size;
};
std::vector<FrameRead> g_frameReads;
std::unordered_set<uint64_t> g_frameReadKeys;  // (address, size) already listed
bool g_frameMemExport = false;
bool ReadThisFrame(uint32_t address, uint32_t size) {
  for (const auto& read : g_frameReads) {
    if (address < read.address + read.size && read.address < address + size) {
      return true;
    }
  }
  return false;
}

// Makes guest physical [address, address + size) current in g_guestMemory.
// always: inline vertex data in the ring buffer, rewritten at any time.
// bones: a bone palette (fetch slot 94), late from the start (see GuestMemoryRange).
void SyncGuestMemory(uint32_t address, uint32_t size, bool always = false, bool bones = false) {
  if (!size || uint64_t(address) + size > GUEST_MEMORY_SIZE) {
    return;
  }
  StageTimer timer(Stage::kSync);
  bool inOrder = true;
  if (g_prologueMode) {
    // (a bone palette with interpolation: in the frame's commands, where the
    // pictures between put their own in its place)
    inOrder = g_frameMemExport || ReadThisFrame(address, size) || (bones && InterpEnabled());
    if (g_frameReadKeys.insert((uint64_t(address) << 32) | size).second) {
      g_frameReads.push_back({address, size});
    }
  }
  // (inline draws' data, always copied, at addresses and sizes that vary
  // without end: a range of their own, not kept)
  GuestMemoryRange scratch;
  auto& range = always ? scratch : g_guestMemoryRanges[(uint64_t(address) << 32) | size];
  if (bones) {
    range.late = true;
  }
  if (range.late) {
    if (range.lateFrame != g_frameCount) {
      range.lateFrame = g_frameCount;
      Upload upload = AllocateCopySource(size, 16);
      g_copyTag = bones && InterpEnabled() ? NoteInterpPalette(address, size) : -1;
      RecordGuestMemoryCopy(address, upload, size, inOrder);
      g_copyTag = -1;
      g_frameRanges.push_back({address, size, &range, upload.data});
    }
    return;
  }
  bool first = range.checkedFrame == ~0ull;
  // Unchanged for kRangeStableFrames: compared every kRangeRecheckFrames
  // frames (static geometry; comparing it all twice a frame was most of this
  // stage). A rewrite after that shows up to that many frames late.
  if (!always && !first && !range.dynamic &&
      g_frameCount - range.changedFrame > kRangeStableFrames &&
      g_frameCount - range.checkedFrame < kRangeRecheckFrames) {
    return;
  }
  if (!always && range.checkedFrame != g_frameCount) {
    g_frameRanges.push_back({address, size, &range, nullptr});
  }
  // Unchanged for a while (memory reused, a buffer patched once): back to once a frame.
  if (range.dynamic && range.changedFrame + 8 < g_frameCount) {
    range.dynamic = false;
  }
  bool stable = !first && !range.dynamic && range.changedFrame + 1 < g_frameCount;
  if (!always && stable && range.checkedFrame == g_frameCount) {
    return;
  }
  range.checkedFrame = g_frameCount;
  const uint8_t* source = guest::Physical(address);
  uint8_t* shadow = g_guestMemoryShadow + address;
  g_profile.comparedBytes += size;
  if (!first && g_frameCount - range.changedFrame > 60) {
    g_profile.quietBytes += size;
  }
  // Upload only the span between the first and last block that differ.
  uint32_t begin = 0, end = size;
  if (!first) {
    if (std::memcmp(source, shadow, size) == 0) {
      return;
    }
    constexpr uint32_t kBlock = 256;
    while (begin < size &&
           std::memcmp(source + begin, shadow + begin, std::min(kBlock, size - begin)) == 0) {
      begin += kBlock;
    }
    while (end > begin) {
      uint32_t blockStart = std::max(begin, (end - 1) / kBlock * kBlock);
      if (std::memcmp(source + blockStart, shadow + blockStart, end - blockStart) != 0) {
        break;
      }
      end = blockStart;
    }
  }
  // (the game may write it between the comparisons above: by the blocks it is
  // unchanged after all, and the GPU's copy already matches)
  if (begin >= end) {
    return;
  }
  uint32_t length = end - begin;
  range.changedFrame = g_frameCount;
  g_profile.uploadedBytes += length;
  std::memcpy(shadow + begin, source + begin, length);
  Upload upload = AllocateCopySource(length, 16);
  std::memcpy(upload.data, source + begin, length);
  RecordGuestMemoryCopy(address + begin, upload, length, inOrder);
}

// End of frame, before submitting: fills the late ranges' copies and finds
// the ranges written after their draws.
void FinishGuestMemory() {
  uint64_t startTicks = g_profile.enabled ? TimerTicks() : 0;
  // Find the ranges written after their draws first, against the shadow
  // before the late copies below change it.
  for (auto& frameRange : g_frameRanges) {
    auto& range = *frameRange.range;
    // Unchanged for over a second: looked at here every 8th time it comes
    // by (its own count, started from a hash of its address so each frame
    // takes a share; stable ranges come by only every 4th frame). Nearly all
    // the bytes here were such ranges, and this second comparison of them
    // was most of the present stage on CPUs without a large cache (#78). One
    // the game starts writing after its draws is still copied at its next
    // draw, which marks it changed and so looked at here every frame again:
    // found late a few frames later than before.
    if (!frameRange.lateCopy && g_frameCount - range.changedFrame > 60 &&
        (range.finishTurn++ + (frameRange.address * 0x9E3779B1u >> 29)) % 8 != 0) {
      continue;
    }
    if (!frameRange.lateCopy) {
      g_profile.finishBytes += frameRange.size;
    }
    if (frameRange.lateCopy ||
        std::memcmp(guest::Physical(frameRange.address),
                    g_guestMemoryShadow + frameRange.address, frameRange.size) == 0) {
      continue;
    }
    if (range.changedFrame + 1 >= g_frameCount) {
      // Checked at every draw this frame and still written after the last.
      range.late = true;
      REXLOG_DEBUG("video: {:#x} ({} bytes) is written after its draws", frameRange.address,
                   frameRange.size);
    } else {
      // Checked once this frame: it may be filled between two of its draws, so from now on
      // check it at every draw.
      range.changedFrame = g_frameCount;
      range.dynamic = true;
    }
  }
  for (auto& frameRange : g_frameRanges) {
    if (frameRange.lateCopy) {
      const uint8_t* source = guest::Physical(frameRange.address);
      std::memcpy(frameRange.lateCopy, source, frameRange.size);
      std::memcpy(g_guestMemoryShadow + frameRange.address, source, frameRange.size);
      g_profile.uploadedBytes += frameRange.size;
    }
  }
  g_frameRanges.clear();
  g_frameReads.clear();
  g_frameReadKeys.clear();
  g_frameMemExport = false;
  if (g_profile.enabled) {
    g_profile.finishNs += TicksToNs(TimerTicks() - startTicks);
  }
}

// Shaders ---------------------------------------------------------------------

const ShaderCacheEntry* FindShaderCacheEntry(uint64_t hash) {
  if (!g_shaderCacheHasMasks) {  // (a real reference: links only against a current cache)
    return nullptr;
  }
  auto* begin = g_shaderCacheEntries;
  auto* end = g_shaderCacheEntries + g_shaderCacheEntryCount;
  auto* it = std::lower_bound(begin, end, hash, [](const ShaderCacheEntry& entry,
                                                   uint64_t value) { return entry.hash < value; });
  return (it != end && it->hash == hash) ? it : nullptr;
}

// Vertex shaders ask for round toward zero (docs/shaders.md); a GPU without
// it gets them without: the capability, its extension and the mode removed.
// NG2_RTZ=0 removes it everywhere (a test switch for #18, Intel Arc).
bool RoundTowardZero() {
  static const bool on = [] {
    const char* v = std::getenv("NG2_RTZ");
    return g_device->getCapabilities().roundingModeRTZ && !(v && v[0] == '0');
  }();
  return on;
}

void DropRoundTowardZero(std::vector<uint8_t>& spirv) {
  constexpr uint32_t kOpExtension = 10, kOpExecutionMode = 16, kOpCapability = 17;
  constexpr uint32_t kRoundingModeRTZ = 4463, kCapabilityRTZ = 4468;
  std::vector<uint32_t> words(spirv.size() / 4);
  std::memcpy(words.data(), spirv.data(), words.size() * 4);
  std::vector<uint32_t> kept(words.begin(), words.begin() + std::min<size_t>(5, words.size()));
  for (size_t at = 5; at < words.size();) {
    uint32_t opcode = words[at] & 0xFFFF, count = words[at] >> 16;
    if (count == 0 || at + count > words.size()) {
      return;  // not well formed: left alone
    }
    bool drop = (opcode == kOpCapability && words[at + 1] == kCapabilityRTZ) ||
                (opcode == kOpExecutionMode && count > 2 && words[at + 2] == kRoundingModeRTZ) ||
                (opcode == kOpExtension &&
                 std::strncmp(reinterpret_cast<const char*>(&words[at + 1]), "SPV_KHR_float_controls",
                              (count - 1) * 4) == 0);
    if (!drop) {
      kept.insert(kept.end(), words.begin() + at, words.begin() + at + count);
    }
    at += count;
  }
  spirv.resize(kept.size() * 4);
  std::memcpy(spirv.data(), kept.data(), spirv.size());
}

// On NVIDIA the shaders that hide cut-off parts interpolate the part id
// themselves where the GPU has fragment shader barycentrics: its hardware
// interpolation is a hair off there (speckled cut limbs). Elsewhere the
// hardware's is exact enough. NG2_BARYCENTRIC=1 or 0 forces it on or off.
bool UsesBarycentricVariant(const ShaderCacheEntry* entry) {
  static const bool barycentric = [] {
    const char* v = std::getenv("NG2_BARYCENTRIC");
    bool wanted = v ? v[0] == '1' : g_device->getDescription().vendor == RenderDeviceVendor::NVIDIA;
    bool on = g_device->getCapabilities().fragmentShaderBarycentric && wanted;
    REXLOG_INFO("video: part ids interpolated {}", on ? "from barycentrics" : "by the hardware");
    return on;
  }();
  return barycentric && entry && entry->barycentricSpirvSize;
}

RenderShader* HostShader(const ShaderCacheEntry* entry) {
  auto& host = g_hostShaders[entry];
  if (!host) {
    if (!g_spirvCache) {
      g_spirvCache = std::make_unique<uint8_t[]>(g_spirvCacheDecompressedSize);
      ZSTD_decompress(g_spirvCache.get(), g_spirvCacheDecompressedSize, g_compressedSpirvCache,
                      g_spirvCacheCompressedSize);
    }
    bool variant = UsesBarycentricVariant(entry);
    const uint8_t* encoded =
        g_spirvCache.get() + (variant ? entry->barycentricSpirvOffset : entry->spirvOffset);
    uint32_t encodedSize = variant ? entry->barycentricSpirvSize : entry->spirvSize;
    size_t size = smolv::GetDecodedBufferSize(encoded, encodedSize);
    std::vector<uint8_t> spirv(size);
    if (smolv::Decode(encoded, encodedSize, spirv.data(), size)) {
      MakeTimer made(g_frameStats.shaders, g_frameStats.shaderNs);
      if (!RoundTowardZero()) {
        DropRoundTowardZero(spirv);
      }
      host = g_device->createShader(spirv.data(), spirv.size(), "main", RenderShaderFormat::SPIRV);
    }
  }
  return host.get();
}

RenderShader* GetHostShader(GuestShader& guestShader) {
  return guestShader.entry ? HostShader(guestShader.entry) : nullptr;
}


// Textures --------------------------------------------------------------------

struct TextureFormatInfo {
  RenderFormat format = RenderFormat::UNKNOWN;
  uint32_t blockSize = 1;      // texels per block side
  uint32_t bytesPerBlock = 0;
};

TextureFormatInfo GetTextureFormatInfo(xenos::TextureFormat format) {
  using F = xenos::TextureFormat;
  switch (format) {
    case F::k_8: return {RenderFormat::R8_UNORM, 1, 1};
    case F::k_8_8: return {RenderFormat::R8G8_UNORM, 1, 2};
    case F::k_8_8_8_8:
    case F::k_8_8_8_8_A:
    case F::k_8_8_8_8_AS_16_16_16_16: return {RenderFormat::R8G8B8A8_UNORM, 1, 4};
    case F::k_2_10_10_10:
    case F::k_2_10_10_10_AS_16_16_16_16: return {RenderFormat::R10G10B10A2_UNORM, 1, 4};
    // Red in the low bits: swapped with blue at upload (SwapRedBlue565), as Xenia does.
    case F::k_5_6_5: return {RenderFormat::B5G6R5_UNORM, 1, 2};
    case F::k_16: return {RenderFormat::R16_UNORM, 1, 2};
    case F::k_16_16: return {RenderFormat::R16G16_UNORM, 1, 4};
    case F::k_16_16_16_16: return {RenderFormat::R16G16B16A16_UNORM, 1, 8};
    case F::k_16_FLOAT: return {RenderFormat::R16_FLOAT, 1, 2};
    case F::k_16_16_FLOAT: return {RenderFormat::R16G16_FLOAT, 1, 4};
    case F::k_16_16_16_16_FLOAT:
    case F::k_16_16_16_16_EXPAND: return {RenderFormat::R16G16B16A16_FLOAT, 1, 8};
    case F::k_32_FLOAT: return {RenderFormat::R32_FLOAT, 1, 4};
    case F::k_32_32_FLOAT: return {RenderFormat::R32G32_FLOAT, 1, 8};
    case F::k_32_32_32_32_FLOAT: return {RenderFormat::R32G32B32A32_FLOAT, 1, 16};
    case F::k_DXT1: return {RenderFormat::BC1_UNORM, 4, 8};
    case F::k_DXT2_3: return {RenderFormat::BC2_UNORM, 4, 16};
    case F::k_DXT4_5: return {RenderFormat::BC3_UNORM, 4, 16};
    case F::k_DXN: return {RenderFormat::BC5_UNORM, 4, 16};
    case F::k_DXT5A: return {RenderFormat::BC4_UNORM, 4, 8};
    default: return {};
  }
}

// k_5_6_5 keeps red in the low 5 bits; the host format (VK R5G6B5_PACK16,
// DXGI B5G6R5) has it in the high ones.
void SwapRedBlue565(std::vector<uint8_t>& data) {
  for (size_t i = 0; i + 1 < data.size(); i += 2) {
    uint16_t v;
    std::memcpy(&v, data.data() + i, 2);
    v = uint16_t((v >> 11) | (v & 0x07E0) | (v << 11));
    std::memcpy(data.data() + i, &v, 2);
  }
}

// Address of block (x, y) in a tiled 2D texture, from Xenia
// (texture_util.cc, after UModel's UnTexture.cpp).
int32_t TiledOffset2D(int32_t x, int32_t y, uint32_t pitch, uint32_t bytesPerBlockLog2) {
  pitch = (pitch + 31) & ~31u;
  int32_t macro = ((x >> 5) + (y >> 5) * int32_t(pitch >> 5)) << (bytesPerBlockLog2 + 7);
  int32_t micro = ((x & 7) + ((y & 0xE) << 2)) << bytesPerBlockLog2;
  int32_t offset = macro + ((micro & ~0xF) << 1) + (micro & 0xF) + ((y & 1) << 4);
  return ((offset & ~0x1FF) << 3) + ((y & 16) << 7) + ((offset & 0x1C0) << 2) +
         (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (offset & 0x3F);
}

void EndianSwap(uint8_t* data, size_t size, xenos::Endian endian) {
  switch (endian) {
    // Whole words (the compiler vectorizes these loops).
    case xenos::Endian::k8in16:
      for (size_t i = 0; i + 1 < size; i += 2) {
        uint16_t v;
        std::memcpy(&v, data + i, 2);
        v = rex::byte_swap(v);
        std::memcpy(data + i, &v, 2);
      }
      break;
    case xenos::Endian::k8in32:
      for (size_t i = 0; i + 3 < size; i += 4) {
        uint32_t v;
        std::memcpy(&v, data + i, 4);
        v = rex::byte_swap(v);
        std::memcpy(data + i, &v, 4);
      }
      break;
    case xenos::Endian::k16in32:
      for (size_t i = 0; i + 3 < size; i += 4) {
        uint32_t v;
        std::memcpy(&v, data + i, 4);
        v = (v >> 16) | (v << 16);
        std::memcpy(data + i, &v, 4);
      }
      break;
    default:
      break;
  }
}

RenderSwizzle ConvertSwizzle(uint32_t component) {
  switch (component) {
    case 0: return RenderSwizzle::R;
    case 1: return RenderSwizzle::G;
    case 2: return RenderSwizzle::B;
    case 3: return RenderSwizzle::A;
    case 4: return RenderSwizzle::ZERO;
    default: return RenderSwizzle::ONE;
  }
}

RenderTextureAddressMode ConvertClamp(xenos::ClampMode mode) {
  switch (mode) {
    case xenos::ClampMode::kRepeat: return RenderTextureAddressMode::WRAP;
    case xenos::ClampMode::kMirroredRepeat: return RenderTextureAddressMode::MIRROR;
    case xenos::ClampMode::kMirrorClampToEdge:
    case xenos::ClampMode::kMirrorClampToHalfway: return RenderTextureAddressMode::MIRROR_ONCE;
    case xenos::ClampMode::kClampToBorder:
    case xenos::ClampMode::kMirrorClampToBorder:
      return TestNoBorder() ? RenderTextureAddressMode::CLAMP : RenderTextureAddressMode::BORDER;
    default: return RenderTextureAddressMode::CLAMP;
  }
}

uint32_t GetSampler(const xenos::xe_gpu_texture_fetch_t& fetch, bool smoothNormals = false) {
  RenderSamplerDesc desc;
  desc.addressU = ConvertClamp(fetch.clamp_x);
  desc.addressV = ConvertClamp(fetch.clamp_y);
  desc.addressW = ConvertClamp(fetch.clamp_z);
  desc.magFilter = fetch.mag_filter == xenos::TextureFilter::kPoint ? RenderFilter::NEAREST
                                                                    : RenderFilter::LINEAR;
  desc.minFilter = fetch.min_filter == xenos::TextureFilter::kPoint ? RenderFilter::NEAREST
                                                                    : RenderFilter::LINEAR;
  desc.mipmapMode = fetch.mip_filter == xenos::TextureFilter::kLinear ? RenderMipmapMode::LINEAR
                                                                       : RenderMipmapMode::NEAREST;
  // The texture views hold only the levels the fetch constant has.
  // Without a base address only the mips are there (Xenia's
  // GetSubresourcesFromFetchConstant).
  desc.minLOD = float(fetch.base_address ? uint32_t(fetch.mip_min_level)
                                         : std::max(uint32_t(fetch.mip_min_level), 1u));
  desc.maxLOD = fetch.mip_filter == xenos::TextureFilter::kBaseMap ? desc.minLOD : FLT_MAX;
  // Normal Map Filtering, Trilinear: a normal map filtered between its mips too
  // (trilinear), so the line where one mip gives way to the next doesn't
  // slide over lit surfaces and their highlights.
  if (smoothNormals && fetch.mip_filter != xenos::TextureFilter::kBaseMap) {
    desc.magFilter = RenderFilter::LINEAR;
    desc.minFilter = RenderFilter::LINEAR;
    desc.mipmapMode = RenderMipmapMode::LINEAR;
  }
  desc.mipLODBias = std::clamp(float(fetch.lod_bias) / 32.0f, -15.0f, 15.0f);
  if (int32_t bias = REXCVAR_GET(texture_lod_bias); bias == 1 || bias == 2) {
    desc.mipLODBias = bias == 1 ? 0.0f : -1.0f;
  }
  // Anisotropy as the fetch constant asks (1x-16x), for filtered mipmapped
  // sampling like Xenia's; it implies linear filtering.
  uint32_t aniso = uint32_t(fetch.aniso_filter);
  if (int32_t forced = REXCVAR_GET(anisotropic_filtering); forced >= 0) {
    aniso = uint32_t(forced);  // the player's choice, as Xenia's anisotropic_override
  }
  if (aniso >= 2 && aniso <= 5 && fetch.mip_filter != xenos::TextureFilter::kBaseMap &&
      desc.minFilter == RenderFilter::LINEAR && desc.magFilter == RenderFilter::LINEAR) {
    desc.anisotropyEnabled = true;
    desc.maxAnisotropy = 1u << (aniso - 1);
  }
  // By field: the desc has padding bytes.
  float lod[3] = {desc.minLOD, desc.maxLOD, desc.mipLODBias};
  uint32_t keyData[10] = {uint32_t(desc.addressU), uint32_t(desc.addressV),
                          uint32_t(desc.addressW), uint32_t(desc.magFilter),
                          uint32_t(desc.minFilter), uint32_t(desc.mipmapMode),
                          desc.anisotropyEnabled ? desc.maxAnisotropy : 0u};
  std::memcpy(&keyData[7], lod, sizeof(lod));
  uint64_t hash = XXH3_64bits(keyData, sizeof(keyData));
  auto& sampler = g_samplers[hash];
  if (!sampler.second) {
    if (g_nextSampler >= SAMPLER_DESCRIPTOR_COUNT) {
      return SAMPLER_LINEAR_CLAMP;
    }
    sampler.first = g_nextSampler++;
    sampler.second = g_device->createSampler(desc);
    RenderSampler* made = sampler.second.get();
    uint32_t index = sampler.first;
    OnRenderThread([=](RenderCommandList*) { g_samplerDescriptorSet->setSampler(index, made); });
  }
  return sampler.first;
}

// Where each level of a guest texture lies in memory (Xenia's
// texture_util::GetGuestTextureLayout and GetPackedMipOffset, 2D only).
struct LevelLayout {
  uint32_t width, height;     // texels
  uint32_t pitchBlocks;       // row pitch, aligned to a 32-block tile
  uint32_t offsetX, offsetY;  // blocks into the packed mip tail
  uint64_t start;             // bytes from the base or mip address
  uint64_t size;              // bytes from start the level spans
};
struct TextureLayout {
  std::vector<LevelLayout> levels;  // the base, then the mips
  uint32_t mipAddress = 0;          // guest physical
  uint64_t mipsSize = 0;            // bytes from mipAddress the mips span
};

uint32_t Log2Ceil(uint32_t value) { return uint32_t(std::bit_width(value - 1)); }

// Bytes a level spans from its start. Tiled addresses of the last tile can
// reach past pitch x rows (the 8-bit last row of a 300x145 HUD texture):
// Xenia's GetTiledAddressUpperBound2D, from the origin of the last 32x32 tile.
uint64_t LevelExtent(bool tiled, uint32_t pitchBlocks, uint32_t rightBlocks,
                     uint32_t bottomBlocks, uint32_t bytesPerBlock) {
  if (!tiled) {
    return uint64_t(pitchBlocks) * (bottomBlocks - 1) * bytesPerBlock +
           uint64_t(rightBlocks) * bytesPerBlock;
  }
  uint32_t bppLog2 = uint32_t(std::countr_zero(bytesPerBlock));
  uint64_t bound = uint32_t(TiledOffset2D(int32_t((rightBlocks - 1) & ~31u),
                                          int32_t((bottomBlocks - 1) & ~31u), pitchBlocks,
                                          bppLog2));
  return bound + (bppLog2 == 0 ? 0xA00 : bppLog2 == 1 ? 0xC00 : 0x400u << bppLog2);
}

// Levels from packedLevel on share one 32x32 tile, each at its own offset:
// 16 texels across for the first (down for wide textures), then 8 and 4, then
// the 2x2 and 1x1 ones along the other axis.
void PackedMipOffset(uint32_t width, uint32_t height, uint32_t level, uint32_t blockSize,
                     uint32_t& x, uint32_t& y) {
  uint32_t log2Width = Log2Ceil(width), log2Height = Log2Ceil(height);
  uint32_t log2Size = std::min(log2Width, log2Height);
  uint32_t packedBase = log2Size > 4 ? log2Size - 4 : 0;
  uint32_t packed = level - packedBase;
  bool wide = log2Width > std::max(log2Height, 1u);  // 2x1 packs like a square
  x = y = 0;
  if (packed < 3) {
    (wide ? y : x) = 16 >> packed;
  } else if (wide) {
    x = (1u << (log2Width - packedBase)) >> (packed - 2);
  } else {
    y = (1u << (log2Height - packedBase)) >> (packed - 2);
  }
  x /= blockSize;
  y /= blockSize;
}

TextureLayout GetTextureLayout(const xenos::xe_gpu_texture_fetch_t& fetch,
                               const TextureFormatInfo& info, uint32_t width, uint32_t height) {
  TextureLayout layout;
  auto blocks = [&](uint32_t texels) { return (texels + info.blockSize - 1) / info.blockSize; };
  bool oneD = fetch.dimension == xenos::DataDimension::k1D;
  // (1D textures don't pack their mips: Xenia ignores the flag there.)
  uint32_t log2Size = std::min(Log2Ceil(width), Log2Ceil(height));
  uint32_t packedLevel =
      fetch.packed_mips && !oneD ? (log2Size > 4 ? log2Size - 4 : 0) : ~0u;

  LevelLayout base = {width, height};
  uint32_t pitchTexels = std::max(uint32_t(fetch.pitch) << 5, width);
  base.pitchBlocks = (blocks(pitchTexels) + 31) & ~31u;
  if (packedLevel == 0) {
    PackedMipOffset(width, height, 0, info.blockSize, base.offsetX, base.offsetY);
  }
  base.size = LevelExtent(fetch.tiled, base.pitchBlocks, blocks(width) + base.offsetX,
                          blocks(height) + base.offsetY, info.bytesPerBlock);
  layout.levels.push_back(base);

  // With the base in the mip tail, the whole tail is at the base address.
  uint32_t mipPage = packedLevel == 0 && fetch.base_address ? uint32_t(fetch.base_address)
                                                            : uint32_t(fetch.mip_address);
  // No mips for 1D or stacked textures (sampled as one 2D slice).
  uint32_t sizeMaxLevel = uint32_t(std::bit_width(std::max(width, height)) - 1);
  uint32_t maxLevel = 0;
  static const bool noMips = std::getenv("GBMP_NR_NOMIPS") != nullptr;  // gbmp test switch: base levels only
  if (mipPage && !oneD && !fetch.stacked && !noMips) {
    maxLevel = std::max(std::min(uint32_t(fetch.mip_max_level), sizeMaxLevel),
                        std::min(uint32_t(fetch.mip_min_level), sizeMaxLevel));
  }
  layout.mipAddress = mipPage << 12;
  // Mips are laid out as for power-of-two base sizes, each level's rows
  // aligned to 32 blocks (linear ones to 256 bytes) and its storage to 4 KB.
  uint32_t pitchAlignment = fetch.tiled ? 32 : std::max(256 / info.bytesPerBlock, 32u);
  uint64_t offset = 0;
  for (uint32_t level = 1; level <= maxLevel; level++) {
    uint32_t stored = std::min(level, packedLevel);
    LevelLayout mip = {std::max(width >> level, 1u), std::max(height >> level, 1u)};
    uint32_t pitch = blocks(std::max(std::bit_ceil(width) >> stored, 1u));
    mip.pitchBlocks = (pitch + pitchAlignment - 1) / pitchAlignment * pitchAlignment;
    if (level >= packedLevel) {
      PackedMipOffset(width, height, level, info.blockSize, mip.offsetX, mip.offsetY);
    }
    mip.start = offset;
    mip.size = LevelExtent(fetch.tiled, mip.pitchBlocks, blocks(mip.width) + mip.offsetX,
                           blocks(mip.height) + mip.offsetY, info.bytesPerBlock);
    layout.mipsSize = std::max(layout.mipsSize, mip.start + mip.size);
    if (level < packedLevel) {
      uint32_t rows = (blocks(std::max(std::bit_ceil(height) >> stored, 1u)) + 31) & ~31u;
      offset += (uint64_t(mip.pitchBlocks) * rows * info.bytesPerBlock + 0xFFF) & ~0xFFFull;
    }
    layout.levels.push_back(mip);
  }
  return layout;
}

// Untiles one level into rows of its blocks. data and size: the memory at
// the level's base or mip address, endian swapped.
// A tiled level's rows, a block at a time: Bytes fixed so each copy is a
// move, not a memcpy call (8- and 16-bit textures made one call a texel).
template <uint32_t Bytes>
void CopyTiledRows(const LevelLayout& level, uint32_t blocksX, uint32_t blocksY, uint32_t bppLog2,
                   const uint8_t* data, uint64_t size, uint8_t* out) {
  // In Xenos tiling a run of texels along x is contiguous: 8 one-byte texels,
  // else 16 bytes' worth (x's low bits land in the address's low 3 or 4 bits).
  constexpr uint32_t kRun = Bytes == 1 ? 8 : (Bytes >= 16 ? 1 : 16 / Bytes);
  bool aligned = level.offsetX % kRun == 0;
  for (uint32_t y = 0; y < blocksY; y++) {
    uint8_t* row = out + uint64_t(y) * blocksX * Bytes;
    int32_t guestY = int32_t(y + level.offsetY);
    uint32_t x = 0;
    if (aligned) {
      for (; x + kRun <= blocksX; x += kRun) {
        int32_t offset =
            TiledOffset2D(int32_t(x + level.offsetX), guestY, level.pitchBlocks, bppLog2);
        if (offset >= 0 && uint64_t(offset) + kRun * Bytes <= size) {
          std::memcpy(row + x * Bytes, data + offset, kRun * Bytes);
        } else if (offset >= 0) {
          for (uint32_t k = 0; k < kRun && uint64_t(offset) + (k + 1) * Bytes <= size; k++) {
            std::memcpy(row + (x + k) * Bytes, data + offset + k * Bytes, Bytes);
          }
        }
      }
    }
    for (; x < blocksX; x++) {
      int32_t offset = TiledOffset2D(int32_t(x + level.offsetX), guestY, level.pitchBlocks, bppLog2);
      if (offset >= 0 && uint64_t(offset) + Bytes <= size) {
        std::memcpy(row + x * Bytes, data + offset, Bytes);
      }
    }
  }
}

void CopyLevel(const xenos::xe_gpu_texture_fetch_t& fetch, const TextureFormatInfo& info,
               const LevelLayout& level, const uint8_t* data, uint64_t size, uint8_t* out) {
  uint32_t blocksX = (level.width + info.blockSize - 1) / info.blockSize;
  uint32_t blocksY = (level.height + info.blockSize - 1) / info.blockSize;
  uint32_t bppLog2 = uint32_t(std::countr_zero(info.bytesPerBlock));
  uint64_t rowBytes = uint64_t(blocksX) * info.bytesPerBlock;
  uint64_t linearRowBytes = uint64_t(level.pitchBlocks) * info.bytesPerBlock;
  if (level.start >= size) {
    return;
  }
  data += level.start;
  size -= level.start;
  if (fetch.tiled) {
    switch (info.bytesPerBlock) {
      case 1: return CopyTiledRows<1>(level, blocksX, blocksY, bppLog2, data, size, out);
      case 2: return CopyTiledRows<2>(level, blocksX, blocksY, bppLog2, data, size, out);
      case 4: return CopyTiledRows<4>(level, blocksX, blocksY, bppLog2, data, size, out);
      case 8: return CopyTiledRows<8>(level, blocksX, blocksY, bppLog2, data, size, out);
      case 16: return CopyTiledRows<16>(level, blocksX, blocksY, bppLog2, data, size, out);
      default: break;
    }
  }
  for (uint32_t y = 0; y < blocksY; y++) {
    uint8_t* row = out + y * rowBytes;
    uint32_t guestY = y + level.offsetY;
    if (fetch.tiled) {
      for (uint32_t x = 0; x < blocksX; x++) {
        int32_t offset = TiledOffset2D(int32_t(x + level.offsetX), int32_t(guestY),
                                       level.pitchBlocks, bppLog2);
        if (offset >= 0 && uint64_t(offset) + info.bytesPerBlock <= size) {
          std::memcpy(row + x * info.bytesPerBlock, data + offset, info.bytesPerBlock);
        }
      }
    } else {
      uint64_t start = guestY * linearRowBytes + uint64_t(level.offsetX) * info.bytesPerBlock;
      if (start + rowBytes <= size) {
        std::memcpy(row, data + start, rowBytes);
      }
    }
  }
}

// gbmp: the Ghostbusters II shoulder patch (the Jumpsuit DLC). In multiplayer a jumpsuit is coloured
// where the mask tw_jumpsuit_mask_diff (BC3, 1024x1024, red and alpha) is 1 and shows its diffuse
// where it is 0. The mask is cut for the usual logo; jumpsuit_gb2_pack.mtb swaps in its own diffuse
// (jumpsuit_II_pack_diff, BC1) but keeps that mask: the old ghost's arm, left of the circle, showed
// the dark GB2 cloth as a dark patch, and the "2" fingers were coloured like the suit (the same on the
// console). Draws with the GB2 diffuse get a copy of the mask cut for the GB2 logo, found in the
// diffuse itself: its white and red pixels with a 1 texel outline, and what they enclose.
namespace gb2patch {
// FNV-1a 64 of the first 64 KB of level 0 as uploaded (untiled, little endian).
constexpr uint64_t kDiffuseHash = 0x68a23ae02075e27dull;
constexpr uint64_t kMaskHash = 0x4a51dc9f74bea301ull;
constexpr uint32_t kSize = 1024;
constexpr uint32_t kX0 = 840, kY0 = 16, kX1 = 964, kY1 = 136;  // the logo's area (both logos)
constexpr uint32_t kW = kX1 - kX0, kH = kY1 - kY0;
std::vector<uint8_t> g_logo;  // kW x kH, 1 = the GB2 logo
uint32_t g_generation = 0;    // a new logo
uint32_t g_diffuseDescriptor = 0, g_maskDescriptor = 0, g_fixedDescriptor = 0;

uint64_t Fnv(const uint8_t* data, size_t bytes) {
  uint64_t h = 0xcbf29ce484222325ull;
  for (size_t i = 0; i < bytes; i++) {
    h = (h ^ data[i]) * 0x100000001b3ull;
  }
  return h;
}

uint16_t Le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

// A BC1 pixel's colour (r, g, b, 0..255).
std::array<int, 3> Bc1Pixel(const uint8_t* level, uint32_t width, uint32_t x, uint32_t y) {
  const uint8_t* block = level + (size_t(y / 4) * (width / 4) + x / 4) * 8;
  uint16_t c[2] = {Le16(block), Le16(block + 2)};
  uint32_t bits = uint32_t(block[4]) | uint32_t(block[5]) << 8 | uint32_t(block[6]) << 16 |
                  uint32_t(block[7]) << 24;
  uint32_t index = (bits >> (2 * ((y & 3) * 4 + (x & 3)))) & 3;
  std::array<int, 3> e[2];
  for (int i = 0; i < 2; i++) {
    e[i] = {(c[i] >> 11) * 255 / 31, ((c[i] >> 5) & 63) * 255 / 63, (c[i] & 31) * 255 / 31};
  }
  if (index < 2) return e[index];
  std::array<int, 3> out;
  for (int k = 0; k < 3; k++) {
    out[k] = c[0] > c[1] ? (index == 2 ? (2 * e[0][k] + e[1][k]) / 3 : (e[0][k] + 2 * e[1][k]) / 3)
                         : (index == 2 ? (e[0][k] + e[1][k]) / 2 : 0);
  }
  return out;
}

// A BC3 pixel's alpha.
int Bc3Alpha(const uint8_t* level, uint32_t width, uint32_t x, uint32_t y) {
  const uint8_t* block = level + (size_t(y / 4) * (width / 4) + x / 4) * 16;
  int a0 = block[0], a1 = block[1];
  uint64_t bits = 0;
  for (int i = 0; i < 6; i++) bits |= uint64_t(block[2 + i]) << (8 * i);
  uint32_t index = uint32_t(bits >> (3 * ((y & 3) * 4 + (x & 3)))) & 7;
  if (index == 0) return a0;
  if (index == 1) return a1;
  if (a0 > a1) return ((8 - index) * a0 + (index - 1) * a1) / 7;
  if (index == 6) return 0;
  if (index == 7) return 255;
  return ((6 - index) * a0 + (index - 1) * a1) / 5;
}

// The art's dark red strip between the circle and the left of the tail (2 texels wide, it showed as a
// black spot): the circle's red, and the tail's pinkish edge next to it white, in level 0 and in the
// mips that cover it (blocks encoded again).
constexpr uint32_t kTailX0 = 888, kTailX1 = 892, kTailY0 = 98, kTailY1 = 104;
constexpr uint32_t kTailEdgeX = 890, kTailEdgeY = 100;  // the tail's edge: from here, white
constexpr std::array<int, 3> kTailWhite = {0xff, 0xff, 0xff};
constexpr std::array<int, 3> kCircleRed = {0xb4, 0x08, 0x08};

uint16_t To565(const std::array<int, 3>& c) {
  return uint16_t((std::clamp(c[0], 0, 255) * 31 + 127) / 255 << 11 |
                  (std::clamp(c[1], 0, 255) * 63 + 127) / 255 << 5 | (std::clamp(c[2], 0, 255) * 31 + 127) / 255);
}

void EncodeBc1(const std::array<std::array<int, 3>, 16>& pixels, uint8_t* block) {
  // endpoints: the two pixels furthest apart; 4 colour mode (c0 > c1)
  int best = -1;
  uint32_t a = 0, b = 0;
  for (uint32_t i = 0; i < 16; i++) {
    for (uint32_t j = i + 1; j < 16; j++) {
      int d = 0;
      for (int k = 0; k < 3; k++) d += (pixels[i][k] - pixels[j][k]) * (pixels[i][k] - pixels[j][k]);
      if (d > best) best = d, a = i, b = j;
    }
  }
  uint16_t c0 = To565(pixels[a]), c1 = To565(pixels[b]);
  if (c0 < c1) std::swap(c0, c1);
  if (c0 == c1) c1 = c0 > 0 ? c0 - 1 : 0, c0 = c1 + 1;  // (still 4 colour mode)
  auto expand = [](uint16_t c) {
    return std::array<int, 3>{(c >> 11) * 255 / 31, ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31};
  };
  std::array<int, 3> e0 = expand(c0), e1 = expand(c1);
  std::array<std::array<int, 3>, 4> palette;
  palette[0] = e0, palette[1] = e1;
  for (int k = 0; k < 3; k++) {
    palette[2][k] = (2 * e0[k] + e1[k]) / 3;
    palette[3][k] = (e0[k] + 2 * e1[k]) / 3;
  }
  uint32_t bits = 0;
  for (uint32_t i = 0; i < 16; i++) {
    int bestIndex = 0, bestD = INT32_MAX;
    for (int n = 0; n < 4; n++) {
      int d = 0;
      for (int k = 0; k < 3; k++) d += (pixels[i][k] - palette[n][k]) * (pixels[i][k] - palette[n][k]);
      if (d < bestD) bestD = d, bestIndex = n;
    }
    bits |= uint32_t(bestIndex) << (2 * i);
  }
  block[0] = uint8_t(c0), block[1] = uint8_t(c0 >> 8), block[2] = uint8_t(c1), block[3] = uint8_t(c1 >> 8);
  for (int k = 0; k < 4; k++) block[4 + k] = uint8_t(bits >> (8 * k));
}

void TouchUpDiffuse(std::vector<uint8_t*>& levels, const std::vector<std::pair<uint32_t, uint32_t>>& sizes) {
  std::vector<uint8_t> level0(levels[0], levels[0] + size_t(kSize / 4) * (kSize / 4) * 8);
  auto value0 = [&](uint32_t x, uint32_t y) {
    std::array<int, 3> c = Bc1Pixel(level0.data(), kSize, x, y);
    if (x >= kTailX0 && x < kTailX1 && y >= kTailY0 && y < kTailY1) {
      if (x < kTailEdgeX) return kCircleRed;
      if (y >= kTailEdgeY && c[0] + c[1] + c[2] > 3 * 0x50) return kTailWhite;
    }
    return c;
  };
  for (size_t i = 0; i < levels.size() && i < 4; i++) {
    auto [width, height] = sizes[i];
    uint32_t step = 1u << i;
    if (width < 4 || height < 4 || kSize >> i != width) break;
    for (uint32_t by = kTailY0 / step / 4; by <= (kTailY1 - 1) / step / 4; by++) {
      for (uint32_t bx = kTailX0 / step / 4; bx <= (kTailX1 - 1) / step / 4; bx++) {
        std::array<std::array<int, 3>, 16> pixels;
        for (uint32_t p = 0; p < 16; p++) {
          uint32_t x = (bx * 4 + p % 4) * step, y = (by * 4 + p / 4) * step;
          std::array<int, 3> sum = {0, 0, 0};
          for (uint32_t dy = 0; dy < step; dy++) {
            for (uint32_t dx = 0; dx < step; dx++) {
              auto c = value0(x + dx, y + dy);
              for (int k = 0; k < 3; k++) sum[k] += c[k];
            }
          }
          for (int k = 0; k < 3; k++) pixels[p][k] = sum[k] / int(step * step);
        }
        EncodeBc1(pixels, levels[i] + (size_t(by) * (width / 4) + bx) * 8);
      }
    }
  }
}

// From the GB2 diffuse's level 0.
void ReadLogo(const uint8_t* level) {
  std::vector<std::array<int, 3>> pixels(kW * kH);
  for (uint32_t y = 0; y < kH; y++) {
    for (uint32_t x = 0; x < kW; x++) {
      pixels[y * kW + x] = Bc1Pixel(level, kSize, kX0 + x, kY0 + y);
    }
  }
  // The logo's own colours (white, light grey, red) and a 1 texel outline around them: the dark
  // shadow the art has right of the fingers and under the tail (2-3 texels) goes with the cloth.
  std::vector<uint8_t> core(kW * kH), barrier(kW * kH, 0);
  for (uint32_t i = 0; i < kW * kH; i++) {
    core[i] = std::max({pixels[i][0], pixels[i][1], pixels[i][2]}) >= 100;
  }
  for (uint32_t y = 0; y < kH; y++) {
    for (uint32_t x = 0; x < kW; x++) {
      for (int dy = -1; dy <= 1 && !barrier[y * kW + x]; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
          int nx = int(x) + dx, ny = int(y) + dy;
          if (nx >= 0 && ny >= 0 && nx < int(kW) && ny < int(kH) && core[ny * kW + nx]) {
            barrier[y * kW + x] = 1;
            break;
          }
        }
      }
    }
  }
  auto isCloth = [&](uint32_t i) { return !barrier[i]; };
  std::vector<uint8_t> reached(kW * kH, 0);
  std::vector<uint32_t> stack;
  for (uint32_t y = 0; y < kH; y++) {
    for (uint32_t x = 0; x < kW; x++) {
      if (y == 0 || y == kH - 1 || x == 0 || x == kW - 1) stack.push_back(y * kW + x);
    }
  }
  while (!stack.empty()) {
    uint32_t i = stack.back();
    stack.pop_back();
    if (reached[i] || !isCloth(i)) continue;
    reached[i] = 1;
    uint32_t x = i % kW, y = i / kW;
    if (x > 0) stack.push_back(i - 1);
    if (x + 1 < kW) stack.push_back(i + 1);
    if (y > 0) stack.push_back(i - kW);
    if (y + 1 < kH) stack.push_back(i + kW);
  }
  std::vector<uint8_t> logo(kW * kH);
  uint32_t count = 0;
  for (uint32_t i = 0; i < kW * kH; i++) {
    logo[i] = !reached[i];
    count += logo[i];
  }
  if (logo != g_logo) {
    g_logo = std::move(logo);
    g_generation++;
    REXLOG_INFO("video: GB2 shoulder patch found ({} pixels): its own cut of the jumpsuit mask", count);
  }
}

// The mask's levels (BC3, as uploaded), cut for the GB2 logo: level 0's pixels in the area are 0 on
// the logo and 1 elsewhere, the other levels' averages of level 0. Red and alpha both.
void CutMask(std::vector<uint8_t*>& levels, const std::vector<std::pair<uint32_t, uint32_t>>& sizes) {
  const uint8_t* original = nullptr;
  std::vector<uint8_t> level0(levels[0], levels[0] + size_t(kSize / 4) * (kSize / 4) * 16);
  original = level0.data();
  auto value0 = [&](uint32_t x, uint32_t y) -> int {
    if (x >= kX0 && x < kX1 && y >= kY0 && y < kY1) {
      return g_logo[(y - kY0) * kW + (x - kX0)] ? 0 : 255;
    }
    return Bc3Alpha(original, kSize, x, y);
  };
  for (size_t i = 0; i < levels.size(); i++) {
    auto [width, height] = sizes[i];
    uint32_t step = 1u << i;
    if (width < 4 || height < 4 || kSize >> i != width) break;
    uint32_t bx0 = (kX0 / step) / 4, bx1 = ((kX1 + step - 1) / step + 3) / 4;
    uint32_t by0 = (kY0 / step) / 4, by1 = ((kY1 + step - 1) / step + 3) / 4;
    for (uint32_t by = by0; by < std::min(by1, height / 4); by++) {
      for (uint32_t bx = bx0; bx < std::min(bx1, width / 4); bx++) {
        uint64_t alphaBits = 0;
        uint32_t colorBits = 0;
        for (uint32_t p = 0; p < 16; p++) {
          uint32_t x = (bx * 4 + p % 4) * step, y = (by * 4 + p / 4) * step;
          int sum = 0;
          for (uint32_t dy = 0; dy < step; dy++) {
            for (uint32_t dx = 0; dx < step; dx++) sum += value0(x + dx, y + dy);
          }
          int v = sum / int(step * step);
          // alpha 255, 0 and six steps between (index 2 = 6/7 ... 7 = 1/7)
          int a = (v * 7 + 127) / 255;  // 0..7 sevenths
          uint32_t alphaIndex = a == 7 ? 0 : a == 0 ? 1 : uint32_t(8 - a);
          // red 255, 0, 2/3, 1/3
          int r = (v * 3 + 127) / 255;  // 0..3 thirds
          uint32_t colorIndex = r == 3 ? 0 : r == 0 ? 1 : r == 2 ? 2 : 3;
          alphaBits |= uint64_t(alphaIndex) << (3 * p);
          colorBits |= colorIndex << (2 * p);
        }
        uint8_t* block = levels[i] + (size_t(by) * (width / 4) + bx) * 16;
        block[0] = 255;
        block[1] = 0;
        for (int k = 0; k < 6; k++) block[2 + k] = uint8_t(alphaBits >> (8 * k));
        block[8] = 0x00, block[9] = 0xF8;  // red
        block[10] = 0, block[11] = 0;     // black
        for (int k = 0; k < 4; k++) block[12 + k] = uint8_t(colorBits >> (8 * k));
      }
    }
  }
}

// A freed texture (ReclaimSlot): not drawn with again.
void Forget(const HostTexture& texture) {
  if (texture.descriptor && texture.descriptor == g_diffuseDescriptor) g_diffuseDescriptor = 0;
  if (texture.descriptor && texture.descriptor == g_maskDescriptor) {
    g_maskDescriptor = 0;
    g_fixedDescriptor = 0;
  }
}
}  // namespace gb2patch

// Uploads a guest texture and its mips: endian swap, untile.
std::unique_ptr<HostTexture> CreateTexture(const xenos::xe_gpu_texture_fetch_t& fetch,
                                           const TextureFormatInfo& info,
                                           const TextureLayout& layout, const uint8_t* baseData,
                                           uint64_t baseSize, const uint8_t* mipData,
                                           uint64_t mipSize, bool* retry = nullptr) {
  uint32_t width = layout.levels[0].width, height = layout.levels[0].height;
  std::vector<uint8_t> base(baseData, baseData + baseSize);
  EndianSwap(base.data(), base.size(), fetch.endianness);
  std::vector<uint8_t> mips(mipData, mipData + mipSize);
  EndianSwap(mips.data(), mips.size(), fetch.endianness);
  if (fetch.format == xenos::TextureFormat::k_5_6_5) {
    SwapRedBlue565(base);
    SwapRedBlue565(mips);
  }

  // The Options header while RECOMP SETTINGS is open: a wider picture of
  // ours, one level (its draws are widened to match in Draw).
  std::vector<uint8_t> header;
  uint32_t headerWidth = 0;
  if ((uint32_t(fetch.base_address) << 12) == g_menuHeader.base) {
    g_menuHeader.widthScale = 1.0f;  // something else there now, unless it's the header again
  }
  if ((uint32_t(fetch.base_address) << 12) == g_inGameHeaderBase) {
    g_inGameHeaderBase = ~0u;
  }
  if (info.format == RenderFormat::R8_UNORM && info.blockSize == 1 &&
      IsMenuHeaderSize(width, height)) {
    std::vector<uint8_t> level0(size_t(width) * height);
    CopyLevel(fetch, info, layout.levels[0], base.data(), base.size(), level0.data());
    MenuHeaderKind kind = MenuHeaderKind::kNone;
    bool ours = ReplaceMenuHeader(width, height, level0.data(), header, headerWidth, kind);
    if (kind == MenuHeaderKind::kOptions) {
      g_menuHeader = {uint32_t(fetch.base_address) << 12,
                      ours ? float(headerWidth) / float(width) : 1.0f};
    } else if (kind == MenuHeaderKind::kInGame) {
      g_inGameHeaderBase = uint32_t(fetch.base_address) << 12;
    }
  }
  TextureLayout replaced;
  const TextureLayout* used = &layout;
  if (!header.empty()) {
    replaced.levels = {LevelLayout{headerWidth, height, 0, 0, 0, 0, header.size()}};
    used = &replaced;
    width = headerWidth;
  }

  std::vector<Upload> uploads;
  bool isPrompts = false;
  uint32_t labelRows = 0;  // rows of the base level a menu label rewrote
  for (size_t i = 0; i < used->levels.size(); i++) {
    const LevelLayout& level = used->levels[i];
    uint64_t bytes = uint64_t((level.width + info.blockSize - 1) / info.blockSize) *
                     ((level.height + info.blockSize - 1) / info.blockSize) * info.bytesPerBlock;
    Upload upload = AllocateCopySource(bytes, 16);
    std::memset(upload.data, 0, bytes);
    if (!header.empty()) {
      std::memcpy(upload.data, header.data(), header.size());
    } else if (i == 0) {
      CopyLevel(fetch, info, level, base.data(), base.size(), upload.data);
      // The button atlas and its palette: the chosen prompts (prompts.cpp).
      isPrompts = prompts::Apply(level.width, level.height,
                     info.format == RenderFormat::R8_UNORM          ? prompts::Kind::kIndex8
                     : info.format == RenderFormat::R8G8B8A8_UNORM ? prompts::Kind::kRGBA8
                                                                    : prompts::Kind::kOther,
                     upload.data, bytes);
      // Another language's title atlas: the English one (loaded with it, one
      // package for every language) found in memory by its first 4 KB as
      // stored, and decoded alike, for its letters (menu_label.cpp).
      if (info.format == RenderFormat::R8_UNORM &&
          NeedsEnglishAtlas(level.width, level.height, upload.data)) {
        constexpr uint64_t kEnglishAtlasStart = 0x67d8418c93aeec2bull;
        constexpr uint32_t kUsual = 0x1037A000;  // where it is with this game's packages
        constexpr uint32_t kPhysicalSize = 512u << 20;
        bool found = false;
        auto tryAt = [&](uint32_t at) {
          if (at + baseSize > kPhysicalSize ||
              XXH3_64bits(guest::Physical(at), 4096) != kEnglishAtlasStart) {
            return false;
          }
          std::vector<uint8_t> english(guest::Physical(at), guest::Physical(at) + baseSize);
          EndianSwap(english.data(), english.size(), fetch.endianness);
          std::vector<uint8_t> pixels(size_t(level.width) * level.height);
          CopyLevel(fetch, info, level, english.data(), english.size(), pixels.data());
          return SetEnglishAtlas(pixels.data());
        };
        found = tryAt(kUsual);
        // Near this atlas first (the same package), then everywhere.
        uint32_t here = uint32_t(fetch.base_address) << 12;
        uint32_t nearFrom = here > (16u << 20) ? here - (16u << 20) : 0;
        uint32_t nearTo = std::min(here + (16u << 20), kPhysicalSize);
        for (uint32_t at = nearFrom & ~4095u; !found && at + 4096 <= nearTo; at += 4096) {
          found = at != kUsual && tryAt(at);
        }
        for (uint32_t at = 0; !found && at + 4096 <= kPhysicalSize; at += 4096) {
          found = at != kUsual && (at < nearFrom || at >= nearTo) && tryAt(at);
        }
        if (!found) {
          REXLOG_WARN("video: the title menu's English letters weren't found: its labels stay");
          EnglishAtlasMissing();
        }
      }
      if (info.format == RenderFormat::R8_UNORM) {
        LabelResult result = RewriteMenuLabel(level.width, level.height, upload.data, &labelRows);
        if (result == LabelResult::kRetry && retry) {
          *retry = true;
        }
        if (result == LabelResult::kRewritten && level.height == labelRows) {
          g_menuLabelBase = uint32_t(fetch.base_address) << 12;  // the label alone, ours
        }
      }
    } else {
      CopyLevel(fetch, info, level, mips.data(), mips.size(), upload.data);
      // The rewritten rows' mips: 2x2 averages of the level above.
      const LevelLayout& above = used->levels[i - 1];
      uint32_t rows = std::min((labelRows + (1u << i) - 1) >> i, level.height);
      for (uint32_t y = 0; labelRows && y < rows; y++) {
        for (uint32_t x = 0; x < level.width; x++) {
          uint32_t sum = 0;
          for (uint32_t k = 0; k < 4; k++) {
            uint32_t sx = std::min(2 * x + (k & 1), above.width - 1);
            uint32_t sy = std::min(2 * y + (k >> 1), above.height - 1);
            sum += uploads[i - 1].data[sy * above.width + sx];
          }
          upload.data[y * level.width + x] = uint8_t((sum + 2) / 4);
        }
      }
    }
    uploads.push_back(upload);
  }
  // gbmp: the GB2 shoulder patch's diffuse and the jumpsuit mask (gb2patch).
  bool gbDiffuse = false, gbMask = false;
  std::vector<Upload> gbFixedUploads;
  if (header.empty() && width == gb2patch::kSize && height == gb2patch::kSize &&
      (info.format == RenderFormat::BC1_UNORM || info.format == RenderFormat::BC3_UNORM)) {
    uint64_t h = gb2patch::Fnv(uploads[0].data, 65536);
    if (info.format == RenderFormat::BC1_UNORM && h == gb2patch::kDiffuseHash) {
      gbDiffuse = true;
      std::vector<uint8_t*> levels;
      std::vector<std::pair<uint32_t, uint32_t>> sizes;
      for (size_t i = 0; i < uploads.size(); i++) {
        levels.push_back(uploads[i].data);
        sizes.push_back({used->levels[i].width, used->levels[i].height});
      }
      gb2patch::TouchUpDiffuse(levels, sizes);
      gb2patch::ReadLogo(uploads[0].data);
    } else if (info.format == RenderFormat::BC3_UNORM && h == gb2patch::kMaskHash) {
      gbMask = true;
      if (!gb2patch::g_logo.empty()) {
        std::vector<uint8_t*> levels;
        std::vector<std::pair<uint32_t, uint32_t>> sizes;
        for (size_t i = 0; i < uploads.size(); i++) {
          const LevelLayout& level = used->levels[i];
          uint64_t bytes = uint64_t((level.width + 3) / 4) * ((level.height + 3) / 4) * 16;
          Upload copy = AllocateCopySource(bytes, 16);
          std::memcpy(copy.data, uploads[i].data, bytes);
          gbFixedUploads.push_back(copy);
          levels.push_back(copy.data);
          sizes.push_back({level.width, level.height});
        }
        gb2patch::CutMask(levels, sizes);
      }
    } else if (info.format == RenderFormat::BC3_UNORM && h == gbmp::peck_badge::kHash) {
      // gbmp: Walter Peck's head (unreleased character): the name badge it lacks (peck_badge.cpp).
      std::vector<uint8_t*> levels;
      std::vector<std::pair<uint32_t, uint32_t>> sizes;
      for (size_t i = 0; i < uploads.size(); i++) {
        levels.push_back(uploads[i].data);
        sizes.push_back({used->levels[i].width, used->levels[i].height});
      }
      gbmp::peck_badge::Apply(levels, sizes);
    }
  }
  // The base level, for the dumps below.
  uint32_t blocksX = (width + info.blockSize - 1) / info.blockSize;
  uint32_t blocksY = (height + info.blockSize - 1) / info.blockSize;
  uint64_t rowBytes = uint64_t(blocksX) * info.bytesPerBlock;
  const Upload& upload = uploads[0];

  // NG2_DUMP_TEXTURES=<dir>: write decoded 8-bit and 8888 textures (PGM/PAM).
  static const char* dumpDir = std::getenv("NG2_DUMP_TEXTURES");
  // gbmp: NG2_DUMP_MIPS=<dir>: every level of the block-compressed textures, one DDS each
  // (<base>_<w>x<h>_l<level>.dds), to compare a texture's mips (test aid).
  static const char* mipsDir = std::getenv("NG2_DUMP_MIPS");
  if (mipsDir && (info.format == RenderFormat::BC1_UNORM || info.format == RenderFormat::BC2_UNORM ||
                  info.format == RenderFormat::BC3_UNORM)) {
    for (size_t i = 0; i < uploads.size(); i++) {
      const LevelLayout& level = used->levels[i];
      uint32_t bx = (level.width + 3) / 4, by = (level.height + 3) / 4;
      std::string path = fmt::format("{}/{:08x}_{}x{}_l{}.dds", mipsDir, uint32_t(fetch.base_address) << 12, width,
                                     height, i);
      if (FILE* f = std::fopen(path.c_str(), "wb")) {
        uint32_t header[32] = {};
        header[0] = 0x20534444;
        header[1] = 124;
        header[2] = 0x1007;
        header[3] = std::max(level.height, 4u);
        header[4] = std::max(level.width, 4u);
        header[19] = 32;
        header[20] = 4;
        header[21] = info.format == RenderFormat::BC1_UNORM   ? 0x31545844
                     : info.format == RenderFormat::BC2_UNORM ? 0x33545844
                                                              : 0x35545844;
        header[27] = 0x1000;
        std::fwrite(header, 4, 32, f);
        std::fwrite(uploads[i].data, 1, uint64_t(bx) * by * info.bytesPerBlock, f);
        std::fclose(f);
      }
    }
  }
  // Block-compressed textures as DDS (DXT1/DXT3/DXT5).
  if (dumpDir && (info.format == RenderFormat::BC1_UNORM ||
                  info.format == RenderFormat::BC2_UNORM ||
                  info.format == RenderFormat::BC3_UNORM)) {
    std::string path = fmt::format("{}/{:08x}_{}x{}.dds", dumpDir,
                                   uint32_t(fetch.base_address) << 12, width, height);
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
      uint32_t header[32] = {};
      header[0] = 0x20534444;  // "DDS "
      header[1] = 124;
      header[2] = 0x1007;  // caps, height, width, pixel format
      header[3] = height;
      header[4] = width;
      header[19] = 32;
      header[20] = 4;  // FOURCC
      header[21] = info.format == RenderFormat::BC1_UNORM   ? 0x31545844   // DXT1
                   : info.format == RenderFormat::BC2_UNORM ? 0x33545844   // DXT3
                                                            : 0x35545844;  // DXT5
      header[27] = 0x1000;
      std::fwrite(header, 4, 32, f);
      std::fwrite(upload.data, 1, rowBytes * blocksY, f);
      std::fclose(f);
    }
  }
  if (dumpDir && (info.format == RenderFormat::R8_UNORM ||
                  info.format == RenderFormat::R8G8B8A8_UNORM)) {
    bool gray = info.format == RenderFormat::R8_UNORM;
    std::string path = fmt::format("{}/{:08x}_{}x{}.{}", dumpDir,
                                   uint32_t(fetch.base_address) << 12, width, height,
                                   gray ? "pgm" : "pam");
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
      if (gray) {
        std::fprintf(f, "P5\n%u %u\n255\n", width, height);
      } else {
        std::fprintf(f, "P7\nWIDTH %u\nHEIGHT %u\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n",
                     width, height);
      }
      for (uint32_t y = 0; y < height; y++) {
        std::fwrite(upload.data + y * rowBytes, 1, width * info.bytesPerBlock, f);
      }
      std::fclose(f);
    }
  }

  if (dumpDir && info.format == RenderFormat::B5G6R5_UNORM) {  // (as RGB, red from the high bits)
    std::string path = fmt::format("{}/{:08x}_{}x{}_565.ppm", dumpDir,
                                   uint32_t(fetch.base_address) << 12, width, height);
    if (FILE* f = std::fopen(path.c_str(), "wb")) {
      std::fprintf(f, "P6\n%u %u\n255\n", width, height);
      for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < width; x++) {
          uint16_t v;
          std::memcpy(&v, upload.data + y * rowBytes + x * 2, 2);
          uint8_t rgb[3] = {uint8_t((v >> 11) * 255 / 31), uint8_t(((v >> 5) & 63) * 255 / 63),
                            uint8_t((v & 31) * 255 / 31)};
          std::fwrite(rgb, 1, 3, f);
        }
      }
      std::fclose(f);
    }
  }
  auto make = [&](const std::vector<Upload>& levelUploads) -> std::unique_ptr<HostTexture> {
  auto host = std::make_unique<HostTexture>();
  host->prompts = isPrompts;
  host->width = width;
  host->height = height;
  host->format = info.format;
  uint32_t levelCount = uint32_t(used->levels.size());
  host->texture = g_device->createTexture(
      RenderTextureDesc::Texture2D(width, height, levelCount, info.format));
  if (!host->texture) {
    REXLOG_ERROR("video: no {}x{} texture", width, height);
    return nullptr;
  }
  Transition(*host, RenderTextureLayout::COPY_DEST);
  for (uint32_t i = 0; i < levelCount; i++) {
    const LevelLayout& level = used->levels[i];
    uint32_t rowTexels = (level.width + info.blockSize - 1) / info.blockSize * info.blockSize;
    CommandList()->copyTextureRegion(
        RenderTextureCopyLocation::Subresource(host->texture.get(), i),
        RenderTextureCopyLocation::PlacedFootprint(levelUploads[i].buffer, info.format, level.width,
                                                   level.height, 1, rowTexels,
                                                   levelUploads[i].offset));
  }

  RenderTextureViewDesc viewDesc;
  viewDesc.format = info.format;
  viewDesc.dimension = RenderTextureViewDimension::TEXTURE_2D;
  viewDesc.mipLevels = levelCount;
  viewDesc.componentMapping = RenderComponentMapping(
      ConvertSwizzle(fetch.swizzle & 7), ConvertSwizzle((fetch.swizzle >> 3) & 7),
      ConvertSwizzle((fetch.swizzle >> 6) & 7), ConvertSwizzle((fetch.swizzle >> 9) & 7));
  host->view = host->texture->createTextureView(viewDesc);
  host->descriptor = g_descriptors.Allocate();
  if (host->descriptor) {
    WriteTextureDescriptor(host->descriptor, host->texture.get(), host->view.get());
  }
  return host;
  };
  auto host = make(uploads);
  if (host && gbDiffuse) {
    gb2patch::g_diffuseDescriptor = host->descriptor;
  }
  if (host && gbMask) {
    host->gbMask = true;
    host->gbGeneration = gb2patch::g_generation;
    gb2patch::g_maskDescriptor = host->descriptor;
    gb2patch::g_fixedDescriptor = 0;
    if (!gbFixedUploads.empty()) {
      host->gbFixed = make(gbFixedUploads);
      if (host->gbFixed) {
        Transition(*host->gbFixed, RenderTextureLayout::SHADER_READ);
        gb2patch::g_fixedDescriptor = host->gbFixed->descriptor;
      }
    }
  }
  return host;
}

// Logs each kind of texture the renderer can't sample yet, once.
void ReportUnsupportedTexture(const char* reason, const xenos::xe_gpu_texture_fetch_t& fetch) {
  static std::unordered_set<uint32_t> reported;
  uint32_t kind = (uint32_t(fetch.format) << 8) | (uint32_t(fetch.dimension) << 4) |
                  (reason[0] & 0xF);
  if (reported.insert(kind).second) {
    REXLOG_WARN("video: texture skipped ({}): format {} dimension {}", reason,
                uint32_t(fetch.format), uint32_t(fetch.dimension));
  }
}

// Descriptor index for a texture fetch constant, 0 if it can't be sampled.
// The bloom (blurred bright parts, blended with the previous frame's) is
// added to the picture by two passes, both from fetch slot 1: tone mapping
// and the last full-screen composite. The bloom setting acts on what those
// two read; the pass that blends in the previous frame still reads it all.
constexpr uint64_t kToneMapPixelShader = 0x2CB124864F1A4460;
constexpr uint64_t kCompositePixelShader = 0xEAE805C57979C8A5;
constexpr uint32_t kBloomSlot = 1;
std::unique_ptr<HostTexture> g_reducedBloom;  // bloom 1: the bloom at half strength

// The bloom as the composite should read it (descriptor with the scale bits),
// for bloom settings below 2.
uint32_t AdjustBloom(const xenos::xe_gpu_texture_fetch_t& fetch, uint32_t descriptor) {
  int32_t setting = REXCVAR_GET(bloom);
  if (setting >= 2 || !descriptor) {
    return descriptor;
  }
  if (setting <= 0) {
    return DESCRIPTOR_NULL_2D;  // blank: nothing added
  }
  // The resolved texture behind the descriptor (GetTexture's lookup).
  uint32_t base = uint32_t(fetch.base_address) << 12;
  HostTexture* source = nullptr;
  if (!ResolveCurrent(base)) {
    // GetTexture read guest memory instead
  } else if (auto it = g_resolvedTextures.find(ResolvedKey(base, fetch));
             it != g_resolvedTextures.end()) {
    source = it->second.get();
  } else if (auto last = g_lastResolve.find(base); last != g_lastResolve.end()) {
    source = last->second;
  }
  if (!source || !source->descriptor) {
    return descriptor;
  }
  auto& dest = g_reducedBloom;
  if (dest && (dest->width != source->width || dest->height != source->height ||
               dest->format != source->format || dest->halfScale != source->halfScale)) {
    g_garbage[g_frame].push_back(std::move(dest));
  }
  if (!dest) {
    dest = std::make_unique<HostTexture>();
    dest->width = source->width;
    dest->height = source->height;
    dest->format = source->format;
    dest->halfScale = source->halfScale;
    dest->texture = g_device->createTexture(RenderTextureDesc::Texture2D(
        dest->width, dest->height, 1, dest->format, RenderTextureFlag::RENDER_TARGET));
    if (!dest->texture) {
      dest.reset();
      return descriptor;
    }
    SetDescriptor(*dest);
  }
  auto& pipeline = g_copyPipelines[(uint64_t(reinterpret_cast<uintptr_t>(g_scaleShader.get())) << 8) ^
                                   uint64_t(dest->format)];
  if (!pipeline) {
    RenderGraphicsPipelineDesc desc;
    desc.pipelineLayout = g_pipelineLayout.get();
    desc.vertexShader = g_fullscreenShader.get();
    desc.pixelShader = g_scaleShader.get();
    desc.renderTargetFormat[0] = dest->format;
    desc.renderTargetBlend[0] = RenderBlendDesc::Copy();
    desc.renderTargetCount = 1;
    pipeline = g_device->createGraphicsPipeline(desc);
  }
  Transition(*source, RenderTextureLayout::SHADER_READ);
  BindFramebuffer(dest.get(), nullptr);
  auto* commandList = CommandList();
  RenderViewport viewport(0.0f, 0.0f, float(dest->width), float(dest->height));
  RenderRect scissor(0, 0, int32_t(dest->width), int32_t(dest->height));
  float factor = 0.5f;
  uint32_t constants[2] = {source->descriptor, 0};
  std::memcpy(&constants[1], &factor, sizeof(factor));
  commandList->setGraphicsPipelineLayout(g_pipelineLayout.get());
  commandList->setPipeline(pipeline.get());
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 0);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 1);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 2);
  commandList->setGraphicsDescriptorSet(g_samplerDescriptorSet.get(), 3);
  commandList->setGraphicsPushConstants(0, constants, 0, sizeof(constants));
  commandList->setViewports(&viewport, 1);
  commandList->setScissors(&scissor, 1);
  commandList->drawInstanced(3, 1, 0, 0);
  Transition(*dest, RenderTextureLayout::SHADER_READ);
  return dest->descriptor | ((dest->halfScale - 2) << 20);
}

// gbmp: cube textures (ng2recomp leaves them out: "texture skipped (3D or cube)"). Our game lights its
// dynamic objects (characters, props) from cube maps; without them those drew black. Six faces, each laid
// out as a 2D level (GetTextureLayout's base level) one after the other, every face's storage aligned to
// 4 KB (Xenia's array slice stride). Base level only for now.
// gbmp: cube textures with their mips. Each level stores the six faces one after another, a face
// every "slice stride" (its rows aligned to 32 blocks, the slice to 4 KB; Xenia's
// GetGuestTextureLayout with an array size of 6); levels below the packed one follow each other from
// the mip address, the packed tail is one more level whose six slices hold every packed level at its
// own offset. A cube whose base is in the tail (16 texels or less) keeps its base level alone.
uint32_t LookUpCubeTexture(const xenos::xe_gpu_texture_fetch_t& fetch) {
  TextureFormatInfo info = GetTextureFormatInfo(fetch.format);
  if (info.format == RenderFormat::UNKNOWN) {
    ReportUnsupportedTexture("cube format", fetch);
    return 0;
  }
  uint32_t base = uint32_t(fetch.base_address) << 12;
  uint32_t width = fetch.size_2d.width + 1, height = fetch.size_2d.height + 1;
  TextureLayout layout = GetTextureLayout(fetch, info, width, height);
  auto blocks = [&](uint32_t texels) { return (texels + info.blockSize - 1) / info.blockSize; };
  uint32_t blocksY = blocks(height);
  uint64_t faceStride =
      (uint64_t(layout.levels[0].pitchBlocks) * ((blocksY + 31) & ~31u) * info.bytesPerBlock + 0xFFF) & ~0xFFFull;
  uint64_t guestSize = faceStride * 5 + layout.levels[0].size;
  if (base + guestSize > GUEST_MEMORY_SIZE) {
    ReportUnsupportedTexture("cube size", fetch);
    return 0;
  }
  // Where each level's faces are: start (from the mip address) and slice stride.
  uint32_t log2Size = std::min(Log2Ceil(width), Log2Ceil(height));
  uint32_t packedLevel = fetch.packed_mips ? (log2Size > 4 ? log2Size - 4 : 0) : ~0u;
  if (packedLevel == 0) {
    layout.levels.resize(1);
  }
  struct FacePlace {
    uint64_t start, stride;
  };
  std::vector<FacePlace> places(layout.levels.size(), FacePlace{0, faceStride});
  uint64_t mipsSize = 0, offset = 0;
  for (uint32_t level = 1; level < layout.levels.size(); level++) {
    uint32_t stored = std::min(level, packedLevel);
    uint32_t rows = (blocks(std::max(std::bit_ceil(height) >> stored, 1u)) + 31) & ~31u;
    uint64_t stride =
        (uint64_t(layout.levels[level].pitchBlocks) * rows * info.bytesPerBlock + 0xFFF) & ~0xFFFull;
    places[level] = {offset, stride};
    mipsSize = std::max(mipsSize, offset + stride * 5 + layout.levels[level].size);
    if (level < packedLevel) {
      offset += stride * 6;
    }
  }
  if (layout.levels.size() > 1 && uint64_t(layout.mipAddress) + mipsSize > GUEST_MEMORY_SIZE) {
    layout.levels.resize(1);  // mips past the end of memory: the base alone
    mipsSize = 0;
  }
  uint32_t levelCount = uint32_t(layout.levels.size());
  uint32_t keyData[6] = {fetch.dword_0 & ~0x3FFFFFu, fetch.dword_1, fetch.dword_2,
                         uint32_t(fetch.swizzle), fetch.dword_4 & 0x3FC, fetch.dword_5 & 0xFFFFFE00};
  uint64_t key = XXH3_64bits(keyData, sizeof(keyData)) ^ 0xC0BEC0BEC0BEull;
  auto& cached = g_textures[key];
  if (cached.checkedFrame != g_frameCount) {
    cached.checkedFrame = g_frameCount;
    const uint8_t* data = guest::Physical(base);
    const uint8_t* mipData = mipsSize ? guest::Physical(layout.mipAddress) : nullptr;
    uint64_t hash = XXH3_64bits(data, guestSize) ^
                    (mipsSize ? XXH3_64bits(mipData, mipsSize) * 0x9E3779B97F4A7C15ull : 0);
    if (hash != cached.contentHash || !cached.host) {
      cached.contentHash = hash;
      // gbmp: the same size and levels (a light probe the CPU keeps updating): new contents in place,
      // same texture, view and descriptor; otherwise a new texture.
      bool inPlace = cached.host && cached.host->width == width && cached.host->height == height &&
                     cached.host->format == info.format && cached.host->levels == layout.levels.size() &&
                     !std::getenv("GBMP_NR_CUBE_RECREATE");
      if (cached.host && !inPlace) {
        g_garbage[g_frame].push_back(std::move(cached.host));
      }
      std::vector<uint8_t> bytes(data, data + guestSize);
      EndianSwap(bytes.data(), bytes.size(), fetch.endianness);
      std::vector<uint8_t> mips(mipData, mipData + mipsSize);
      EndianSwap(mips.data(), mips.size(), fetch.endianness);
      if (fetch.format == xenos::TextureFormat::k_5_6_5) {
        SwapRedBlue565(bytes);
        SwapRedBlue565(mips);
      }
      std::unique_ptr<HostTexture> host;
      if (inPlace) {
        host = std::move(cached.host);
      } else {
        host = std::make_unique<HostTexture>();
        host->width = width;
        host->height = height;
        host->format = info.format;
        host->levels = levelCount;
        RenderTextureDesc desc =
            RenderTextureDesc::Texture2D(width, height, levelCount, info.format, RenderTextureFlag::CUBE);
        desc.arraySize = 6;
        host->texture = g_device->createTexture(desc);
        if (!host->texture) {
          REXLOG_ERROR("video: no {}x{} cube texture", width, height);
          return 0;
        }
      }
      Transition(*host, RenderTextureLayout::COPY_DEST);
      for (uint32_t level = 0; level < levelCount; level++) {
        const LevelLayout& lv = layout.levels[level];
        const std::vector<uint8_t>& src = level == 0 ? bytes : mips;
        uint64_t faceBytes = uint64_t(blocks(lv.width)) * blocks(lv.height) * info.bytesPerBlock;
        uint32_t rowTexels = blocks(lv.width) * info.blockSize;
        for (uint32_t f = 0; f < 6; f++) {
          uint64_t at = places[level].start + f * places[level].stride;
          Upload upload = AllocateCopySource(faceBytes, 16);
          std::memset(upload.data, 0, faceBytes);
          if (at < src.size()) {
            CopyLevel(fetch, info, lv, src.data() + at, src.size() - at, upload.data);
          }
          CommandList()->copyTextureRegion(
              RenderTextureCopyLocation::Subresource(host->texture.get(), level, f),
              RenderTextureCopyLocation::PlacedFootprint(upload.buffer, info.format, lv.width, lv.height, 1,
                                                         rowTexels, upload.offset));
        }
      }
      Transition(*host, RenderTextureLayout::SHADER_READ);
      if (inPlace) {
        cached.host = std::move(host);
        return cached.host->descriptor;
      }
      RenderTextureViewDesc viewDesc;
      viewDesc.format = info.format;
      viewDesc.dimension = RenderTextureViewDimension::TEXTURE_CUBE;
      viewDesc.mipLevels = levelCount;
      viewDesc.componentMapping = RenderComponentMapping(
          ConvertSwizzle(fetch.swizzle & 7), ConvertSwizzle((fetch.swizzle >> 3) & 7),
          ConvertSwizzle((fetch.swizzle >> 6) & 7), ConvertSwizzle((fetch.swizzle >> 9) & 7));
      host->view = host->texture->createTextureView(viewDesc);
      host->descriptor = g_descriptors.Allocate();
      if (host->descriptor) {
        WriteTextureDescriptor(host->descriptor, host->texture.get(), host->view.get());
      }
      static bool logged = false;
      if (!logged && levelCount > 1) {
        logged = true;
        REXLOG_INFO("video: cube texture {}x{} format {} with {} levels (packed from {})", width, height,
                    uint32_t(fetch.format), levelCount, packedLevel);
      }
      cached.host = std::move(host);
    }
  }
  return cached.host ? cached.host->descriptor : 0;
}

uint32_t LookUpTexture(const xenos::xe_gpu_texture_fetch_t& fetch) {
  bool oneD = fetch.dimension == xenos::DataDimension::k1D;
  if (fetch.dimension == xenos::DataDimension::kCube) {
    return LookUpCubeTexture(fetch);
  }
  if (!oneD && fetch.dimension != xenos::DataDimension::k2DOrStacked) {
    ReportUnsupportedTexture("3D or cube", fetch);
    return 0;
  }
  uint32_t base = uint32_t(fetch.base_address) << 12;

  // Render-to-texture results live on the GPU.
  if (ResolveCurrent(base)) {
    // The render scale above bit 20: shaders take fetch offsets in guest
    // texels (XenosRecomp's getGuestTexture2DDimensions).
    if (auto it = g_resolvedTextures.find(ResolvedKey(base, fetch));
        it != g_resolvedTextures.end()) {
      NoteCarriedRead(it->second.get());
      Transition(*it->second, RenderTextureLayout::SHADER_READ);
      return it->second->descriptor | ((it->second->halfScale - 2) << 20);
    }
    if (auto it = g_lastResolve.find(base); it != g_lastResolve.end()) {
      // gbmp: a texture read from an older resolve of another shape, once per shape (to see a
      // texture taken for a picture, as the results screen's font was)
      if (auto m = g_resolvedMemory.find(base);
          m != g_resolvedMemory.end() && g_frameCount - m->second.resolvedFrame > 60) {
        static std::unordered_set<uint64_t> logged;
        uint64_t shape = XXH3_64bits(&fetch, sizeof(fetch)) ^ base;
        if (logged.size() < 200 && logged.insert(shape).second) {
          REXLOG_INFO("video: texture {:#x} {}x{} format {} read from a {}x{} resolve {} frames old",
                      base, fetch.size_2d.width + 1, fetch.size_2d.height + 1,
                      uint32_t(fetch.format), it->second->width, it->second->height,
                      g_frameCount - m->second.resolvedFrame);
        }
      }
      NoteCarriedRead(it->second);
      Transition(*it->second, RenderTextureLayout::SHADER_READ);
      return it->second->descriptor | ((it->second->halfScale - 2) << 20);
    }
  }

  TextureFormatInfo info = GetTextureFormatInfo(fetch.format);
  if (info.format == RenderFormat::UNKNOWN) {
    ReportUnsupportedTexture("format", fetch);
    return 0;
  }
  uint32_t width = oneD ? fetch.size_1d.width + 1 : fetch.size_2d.width + 1;
  uint32_t height = oneD ? 1 : fetch.size_2d.height + 1;
  TextureLayout layout = GetTextureLayout(fetch, info, width, height);
  uint64_t guestSize = layout.levels[0].size;
  if (guestSize == 0 || base + guestSize > GUEST_MEMORY_SIZE) {
    ReportUnsupportedTexture("size", fetch);
    return 0;
  }
  if (layout.mipAddress + layout.mipsSize > GUEST_MEMORY_SIZE) {
    layout.levels.resize(1);  // mips past the end of memory: the base alone
    layout.mipsSize = 0;
  }

  // Shape and view: dwords 0-2, the swizzle, the mip levels of dword 4, and
  // the dimension, packed mips bit and mip address of dword 5; sampler fields
  // don't matter.
  uint32_t keyData[6] = {fetch.dword_0 & ~0x3FFFFFu, fetch.dword_1, fetch.dword_2,
                         uint32_t(fetch.swizzle), fetch.dword_4 & 0x3FC,
                         fetch.dword_5 & 0xFFFFFE00};
  uint64_t key = XXH3_64bits(keyData, sizeof(keyData));
  auto& cached = g_textures[key];
  // The headers are made again when ours comes or goes: always checked.
  bool header = info.format == RenderFormat::R8_UNORM &&
                (base == g_menuHeader.base || base == g_inGameHeaderBase);
  // The button atlas and its palette too, with the prompts shown in the hash.
  bool promptTexture = cached.host && cached.host->prompts;
  header |= promptTexture;
  bool stable = cached.host && !header && cached.checkedFrame != ~0ull &&
                g_frameCount - cached.changedFrame > kTextureStableFrames;
  bool due = stable ? g_frameCount - cached.checkedFrame >= kTextureRecheckFrames
                    : cached.checkedFrame != g_frameCount;
  // gbmp: the jumpsuit mask, made again once the GB2 shoulder patch is known (gb2patch).
  bool gbMask = cached.host && cached.host->gbMask;
  due |= gbMask && cached.host->gbGeneration != gb2patch::g_generation;
  g_profile.textureLookups++;
  if (due) {
    cached.checkedFrame = g_frameCount;
    g_profile.hashedBytes += guestSize + layout.mipsSize;
    const uint8_t* data = guest::Physical(base);
    const uint8_t* mipData = guest::Physical(layout.mipAddress);
    uint64_t hash = XXH3_64bits(data, guestSize) ^
                    (layout.mipsSize ? XXH3_64bits(mipData, layout.mipsSize) * 0x9E3779B97F4A7C15ull
                                     : 0);
    if (header) {
      hash += MenuHeaderGeneration();
    }
    if (gbMask) {
      hash += uint64_t(gb2patch::g_generation) * 0x9E3779B97F4A7C15ull;
    }
    if (promptTexture) {
      // (once a frame, so the atlas and its palette are made for the same set)
      static uint64_t generationFrame = ~0ull;
      static uint32_t generation = 0;
      if (generationFrame != g_frameCount) {
        generationFrame = g_frameCount;
        generation = prompts::Generation();
      }
      hash += uint64_t(generation) * 0x9E3779B97F4A7C15ull;
    }
    if (hash != cached.contentHash || (!cached.host && cached.contentHash == 0)) {
      cached.changedFrame = g_frameCount;
      if (cached.host) {
        g_garbage[g_frame].push_back(std::move(cached.host));
      }
      bool retry = false;  // made differently once another texture is seen
      MakeTimer made(g_frameStats.textures, g_frameStats.textureNs);
      g_frameStats.textureBytes += guestSize + layout.mipsSize;
      g_profile.texturesMade++;
      g_profile.textureMadeBytes += guestSize + layout.mipsSize;
      cached.host =
          CreateTexture(fetch, info, layout, data, guestSize, mipData, layout.mipsSize, &retry);
      // (a texture that couldn't be made keeps its hash too: not retried until
      // its content changes)
      cached.contentHash = retry && cached.host ? 0 : hash;
      if (cached.host && cached.host->gbMask && !gbMask && cached.contentHash) {
        cached.contentHash += uint64_t(gb2patch::g_generation) * 0x9E3779B97F4A7C15ull;
      }
    }
  }
  if (!cached.host) {
    return 0;  // (couldn't be made: drawn without it)
  }
  Transition(*cached.host, RenderTextureLayout::SHADER_READ);
  return cached.host->descriptor;
}

// The frame's texture lookups by fetch constant: a frame looks up thousands
// (every slot of every draw) of a few hundred textures. Forgotten at each
// frame, and a resolve forgets the ones at its destination (what it holds and
// the resolved texture's layout change).
struct FetchKey {
  uint32_t dwords[6];
  bool operator==(const FetchKey& other) const {
    return std::memcmp(dwords, other.dwords, sizeof(dwords)) == 0;
  }
};
struct FetchKeyHash {
  size_t operator()(const FetchKey& key) const { return XXH3_64bits(key.dwords, sizeof(key.dwords)); }
};
std::unordered_map<FetchKey, uint32_t, FetchKeyHash> g_frameTextures;
// The memo's keys by base address, for a resolve's (each list is the frame's
// it's stamped with: older ones are empty).
struct FrameTextureKeys {
  uint64_t frame = ~0ull;
  std::vector<FetchKey> keys;
};
std::unordered_map<uint32_t, FrameTextureKeys> g_frameTexturesByBase;
uint64_t g_frameTexturesFrame = ~0ull;

void ForgetFrameTextures(uint32_t base) {
  auto it = g_frameTexturesByBase.find(base);
  if (it == g_frameTexturesByBase.end() || it->second.frame != g_frameCount) {
    return;
  }
  for (const FetchKey& key : it->second.keys) {
    g_frameTextures.erase(key);
  }
  it->second.keys.clear();
}

uint32_t GetTexture(const xenos::xe_gpu_texture_fetch_t& fetch) {
  StageTimer timer(Stage::kTexture);
  if (g_frameTexturesFrame != g_frameCount) {
    g_frameTexturesFrame = g_frameCount;
    g_frameTextures.clear();
  }
  FetchKey key;
  std::memcpy(key.dwords, &fetch.dword_0, sizeof(key.dwords));
  auto [it, inserted] = g_frameTextures.try_emplace(key, 0u);
  if (inserted) {
    it->second = LookUpTexture(fetch);
    FrameTextureKeys& byBase = g_frameTexturesByBase[uint32_t(fetch.base_address) << 12];
    if (byBase.frame != g_frameCount) {
      byBase.frame = g_frameCount;
      byBase.keys.clear();
    }
    byBase.keys.push_back(key);
  }
  return it->second;
}

// Device state ----------------------------------------------------------------

// The device keeps GPU register shadows in blocks (docs/d3d-map-c.md).
uint32_t Register(uint32_t device, uint32_t index) {
  struct Block {
    uint32_t first, count, offset;
  };
  static constexpr Block blocks[] = {
      {0x2000, 16, 0x2880}, {0x2100, 21, 0x28CC}, {0x2180, 5, 0x2920},  {0x2200, 12, 0x2934},
      {0x2280, 21, 0x2964}, {0x2300, 38, 0x29B8}, {0x2380, 8, 0x2A50},
  };
  for (const auto& block : blocks) {
    if (index >= block.first && index < block.first + block.count) {
      return guest::Load32(device + block.offset + (index - block.first) * 4);
    }
  }
  return 0;
}

float RegisterFloat(uint32_t device, uint32_t index) {
  uint32_t bits = Register(device, index);
  float value;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

// Whether a target's blend reads the blend constants (RB_BLEND_RED..ALPHA):
// the game fades a frozen picture out over a cut with them (#58).
bool UsesBlendConstants(uint32_t blendControl) {
  reg::RB_BLENDCONTROL blend;
  blend.value = blendControl;
  auto constant = [](xenos::BlendFactor f) {
    return f == xenos::BlendFactor::kConstantColor || f == xenos::BlendFactor::kOneMinusConstantColor ||
           f == xenos::BlendFactor::kConstantAlpha || f == xenos::BlendFactor::kOneMinusConstantAlpha;
  };
  return constant(blend.color_srcblend) || constant(blend.color_destblend) ||
         constant(blend.alpha_srcblend) || constant(blend.alpha_destblend);
}

RenderBlend ConvertBlend(xenos::BlendFactor factor) {
  switch (factor) {
    case xenos::BlendFactor::kZero: return RenderBlend::ZERO;
    case xenos::BlendFactor::kOne: return RenderBlend::ONE;
    case xenos::BlendFactor::kSrcColor: return RenderBlend::SRC_COLOR;
    case xenos::BlendFactor::kOneMinusSrcColor: return RenderBlend::INV_SRC_COLOR;
    case xenos::BlendFactor::kSrcAlpha: return RenderBlend::SRC_ALPHA;
    case xenos::BlendFactor::kOneMinusSrcAlpha: return RenderBlend::INV_SRC_ALPHA;
    case xenos::BlendFactor::kDstColor: return RenderBlend::DEST_COLOR;
    case xenos::BlendFactor::kOneMinusDstColor: return RenderBlend::INV_DEST_COLOR;
    case xenos::BlendFactor::kDstAlpha: return RenderBlend::DEST_ALPHA;
    case xenos::BlendFactor::kOneMinusDstAlpha: return RenderBlend::INV_DEST_ALPHA;
    case xenos::BlendFactor::kConstantColor: return RenderBlend::BLEND_FACTOR;
    case xenos::BlendFactor::kOneMinusConstantColor: return RenderBlend::INV_BLEND_FACTOR;
    case xenos::BlendFactor::kConstantAlpha: return RenderBlend::BLEND_FACTOR_ALPHA;
    case xenos::BlendFactor::kOneMinusConstantAlpha: return RenderBlend::INV_BLEND_FACTOR_ALPHA;
    case xenos::BlendFactor::kSrcAlphaSaturate: return RenderBlend::SRC_ALPHA_SAT;
  }
  return RenderBlend::ONE;
}

RenderBlendOperation ConvertBlendOp(xenos::BlendOp op) {
  switch (op) {
    case xenos::BlendOp::kAdd: return RenderBlendOperation::ADD;
    case xenos::BlendOp::kSubtract: return RenderBlendOperation::SUBTRACT;
    case xenos::BlendOp::kMin: return RenderBlendOperation::MIN;
    case xenos::BlendOp::kMax: return RenderBlendOperation::MAX;
    case xenos::BlendOp::kRevSubtract: return RenderBlendOperation::REV_SUBTRACT;
  }
  return RenderBlendOperation::ADD;
}

RenderComparisonFunction ConvertCompare(xenos::CompareFunction function) {
  switch (function) {
    case xenos::CompareFunction::kNever: return RenderComparisonFunction::NEVER;
    case xenos::CompareFunction::kLess: return RenderComparisonFunction::LESS;
    case xenos::CompareFunction::kEqual: return RenderComparisonFunction::EQUAL;
    case xenos::CompareFunction::kLessEqual: return RenderComparisonFunction::LESS_EQUAL;
    case xenos::CompareFunction::kGreater: return RenderComparisonFunction::GREATER;
    case xenos::CompareFunction::kNotEqual: return RenderComparisonFunction::NOT_EQUAL;
    case xenos::CompareFunction::kGreaterEqual: return RenderComparisonFunction::GREATER_EQUAL;
    case xenos::CompareFunction::kAlways: return RenderComparisonFunction::ALWAYS;
  }
  return RenderComparisonFunction::ALWAYS;
}

RenderStencilOp ConvertStencilOp(xenos::StencilOp op) {
  switch (op) {
    case xenos::StencilOp::kKeep: return RenderStencilOp::KEEP;
    case xenos::StencilOp::kZero: return RenderStencilOp::ZERO;
    case xenos::StencilOp::kReplace: return RenderStencilOp::REPLACE;
    case xenos::StencilOp::kIncrementClamp: return RenderStencilOp::INCREMENT_AND_CLAMP;
    case xenos::StencilOp::kDecrementClamp: return RenderStencilOp::DECREMENT_AND_CLAMP;
    case xenos::StencilOp::kInvert: return RenderStencilOp::INVERT;
    case xenos::StencilOp::kIncrementWrap: return RenderStencilOp::INCREMENT_AND_WRAP;
    case xenos::StencilOp::kDecrementWrap: return RenderStencilOp::DECREMENT_AND_WRAP;
  }
  return RenderStencilOp::KEEP;
}

// D3DDECLTYPE on the 360: bits 0-5 GPU vertex format, 8 signed, 9 integer.
uint32_t ElementFlags(uint32_t declType) {
  uint32_t format = declType & 0x3F;
  uint32_t flags = format | (declType & 0x300);
  static const bool noColorSwap = std::getenv("GBMP_NR_NOCOLORSWAP") != nullptr;  // gbmp test switch
  if (declType == 0x182886 && !noColorSwap) {  // D3DDECLTYPE_D3DCOLOR: BGRA in memory
    flags |= 0x800;
  }
  return flags;
}

// D3D's scissor state in the device (docs/d3d-map-c.md, SetScissorRect):
// D3DRS_SCISSORTESTENABLE, and the rect (left, top, right, bottom).
// gbmp: our device: D3DRS_SCISSORTESTENABLE at 11860 (NG2 11848), the rect at 12684 (NG2 12668), both
// written by our SetRenderTarget / BeginTiling helpers (sub_828F1298, sub_828F1FF8; reports/d3d_map.md).
constexpr uint32_t kScissorEnable = 11860, kScissorRect = 12684;

// Shared constants, laid out as docs/shaders.md describes.
struct SharedConstants {
  uint32_t textureIndices[4][32];
  uint32_t samplerIndices[32];
  uint32_t booleans[8];
  uint32_t swappedTexcoords;
  float alphaThreshold;
  float halfPixelOffset[2];
  uint64_t guestMemoryBase;
  uint32_t vertexFetch[96][2];
  uint32_t vertexElements[16][4];
  float ndcTransform[4];
  uint32_t alphaFunc;  // RB_COLORCONTROL alpha_func
  float resolutionScale;  // host pixels per guest pixel (g_resolutionScale)
  float debugColor[4];  // NG2_DEBUG_HIGHLIGHT
};
static_assert(offsetof(SharedConstants, samplerIndices) == 512);
static_assert(offsetof(SharedConstants, booleans) == 640);
static_assert(offsetof(SharedConstants, guestMemoryBase) == 688);
static_assert(offsetof(SharedConstants, vertexFetch) == 696);
static_assert(offsetof(SharedConstants, vertexElements) == 1464);
static_assert(offsetof(SharedConstants, ndcTransform) == 1720);
static_assert(offsetof(SharedConstants, alphaFunc) == 1736);
static_assert(offsetof(SharedConstants, resolutionScale) == 1740);
static_assert(offsetof(SharedConstants, debugColor) == 1744);

// gbmp: the gold overlay of charged ghosts (Disruptor, Containment and others), see XenosRecomp patch
// 0006. A ghost mesh is drawn in passes, blended: e.g. alpha only (the Disruptor builder: pixel shader
// BD775EBC8243F5FC, slot 0 = the mesh's cut-out texture at its TEXCOORD0), then the gold overlay
// (853945FF2B351630), then its colour. The latest blended pass before the overlay of the same mesh (its
// vertex data, fetch constant 95) with a TEXCOORD0 element and a 2D texture in slot 0 gives the overlay
// that texture and element as slot 31 and element 15. Kept by mesh for 100 ms: some meshes have only a pass after
// the overlay (the frame before's is taken), and with several ghosts and effects on screen a list of the last 64
// blended draws lost passes (Valkyries' skirts flashed as whole orange sheets, 2026-12-23). GBMP_GHOST_GOLD=0: off (the overlay as the game draws it, gold sheets).
bool GhostGoldMaskOn() {
  static const bool on = [] {
    const char* v = std::getenv("GBMP_GHOST_GOLD");
    return !v || *v != '0';
  }();
  return on;
}

// gbmp: GBMP_POSTFX_LOG=1, a test aid: the game's bloom chain constants, logged when they change (at most ten
// times a second): the bright pass (contrast, exposure, threshold), the blur (its two centre weights: 0.399 and
// 0.242 x the bloom multiplier; each direction) and the composite (bloom intensity, contrast, exposure). Also the ghosts' gold overlay: its glow scale
// (cSelfIllumScale: above 1 its colour goes over 1, into the bloom), its colour and whether GhostGoldMask masked it.
void LogPostFx(uint64_t pixelShader, const uint8_t* constants, bool goldMasked) {
  static const bool on = [] {
    const char* v = std::getenv("GBMP_POSTFX_LOG");
    return v && *v == '1';
  }();
  if (!on) {
    return;
  }
  constexpr uint64_t kBright = 0x8CFCD59BA63C856Bull, kBlur = 0x315A5B381D5C6944ull, kComposite = 0x2F82069F5DBC7C5Cull;
  if (pixelShader == 0x853945FF2B351630ull) {
    std::array<float, 6> gold;
    std::memcpy(gold.data(), constants + 54 * 16, 4);
    std::memcpy(gold.data() + 1, constants + 2 * 16, 16);
    gold[5] = goldMasked;
    static uint32_t goldCount[2] = {};
    static std::chrono::steady_clock::time_point goldSecond;
    goldCount[goldMasked]++;
    if (const auto t = std::chrono::steady_clock::now(); t - goldSecond >= std::chrono::seconds(1)) {
      REXLOG_INFO("gbmp-postfx: ghost gold draws: {} masked, {} not", goldCount[1], goldCount[0]);
      goldSecond = t;
      goldCount[0] = goldCount[1] = 0;
    }
    static std::array<float, 6> goldLogged[2] = {};
    static std::chrono::steady_clock::time_point goldLast[2];
    const auto goldTime = std::chrono::steady_clock::now();
    if (gold != goldLogged[goldMasked] && goldTime - goldLast[goldMasked] >= std::chrono::milliseconds(100)) {
      goldLogged[goldMasked] = gold;
      goldLast[goldMasked] = goldTime;
      REXLOG_INFO("gbmp-postfx: ghost gold scale {:g} colour {:g} {:g} {:g} {:g} {}", gold[0], gold[1], gold[2], gold[3],
                  gold[4], goldMasked ? "masked" : "NOT masked");
    }
    return;
  }
  if (pixelShader != kBright && pixelShader != kBlur && pixelShader != kComposite) {
    return;
  }
  auto read = [&](uint32_t reg, uint32_t c) {
    float f;
    std::memcpy(&f, constants + reg * 16 + c * 4, 4);
    return f;
  };
  static std::array<float, 12> now = {}, logged = {};  // (the draw worker's thread only)
  if (pixelShader == kBright) {
    now[0] = read(5, 0), now[1] = read(5, 1), now[2] = read(5, 2), now[3] = read(6, 0);
    return;
  }
  if (pixelShader == kBlur) {
    const bool vertical = read(6, 0) == 0.0f;
    now[vertical ? 6 : 4] = read(22, 0), now[vertical ? 7 : 5] = read(23, 0);
    return;
  }
  now[8] = read(4, 0), now[9] = read(5, 0), now[10] = read(5, 1), now[11] = read(6, 0);
  static std::chrono::steady_clock::time_point last;
  const auto time = std::chrono::steady_clock::now();
  if (now == logged || time - last < std::chrono::milliseconds(100)) {
    return;
  }
  last = time;
  logged = now;
  REXLOG_INFO("gbmp-postfx: bright pass contrast {:g} exposure {:g} brightness {:g} threshold {:g}; blur h {:g} {:g}, "
              "v {:g} {:g}; composite bloom {:g} contrast {:g} exposure {:g} threshold {:g}",
              now[0], now[1], now[2], now[3], now[4], now[5], now[6], now[7], now[8], now[9], now[10], now[11]);
}

// The slot of a ghost pass's cut-out texture (the one its alpha comes from), by pixel shader: 0 in most. -1: none
// (0620D148F54E02A7's alpha is 1 - the texture's: used as it is, it would gild the holes and leave the rest).
int32_t GhostCutoutSlot(uint64_t pixelShader) {
  switch (pixelShader) {
    case 0x7D49D7DDD6F32F90ull: return 3;
    case 0xE69D135502FE9446ull: return 2;
    case 0x3234D737F155F675ull: return 4;
    case 0x0620D148F54E02A7ull: return -1;
    default: return 0;
  }
}

// The passes whose alpha is 0.4 x the cut-out texture's: their alpha test does the cutting, and the texture's holes may
// be nearly opaque (the Valkyries' skirt: 240 of 255), so the overlay needs that test too, not only the product.
bool GhostCutoutByTest(uint64_t pixelShader) {
  return pixelShader == 0xBD775EBC8243F5FCull || pixelShader == 0x4FADE44437CBF89Bull ||
         pixelShader == 0xB789F390A94CB8F0ull || pixelShader == 0xAC39E74A4C4E5616ull;
}

// The texture alpha the current gold draw's mesh is cut at (0: none), for GhostGoldThreshold.
float g_ghostGoldCut = 0.0f;

// The overlay's alpha is 0.7 x cConstantColor.w (c2) x the texture's: tested at the same texture alpha as the pass.
void GhostGoldThreshold(SharedConstants& shared, const uint8_t* psConstants) {
  if (g_ghostGoldCut <= 0.0f) {
    return;
  }
  float alpha;
  std::memcpy(&alpha, psConstants + 2 * 16 + 12, sizeof(alpha));
  shared.alphaThreshold = std::max(shared.alphaThreshold, 0.7f * alpha * g_ghostGoldCut);
}

template <typename Shader>
void GhostGoldMask(const Shader* vs, const Shader* ps, SharedConstants& shared, uint32_t blendControl) {
  constexpr uint64_t kGold = 0x853945FF2B351630ull;
  g_ghostGoldCut = 0.0f;
  if (!ps || !GhostGoldMaskOn()) {
    return;
  }
  struct Pass {
    std::chrono::steady_clock::time_point at;
    uint64_t pixelShader = 0;
    uint32_t texture = 0, sampler = 0;
    float cut = 0.0f;  // the texture alpha its alpha test cuts at (0: unknown or none)
    uint32_t element[4] = {};
  };
  static std::unordered_map<uint32_t, Pass> passes;  // by vertex data (the draw worker's thread only)
  uint32_t vertexData = shared.vertexFetch[95][0];
  if (ps->entry->hash != kGold) {
    if (blendControl == 0x00010001) {
      return;  // (opaque)
    }
    const int32_t cutout = GhostCutoutSlot(ps->entry->hash);
    if (cutout < 0 || !(ps->entry->textureSlotMask >> cutout & 1) ||
        shared.textureIndices[0][cutout] == DESCRIPTOR_NULL_2D) {
      return;  // (no 2D texture there)
    }
    for (size_t slot = 0; slot < vs->elements.size() && slot < 16; slot++) {
      if (vs->elements[slot] == std::pair<uint8_t, uint8_t>(5, 0) && shared.vertexElements[slot][2]) {
        if (passes.size() > 4096) passes.clear();
        Pass& pass = passes[vertexData];
        pass.at = std::chrono::steady_clock::now();
        pass.pixelShader = ps->entry->hash;
        pass.texture = shared.textureIndices[0][cutout];
        pass.sampler = shared.samplerIndices[cutout];
        const float cut = shared.alphaThreshold / 0.4f;
        pass.cut = GhostCutoutByTest(pass.pixelShader) && (shared.alphaFunc == 4 || shared.alphaFunc == 6) &&
                           cut > 0.0f && cut < 1.0f ? cut : 0.0f;
        std::memcpy(pass.element, shared.vertexElements[slot], sizeof(pass.element));
        return;
      }
    }
    return;
  }
  // (only the overlay's vertex shaders that pass the texture coordinates: patch 0006's list)
  if (vs->entry->hash != 0xF4AEA24712B8F403ull && vs->entry->hash != 0x487FB51CC3DB9C0Full) {
    static std::unordered_set<uint64_t> logged;
    if (logged.insert(vs->entry->hash).second) {
      REXLOG_INFO("video: ghost gold overlay with vertex shader {:016X}: not masked", vs->entry->hash);
    }
    return;
  }
  if (auto it = passes.find(vertexData); it != passes.end()) {
    const Pass& pass = it->second;
    if (std::chrono::steady_clock::now() - pass.at < std::chrono::milliseconds(100)) {
      shared.textureIndices[0][31] = pass.texture;
      shared.samplerIndices[31] = pass.sampler;
      std::memcpy(shared.vertexElements[15], pass.element, sizeof(pass.element));
      g_ghostGoldCut = pass.cut;
      static std::unordered_set<uint64_t> logged;
      if (logged.insert(pass.pixelShader ^ uint64_t(pass.cut * 1000.0f)).second) {
        REXLOG_INFO("video: ghost gold overlay masked by the pass of pixel shader {:016X}, cut at alpha {:.4f}",
                    pass.pixelShader, pass.cut);
        // (GBMP_GHOST_GOLD_TRACE=1, a test aid: a trace, as F7, the first time each other pass masks it)
        static const bool trace = [] {
          const char* v = std::getenv("GBMP_GHOST_GOLD_TRACE");
          return v && *v == '1';
        }();
        if (trace && pass.pixelShader != 0xBD775EBC8243F5FCull) {
          g_traceRequest = true;
        }
      }
      return;
    }
  }
  static std::unordered_set<uint64_t> logged;
  if (logged.insert(vs->entry->hash).second) {
    REXLOG_INFO("video: ghost gold overlay (vertex shader {:016X}) without an earlier blended pass of its "
                "mesh: not masked", vs->entry->hash);
  }
}

// Pipeline state that varies per draw (hashed into the pipeline key).
// The depth bias of a draw (PA_SU_POLY_OFFSET_*) in Vulkan's terms, picked
// as Xenia does (draw_util::GetPreferredFacePolygonOffset): one bias for the
// whole draw, the front face's unless that face is culled. The guest offset
// is in depth units, about 2^-24 each on the host's float buffer near 1; the
// scale is in 1/16 subpixels.
void PolygonOffset(uint32_t device, reg::PA_SU_SC_MODE_CNTL mode, uint32_t primitive,
                   float resolutionScale, float& constant, float& slope) {
  float scale = 0.0f, offset = 0.0f;
  auto type = xenos::PrimitiveType(primitive);
  bool polygonal = type != xenos::PrimitiveType::kPointList &&
                   type != xenos::PrimitiveType::kLineList &&
                   type != xenos::PrimitiveType::kLineStrip &&
                   type != xenos::PrimitiveType::kLineLoop &&
                   type != xenos::PrimitiveType::kRectangleList;
  if (polygonal) {
    if (mode.poly_offset_front_enable && !mode.cull_front) {
      scale = RegisterFloat(device, 0x2380);
      offset = RegisterFloat(device, 0x2381);
    }
    if (mode.poly_offset_back_enable && !mode.cull_back && scale == 0.0f && offset == 0.0f) {
      scale = RegisterFloat(device, 0x2382);
      offset = RegisterFloat(device, 0x2383);
    }
  } else if (mode.poly_offset_para_enable) {
    scale = RegisterFloat(device, 0x2380);
    offset = RegisterFloat(device, 0x2381);
  }
  // The pipeline takes whole units: rounded away from zero, as Xenia's
  // GetD3D10IntegerPolygonOffset (more bias is better than none).
  constant = std::copysign(std::ceil(std::abs(offset) * float(1u << 24)), offset);
  // Per host pixel the depth slope is smaller by the target's scale (Xenia
  // multiplies by its resolution scale too; small targets are drawn at 1x).
  slope = scale * xenos::kPolygonOffsetScaleSubpixelUnit * resolutionScale;
}

struct PipelineKey {
  uint64_t vertexShader;  // shader cache entry hashes
  uint64_t pixelShader;
  uint32_t primitive;
  uint32_t colorFormats[4];  // RenderFormat::UNKNOWN past the bound targets
  uint32_t depthFormat;
  uint32_t samples;
  uint32_t blendControls[4];
  uint32_t colorMask;  // RB_COLOR_MASK, 4 bits a target, minus unwritten outputs
  uint32_t depthControl;
  uint32_t stencilMasks;
  uint32_t cull;
  uint32_t alphaTest;
  uint32_t alphaToCoverage;
  float depthBias;  // host units (PolygonOffset)
  float slopeDepthBias;
  // PA_CL_CLIP_CNTL.clip_disable: geometry isn't clipped at the near and far
  // planes, its depth clamped (0, as in the seed's lists: clipped).
  uint32_t clipDisabled = 0;
};
static_assert(sizeof(PipelineKey) == 96);

// NG2_PIPELINE_STATS=1: the driver's statistics of each shader pair's first
// pipeline (VK_KHR_pipeline_executable_properties: registers, scratch,
// instructions), to see what a slow draw's shaders compiled to on a driver
// that has no other way to show it (#2, AMD's Windows driver).
void LogPipelineStatistics(const PipelineKey& key, const RenderPipeline& pipeline) {
  static std::mutex mutex;
  static std::unordered_set<uint64_t> logged;
  uint64_t pair = key.vertexShader * 31 + key.pixelShader;
  {
    std::lock_guard lock(mutex);
    if (!logged.insert(pair).second) {
      return;
    }
  }
  std::string text = pipeline.getStatistics();
  if (text.empty()) {
    REXLOG_INFO("video: pipeline vs {:016X} ps {:016X}: no statistics from the driver",
                key.vertexShader, key.pixelShader);
    return;
  }
  for (size_t begin = 0, end; begin < text.size(); begin = end + 1) {
    end = text.find('\n', begin);
    if (end == std::string::npos) {
      end = text.size();
    }
    if (end > begin) {
      REXLOG_INFO("video: pipeline vs {:016X} ps {:016X} {}", key.vertexShader, key.pixelShader,
                  std::string_view(text).substr(begin, end - begin));
    }
  }
}

std::unique_ptr<RenderPipeline> MakePipeline(const PipelineKey& key, RenderShader* vertexShader,
                                             RenderShader* pixelShader) {
  RenderGraphicsPipelineDesc desc;
  desc.pipelineLayout = g_pipelineLayout.get();
  desc.vertexShader = vertexShader;
  desc.pixelShader = pixelShader;
  if (key.primitive == uint32_t(xenos::PrimitiveType::kRectangleList)) {
    desc.geometryShader = g_rectListShader.get();
    desc.primitiveTopology = RenderPrimitiveTopology::TRIANGLE_LIST;
  } else {
    switch (xenos::PrimitiveType(key.primitive)) {
      case xenos::PrimitiveType::kPointList:
        desc.primitiveTopology = RenderPrimitiveTopology::POINT_LIST;
        break;
      case xenos::PrimitiveType::kLineList:
        desc.primitiveTopology = RenderPrimitiveTopology::LINE_LIST;
        break;
      case xenos::PrimitiveType::kLineStrip:
        desc.primitiveTopology = RenderPrimitiveTopology::LINE_STRIP;
        break;
      case xenos::PrimitiveType::kTriangleFan:
        desc.primitiveTopology = RenderPrimitiveTopology::TRIANGLE_FAN;
        break;
      case xenos::PrimitiveType::kTriangleStrip:
        desc.primitiveTopology = RenderPrimitiveTopology::TRIANGLE_STRIP;
        break;
      default:
        desc.primitiveTopology = RenderPrimitiveTopology::TRIANGLE_LIST;
        break;
    }
  }
  // Clipped at the near and far planes as on the console, unless the game
  // turns clipping off. Left to plume's default (depth clamp, no clipping), a
  // triangle that came up to the camera was drawn all the way to the eye, where
  // it covers the screen: a Ninpo cast's swirl seen from inside it (cast in
  // water, the camera turned by hand) drew long wedges of the scene's copy
  // across the picture (#119).
  desc.depthClipEnabled = !key.clipDisabled;
  reg::PA_SU_SC_MODE_CNTL mode;
  mode.value = key.cull;
  // Front faces are counter-clockwise unless PA_SU_SC_MODE_CNTL.face (as
  // Xenia sets VkPipelineRasterizationStateCreateInfo.frontFace); plume's
  // pipelines take clockwise as front, so a culled side is the other one.
  if (mode.cull_front && mode.cull_back) {
    desc.cullMode = RenderCullMode::NONE;  // everything culled: drawn as nothing below
  } else if (mode.cull_front) {
    desc.cullMode = mode.face ? RenderCullMode::FRONT : RenderCullMode::BACK;
  } else if (mode.cull_back) {
    desc.cullMode = mode.face ? RenderCullMode::BACK : RenderCullMode::FRONT;
  }
  for (uint32_t i = 0; i < 4 && key.colorFormats[i] != uint32_t(RenderFormat::UNKNOWN); i++) {
    desc.renderTargetFormat[i] = RenderFormat(key.colorFormats[i]);
    desc.renderTargetCount = i + 1;
    reg::RB_BLENDCONTROL blend;
    blend.value = key.blendControls[i];
    auto& target = desc.renderTargetBlend[i];
    target.srcBlend = ConvertBlend(blend.color_srcblend);
    target.dstBlend = ConvertBlend(blend.color_destblend);
    target.blendOp = ConvertBlendOp(blend.color_comb_fcn);
    target.srcBlendAlpha = ConvertBlend(blend.alpha_srcblend);
    target.dstBlendAlpha = ConvertBlend(blend.alpha_destblend);
    target.blendOpAlpha = ConvertBlendOp(blend.alpha_comb_fcn);
    target.blendEnabled =
        !(target.srcBlend == RenderBlend::ONE && target.dstBlend == RenderBlend::ZERO &&
          target.blendOp == RenderBlendOperation::ADD &&
          target.srcBlendAlpha == RenderBlend::ONE && target.dstBlendAlpha == RenderBlend::ZERO &&
          target.blendOpAlpha == RenderBlendOperation::ADD);
    if (target.blendEnabled && UsesBlendConstants(key.blendControls[i])) {
      desc.dynamicBlendConstantsEnabled = true;  // RB_BLEND_RED..ALPHA, set with each draw
    }
    target.renderTargetWriteMask = uint8_t((key.colorMask >> (i * 4)) & 0xF);
  }
  desc.depthTargetFormat = RenderFormat(key.depthFormat);
  if (desc.depthTargetFormat != RenderFormat::UNKNOWN) {
    reg::RB_DEPTHCONTROL depth;
    depth.value = key.depthControl;
    desc.depthEnabled = depth.z_enable;
    desc.depthWriteEnabled = depth.z_enable && depth.z_write_enable;
    desc.depthFunction = ConvertCompare(depth.zfunc);
    desc.depthBias = int32_t(key.depthBias);
    desc.slopeScaledDepthBias = key.slopeDepthBias;
    desc.stencilEnabled = depth.stencil_enable;
    // gbmp test switches (stage 1b, missing light passes): GBMP_NR_NOSTENCIL=1 drops the stencil test,
    // GBMP_NR_NODEPTHEQ=1 the depth test of passes that don't write depth.
    static const bool noStencil = std::getenv("GBMP_NR_NOSTENCIL") != nullptr;
    static const bool noDepthEq = std::getenv("GBMP_NR_NODEPTHEQ") != nullptr;
    if (noStencil) desc.stencilEnabled = false;
    if (noDepthEq && !depth.z_write_enable) desc.depthFunction = RenderComparisonFunction::ALWAYS;
    desc.stencilFrontFace.compareFunction = ConvertCompare(depth.stencilfunc);
    desc.stencilFrontFace.failOp = ConvertStencilOp(depth.stencilfail);
    desc.stencilFrontFace.passOp = ConvertStencilOp(depth.stencilzpass);
    desc.stencilFrontFace.depthFailOp = ConvertStencilOp(depth.stencilzfail);
    if (depth.backface_enable) {
      desc.stencilBackFace.compareFunction = ConvertCompare(depth.stencilfunc_bf);
      desc.stencilBackFace.failOp = ConvertStencilOp(depth.stencilfail_bf);
      desc.stencilBackFace.passOp = ConvertStencilOp(depth.stencilzpass_bf);
      desc.stencilBackFace.depthFailOp = ConvertStencilOp(depth.stencilzfail_bf);
    } else {
      desc.stencilBackFace = desc.stencilFrontFace;
    }
    reg::RB_STENCILREFMASK stencil;
    stencil.value = key.stencilMasks;
    desc.stencilReadMask = stencil.stencilmask;
    desc.stencilWriteMask = stencil.stencilwritemask;
    desc.stencilReference = stencil.stencilref;
  }
  desc.multisampling.sampleCount = RenderSampleCounts(key.samples);
  desc.alphaToCoverageEnabled = key.alphaToCoverage != 0;
  // alphaTest 2: a cut-out shaded once per sample (cutout_msaa).
  desc.sampleShadingEnabled = key.alphaTest == 2;
  RenderSpecConstant specConstant(0, key.alphaTest ? 0x2u : 0u);  // SPEC_CONSTANT_ALPHA_TEST
  desc.specConstants = &specConstant;
  desc.specConstantsCount = 1;
  static const bool statistics = std::getenv("NG2_PIPELINE_STATS") != nullptr;
  desc.captureStatistics = statistics;
  auto pipeline = g_device->createGraphicsPipeline(desc);
  if (statistics && pipeline) {
    LogPipelineStatistics(key, *pipeline);
  }
  return pipeline;
}

// Pipelines are made on worker threads (async_pipelines): a draw whose
// pipeline isn't made yet is left out until it is, rather than the game
// waiting tens of milliseconds for the driver. Every pipeline made is kept
// in a list next to the settings (ng2-pipelines.bin), and those are made in
// the background when the game starts, before they're needed again.
struct PipelineJob {
  uint64_t hash;
  PipelineKey key;
  RenderShader* vertexShader;
  RenderShader* pixelShader;
};
struct PipelineWorkers {
  std::mutex mutex;
  std::condition_variable wake;
  std::deque<PipelineJob> jobs;
  std::vector<std::pair<uint64_t, std::unique_ptr<RenderPipeline>>> made;
  std::vector<std::thread> threads;
  bool stop = false;
};
// Never destroyed: the game exits without DestroyHostDevice, so the workers are still running at exit and
// destroying their joinable std::threads called std::terminate (abort 0xc0000409 on closing the game).
PipelineWorkers& g_pipelineWorkers = *new PipelineWorkers;
std::unordered_set<uint64_t> g_pendingPipelines;  // asked of the workers, not taken yet
std::unordered_set<uint64_t> g_earlyQueued;  // asked early, still in the queue (under its mutex)
// gbmp: the pipelines asked early (the list, the seed) not made yet, how many and since when (under the
// queue's mutex): when the last is made, the log says how long the background making took.
std::unordered_set<uint64_t> g_earlyBatch;
uint32_t g_earlyBatchCount = 0;
bool g_earlyBatchAsking = false;  // MakeListedPipelines still asking: not done even if the set is empty
std::chrono::steady_clock::time_point g_earlyBatchStart;

// The early batch's end in the log (under the queue's mutex).
void ReportEarlyBatch() {
  const double seconds =
      std::chrono::duration<double>(std::chrono::steady_clock::now() - g_earlyBatchStart).count();
  REXLOG_INFO("video: {} listed pipelines made in the background in {:.1f} s", g_earlyBatchCount, seconds);
  g_earlyBatchCount = 0;
}
std::filesystem::path g_pipelineListPath;
std::unordered_set<uint64_t> g_listedPipelines;   // in the list file
constexpr uint32_t kPipelineListMagic = 0x4E473250;  // "NG2P"
constexpr uint32_t kPipelineListVersion = 1;

void PipelineWorker() {
  auto& w = g_pipelineWorkers;
  for (;;) {
    PipelineJob job;
    {
      std::unique_lock lock(w.mutex);
      w.wake.wait(lock, [&] { return w.stop || !w.jobs.empty(); });
      if (w.stop) {
        return;
      }
      job = w.jobs.front();
      w.jobs.pop_front();
      g_earlyQueued.erase(job.hash);
    }
    auto pipeline = MakePipeline(job.key, job.vertexShader, job.pixelShader);
    std::lock_guard lock(w.mutex);
    w.made.emplace_back(job.hash, std::move(pipeline));
    if (g_earlyBatch.erase(job.hash) && g_earlyBatch.empty() && !g_earlyBatchAsking) {
      ReportEarlyBatch();
    }
  }
}

void StartPipelineWorkers() {
  uint32_t count = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
  for (uint32_t i = 0; i < count; i++) {
    g_pipelineWorkers.threads.emplace_back(PipelineWorker);
  }
}

void StopPipelineWorkers() {
  auto& w = g_pipelineWorkers;
  {
    std::lock_guard lock(w.mutex);
    w.stop = true;
    w.jobs.clear();
    g_earlyQueued.clear();
    g_earlyBatch.clear();
    g_earlyBatchCount = 0;
  }
  w.wake.notify_all();
  for (auto& thread : w.threads) {
    thread.join();
  }
  w.threads.clear();
  w.made.clear();
  w.stop = false;
  g_pendingPipelines.clear();
}

// A draw's pipeline goes first; the listed ones (early) wait their turn.
void AskForPipeline(uint64_t hash, const PipelineKey& key, RenderShader* vertexShader,
                    RenderShader* pixelShader, bool early = false) {
  if (!g_pendingPipelines.insert(hash).second) {
    if (!early) {
      // Asked for early (the list, the seed) and still waiting: a draw needs it now.
      std::lock_guard lock(g_pipelineWorkers.mutex);
      if (!g_earlyQueued.erase(hash)) {
        return;  // already made, being made, or already moved up
      }
      auto& jobs = g_pipelineWorkers.jobs;
      auto it = std::find_if(jobs.begin(), jobs.end(),
                             [&](const PipelineJob& job) { return job.hash == hash; });
      if (it != jobs.end() && it != jobs.begin()) {
        PipelineJob job = *it;
        jobs.erase(it);
        jobs.push_front(job);
      }
    }
    return;
  }
  {
    std::lock_guard lock(g_pipelineWorkers.mutex);
    PipelineJob job{hash, key, vertexShader, pixelShader};
    if (early) {
      g_earlyQueued.insert(hash);
      if (g_earlyBatchCount == 0) {
        g_earlyBatchStart = std::chrono::steady_clock::now();
      }
      g_earlyBatch.insert(hash);
      g_earlyBatchCount++;
      g_pipelineWorkers.jobs.push_back(job);
    } else {
      g_pipelineWorkers.jobs.push_front(job);
    }
  }
  g_pipelineWorkers.wake.notify_one();
}

void TakeMadePipelines() {
  std::vector<std::pair<uint64_t, std::unique_ptr<RenderPipeline>>> made;
  {
    std::lock_guard lock(g_pipelineWorkers.mutex);
    made.swap(g_pipelineWorkers.made);
  }
  for (auto& [hash, pipeline] : made) {
    g_pendingPipelines.erase(hash);
    // Kept only if none was made meanwhile (async_pipelines turned off):
    // that one may already be in a recorded command list.
    if (pipeline) {
      g_pipelines.try_emplace(hash, std::move(pipeline));
    }
  }
}

// fopen by a path, which on Windows may hold any character (path::string()
// there is the ANSI code page, and throws for a name it can't hold).
FILE* OpenFile(const std::filesystem::path& path, const char* mode) {
#if defined(_WIN32)
  std::wstring wide(mode, mode + std::strlen(mode));
  return _wfopen(path.c_str(), wide.c_str());
#else
  return std::fopen(path.c_str(), mode);
#endif
}

// gbmp: the guest MSAA of the target being drawn (0 none, 1 2x, 2 4x), set before its pipeline is asked
// for. A pipeline of a target the game multisamples is listed with the samples the game's own 2x would
// give it (2, 4 for its 4x ones), whatever the MSAA setting, so the list is read back for any setting
// (AskForListedPipelines moves them to the one in use, as the seed's).
uint32_t g_drawGuestMsaa = 0;

// A new pipeline into the list file (not the debug shader's).
void ListPipeline(uint64_t hash, const PipelineKey& listed) {
  if (g_pipelineListPath.empty() || listed.pixelShader == 0 ||
      !g_listedPipelines.insert(hash).second) {
    return;
  }
  PipelineKey key = listed;
  if (g_drawGuestMsaa == 1 || g_drawGuestMsaa == 2) {
    key.samples = g_drawGuestMsaa == 2 ? 4 : 2;
  }
  std::error_code ec;  // (none of these throw: a list it can't use is just not used)
  bool fresh = !std::filesystem::exists(g_pipelineListPath, ec);
  if (FILE* f = OpenFile(g_pipelineListPath, "ab")) {
    if (fresh) {
      uint32_t header[3] = {kPipelineListMagic, kPipelineListVersion, uint32_t(sizeof(key))};
      std::fwrite(header, sizeof(header), 1, f);
    }
    std::fwrite(&key, sizeof(key), 1, f);
    std::fclose(f);
  }
}

RenderShader* HostShader(const ShaderCacheEntry* entry);

// cutout_msaa for a pixel shader, where the GPU can shade per sample. Not
// the shaders drawn with their barycentric variant (NVIDIA): its Windows
// driver crashed building one per sample (#149).
bool CutoutMsaa(const ShaderCacheEntry* ps) {
  static const bool on = REXCVAR_GET(cutout_msaa) && g_device->getCapabilities().sampleRateShading;
  return on && !UsesBarycentricVariant(ps);
}

// The pipelines in a list file, asked of the workers. The player's list is
// repaired (a record cut short when the game stopped while writing it) or,
// from another version, dropped. The seed (packaging: pipelines recorded
// playing the game at the default 2x antialiasing) is only read, its
// multisampled pipelines moved to the antialiasing in use.
uint32_t AskForListedPipelines(const std::filesystem::path& path, bool seed) {
  FILE* f = OpenFile(path, "rb");
  if (!f) {
    return 0;
  }
  uint32_t header[3] = {};
  if (std::fread(header, sizeof(header), 1, f) != 1 || header[0] != kPipelineListMagic ||
      header[1] != kPipelineListVersion || header[2] != sizeof(PipelineKey)) {
    std::fclose(f);
    REXLOG_WARN("video: {} is from another version; {}", rex::path_to_utf8(path),
                seed ? "not used" : "starting a new one");
    if (!seed) {
      std::error_code ec;
      std::filesystem::remove(path, ec);
    }
    return 0;
  }
  if (!seed) {
    // A record cut short is cut off, so later ones line up.
    std::error_code ec;
    uint64_t size = std::filesystem::file_size(path, ec);
    if (ec || size < sizeof(header)) {
      std::fclose(f);
      return 0;
    }
    uint64_t whole =
        sizeof(header) + (size - sizeof(header)) / sizeof(PipelineKey) * sizeof(PipelineKey);
    if (whole != size) {
      std::fclose(f);
      std::filesystem::resize_file(path, whole, ec);
      if (ec) {
        REXLOG_WARN("video: can't repair {}: not used", rex::path_to_utf8(path));
        return 0;
      }
      f = OpenFile(path, "rb");
      if (!f || std::fseek(f, sizeof(header), SEEK_SET) != 0) {
        if (f) {
          std::fclose(f);
        }
        return 0;
      }
    }
  }
  uint32_t antialiasing = AntialiasingSetting();
  PipelineKey key;
  uint32_t asked = 0;
  while (std::fread(&key, sizeof(key), 1, f) == 1) {
    // Recorded at 2x antialiasing (the seed; gbmp: the player's list too, ListPipeline): a game 2x
    // target had 2 samples, a 4x one 4 (SampleCount): moved to the antialiasing in use.
    if (key.samples > 1) {
      key.samples = antialiasing < 2 ? 1 : std::max(antialiasing, key.samples);
    }
    if (seed) {
      // Recorded at render scale 1: the slope bias grows with the scale (PolygonOffset).
      key.slopeDepthBias *= ScaleOf(g_resolutionScale);
    }
    const ShaderCacheEntry* vs = FindShaderCacheEntry(key.vertexShader);
    const ShaderCacheEntry* ps =
        key.pixelShader == 1 ? nullptr : FindShaderCacheEntry(key.pixelShader);
    // A per-sample one recorded while it was on, built plain when it's off.
    if (key.alphaTest == 2 && !CutoutMsaa(ps)) {
      key.alphaTest = 1;
    }
    // Multisampled alpha tests recorded before cutout_msaa (the seed, older lists) or with it
    // off: their per-sample twin too, the reference (only known at the draw) deciding which
    // is used.
    bool twin = key.alphaTest == 1 && !key.alphaToCoverage && key.samples > 1 &&
                key.pixelShader != 1 && CutoutMsaa(ps);
    for (int pass = 0; pass < (twin ? 2 : 1); pass++) {
      if (pass == 1) {
        key.alphaTest = 2;
      }
      uint64_t hash = XXH3_64bits(&key, sizeof(key));
      if (!g_listedPipelines.insert(hash).second) {
        continue;
      }
      RenderShader* vertexShader = vs ? HostShader(vs) : nullptr;
      RenderShader* pixelShader = ps ? HostShader(ps) : nullptr;
      if (!vertexShader || (key.pixelShader != 1 && !pixelShader)) {
        break;
      }
      AskForPipeline(hash, key, vertexShader, pixelShader, true);
      asked++;
    }
  }
  std::fclose(f);
  return asked;
}

// The packaged seed: next to the executable, or in ../share/ng2 (the AppImage).
std::filesystem::path PipelineSeedPath() {
  std::filesystem::path dir = rex::filesystem::GetExecutableFolder();
  std::error_code ec;
  for (const auto& path : {dir / "ng2-pipelines-seed.bin",
                           dir.parent_path() / "share" / "ng2" / "ng2-pipelines-seed.bin"}) {
    if (std::filesystem::is_regular_file(path, ec)) {
      return path;
    }
  }
  return {};
}

// The listed pipelines (the player's, then the seed's), asked of the workers
// at start. The seed's aren't copied into the player's list: it's read at
// every start, so the player's list holds only what the seed lacks.
void MakeListedPipelines() {
  {
    std::lock_guard lock(g_pipelineWorkers.mutex);
    g_earlyBatchAsking = true;
  }
  uint32_t own = 0, seeded = 0;
  if (!g_pipelineListPath.empty()) {
    own = AskForListedPipelines(g_pipelineListPath, false);
  }
  if (std::filesystem::path seed = PipelineSeedPath(); !seed.empty()) {
    seeded = AskForListedPipelines(seed, true);
  }
  REXLOG_INFO("video: making {} listed pipelines and {} from the seed in the background", own,
              seeded);
  std::lock_guard lock(g_pipelineWorkers.mutex);
  g_earlyBatchAsking = false;
  if (g_earlyBatch.empty() && g_earlyBatchCount != 0) {
    ReportEarlyBatch();  // (all made while they were being asked)
  }
}

RenderPipeline* GetPipeline(const PipelineKey& key, RenderShader* vertexShader,
                            RenderShader* pixelShader) {
  StageTimer timer(Stage::kPipeline);
  uint64_t hash = XXH3_64bits(&key, sizeof(key));
  if (auto it = g_pipelines.find(hash); it != g_pipelines.end()) {
    return it->second.get();
  }
  TakeMadePipelines();
  if (auto it = g_pipelines.find(hash); it != g_pipelines.end()) {
    return it->second.get();
  }
  ListPipeline(hash, key);
  if (REXCVAR_GET(async_pipelines) && !g_pipelineWorkers.threads.empty()) {
    AskForPipeline(hash, key, vertexShader, pixelShader);
    return nullptr;  // the draw is left out until it's made
  }
  MakeTimer made(g_frameStats.pipelines, g_frameStats.pipelineNs);
  auto& pipeline = g_pipelines[hash];
  pipeline = MakePipeline(key, vertexShader, pixelShader);
  return pipeline.get();
}

// A draw with everything captured, ready to record.
struct DrawRecord {
  RenderPipeline* pipeline = nullptr;
  bool memExport = false;
  HostTexture* targets[4] = {};
  uint32_t targetCount = 0;
  HostTexture* depth = nullptr;
  RenderViewport viewport;
  RenderRect scissor;
  uint64_t pushConstants[3] = {};
  bool blendConstants = false;  // the pipeline takes them per draw
  float blendColor[4] = {};     // RB_BLEND_RED, GREEN, BLUE, ALPHA
  // gbmp: a full-screen 2D frame kept at 16:9 at a wider aspect (the PKE goggles'): the target's sides
  // outside the squeezed picture made black after it, host pixels [0, pillarLeft) and [pillarRight, width)
  int32_t pillarLeft = 0, pillarRight = 0;
  bool indexed = false;
  std::optional<RenderIndexBufferView> indexView;
  uint32_t drawCount = 0;
  uint32_t startVertex = 0;
  uint64_t vertexShader = 0, pixelShader = 0;  // hashes, for NG2_PROFILE=2
  int32_t interpIndex = -1;  // in g_interp.current (NG2_INTERP)
};

// BeginVertices / BeginIndexedVertices hand the game a pointer into the
// command ring and the game writes the data after the call: the draw is
// captured at Begin and recorded at the next hooked call.
struct InlineData {
  uint32_t vertexAddress = 0;  // guest virtual
  uint32_t vertexBytes = 0;
  uint32_t stride = 0;         // bytes
  uint32_t indexAddress = 0;   // guest virtual, 0 if not indexed
  uint32_t indexCount = 0;
  bool wideIndices = false;
  bool quadList = false;        // indexed quads (made triangles)
};
struct PendingDraw {
  DrawRecord record;
  InlineData data;
  float widen = 1.0f;  // the Options header's: x by this much from its left edge
  bool movie = false;  // a movie the game draws itself (a scroll's): 2D at other aspects
  bool hud = false;    // gbmp: 2D after the composite (squeezed in Draw, placed per piece in FlushPendingDraw)
  bool hudScissor = false;  // the game's scissor is on for it
  uint32_t hudPrimitive = 0;
  uint64_t hudPs = 0;
  HostTexture* postTarget = nullptr;  // gbmp: the final composite's target: FXAA / CAS once it is drawn
};
std::optional<PendingDraw> g_pendingDraw;
// gbmp: the PKE goggles' frame (a full-screen rect of a 1024x512 picture, after the composite).
constexpr uint64_t kGogglesFramePixelShader = 0x6B766CC757A35A2D;
// gbmp: the ring of a ghost's health over the ghost (48x48): a label, always about the centre.
constexpr uint64_t kGhostHealthPixelShader = 0xF723F9AE95256B96;
// gbmp: the target the final composite was drawn into this frame: what follows into it is the 2D (HUD,
// text, menus), squeezed about the centre at a wider aspect (Draw) for the presenter to stretch back.
HostTexture* g_hudTarget = nullptr;
// gbmp: frames with the final composite (a match) are shown at the chosen aspect; menus, the lobby and
// loading screens (no composite: their 2D is not squeezed) at 16:9 with black bars. Decided per frame (RunSwap).
std::atomic<bool> g_presentWide{false};
// gbmp: at a wider aspect the HUD at the screen's edges (else it stays in the 16:9 area at the centre; the F8
// menu's HUD row, hud in GBReconnected_graphics.toml).
std::atomic<bool> g_hudEdges{true};
float PresentAspect() {
  return g_presentWide.load(std::memory_order_relaxed) ? ng2::aspect::Aspect() : 16.0f / 9.0f;
}
bool g_hudBoxFrame = false;  // GBMP_HUD_BOXES: this frame's 2D boxes are logged (one frame in 5 s)

// gbmp: where a 2D piece after the composite goes at a wider aspect: kept to a screen edge, or about the
// centre. Decided for groups, not single pieces: a row of icons (the hunters' heads, the thief artifacts),
// the weapon wheel with its money, an icon with its text move together. The pieces (boxes in the game's
// 1280x720 pixels, as the game placed them) of a frame are grouped when they touch or are a few pixels
// apart; a group in the top or bottom band, narrower than half the screen and centred in an outer 35%
// keeps to that edge. The next frame's pieces take their group's pivot (the layout barely changes from a
// frame to the next); a piece with no group yet, by the same rule alone. Labels over players and ghosts
// (the world-to-screen hooks' points) stay about the centre and are not grouped.
struct HudBox {
  float x0, x1, y0, y1;
  float pivot = 640.0f;
  float candidate = 640.0f;  // a different group pivot, taken once it held kHudSettle frames
  uint32_t held = 0;
};
constexpr uint32_t kHudSettle = 8;
std::vector<HudBox> g_hudBoxes;   // this frame's pieces
std::vector<HudBox> g_hudLayout;  // the last frame's, with their group's pivot

float HudGroupPivot(float x0, float x1, float y0, float y1) {
  const float middle = (y0 + y1) * 0.5f, centre = (x0 + x1) * 0.5f;
  // (the bottom band from 72%: the weapon wheel's middle is at 84%, the trap's "Recover Trap" prompt
  // settles at 78% and grows in from below; screens without the wheel - the results - keep all centred)
  const bool band = middle > 720.0f * 0.72f || middle < 720.0f * 0.25f;
  if (!band || x1 - x0 > 640.0f) return 640.0f;
  return centre < 1280.0f * 0.35f ? 0.0f : centre > 1280.0f * 0.65f ? 1280.0f : 640.0f;
}

// The same piece as last frame's box: its middle inside it and about its size (not any piece inside a big
// one: a prompt's button growing in over a message's bar in the middle).
bool SameHudPiece(const HudBox& box, float x0, float x1, float y0, float y1) {
  const float mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f, w = x1 - x0, h = y1 - y0;
  const float bw = box.x1 - box.x0, bh = box.y1 - box.y0;
  return mx >= box.x0 - 4.0f && mx <= box.x1 + 4.0f && my >= box.y0 - 4.0f && my <= box.y1 + 4.0f &&
         w >= bw * 0.5f - 2.0f && w <= bw * 2.0f + 2.0f && h >= bh * 0.5f - 2.0f && h <= bh * 2.0f + 2.0f;
}

// The places of pieces that were kept to an edge (an icon, a string, a slot of a row): a piece drawn
// there again keeps that edge, though its row lost a neighbour (a stolen artifact's slot), it pulses or a
// player's tag passes over it. Forgotten after kHudSlotFrames frames without a piece there.
struct HudSlot {
  float cx, cy, w, h, pivot;
  uint32_t seen;
};
std::vector<HudSlot> g_hudSlots;
uint32_t g_hudFrame = 0;
constexpr uint32_t kHudSlotFrames = 300;

HudSlot* FindHudSlot(float x0, float x1, float y0, float y1) {
  const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f, w = x1 - x0, h = y1 - y0;
  for (HudSlot& slot : g_hudSlots) {
    if (std::abs(cx - slot.cx) <= 4.0f && std::abs(cy - slot.cy) <= 4.0f && w >= slot.w * 0.6f &&
        w <= slot.w * 1.6f + 2.0f && h >= slot.h * 0.6f && h <= slot.h * 1.6f + 2.0f) {
      return &slot;
    }
  }
  return nullptr;
}

// The match's HUD is up: a slot of the weapon wheel was drawn in the last half
// second. Only then are pieces kept to an edge (the results, menus over the picture stay centred).
// The results (drawn over the match's HUD, the wheel too) have a long thin rule (225..1055, 4 high) and
// a dark panel over nearly the whole screen (20..1260, 20..720): with one in the last half second, all
// stays centred.
uint32_t g_hudWheelFrame = 0, g_hudOverlayFrame = 0;
bool g_hudWheelSeen = false, g_hudOverlaySeen = false;
bool HudInMatch() {
  return g_hudWheelSeen && g_hudFrame - g_hudWheelFrame < 30 &&
         !(g_hudOverlaySeen && g_hudFrame - g_hudOverlayFrame < 30);
}

float HudPivot(float x0, float x1, float y0, float y1) {
  // (any of the wheel's 4 slots, centred at (85,605), (128,565), (170,605), (128,645); 38 pixels, 48 for
  // the selected one)
  {
    static constexpr float kSlots[4][2] = {{85.0f, 605.0f}, {128.0f, 565.0f}, {170.0f, 605.0f}, {128.0f, 645.0f}};
    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f, w = x1 - x0, h = y1 - y0;
    for (const auto& slot : kSlots) {
      if (std::abs(cx - slot[0]) <= 4.0f && std::abs(cy - slot[1]) <= 4.0f && w >= 30.0f && w <= 56.0f &&
          h >= 30.0f && h <= 56.0f) {
        g_hudWheelFrame = g_hudFrame, g_hudWheelSeen = true;
      }
    }
  }
  const bool rule = x1 - x0 > 700.0f && y1 - y0 <= 8.0f;
  const bool panel = x0 > 5.0f && x0 < 40.0f && x1 > 1240.0f && x1 < 1275.0f && y0 > 5.0f && y0 < 40.0f;
  if (rule || panel) {
    g_hudOverlayFrame = g_hudFrame, g_hudOverlaySeen = true;
  }
  if (!HudInMatch()) {
    if (g_hudBoxes.size() < 2048) g_hudBoxes.push_back({x0, x1, y0, y1});
    return 640.0f;
  }
  if (HudSlot* slot = FindHudSlot(x0, x1, y0, y1)) {
    slot->seen = g_hudFrame;
    if (g_hudBoxes.size() < 2048) g_hudBoxes.push_back({x0, x1, y0, y1});
    return slot->pivot;
  }
  if (gbmp::aspect::NearPoint(x0, x1, y0, y1)) {
    if (g_hudBoxFrame && std::getenv("GBMP_HUD_BOXES")) {
      REXLOG_INFO("gbmp-hudbox: label x {:.0f}..{:.0f} y {:.0f}..{:.0f}", x0, x1, y0, y1);
    }
    return 640.0f;
  }
  if (g_hudBoxes.size() < 2048) g_hudBoxes.push_back({x0, x1, y0, y1});
  for (const HudBox& box : g_hudLayout) {
    if (SameHudPiece(box, x0, x1, y0, y1)) return box.pivot;
  }
  // (a piece not seen last frame: by its own box until its group is known next frame)
  return HudGroupPivot(x0, x1, y0, y1);
}

struct HudGroupTrack {
  float x0, x1, y0, y1;
  uint32_t stillLeft, stillRight;  // frames its left / right side has not moved
};
std::vector<HudGroupTrack> g_hudGroupTracks;
constexpr uint32_t kHudStill = 4;

// At the frame's end: this frame's pieces grouped into the next frame's layout.
void HudLayoutFrame() {
  // (a piece in the middle fifth - a subtitle's bar, the timer - joins no group: the weapon wheel is not
  // pulled to the centre by a message beside it)
  constexpr float kGap = 24.0f;
  auto middle = [](const HudBox& b) { return (b.x0 + b.x1) * 0.5f > 512.0f && (b.x0 + b.x1) * 0.5f < 768.0f; };
  const size_t n = g_hudBoxes.size();
  std::vector<uint32_t> parent(n);
  for (size_t i = 0; i < n; i++) parent[i] = uint32_t(i);
  auto root = [&](uint32_t i) {
    while (parent[i] != i) i = parent[i] = parent[parent[i]];
    return i;
  };
  for (size_t i = 0; i < n; i++) {
    const HudBox& a = g_hudBoxes[i];
    if (middle(a)) continue;
    for (size_t j = i + 1; j < n; j++) {
      const HudBox& b = g_hudBoxes[j];
      if (middle(b)) continue;
      if (a.x0 <= b.x1 + kGap && b.x0 <= a.x1 + kGap && a.y0 <= b.y1 + kGap && b.y0 <= a.y1 + kGap) {
        parent[root(uint32_t(i))] = root(uint32_t(j));
      }
    }
  }
  std::vector<HudBox> groups(n, HudBox{1e9f, -1e9f, 1e9f, -1e9f});
  for (size_t i = 0; i < n; i++) {
    HudBox& g = groups[root(uint32_t(i))];
    const HudBox& b = g_hudBoxes[i];
    g.x0 = std::min(g.x0, b.x0), g.x1 = std::max(g.x1, b.x1), g.y0 = std::min(g.y0, b.y0), g.y1 = std::max(g.y1, b.y1);
  }
  // A group keeps to an edge only once its side at that edge has stood still for kHudStill frames: a
  // prompt growing in from a fixed right end, the wheel, a row of icons do; a ghost's health over the
  // ghost and other labels that move with something in the world do not.
  std::vector<HudGroupTrack> tracks;
  std::vector<float> groupPivot(n, 640.0f);
  for (size_t i = 0; i < n; i++) {
    if (root(uint32_t(i)) != i) continue;
    const HudBox& g = groups[i];
    // (a group new this frame counts as still: a prompt appearing, the Slam bar, a wave's icon go to their
    // edge at once; one that then moves - a label - is centred from the next frame)
    HudGroupTrack track{g.x0, g.x1, g.y0, g.y1, kHudStill, kHudStill};
    for (const HudGroupTrack& last : g_hudGroupTracks) {
      const float ox = std::min(g.x1, last.x1) - std::max(g.x0, last.x0);
      const float oy = std::min(g.y1, last.y1) - std::max(g.y0, last.y0);
      if (ox > 0.0f && oy > 0.0f) {
        track.stillLeft = std::abs(g.x0 - last.x0) <= 0.5f ? last.stillLeft + 1 : 0;
        track.stillRight = std::abs(g.x1 - last.x1) <= 0.5f ? last.stillRight + 1 : 0;
        break;
      }
    }
    float pivot = HudGroupPivot(g.x0, g.x1, g.y0, g.y1);
    if ((pivot == 0.0f && track.stillLeft < kHudStill) || (pivot == 1280.0f && track.stillRight < kHudStill)) {
      pivot = 640.0f;
    }
    groupPivot[i] = pivot;
    tracks.push_back(track);
  }
  g_hudGroupTracks = std::move(tracks);
  // A piece seen last frame at an edge keeps it until its group's pivot has differed for kHudSettle
  // frames (a group splitting for a moment - a row being built, an icon pulsing - does not move it); a
  // centred one goes to its group's edge at once.
  std::vector<HudBox> layout;
  layout.reserve(n);
  for (size_t i = 0; i < n; i++) {
    const HudBox& g = groups[root(uint32_t(i))];
    HudBox b = g_hudBoxes[i];
    const float pivot = groupPivot[root(uint32_t(i))];
    b.pivot = pivot;
    for (const HudBox& last : g_hudLayout) {
      if (SameHudPiece(last, b.x0, b.x1, b.y0, b.y1)) {
        // (to an edge at once: a prompt growing in at the right must not stay centred while it moves)
        if (pivot != last.pivot && last.pivot != 640.0f) {
          b.candidate = pivot;
          b.held = last.candidate == pivot ? last.held + 1 : 1;
          b.pivot = b.held >= kHudSettle ? pivot : last.pivot;
        }
        break;
      }
    }
    layout.push_back(b);
    if (g_hudBoxFrame && std::getenv("GBMP_HUD_BOXES")) {
      REXLOG_INFO("gbmp-hudbox: piece x {:.0f}..{:.0f} y {:.0f}..{:.0f} group x {:.0f}..{:.0f} y {:.0f}..{:.0f} pivot {:.0f}",
                  b.x0, b.x1, b.y0, b.y1, g.x0, g.x1, g.y0, g.y1, b.pivot);
    }
  }
  if (g_hudBoxFrame && std::getenv("GBMP_HUD_BOXES")) gbmp::aspect::LogPoints();
  // (the edge places of this frame remembered; a slot keeps the edge it got first)
  if (!HudInMatch()) {
    g_hudSlots.clear();
    for (HudBox& b : layout) b.pivot = 640.0f, b.held = 0;
  }
  for (const HudBox& b : layout) {
    if (b.pivot == 640.0f) continue;
    if (HudSlot* slot = FindHudSlot(b.x0, b.x1, b.y0, b.y1)) {
      slot->seen = g_hudFrame;
    } else if (g_hudSlots.size() < 256) {
      g_hudSlots.push_back({(b.x0 + b.x1) * 0.5f, (b.y0 + b.y1) * 0.5f, b.x1 - b.x0, b.y1 - b.y0, b.pivot, g_hudFrame});
    }
  }
  std::erase_if(g_hudSlots, [](const HudSlot& slot) { return g_hudFrame - slot.seen > kHudSlotFrames; });
  g_hudFrame++;
  g_hudLayout = std::move(layout);
  g_hudBoxes.clear();
}
void RunPostEffects(HostTexture& target);


std::atomic<int64_t> g_modeRefreshNs{0};  // the display mode's refresh (SDL), 0 not known
// The swapchain's images: 8 with interpolation, else 3.
uint32_t SwapChainImages() {
  if (!InterpEnabled()) {
    return 3;
  }
  return 8u;
}

// What interpolation keeps on the GPU from frame to frame: the carried
// render targets' copies, the pictures' upload memory, their lists (with the
// GPU, the render thread and the presenter idle: switched off, or the device
// going).
void ReleaseInterpResources() {
  g_carriedCopies.clear();
  g_carriedRetired.clear();
  for (auto& allocator : g_interpUploads) {
    allocator.chunks.clear();
    allocator.Reset();
  }
  for (auto& lists : g_interpLists) {
    for (auto& list : lists) {
      list.reset();
    }
  }
  for (auto& semaphores : g_interpAcquire) {
    for (auto& semaphore : semaphores) {
      semaphore.reset();
    }
  }
  for (auto& fences : g_interpFences) {
    for (auto& fence : fences) {
      fence.fence.reset();
      fence.state = 0;
    }
  }
}

// Frame Interpolation switched in the menu: between frames, with the GPU and
// the build idle; the swapchain made again with its images (8 with it, 3
// without: FIFO's queue of 7 would be the latency of a frame that outruns
// the display).
void SwitchInterp() {
  bool wanted = InterpWanted();
  if (wanted == InterpEnabled()) {
    return;
  }
  WaitInterpBuild();
  WaitForGPU();
  ResetInterp(wanted);
  if (!wanted) {
    ReleaseInterpResources();  // (memory given back: nothing of it is used off)
    // The third slot's last frame, which no frame comes to reclaim while off.
    for (uint32_t slot = FrameSlots(); slot < NUM_FRAMES; slot++) {
      ReclaimSlot(slot);
    }
  }
  UpdateExclusiveMode();  // (with interpolation only: made again below)
  if (g_frame >= FrameSlots()) {
    g_frame = 0;
  }
  g_swapChain->setTextureCount(SwapChainImages());
  // (with it, an acquire lets the presenter thread's presents through)
  g_swapChain->setAcquireInShortWaits(wanted);
  g_swapChainFramebuffers.clear();
  g_swapChainValid = g_swapChain->resize();
  SetInterpPictureCap();
  LogSwapChainSize();
  REXLOG_INFO("video: frame interpolation {} ({} swapchain images)", wanted ? "on" : "off",
              g_swapChain->getTextureCount());
}

void SubmitDraw(DrawRecord& record) {
  BindFramebuffer(record.targets, record.targetCount, record.depth);
  auto* commandList = CommandList();
  commandList->setGraphicsPipelineLayout(g_pipelineLayout.get());
  commandList->setPipeline(record.pipeline);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 0);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 1);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 2);
  commandList->setGraphicsDescriptorSet(g_samplerDescriptorSet.get(), 3);
  NoteInterpDraw(record.interpIndex, record.pushConstants);
  g_drawTag = record.interpIndex;
  commandList->setGraphicsPushConstants(0, record.pushConstants, 0, sizeof(record.pushConstants));
  g_drawTag = -1;
  // Plume gives a pipeline one viewport per color target.
  RenderViewport viewports[4];
  RenderRect scissors[4];
  uint32_t viewportCount = std::max(record.targetCount, 1u);
  std::fill_n(viewports, viewportCount, record.viewport);
  std::fill_n(scissors, viewportCount, record.scissor);
  commandList->setViewports(viewports, viewportCount);
  commandList->setScissors(scissors, viewportCount);
  if (record.blendConstants) {
    commandList->setBlendConstants(record.blendColor);
  }
  if (g_profile.perDraw) {
    if (uint32_t mark = AllocGpuMark(GpuMark::kDraw); mark != UINT32_MAX) {
      g_gpuTiming[g_frame].drawShaders.emplace_back(record.vertexShader, record.pixelShader);
      WriteGpuMark(commandList, g_frame, mark);
    }
  }
  g_drawMemExport = record.memExport;
  if (record.indexed) {
    commandList->setIndexBuffer(&*record.indexView);
    commandList->drawIndexedInstanced(record.drawCount, 1, 0, int32_t(record.startVertex), 0);
  } else {
    commandList->drawInstanced(record.drawCount, 1, record.startVertex, 0);
  }
  if (record.pillarRight > record.pillarLeft) {
    const int32_t width = int32_t(record.targets[0]->width), height = int32_t(record.targets[0]->height);
    const RenderRect sides[2] = {RenderRect(0, 0, record.pillarLeft, height),
                                 RenderRect(record.pillarRight, 0, width, height)};
    commandList->clearColor(0, RenderColor(0.0f, 0.0f, 0.0f, 1.0f), sides, 2);
  }
  g_drawMemExport = false;
  if (g_profile.perDraw) {
    // (what comes before the next draw, clears and copies, isn't the draw's)
    if (uint32_t mark = AllocGpuMark(GpuMark::kDrawEnd); mark != UINT32_MAX) {
      WriteGpuMark(commandList, g_frame, mark);
    }
  }
  // Memory export results feed later draws.
  if (record.memExport) {
    commandList->barriers(GuestMemoryStages(RenderBarrierStage::GRAPHICS),
                          RenderBufferBarrier(g_guestMemory.get(),
                                              RenderBufferAccess::READ | RenderBufferAccess::WRITE));
  }
}

template <typename T>
void SwapIndices(uint8_t* out, const uint8_t* in, uint32_t count) {
  for (uint32_t i = 0; i < count; i++) {
    reinterpret_cast<T*>(out)[i] = rex::byte_swap(reinterpret_cast<const T*>(in)[i]);
  }
}

// An indexed quad list's indices (big-endian, count of them), as a triangle
// list's: two triangles a quad, as the non-indexed quads below. Returns the
// index count drawn (a partial quad at the end is dropped).
template <typename T>
uint32_t SwapQuadIndices(uint8_t* out, const uint8_t* in, uint32_t count) {
  uint32_t quads = count / 4;
  auto* source = reinterpret_cast<const T*>(in);
  auto* dest = reinterpret_cast<T*>(out);
  for (uint32_t q = 0; q < quads; q++) {
    T v[4];
    for (uint32_t i = 0; i < 4; i++) {
      v[i] = rex::byte_swap(source[q * 4 + i]);
    }
    T* o = dest + q * 6;
    o[0] = v[0]; o[1] = v[1]; o[2] = v[2];
    o[3] = v[0]; o[4] = v[2]; o[5] = v[3];
  }
  return quads * 6;
}

// Indices as the host draws them: swapped, and quads made triangles. Returns
// the index count.
uint32_t ConvertIndices(uint8_t* out, const uint8_t* in, uint32_t count, bool wide, bool quads) {
  if (quads) {
    return wide ? SwapQuadIndices<uint32_t>(out, in, count)
                : SwapQuadIndices<uint16_t>(out, in, count);
  }
  if (wide) {
    SwapIndices<uint32_t>(out, in, count);
  } else {
    SwapIndices<uint16_t>(out, in, count);
  }
  return count;
}

// Room for ConvertIndices' output.
uint64_t ConvertedIndexBytes(uint32_t count, bool wide, bool quads) {
  return uint64_t(quads ? count / 4 * 6 : count) * (wide ? 4 : 2);
}

void FlushPendingDraw() {
  if (!g_pendingDraw) {
    return;
  }
  PendingDraw pending = std::move(*g_pendingDraw);
  g_pendingDraw.reset();
  auto& data = pending.data;
  // The header is a quad of inline vertices (position first), made each
  // frame: wider by as much as the picture, from its left edge.
  if (pending.widen != 1.0f && data.stride >= 12) {
    uint32_t count = data.vertexBytes / data.stride;
    float left = std::numeric_limits<float>::max();
    for (uint32_t i = 0; i < count; i++) {
      left = std::min(left, guest::LoadFloat(data.vertexAddress + i * data.stride));
    }
    for (uint32_t i = 0; i < count; i++) {
      uint32_t address = data.vertexAddress + i * data.stride;
      float x = left + (guest::LoadFloat(address) - left) * pending.widen;
      uint32_t bits;
      std::memcpy(&bits, &x, sizeof(bits));
      *reinterpret_cast<uint32_t*>(guest::Virtual(address)) = rex::byte_swap(bits);
    }
  }
  // A movie in the 2D (a scroll's) is placed in the game's 1280x720 space
  // but not by the 2D's hooks (aspect.cpp): squeezed about the centre as the
  // 2D around it is, for the presenter to stretch back. A full-screen one
  // stays as it is.
  float sx = aspect::SqueezeX(), sy = aspect::SqueezeY();
  if (pending.movie && (sx != 1.0f || sy != 1.0f) && data.stride >= 8) {
    uint32_t count = data.vertexBytes / data.stride;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (uint32_t i = 0; i < count; i++) {
      float x = guest::LoadFloat(data.vertexAddress + i * data.stride);
      float y = guest::LoadFloat(data.vertexAddress + i * data.stride + 4);
      x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    }
    // (pixels, not a clip-space quad, which aspect.cpp's movie hook places)
    bool pixels = x1 - x0 > 4.0f && y1 - y0 > 4.0f;
    if (pixels && !(x0 <= 1.0f && x1 >= 1279.0f && y0 <= 1.0f && y1 >= 719.0f)) {
      for (uint32_t i = 0; i < count; i++) {
        uint32_t address = data.vertexAddress + i * data.stride;
        float p[2] = {640.0f + (guest::LoadFloat(address) - 640.0f) * sx,
                      360.0f + (guest::LoadFloat(address + 4) - 360.0f) * sy};
        for (int k = 0; k < 2; k++) {
          uint32_t bits;
          std::memcpy(&bits, &p[k], sizeof(bits));
          *reinterpret_cast<uint32_t*>(guest::Virtual(address + 4 * k)) = rex::byte_swap(bits);
        }
      }
    }
  }
  // gbmp: the 2D after the composite, at a wider aspect. Draw squeezed it about the centre of the game's
  // 1280-pixel width for the presenter's stretch. Here, with its vertices (in pixels):
  //  - a full-screen pass (a blur of the picture, a fade) is not squeezed: it covers the wider picture
  //    (the goggles' frame is, with black beside it);
  //  - otherwise each piece (a run of adjacent quads: a string, an icon) takes its group's pivot
  //    (HudPivot): the weapon wheel and money, the hunters' heads, an icon row at an edge keep to it; the
  //    rest stays squeezed about the centre (the timer, the results' table, labels over ghosts and
  //    players, which the world-to-screen hooks placed). One draw can hold strings from both sides, so the
  //    vertices are moved (the viewport is back to the game's) rather than the draw. With the game's
  //    scissor on, the whole draw is moved instead, to stay inside it.
  if (pending.hud && data.stride >= 8 && pending.record.targetCount && aspect::SqueezeX() != 1.0f) {
    const float sx = aspect::SqueezeX();
    const uint32_t n = data.vertexBytes / data.stride;
    auto vx = [&](uint32_t i) { return guest::LoadFloat(data.vertexAddress + i * data.stride); };
    auto vy = [&](uint32_t i) { return guest::LoadFloat(data.vertexAddress + i * data.stride + 4); };
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (uint32_t i = 0; i < n; i++) {
      x0 = std::min(x0, vx(i)), x1 = std::max(x1, vx(i)), y0 = std::min(y0, vy(i)), y1 = std::max(y1, vy(i));
    }
    static const bool boxes = std::getenv("GBMP_HUD_BOXES") != nullptr;
    if (boxes && g_hudBoxFrame) {
      REXLOG_INFO("gbmp-hudbox: ps {:016X} prim {} n {} scissor {} x {:.0f}..{:.0f} y {:.0f}..{:.0f}", pending.hudPs,
                  pending.hudPrimitive, n, pending.hudScissor, x0, x1, y0, y1);
    }
    const float hostScale = float(pending.record.targets[0]->width) / 1280.0f;
    const float cx = float(pending.record.targets[0]->width) * 0.5f;
    auto unsqueeze = [&] {
      pending.record.viewport.x = cx + (pending.record.viewport.x - cx) / sx;
      pending.record.viewport.width /= sx;
    };
    // (a piece's pivot: the edge its group keeps to, or the centre - HudPivot)
    // (HUD in the 16:9 area, the F8 menu's choice: every piece about the centre; the layout still kept, so a
    // switch back finds it)
    auto pivotOf = [](float px0, float px1, float py0, float py1) {
      const float pivot = HudPivot(px0, px1, py0, py1);
      return g_hudEdges.load(std::memory_order_relaxed) ? pivot : 640.0f;
    };
    const bool pixelsFull = x0 <= 1.0f && x1 >= 1279.0f && y0 <= 1.0f && y1 >= 719.0f;
    const bool clipFull = x0 <= -0.99f && x1 >= 0.99f && x1 <= 1.01f && y0 <= -0.99f && y1 >= 0.99f && y1 <= 1.01f;
    if (!n) {
    } else if (pixelsFull || clipFull) {
      if (pending.hudPs != kGogglesFramePixelShader) {
        unsqueeze();
        if (pending.hudScissor) {
          pending.record.scissor.left = int32_t(std::floor(cx + (float(pending.record.scissor.left) - cx) / sx));
          pending.record.scissor.right = int32_t(std::ceil(cx + (float(pending.record.scissor.right) - cx) / sx));
        }
      }
    } else if (x1 <= 2.0f || pending.hudPs == kGhostHealthPixelShader) {
      // (clip space, a ghost's health ring: stays squeezed about the centre)
    } else if (pending.hudScissor) {
      const float shift = (pivotOf(x0, x1, y0, y1) - 640.0f) * (1.0f - sx) * hostScale;
      pending.record.viewport.x += shift;
      pending.record.scissor.left = int32_t(std::floor(float(pending.record.scissor.left) + shift));
      pending.record.scissor.right = int32_t(std::ceil(float(pending.record.scissor.right) + shift));
    } else {
      unsqueeze();
      pending.record.scissor = RenderRect(0, 0, int32_t(pending.record.targets[0]->width),
                                          int32_t(pending.record.targets[0]->height));
      const uint32_t per = pending.hudPrimitive == 13 ? 4u : 3u;  // quads, else rects / triangles
      const uint32_t group = n % per == 0 ? per : n;
      auto store = [&](uint32_t i, float x) {
        uint32_t bits;
        std::memcpy(&bits, &x, sizeof(bits));
        *reinterpret_cast<uint32_t*>(guest::Virtual(data.vertexAddress + i * data.stride)) = rex::byte_swap(bits);
      };
      // Runs of adjacent pieces (the glyphs of a string): next one on the same line and close by.
      uint32_t runStart = 0;
      float rx0 = 1e9f, rx1 = -1e9f, ry0 = 1e9f, ry1 = -1e9f, lastX0 = -1e9f;
      auto finishRun = [&](uint32_t end) {
        const float pivot = pivotOf(rx0, rx1, ry0, ry1);
        for (uint32_t i = runStart; i < end; i++) store(i, pivot + (vx(i) - pivot) * sx);
      };
      for (uint32_t g = 0; g < n; g += group) {
        float gx0 = 1e9f, gx1 = -1e9f, gy0 = 1e9f, gy1 = -1e9f;
        for (uint32_t i = g; i < g + group; i++) {
          gx0 = std::min(gx0, vx(i)), gx1 = std::max(gx1, vx(i)), gy0 = std::min(gy0, vy(i)), gy1 = std::max(gy1, vy(i));
        }
        // (and on to the right: a string's glyphs go left to right, so a tag drawn after "Score" over it
        // starts a run of its own)
        const bool adjacent = g > runStart && gx0 <= rx1 + 48.0f && gx1 >= rx0 - 48.0f && gx0 >= lastX0 - 2.0f &&
                              std::abs((gy0 + gy1) - (ry0 + ry1)) * 0.5f < std::max(gy1 - gy0, ry1 - ry0);
        if (g > runStart && !adjacent) {
          finishRun(g);
          runStart = g, rx0 = 1e9f, rx1 = -1e9f, ry0 = 1e9f, ry1 = -1e9f;
        }
        lastX0 = gx0;
        rx0 = std::min(rx0, gx0), rx1 = std::max(rx1, gx1), ry0 = std::min(ry0, gy0), ry1 = std::max(ry1, gy1);
      }
      finishRun(n);
    }
  }
  SyncGuestMemory(PhysicalAddress(data.vertexAddress), data.vertexBytes, true);
  if (Tracing()) {
    const uint32_t* v = reinterpret_cast<const uint32_t*>(guest::Virtual(data.vertexAddress));
    // (up to the first 256 bytes)
    std::string words;
    for (uint32_t i = 0; i < std::min(data.vertexBytes, 256u) / 4; i++) {
      words += fmt::format(" {:08x}", rex::byte_swap(v[i]));
    }
    TraceLog("  inline vertices at {:#x} ({} bytes):{}", data.vertexAddress, data.vertexBytes,
             words);
  }
  if (data.indexAddress) {
    uint32_t indexSize = data.wideIndices ? 4 : 2;
    bool quads = data.quadList;
    Upload indices =
        Allocate(std::max<uint64_t>(ConvertedIndexBytes(data.indexCount, data.wideIndices, quads), 4), 16);
    const uint8_t* source = guest::Virtual(data.indexAddress);
    uint32_t drawn = ConvertIndices(indices.data, source, data.indexCount, data.wideIndices, quads);
    pending.record.drawCount = drawn;
    pending.record.indexView = RenderIndexBufferView(
        RenderBufferReference(indices.buffer, indices.offset), drawn * indexSize,
        data.wideIndices ? RenderFormat::R32_UINT : RenderFormat::R16_UINT);
    pending.record.indexed = true;
  }
  SubmitDraw(pending.record);
  if (pending.postTarget) {
    RunPostEffects(*pending.postTarget);
  }
}

// Captures a draw from the device state; records it now, or keeps it for
// FlushPendingDraw when the data comes inline.
// gbmp: shader constants the game writes straight into the command buffer. Our engine's bone palettes
// (rendd3d_setMatrixPalette, sub_826F23A8) go through sub_8290BB48, which writes a SET_CONSTANT packet
// header and returns where its data goes: the engine stores the matrices there, and the device's copy of
// the constants (which this renderer reads) never sees them; skinned characters drew with stale bones
// and vanished. The loads are noted (OnInlineShaderConstants), read at the next draw once the engine has
// filled them, and laid over the device's constants until the game sets those registers again the
// usual way (the device's copy then differs from what it held at the load).
// gbmp: or until a draw's D3D flush sends their 4-register block again from the device's copy (the
// game's SetVertexShaderConstantF marks the block dirty even with the same value: the copy does not
// change, but the console's register does). The ghost capture bar's shader reads c200, which a bone
// palette (VS 40..231) had overwritten: the bar drew with a bone's matrix row (wedge, flicker).
struct InlineConstantLoad {
  uint32_t first, count, address;  // first register (0-255 VS, 256-511 PS), registers, guest address
  std::vector<float> values;       // (draw worker: copied at the next draw's call; then address unused)
};
std::vector<InlineConstantLoad> g_inlineLoads;
struct InlineOverlay {
  bool valid = false;
  float value[4];
  uint32_t deviceWords[4];  // the device's copy of the register when the load was read
};
InlineOverlay g_inlineOverlay[512];

// The loads noted since the last draw laid over their registers.
void TakeInlineLoads(uint32_t device) {
  for (const InlineConstantLoad& load : g_inlineLoads) {
    for (uint32_t i = 0; i < load.count && load.first + i < 512; i++) {
      uint32_t r = load.first + i;
      InlineOverlay& o = g_inlineOverlay[r];
      for (uint32_t c = 0; c < 4; c++) {
        o.value[c] = load.values.empty() ? guest::LoadFloat(load.address + (i * 4 + c) * 4)
                                         : load.values[i * 4 + c];
      }
      uint32_t at = r < 256 ? device + 0x780 + r * 16 : device + 0x1780 + (r - 256) * 16;
      std::memcpy(o.deviceWords, guest::Virtual(at), 16);
      o.valid = true;
    }
  }
  g_inlineLoads.clear();
}

// gbmp: a draw's D3D flush (the masks at device+0 / +8 before the draw call; block b = registers
// 4b..4b+3 is bit 63-b, as sub_82918A00 walks them with cntlzd): those registers hold the device's copy
// again. The loads written to the command buffer before the flush are taken first (it overwrites them).
// GBMP_NR_NODIRTYFLUSH=1 (test switch): ignored, as before.
void RunConstantFlush(uint32_t device, uint64_t vsMask, uint64_t psMask) {
  static const bool off = std::getenv("GBMP_NR_NODIRTYFLUSH") != nullptr;
  if (off || (!vsMask && !psMask)) {
    return;
  }
  std::lock_guard lock(g_mutex);
  TakeInlineLoads(device);
  for (uint32_t r = 0; r < 512; r++) {
    uint64_t mask = r < 256 ? vsMask : psMask;
    if ((mask >> (63 - (r & 255) / 4)) & 1) {
      g_inlineOverlay[r].valid = false;
    }
  }
}

void ApplyInlineConstants(uint32_t device, uint8_t* vsOut, uint8_t* psOut) {
  TakeInlineLoads(device);
  for (uint32_t r = 0; r < 512; r++) {
    InlineOverlay& o = g_inlineOverlay[r];
    if (!o.valid) {
      continue;
    }
    uint32_t at = r < 256 ? device + 0x780 + r * 16 : device + 0x1780 + (r - 256) * 16;
    if (std::memcmp(o.deviceWords, guest::Virtual(at), 16) != 0) {
      o.valid = false;  // set the usual way since
      continue;
    }
    static const bool noInlinePs = std::getenv("GBMP_NR_NOINLINEPS") != nullptr;  // gbmp test switch
    if (r < 256) {
      std::memcpy(vsOut + r * 16, o.value, 16);
    } else if (psOut && r - 256 < 224 && !noInlinePs) {
      std::memcpy(psOut + (r - 256) * 16, o.value, 16);
    }
  }
}

// The device's constants (big-endian, 256 or 224 registers from `first`) with the inline loads laid over,
// for frame interpolation's capture (it reads the guest's form). Valid until the next call for that bank.
const uint32_t* MergeInlineConstants(const uint32_t* source, uint32_t first) {
  thread_local uint32_t merged[2][256 * 4];
  uint32_t bank = first ? 1 : 0;
  uint32_t registers = first ? 224 : 256;
  std::memcpy(merged[bank], source, registers * 16);
  for (uint32_t r = 0; r < registers; r++) {
    const InlineOverlay& o = g_inlineOverlay[first + r];
    if (o.valid) {
      for (uint32_t c = 0; c < 4; c++) {
        uint32_t bits;
        std::memcpy(&bits, &o.value[c], 4);
        merged[bank][r * 4 + c] = rex::byte_swap(bits);
      }
    }
  }
  return merged[bank];
}

void RunInlineShaderConstants(uint32_t first, uint32_t count, uint32_t address) {
  {  // gbmp: each first/count pair once
    static std::unordered_set<uint32_t> seen;
    if (seen.insert(first << 16 | count).second && seen.size() < 64) {
      REXLOG_INFO("video: inline constants {} {}..{}", first < 256 ? "VS" : "PS", first & 255, (first & 255) + count - 1);
    }
  }
  std::lock_guard lock(g_mutex);
  g_inlineLoads.push_back({first, count, address, {}});
}

// gbmp: the draw worker's replay of inline loads, their values copied at the call.
void RunInlineShaderConstantValues(uint32_t first, uint32_t count, std::vector<float> values) {
  std::lock_guard lock(g_mutex);
  g_inlineLoads.push_back({first, count, 0, std::move(values)});
}

// gbmp: draws left out by reason, once a second in the log (stage 1b diagnostics).
uint64_t g_drawSkips[9] = {};
void NoteDrawSkip(int reason, uint64_t example) {
  g_drawSkips[reason]++;
  static std::unordered_set<uint64_t> shown;
  if (reason == 2 || reason == 3) {
    // (no pixel shader object / its cache entry)
  }
  if (example && reason == 1 && shown.insert(example).second && shown.size() < 20) {
    REXLOG_WARN("video: draw skipped: vertex shader {:016X} has no host shader", example);
  }
  static auto last = std::chrono::steady_clock::now();
  auto now = std::chrono::steady_clock::now();
  if (now - last > std::chrono::seconds(2)) {
    last = now;
    static const char* names[9] = {"unknown vs", "vs no host shader", "unknown ps", "ps no host shader",
                                   "no target", "culled", "no pipeline yet", "no vertices", "drawn"};
    std::string line;
    for (int i = 0; i < 9; i++) {
      if (g_drawSkips[i]) line += std::format(" {} {}", names[i], g_drawSkips[i]);
      g_drawSkips[i] = 0;
    }
    REXLOG_INFO("video: draws (2 s):{}", line);
  }
}

// gbmp: screen-space ambient occlusion -------------------------------------------
// A match draws its 3D scene into one color + depth pair (1280x720 in a 1280x736 tiled area, 2x MSAA,
// reversed Z: depth cleared to 0, tested GEQUAL, viewport depth = 1 - ndc) and, once the scene's
// opaque geometry (and its alpha-tested, depth-writing blends) is drawn, resolves the depth (flags 0x14)
// for its later passes. The AO pass goes in right there: before the effects, particles and post
// processing (bloom, the full-screen composite), which then draw over it as on the console.
// The projection comes from the scene's own draws: their c0..c3 is world x view x projection, rows,
// so with a rigid world (uniform scale at most) row 3 is the view direction (w = distance), row 2 is
// k * row 3 + m (z_clip = k * w + m), and rows 0 and 1 are xs (ys) times the view's right (up) axis
// plus cx (cy) times row 3. Trace of Lost Island: all 2,380 scene draws give xs 0.958, ys 1.704
// (16:9), k 1.0001, m -0.25 (near 0.25, far ~2500).
// gbmp.nr_ao / nr_ao_strength (SetAmbientOcclusion), changed in the game with the F8 menu (AoMenu):
// quality 1 low (half resolution, 2 slices x 3 steps), 2 medium (half, 3 x 4), 3 high (full, 4 x 6);
// strength 0-1, the AO raised to that power (0 none, 1 as computed). Two passes: ao_ps (visibility + view z into an R16G16_FLOAT texture), ao_apply_ps (4x4
// depth-aware filter, upscale, the scene's colour multiplied by it).
// Test switches: GBMP_NR_AO_DEBUG=1 distance, =2 normals, =3 the AO alone (in place of the colour);
// GBMP_NR_AO_RADIUS (view units, default 1), GBMP_NR_AO_POWER (default 1.5).
struct AoProjection {
  const HostTexture* depth = nullptr;  // the depth target the projection was drawn with
  uint64_t frame = ~0ull;              // g_frameCount then
  float xs = 0, ys = 0, cx = 0, cy = 0;
  float k = 0, m = 0;
  float zScale = 0, zOffset = 0;  // viewport: depth = zScale * ndc + zOffset
  float vpXScale = 0, vpXOffset = 0, vpYScale = 0, vpYOffset = 0;  // guest pixels = scale * ndc + offset
  uint64_t draws = 0;  // draws that gave it this frame
};
AoProjection g_aoProjection;
std::atomic<bool> g_aoOn{false};      // nr_ao > 0 at start; the F8 menu's check box
std::atomic<int32_t> g_aoQuality{2};  // 1 low, 2 medium, 3 high
std::atomic<float> g_aoStrength{0.3f};  // 0-1
std::atomic<bool> g_aoMenuOpen{false};  // F8 (AoMenu)
std::unique_ptr<HostTexture> g_aoTexture;  // visibility, view z
// By kind (0 debug, 1 AO, 2 apply, 3 AO alone) << 24 | samples << 16 | format.
std::unordered_map<uint32_t, std::unique_ptr<RenderPipeline>> g_aoPipelines;

int AoDebugMode() {
  static const int mode = [] {
    const char* v = std::getenv("GBMP_NR_AO_DEBUG");
    return v ? std::atoi(v) : 0;
  }();
  return mode;
}

float AoTuning(const char* name, float fallback) {
  const char* v = std::getenv(name);
  return v && *v ? float(std::atof(v)) : fallback;
}

// 0 off, else the quality (1 low, 2 medium, 3 high).
int32_t AoLevel() {
  return g_aoOn.load(std::memory_order_relaxed) ? std::clamp(g_aoQuality.load(std::memory_order_relaxed), 1, 3) : 0;
}

bool AoActive() { return AoLevel() > 0 || AoDebugMode() > 0; }

// A draw into a color + depth pair: its projection, if its c0..c3 is one. Read from the guest's
// register block (big-endian), never from the upload: that is write-combined GPU memory, and reading
// it back cost ~40 us a draw (the match at 14 fps instead of 60).
void CaptureAoProjection(uint32_t device, const HostTexture* depth, const uint64_t (&vsMask)[4],
                         const uint32_t* vsSource) {
  if (!depth || (vsMask[0] & 0xF) != 0xF) {
    return;
  }
  float c[4][4];
  for (int r = 0; r < 4; r++) {
    for (int i = 0; i < 4; i++) {
      c[r][i] = std::bit_cast<float>(rex::byte_swap(vsSource[r * 4 + i]));
    }
  }
  auto dot3 = [](const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  float n3 = dot3(c[3], c[3]);
  if (!(n3 > 1e-12f && n3 < 1e12f)) {
    return;
  }
  float k = dot3(c[2], c[3]) / n3;
  float residual = 0;
  for (int i = 0; i < 3; i++) {
    float d = c[2][i] - k * c[3][i];
    residual += d * d;
  }
  if (!(residual < 1e-6f * n3) || !(k > 0.5f && k < 2.0f)) {
    return;  // not a perspective world x view x projection
  }
  auto axis = [&](const float* row, float& scale, float& center) {
    center = dot3(row, c[3]) / n3;
    float sum = 0;
    for (int i = 0; i < 3; i++) {
      float d = row[i] - center * c[3][i];
      sum += d * d;
    }
    scale = std::sqrt(sum / n3);
  };
  AoProjection p;
  axis(c[0], p.xs, p.cx);
  axis(c[1], p.ys, p.cy);
  p.k = k;
  p.m = c[2][3] - k * c[3][3];
  if (!(p.xs > 0.05f && p.xs < 50.0f && p.ys > 0.05f && p.ys < 50.0f) || p.m == 0.0f) {
    return;
  }
  auto regf = [&](uint32_t index) { return std::bit_cast<float>(Register(device, index)); };
  p.vpXScale = regf(0x210F), p.vpXOffset = regf(0x2110);
  p.vpYScale = regf(0x2111), p.vpYOffset = regf(0x2112);
  p.zScale = regf(0x2113), p.zOffset = regf(0x2114);
  if (p.vpXScale == 0.0f || p.vpYScale == 0.0f || p.zScale == 0.0f) {
    return;
  }
  p.depth = depth;
  p.frame = g_frameCount;
  p.draws = g_aoProjection.depth == depth && g_aoProjection.frame == g_frameCount ? g_aoProjection.draws + 1 : 1;
  g_aoProjection = p;
}

// A full-screen triangle with this pipeline into target (viewport width x height).
void DrawAoPass(RenderPipeline* pipeline, HostTexture& target, uint32_t width, uint32_t height,
                uint64_t params, uint32_t depthIndex, uint32_t aoIndex) {
  BindFramebuffer(&target, nullptr);
  auto* commandList = CommandList();
  RenderViewport viewport(0.0f, 0.0f, float(width), float(height));
  RenderRect scissor(0, 0, int32_t(width), int32_t(height));
  struct {
    uint64_t params;
    uint32_t depthIndex, aoIndex, pad0, pad1;
  } constants = {params, depthIndex, aoIndex, 0, 0};
  static_assert(sizeof(constants) == 24);
  commandList->setGraphicsPipelineLayout(g_pipelineLayout.get());
  commandList->setPipeline(pipeline);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 0);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 1);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 2);
  commandList->setGraphicsDescriptorSet(g_samplerDescriptorSet.get(), 3);
  commandList->setGraphicsPushConstants(0, &constants, 0, sizeof(constants));
  commandList->setViewports(&viewport, 1);
  commandList->setScissors(&scissor, 1);
  commandList->drawInstanced(3, 1, 0, 0);
}

RenderPipeline* AoPipeline(uint32_t kind, RenderShader* shader, RenderFormat format, RenderSampleCounts samples) {
  auto& pipeline = g_aoPipelines[kind << 24 | uint32_t(samples) << 16 | uint32_t(format)];
  if (!pipeline && shader) {
    RenderGraphicsPipelineDesc desc;
    desc.pipelineLayout = g_pipelineLayout.get();
    desc.vertexShader = g_fullscreenShader.get();
    desc.pixelShader = shader;
    desc.renderTargetFormat[0] = format;
    desc.renderTargetBlend[0] = RenderBlendDesc::Copy();
    if (kind == 2) {
      // colour x AO, alpha kept
      auto& blend = desc.renderTargetBlend[0];
      blend.blendEnabled = true;
      blend.srcBlend = RenderBlend::ZERO;
      blend.dstBlend = RenderBlend::SRC_COLOR;
      blend.blendOp = RenderBlendOperation::ADD;
      blend.srcBlendAlpha = RenderBlend::ZERO;
      blend.dstBlendAlpha = RenderBlend::ONE;
      blend.blendOpAlpha = RenderBlendOperation::ADD;
      blend.renderTargetWriteMask = uint8_t(RenderColorWriteEnable::RED) |
                                    uint8_t(RenderColorWriteEnable::GREEN) |
                                    uint8_t(RenderColorWriteEnable::BLUE);
    } else if (kind == 5) {
      // gbmp: the effects' mask, max with the characters' already there
      auto& blend = desc.renderTargetBlend[0];
      blend.blendEnabled = true;
      blend.srcBlend = RenderBlend::ONE;
      blend.dstBlend = RenderBlend::ONE;
      blend.blendOp = RenderBlendOperation::MAX;
      blend.srcBlendAlpha = RenderBlend::ONE;
      blend.dstBlendAlpha = RenderBlend::ONE;
      blend.blendOpAlpha = RenderBlendOperation::MAX;
    }
    desc.renderTargetCount = 1;
    desc.multisampling.sampleCount = samples;
    pipeline = g_device->createGraphicsPipeline(desc);
  }
  return pipeline.get();
}

// After the game resolved depthTarget into resolved (R32_FLOAT, same host pixels): the AO passes on
// the color target bound with it.
void RunAmbientOcclusion(uint32_t device, HostTexture& depthTarget, HostTexture& resolved) {
  if (!AoActive() || !g_aoShader || !g_aoApplyShader || !g_aoDebugShader) {
    return;
  }
  const AoProjection& p = g_aoProjection;
  // Only the scene: a full-screen depth drawn this frame with a projection found.
  if (p.depth != &depthTarget || p.frame != g_frameCount ||
      resolved.width < HostCoord(1024u, depthTarget.halfScale) || resolved.format != RenderFormat::R32_FLOAT) {
    return;
  }
  HostTexture* color = GetSurface(guest::Load32(device + guest::device::kRenderTargets), false);
  if (!color || color->halfScale != depthTarget.halfScale) {
    return;
  }
  const int debug = AoDebugMode();
  const int32_t level = AoLevel();
  const bool full = level >= 3;
  static uint64_t logged = 0;
  if (logged++ % 1800 == 0) {
    REXLOG_INFO("video: AO projection xs {:.4f} ys {:.4f} cx {:.4f} cy {:.4f} k {:.6f} m {:.4f} "
                "z {:.2f} {:.2f} vp {:.1f} {:.1f} {:.1f} {:.1f} ({} draws), depth {}x{}, color {}x{} x{}, "
                "setting {} debug {}",
                p.xs, p.ys, p.cx, p.cy, p.k, p.m, p.zScale, p.zOffset, p.vpXScale, p.vpXOffset,
                p.vpYScale, p.vpYOffset, p.draws, resolved.width, resolved.height, color->width,
                color->height, uint32_t(color->samples), level, debug);
  }

  SetDescriptor(resolved);
  if (!resolved.descriptor) {
    return;
  }
  Transition(resolved, RenderTextureLayout::SHADER_READ);

  const uint32_t aoScale = full ? 1 : 2;  // host pixels per AO texel
  const uint32_t aoWidth = (resolved.width + aoScale - 1) / aoScale;
  const uint32_t aoHeight = (resolved.height + aoScale - 1) / aoScale;
  static const float radius = std::max(0.01f, AoTuning("GBMP_NR_AO_RADIUS", 1.0f));
  static const float power = std::max(0.1f, AoTuning("GBMP_NR_AO_POWER", 1.5f));
  const float strength = std::clamp(g_aoStrength.load(std::memory_order_relaxed), 0.0f, 1.0f);
  static constexpr float kSlices[4] = {3, 2, 3, 4}, kSteps[4] = {4, 3, 4, 6};  // by quality (debug: 0)
  // XeGTAO's falloff: full weight up to 38.5% of the radius, none at the radius.
  const float falloffRange = 0.615f * radius;
  const float falloffFrom = radius - falloffRange;
  const float guestPerHost = 2.0f / float(depthTarget.halfScale);
  float params[28] = {p.xs, p.ys, p.cx, p.cy,
                      p.k, p.m, p.zScale, p.zOffset,
                      p.vpXScale, p.vpXOffset, p.vpYScale, p.vpYOffset,
                      guestPerHost, float(debug), float(resolved.width), float(resolved.height),
                      radius, -1.0f / falloffRange, falloffFrom / falloffRange + 1.0f, power,
                      float(aoScale), kSlices[level], kSteps[level], strength,
                      float(aoWidth), float(aoHeight),
                      // radius in host pixels: at most a sixth of the picture's height, at least 2 AO texels
                      float(resolved.height) / 6.0f, 2.0f * float(aoScale)};
  Upload upload = Allocate(sizeof(params), 16);
  std::memcpy(upload.data, params, sizeof(params));

  const uint32_t width = std::min(color->width, resolved.width);
  const uint32_t height = std::min(color->height, resolved.height);
  if (debug == 1 || debug == 2) {
    if (RenderPipeline* pipeline = AoPipeline(0, g_aoDebugShader.get(), color->format, color->samples)) {
      DrawAoPass(pipeline, *color, width, height, upload.address, resolved.descriptor, 0);
    }
    return;
  }

  auto& ao = g_aoTexture;
  if (ao && (ao->width != aoWidth || ao->height != aoHeight)) {
    g_garbage[g_frame].push_back(std::move(ao));
  }
  if (!ao) {
    ao = std::make_unique<HostTexture>();
    ao->width = aoWidth;
    ao->height = aoHeight;
    ao->format = RenderFormat::R16G16_FLOAT;
    ao->texture = g_device->createTexture(RenderTextureDesc::Texture2D(
        aoWidth, aoHeight, 1, ao->format, RenderTextureFlag::RENDER_TARGET));
    if (!ao->texture) {
      ao.reset();
      return;
    }
    REXLOG_INFO("video: AO texture {}x{} ({} resolution)", aoWidth, aoHeight, full ? "full" : "half");
  }
  RenderPipeline* aoPipeline = AoPipeline(1, g_aoShader.get(), ao->format, RenderSampleCount::COUNT_1);
  RenderPipeline* applyPipeline =
      AoPipeline(debug == 3 ? 3 : 2, g_aoApplyShader.get(), color->format, color->samples);
  if (!aoPipeline || !applyPipeline) {
    return;
  }
  DrawAoPass(aoPipeline, *ao, aoWidth, aoHeight, upload.address, resolved.descriptor, 0);
  SetDescriptor(*ao);
  if (!ao->descriptor) {
    return;
  }
  Transition(*ao, RenderTextureLayout::SHADER_READ);
  DrawAoPass(applyPipeline, *color, width, height, upload.address, resolved.descriptor, ao->descriptor);
}

// gbmp: FXAA / SMAA and CAS on the final picture --------------------------------------
// The match's last full-screen pass, the composite (pixel shader 2F82069F5DBC7C5C: the scene, its
// bloom and colour into the 1280x720 final target, once a frame in every match trace), is followed by
// the HUD (about 13 draws) and the resolve to the front buffer. FXAA (anti-aliasing for old /
// integrated GPUs), SMAA 1x (sharper edges, three passes) and CAS (sharpening) run right after the
// composite, so the HUD's text is left as drawn. The final target is copied, then FXAA or SMAA (copy ->
// temp, or the target alone) and CAS (-> target). FXAA, SMAA and MSAA are one at a time. The picture there is HDR (R16G16B16A16_FLOAT, 7e3): nothing may clamp it to 1.
constexpr uint64_t kFinalCompositePixelShader = 0x2F82069F5DBC7C5C;
std::atomic<bool> g_casOn{true};
std::atomic<float> g_casSharpness{0.5f};  // 0-1
std::atomic<bool> g_fxaaOn{false};
std::atomic<int32_t> g_fxaaQuality{2};  // 1 low, 2 medium, 3 high
std::atomic<bool> g_smaaOn{false};
std::atomic<int32_t> g_smaaQuality{2};  // 1 low, 2 medium, 3 high: SMAA's presets MEDIUM, HIGH, ULTRA
std::atomic<int32_t> g_msaaSamples{4};  // 2, 4 or 8 when MSAA is on (the antialiasing cvar; 0 off)
std::unique_ptr<RenderShader> g_casShader, g_fxaaShader;
// SMAA (deps/smaa, MIT): edge detection, blending weights per quality, neighbourhood blending; its
// precomputed area (RG8 160x560) and search (R8 64x16) textures; the edges (RG8) and weights (RGBA8)
// targets at the picture's size.
std::unique_ptr<RenderShader> g_smaaEdgeShader, g_smaaWeightShaders[3], g_smaaBlendShader;
std::unique_ptr<HostTexture> g_smaaArea, g_smaaSearch, g_smaaEdges, g_smaaWeights;
bool g_smaaLookupFailed = false;
std::unique_ptr<HostTexture> g_postTemps[2];
std::unordered_map<uint32_t, std::unique_ptr<RenderPipeline>> g_postPipelines;  // kind << 24 | format

bool NeuralSharpenOn();
float NeuralSharpness();
bool PostActive() {
  return g_casOn.load(std::memory_order_relaxed) || g_fxaaOn.load(std::memory_order_relaxed) ||
         g_smaaOn.load(std::memory_order_relaxed) || NeuralSharpenOn();
}

HostTexture* PostTemp(int index, const HostTexture& like) {
  auto& temp = g_postTemps[index];
  if (temp && (temp->width != like.width || temp->height != like.height || temp->format != like.format)) {
    g_garbage[g_frame].push_back(std::move(temp));
  }
  if (!temp) {
    temp = std::make_unique<HostTexture>();
    temp->width = like.width;
    temp->height = like.height;
    temp->format = like.format;
    temp->halfScale = like.halfScale;
    temp->texture = g_device->createTexture(RenderTextureDesc::Texture2D(
        like.width, like.height, 1, like.format, RenderTextureFlag::RENDER_TARGET));
    if (!temp->texture) {
      temp.reset();
      return nullptr;
    }
  }
  SetDescriptor(*temp);
  return temp->descriptor ? temp.get() : nullptr;
}

// Test switch GBMP_NR_POST_SPLIT=1: FXAA / CAS reach the final picture's left half only (the right half
// as the game drew it), to compare them in one frame.
bool PostSplit() {
  static const bool split = [] {
    const char* v = std::getenv("GBMP_NR_POST_SPLIT");
    return v && *v == '1';
  }();
  return split;
}

// One full-screen pass: source (sampled) into dest (its left half only when split).
void DrawPostPass(uint32_t kind, RenderShader* shader, HostTexture& source, HostTexture& dest, float param,
                  bool split = false) {
  auto& pipeline = g_postPipelines[kind << 24 | uint32_t(dest.format)];
  if (!pipeline && shader) {
    RenderGraphicsPipelineDesc desc;
    desc.pipelineLayout = g_pipelineLayout.get();
    desc.vertexShader = g_fullscreenShader.get();
    desc.pixelShader = shader;
    desc.renderTargetFormat[0] = dest.format;
    desc.renderTargetBlend[0] = RenderBlendDesc::Copy();
    desc.renderTargetCount = 1;
    pipeline = g_device->createGraphicsPipeline(desc);
  }
  if (!pipeline) {
    return;
  }
  Transition(source, RenderTextureLayout::SHADER_READ);
  BindFramebuffer(&dest, nullptr);
  auto* commandList = CommandList();
  RenderViewport viewport{0.0f, 0.0f, float(dest.width), float(dest.height)};
  RenderRect scissor(0, 0, int32_t(split ? dest.width / 2 : dest.width), int32_t(dest.height));
  struct {
    uint32_t texture, sampler;
    float invWidth, invHeight, param;
    uint32_t pad;
  } constants = {source.descriptor, SAMPLER_LINEAR_CLAMP, 1.0f / float(source.width), 1.0f / float(source.height),
                 param, 0};
  static_assert(sizeof(constants) == 24);
  commandList->setGraphicsPipelineLayout(g_pipelineLayout.get());
  commandList->setPipeline(pipeline.get());
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 0);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 1);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 2);
  commandList->setGraphicsDescriptorSet(g_samplerDescriptorSet.get(), 3);
  commandList->setGraphicsPushConstants(0, &constants, 0, sizeof(constants));
  commandList->setViewports(&viewport, 1);
  commandList->setScissors(&scissor, 1);
  commandList->drawInstanced(3, 1, 0, 0);
}

// An SMAA target (edges, weights) at the picture's size in its own format.
HostTexture* SmaaTarget(std::unique_ptr<HostTexture>& temp, const HostTexture& like, RenderFormat format) {
  if (temp && (temp->width != like.width || temp->height != like.height)) {
    g_garbage[g_frame].push_back(std::move(temp));
  }
  if (!temp) {
    temp = std::make_unique<HostTexture>();
    temp->width = like.width;
    temp->height = like.height;
    temp->format = format;
    temp->texture = g_device->createTexture(
        RenderTextureDesc::Texture2D(like.width, like.height, 1, format, RenderTextureFlag::RENDER_TARGET));
    if (!temp->texture) {
      temp.reset();
      return nullptr;
    }
  }
  SetDescriptor(*temp);
  return temp->descriptor ? temp.get() : nullptr;
}

// SMAA's area and search textures, uploaded once (rows padded to 256 bytes for the copy).
HostTexture* SmaaLookup(std::unique_ptr<HostTexture>& texture, const uint8_t* bytes, uint32_t width, uint32_t height,
                        uint32_t texelBytes, RenderFormat format) {
  if (texture) {
    return texture.get();
  }
  auto made = std::make_unique<HostTexture>();
  made->width = width;
  made->height = height;
  made->format = format;
  made->texture = g_device->createTexture(RenderTextureDesc::Texture2D(width, height, 1, format));
  if (!made->texture) {
    return nullptr;
  }
  SetDescriptor(*made);
  if (!made->descriptor) {
    return nullptr;
  }
  const uint32_t rowBytes = width * texelBytes;
  const uint32_t pitch = (rowBytes + 255) & ~255u;
  Upload upload = AllocateCopySource(uint64_t(pitch) * height, 512);
  for (uint32_t y = 0; y < height; y++) {
    std::memcpy(upload.data + uint64_t(y) * pitch, bytes + uint64_t(y) * rowBytes, rowBytes);
  }
  Transition(*made, RenderTextureLayout::COPY_DEST);
  CommandList()->copyTextureRegion(
      RenderTextureCopyLocation::Subresource(made->texture.get()),
      RenderTextureCopyLocation::PlacedFootprint(upload.buffer, format, width, height, 1, pitch / texelBytes,
                                                 upload.offset));
  Transition(*made, RenderTextureLayout::SHADER_READ);
  texture = std::move(made);
  return texture.get();
}

// One SMAA pass into dest (cleared first for the edges: their pass skips pixels without edges).
void DrawSmaaPass(uint32_t kind, RenderShader* shader, HostTexture& dest, HostTexture* t0, HostTexture* t1,
                  HostTexture* t2, float param, bool clear, bool split) {
  auto& pipeline = g_postPipelines[kind << 24 | uint32_t(dest.format)];
  if (!pipeline && shader) {
    RenderGraphicsPipelineDesc desc;
    desc.pipelineLayout = g_pipelineLayout.get();
    desc.vertexShader = g_fullscreenShader.get();
    desc.pixelShader = shader;
    desc.renderTargetFormat[0] = dest.format;
    desc.renderTargetBlend[0] = RenderBlendDesc::Copy();
    desc.renderTargetCount = 1;
    pipeline = g_device->createGraphicsPipeline(desc);
  }
  if (!pipeline) {
    return;
  }
  for (HostTexture* t : {t0, t1, t2}) {
    if (t) Transition(*t, RenderTextureLayout::SHADER_READ);
  }
  BindFramebuffer(&dest, nullptr);
  auto* commandList = CommandList();
  if (clear) {
    commandList->clearColor(0, RenderColor(0.0f, 0.0f, 0.0f, 0.0f));
  }
  RenderViewport viewport{0.0f, 0.0f, float(dest.width), float(dest.height)};
  RenderRect scissor(0, 0, int32_t(split ? dest.width / 2 : dest.width), int32_t(dest.height));
  struct {
    uint32_t tex0, tex1, tex2, sampler;
    float param;
    uint32_t pad;
  } constants = {t0 ? t0->descriptor : 0, t1 ? t1->descriptor : 0, t2 ? t2->descriptor : 0, SAMPLER_LINEAR_CLAMP,
                 param, 0};
  static_assert(sizeof(constants) == 24);
  commandList->setGraphicsPipelineLayout(g_pipelineLayout.get());
  commandList->setPipeline(pipeline.get());
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 0);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 1);
  commandList->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 2);
  commandList->setGraphicsDescriptorSet(g_samplerDescriptorSet.get(), 3);
  commandList->setGraphicsPushConstants(0, &constants, 0, sizeof(constants));
  commandList->setViewports(&viewport, 1);
  commandList->setScissors(&scissor, 1);
  commandList->drawInstanced(3, 1, 0, 0);
}

// SMAA 1x from source into dest; false (dest untouched) when its textures can't be made.
bool RunSmaa(HostTexture& source, HostTexture& dest, bool split) {
  const int32_t quality = std::clamp(g_smaaQuality.load(), 1, 3);
  if (g_smaaLookupFailed || !g_smaaEdgeShader || !g_smaaBlendShader || !g_smaaWeightShaders[quality - 1]) {
    return false;
  }
  HostTexture* area = SmaaLookup(g_smaaArea, areaTexBytes, AREATEX_WIDTH, AREATEX_HEIGHT, 2, RenderFormat::R8G8_UNORM);
  HostTexture* search =
      SmaaLookup(g_smaaSearch, searchTexBytes, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, 1, RenderFormat::R8_UNORM);
  if (!area || !search) {
    g_smaaLookupFailed = true;
    REXLOG_WARN("video: SMAA's lookup textures could not be made: SMAA off");
    return false;
  }
  HostTexture* edges = SmaaTarget(g_smaaEdges, source, RenderFormat::R8G8_UNORM);
  HostTexture* weights = SmaaTarget(g_smaaWeights, source, RenderFormat::R8G8B8A8_UNORM);
  if (!edges || !weights) {
    return false;
  }
  // The presets' thresholds: MEDIUM 0.1, HIGH 0.1, ULTRA 0.05.
  static constexpr float kThreshold[3] = {0.1f, 0.1f, 0.05f};
  DrawSmaaPass(3, g_smaaEdgeShader.get(), *edges, &source, nullptr, nullptr, kThreshold[quality - 1], true, false);
  DrawSmaaPass(3 + uint32_t(quality), g_smaaWeightShaders[quality - 1].get(), *weights, edges, area, search, 0.0f,
               false, false);
  DrawSmaaPass(7, g_smaaBlendShader.get(), dest, &source, weights, nullptr, 0.0f, false, split);
  return true;
}

// After the composite drew into target: FXAA or SMAA, DLSS's sharpening (CAS at the Neural AA slider's
// strength) and / or CAS on it, in place (between passes: two temporaries in turn).
void RunPostEffects(HostTexture& target) {
  const bool fxaa = g_fxaaOn.load(), cas = g_casOn.load(), neural = NeuralSharpenOn();
  const bool smaa = !fxaa && g_smaaOn.load();
  const int32_t passes = int32_t(fxaa || smaa) + int32_t(neural) + int32_t(cas);
  if (!passes || !g_casShader || !g_fxaaShader || target.samples != RenderSampleCount::COUNT_1) {
    return;
  }
  HostTexture* copy = PostTemp(0, target);
  HostTexture* spare = passes > 1 ? PostTemp(1, target) : &target;
  if (!copy || !spare) {
    return;
  }
  int32_t left = passes;
  HostTexture* from = copy;
  auto next = [&]() -> HostTexture* {  // the next pass's output: the target for the last one
    return --left == 0 ? &target : from == copy ? spare : copy;
  };
  Transition(target, RenderTextureLayout::COPY_SOURCE);
  Transition(*copy, RenderTextureLayout::COPY_DEST);
  RenderBox box(0, 0, int32_t(target.width), int32_t(target.height));
  CommandList()->copyTextureRegion(RenderTextureCopyLocation::Subresource(copy->texture.get()),
                                   RenderTextureCopyLocation::Subresource(target.texture.get()), 0, 0, 0, &box);
  if (fxaa || smaa) {
    HostTexture* to = next();
    if (fxaa) {
      DrawPostPass(1, g_fxaaShader.get(), *from, *to, float(std::clamp(g_fxaaQuality.load(), 1, 3)),
                   to == &target && PostSplit());
      from = to;
    } else if (RunSmaa(*from, *to, to == &target && PostSplit())) {  // (if not: the target is as it was)
      from = to;
    }
  }
  if (neural) {
    HostTexture* to = next();
    DrawPostPass(2, g_casShader.get(), *from, *to, NeuralSharpness(),
                 to == &target && PostSplit());
    from = to;
  }
  if (cas) {
    DrawPostPass(2, g_casShader.get(), *from, target, std::clamp(g_casSharpness.load(), 0.0f, 1.0f), PostSplit());
  }
}

// gbmp: AMD FSR 3.1 as the scene's temporal anti-aliasing and upscaler (fsr.cpp, ffx-api) --------------
// The scene (see the AO section) is drawn with a sub-pixel jitter (Halton 2,3, added to the NDC offset of
// every draw into last frame's scene colour / depth pair, so the shadow map and the 2D passes keep still),
// and once its colour is resolved for the post processing (resolve of that colour target, ~0x300) FSR runs
// on the resolved texture before the first pass that draws elsewhere (bloom, composite, HUD come after,
// unjittered). Its inputs: the resolved colour (HDR), the depth the game resolved for its effects (where AO
// runs; reversed Z), motion vectors and a reactive mask from the scene's colour before its effects (copied
// at the depth resolve) against after them. FSR's output is swapped in for the resolved colour.
// Motion vectors: the camera's for every pixel (fsr_motion_ps: this frame's view-projection = the c0..c3 most
// of the scene's draws carry, the static world's; each pixel reprojected with the last frame's), then the
// objects that moved on their own (players, ghosts, debris: a draw whose own c0..c3 = view-projection x its
// world, and whose world changed since the last frame) drawn again into the motion target with
// fsr_object_ps: the same vertex shader and constants, each pixel where the object is what the scene shows
// (its depth the scene's) reprojected through previous(c0..c3) x inverse(current). Bones are not followed:
// a character's root moves, its limbs' own swing is the camera's. GBMP_FSR_OBJECT_MV=0: the camera's only.
// gbmp.nr_fsr / nr_fsr_mode / nr_fsr_sharpness (SetFsr), the F8 menu's rows; FXAA, SMAA and MSAA are off
// with it.
std::atomic<bool> g_fsrOn{false};
std::atomic<float> g_fsrSharpness{0.5f};
// 0 native (anti-aliasing only), 1 Quality (1.5x), 2 Performance (2x), 3 Ultra Performance (3x): the scene
// drawn that much smaller than the render scale, FSR making it up. Scales go in halves and never below 1x
// (the guest's own resolution): the nearest one that fits (FsrSceneScaleFor).
std::atomic<int32_t> g_fsrMode{0};
constexpr int32_t kFsrModes = 4;
constexpr float kFsrRatios[kFsrModes] = {1.0f, 1.5f, 2.0f, 3.0f};
// Reactive mask: soft (fsr::Inputs::reactiveMode 1; the full one made window glass shimmer).
constexpr int32_t kFsrReactiveMode = 1;
HostTexture* g_fsrSwapped = nullptr;  // a resolved scene colour showing FSR's output (FsrSwap)
std::unique_ptr<RenderShader> g_fsrMotionShader, g_fsrObjectShader, g_fsrEffectsShader;
struct FsrScene {
  const HostTexture* color = nullptr;
  const HostTexture* depth = nullptr;
};
FsrScene g_fsrScene;  // the last scene's colour + depth targets: draws into them are jittered
struct FsrMatrix {
  uint32_t words[16];  // c0..c3 as the guest has them (big-endian)
  uint32_t count;
};
std::array<FsrMatrix, 16> g_fsrMatrices;
uint32_t g_fsrMatrixCount = 0;
uint64_t g_fsrMatrixFrame = ~0ull;
double g_fsrPrevious[16] = {};  // last frame's view-projection
uint64_t g_fsrPreviousFrame = ~0ull;
uint32_t g_fsrPreviousSize[2] = {};
HostTexture* g_fsrResolvedDepth = nullptr;  // this frame's (g_fsrDepthFrame)
uint64_t g_fsrDepthFrame = ~0ull;
HostTexture* g_fsrPending = nullptr;  // the resolved scene colour, FSR not yet run on it
uint64_t g_fsrPendingFrame = ~0ull;
// The texture the guest's post passes read when the resolve went through a scratch one (the destination
// kept at a larger scale, RunResolve): FSR's output goes there, not the raw scene stretched.
HostTexture* g_fsrPendingStretch = nullptr;
std::unique_ptr<HostTexture> g_fsrOpaque, g_fsrMotion, g_fsrReactive, g_fsrOutput, g_fsrCharacters;
std::chrono::steady_clock::time_point g_fsrLastRun;

// The scene's draws that wrote depth with a c0..c3 of their own, this frame (FsrNoteObject), to be drawn
// again into the motion target; and the last frame's, by what they draw (shaders, vertex buffer, count:
// several of one kind, the players, told apart by the nearest matrix).
struct FsrObjectDraw {
  DrawRecord record;
  PipelineKey key;
  RenderShader* vertexShader = nullptr;
  uint64_t id = 0;
  float m[16];  // c0..c3, rows
  bool skinned = false;  // bones in its constants (FsrSkinned): a character, in the characters' mask
};
std::vector<FsrObjectDraw> g_fsrObjects;
uint64_t g_fsrObjectsFrame = ~0ull;
std::unordered_multimap<uint64_t, std::array<float, 16>> g_fsrLastObjects;
uint64_t g_fsrLastObjectsFrame = ~0ull;
// Made on a thread of their own the first time a vertex shader needs one (a draw meanwhile keeps the camera's
// motion): made in the frame they stopped the game for half a second (2026-12-10).
struct FsrObjectPipelineSlot {
  std::future<std::unique_ptr<RenderPipeline>> making;
  std::unique_ptr<RenderPipeline> pipeline;
};
std::unordered_map<uint64_t, FsrObjectPipelineSlot> g_fsrObjectPipelines;
constexpr uint64_t kFsrObjectPixelShader = 0x4653524F424A4D56;  // (a pipeline key's: not a guest shader's)
// The characters' mask (GBMP_FSR_CHAR_MASK): where a skinned draw (a player, a ghost with bones) is what
// the scene shows, the value of GBMP_FSR_CHAR_VALUE (default 1), else 0. Their motion follows the root,
// not the bones (a swinging arm gets the body's), so the upscaler is told to trust their history less:
// 0 off, 1 FSR's transparency-and-composition mask (its own reactive mask kept), 2 FSR's reactive mask
// instead of its own; DLSS takes it as its bias-current-colour mask with either. Default 1.
int32_t FsrCharacterMaskMode() {
  static const int32_t mode = [] {
    const char* v = std::getenv("GBMP_FSR_CHAR_MASK");
    return v && v[0] ? std::clamp(std::atoi(v), 0, 2) : 1;
  }();
  return mode;
}
float FsrCharacterMaskValue() {
  static const float value = [] {
    const char* v = std::getenv("GBMP_FSR_CHAR_VALUE");
    return v && v[0] ? std::clamp(float(std::atof(v)), 0.0f, 1.0f) : 1.0f;
  }();
  return value;
}
// The effects' mask (fsr_effects_ps): the translucent effects drawn after the depth resolve (dust in the light,
// smoke, sparks) found by the scene's colour against its copy from before them, and added (max) to the
// characters' mask, so that the upscaler keeps them rather than averaging small moving ones away (DLAA E and
// FSR wiped the falling dust under the Reading Room's dome, 2026-12-11). Specks only (the change less the
// largest one radius pixels around): window glass and light shafts whole made their frames' edges shimmer.
// GBMP_FSR_FX="threshold gain max radius" (tonemapped change; default 0.01 16 0.8 4), GBMP_FSR_FX=0 off.
struct FsrEffectsMask {
  bool on = true;
  float threshold = 0.01f, gain = 16.0f, max = 0.8f, radius = 4.0f;
};
const FsrEffectsMask& FsrEffects() {
  static const FsrEffectsMask mask = [] {
    FsrEffectsMask m;
    const char* v = std::getenv("GBMP_FSR_FX");
    if (v && v[0]) {
      float t = 0, g = 0, x = 0, r = 4;
      const int n = std::sscanf(v, "%f %f %f %f", &t, &g, &x, &r);
      if (n == 1 && t == 0.0f) {
        m.on = false;
      } else if (n >= 3) {
        m.threshold = t, m.gain = g, m.max = x, m.radius = std::clamp(r, 1.0f, 16.0f);
      }
    }
    return m;
  }();
  return mask;
}
// Skinned: bones are vertex shader constants from c40 on (this game doesn't use fetch slot 94 for them);
// a shader reading 32 or more of c40..c255 is taken for one.
bool FsrSkinned(const uint64_t (&vsMask)[4]) {
  uint32_t bones = std::popcount(vsMask[0] >> 40);
  for (int i = 1; i < 4; i++) bones += std::popcount(vsMask[i]);
  return bones >= 32;
}
bool FsrObjectMotionOn() {
  static const bool on = [] {
    const char* v = std::getenv("GBMP_FSR_OBJECT_MV");
    return !(v && v[0] == '0');
  }();
  return on;
}
// GBMP_FSR_MV_VIEW=1: the motion vectors shown instead of the scene (red / green = x / y, x 0.05 a pixel;
// blue: a pixel an object's own motion wrote), to see what FSR is given.
bool FsrMotionView() {
  static const bool on = std::getenv("GBMP_FSR_MV_VIEW") != nullptr;
  return on;
}

bool FsrActive() {
  return g_fsrOn.load(std::memory_order_relaxed) && !InterpEnabled() && REXCVAR_GET(antialiasing) < 2 &&
         gbmp::fsr::Available();
}

// The scene's scale (halves) for this render scale: lower by the FSR mode's ratio, the nearest half, at
// least 1x.
uint32_t FsrSceneScaleFor(uint32_t scale) {
  if (!FsrActive()) {
    return scale;
  }
  const float ratio = kFsrRatios[std::clamp(g_fsrMode.load(std::memory_order_relaxed), 0, kFsrModes - 1)];
  return std::clamp(uint32_t(std::lround(float(scale) / ratio)), 2u, scale);
}

// Test (GBMP_FSR_JITTER_FILE, a file "draw sx sy" read each second): the jitter the draws get x draw, the one
// FSR is told x (sx, sy). To find what shakes a still picture.
float g_fsrJitterDraw = 1.0f, g_fsrJitterSign[2] = {1.0f, 1.0f};
int g_fsrTestReactive = -1, g_fsrTestZeroMotion = 0, g_fsrTestInverted = 1, g_fsrTestSkip = 0, g_fsrTestDebug = 0;  // (4th-6th: reactive mode, motion 0, depth)
void ReadFsrJitterFile() {
  static const char* path = std::getenv("GBMP_FSR_JITTER_FILE");
  static uint64_t lastFrame = 0;
  if (!path || g_frameCount - lastFrame < 60) return;
  lastFrame = g_frameCount;
  if (FILE* f = std::fopen(path, "rb")) {
    float d = 1, x = 1, y = 1;
    int r = -1, z = 0, inv = 1, skip = 0, dbg = 0;
    if (std::fscanf(f, "%f %f %f %d %d %d %d %d", &d, &x, &y, &r, &z, &inv, &skip, &dbg) >= 3 &&
        (d != g_fsrJitterDraw || x != g_fsrJitterSign[0] || y != g_fsrJitterSign[1] || r != g_fsrTestReactive ||
         z != g_fsrTestZeroMotion || inv != g_fsrTestInverted || skip != g_fsrTestSkip || dbg != g_fsrTestDebug)) {
      g_fsrTestDebug = dbg;
      g_fsrTestSkip = skip;
      g_fsrJitterDraw = d, g_fsrJitterSign[0] = x, g_fsrJitterSign[1] = y;
      g_fsrTestReactive = r, g_fsrTestZeroMotion = z, g_fsrTestInverted = inv;
      REXLOG_INFO("video: FSR jitter test: draws x{} FSR told x{} y{}, reactive {}, motion 0 {}, depth inverted {}", d,
                  x, y, r, z, inv);
    }
    std::fclose(f);
  }
}

// The jitter the scene's draws were given, and the frame they had: FSR is told this one.
float g_fsrDrawnJitter[2] = {};
uint64_t g_fsrDrawnFrame = ~0ull;
uint32_t g_fsrDrawnMismatch = 0;  // (test: runs whose frame number moved on since the draws)

// Neural AA's type (graphics option upscaler, the F8 menu's Type row), all at native resolution: 0 NVIDIA
// DLAA (FSR 3.1 where DLSS can't run), 1 FSR 3.1, 2 FSR 4 (the newest FSR the GPU runs: 3.1 without FSR 4).
std::atomic<int32_t> g_upscaler{2};
// The F8 menu's four types: DLAA E, DLAA K (g_upscaler 0 with DLSS preset E / K), FSR 3.1.6, FSR 4.
// The Sharpness slider's value is kept for each (graphics options sharpness_dlaa_e / _dlaa_k / _fsr3 /
// _fsr4, defaults below, marked on the slider): the slider shows and changes the chosen type's;
// g_fsrSharpness is the one in use.
constexpr const char* kNeuralTypeNames[4] = {"dlaa_e", "dlaa_k", "fsr3", "fsr4"};
constexpr float kNeuralSharpnessDefaults[4] = {0.2f, 0.2f, 0.85f, 0.85f};
std::atomic<float> g_typeSharpness[4] = {0.2f, 0.2f, 0.85f, 0.85f};
int32_t NeuralType() {
  const int32_t upscaler = std::clamp(g_upscaler.load(), 0, 2);
  return upscaler == 0 ? (gbmp::dlss::PresetLetter() == 'E' ? 0 : 1) : upscaler + 1;
}
constexpr const char* kUpscalerNames[3] = {"dlss", "fsr3", "fsr4"};
bool UpscalerDlss() { return g_upscaler.load(std::memory_order_relaxed) == 0; }
// What ran last, for the menu's note: -1 nothing yet, 0 FSR (fsr::ProviderName), 1 DLSS.
std::atomic<int32_t> g_upscalerRan{-1};
// DLSS has no sharpening of its own (NGX's was dropped): the Neural AA slider runs CAS after the composite.
float NeuralSharpness() { return std::clamp(g_fsrSharpness.load(std::memory_order_relaxed), 0.0f, 1.0f); }
bool NeuralSharpenOn() {
  return FsrActive() && g_upscalerRan.load(std::memory_order_relaxed) == 1 &&
         g_fsrSharpness.load(std::memory_order_relaxed) > 0.0f;
}

// This frame's jitter in the scene's host pixels (8 phases x the upscale ratio squared).
void FsrJitter(float& x, float& y) {
  gbmp::fsr::Jitter(g_frameCount, g_sceneScale, g_resolutionScale, x, y);
}

// The resolved scene colour and FSR's output trade their textures (dest then shows the output, at the
// render scale, to the passes after it); traded back at the end of the frame (RunSwap), before the
// next resolve into it.
void FsrSwap(HostTexture& a, HostTexture& b) {
  std::swap(a.texture, b.texture);
  std::swap(a.view, b.view);
  std::swap(a.descriptor, b.descriptor);
  std::swap(a.width, b.width);
  std::swap(a.height, b.height);
  std::swap(a.halfScale, b.halfScale);
  std::swap(a.layout, b.layout);
}

void FsrSwapBack() {
  if (HostTexture* dest = std::exchange(g_fsrSwapped, nullptr); dest && g_fsrOutput) {
    FsrSwap(*dest, *g_fsrOutput);
  }
}

// A draw into the scene's depth: its c0..c3, counted (the most drawn one is the view-projection).
void CaptureFsrMatrix(const uint64_t (&vsMask)[4], const uint32_t* vsSource) {
  if ((vsMask[0] & 0xF) != 0xF) {
    return;
  }
  if (g_fsrMatrixFrame != g_frameCount) {
    g_fsrMatrixFrame = g_frameCount;
    g_fsrMatrixCount = 0;
  }
  for (uint32_t i = 0; i < g_fsrMatrixCount; i++) {
    if (std::memcmp(g_fsrMatrices[i].words, vsSource, 64) == 0) {
      g_fsrMatrices[i].count++;
      return;
    }
  }
  if (g_fsrMatrixCount < g_fsrMatrices.size()) {
    auto& m = g_fsrMatrices[g_fsrMatrixCount++];
    std::memcpy(m.words, vsSource, 64);
    m.count = 1;
  } else {
    // full: the least drawn one gives way (the static world comes in long runs)
    auto least = std::min_element(g_fsrMatrices.begin(), g_fsrMatrices.end(),
                                  [](const FsrMatrix& a, const FsrMatrix& b) { return a.count < b.count; });
    if (least->count <= 1) {
      std::memcpy(least->words, vsSource, 64);
      least->count = 1;
    } else {
      least->count--;
    }
  }
}

// A draw into the scene that writes depth, with its own c0..c3: kept to be drawn again for its motion.
void FsrNoteObject(const DrawRecord& record, const PipelineKey& key, RenderShader* vertexShader,
                   const uint32_t* vsSource, uint64_t vertexBuffer, uint32_t count, bool skinned) {
  if (g_fsrObjectsFrame != g_frameCount) {
    g_fsrObjectsFrame = g_frameCount;
    g_fsrObjects.clear();
  }
  if (g_fsrObjects.size() >= 16384) {
    return;
  }
  FsrObjectDraw& o = g_fsrObjects.emplace_back();
  o.record = record;
  o.key = key;
  o.vertexShader = vertexShader;
  o.skinned = skinned;
  const uint64_t id[4] = {key.vertexShader, key.pixelShader, vertexBuffer, uint64_t(count) << 32 | record.startVertex};
  o.id = XXH3_64bits(id, sizeof(id));
  for (int i = 0; i < 16; i++) {
    o.m[i] = std::bit_cast<float>(rex::byte_swap(vsSource[i]));
  }
}

bool Invert4(const double (&m)[16], double (&out)[16]) {
  double a[4][8];
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      a[r][c] = m[r * 4 + c];
      a[r][c + 4] = r == c ? 1.0 : 0.0;
    }
  }
  for (int c = 0; c < 4; c++) {
    int pivot = c;
    for (int r = c + 1; r < 4; r++) {
      if (std::fabs(a[r][c]) > std::fabs(a[pivot][c])) pivot = r;
    }
    if (std::fabs(a[pivot][c]) < 1e-12) {
      return false;
    }
    if (pivot != c) {
      for (int k = 0; k < 8; k++) std::swap(a[c][k], a[pivot][k]);
    }
    const double inv = 1.0 / a[c][c];
    for (int k = 0; k < 8; k++) a[c][k] *= inv;
    for (int r = 0; r < 4; r++) {
      if (r == c) continue;
      const double f = a[r][c];
      for (int k = 0; k < 8; k++) a[r][k] -= f * a[c][k];
    }
  }
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) out[r * 4 + c] = a[r][c + 4];
  }
  return true;
}

void Multiply4(const double (&a)[16], const double (&b)[16], double (&out)[16]) {
  for (int r = 0; r < 4; r++) {
    for (int c = 0; c < 4; c++) {
      double sum = 0;
      for (int k = 0; k < 4; k++) sum += a[r * 4 + k] * b[k * 4 + c];
      out[r * 4 + c] = sum;
    }
  }
}

// One of FSR's textures, (re)made at this size and format; nullptr if it can't be.
HostTexture* FsrTexture(std::unique_ptr<HostTexture>& t, uint32_t width, uint32_t height, RenderFormat format,
                        RenderTextureFlags flags) {
  if (t && (t->width != width || t->height != height || t->format != format)) {
    g_garbage[g_frame].push_back(std::move(t));
  }
  if (!t) {
    t = std::make_unique<HostTexture>();
    t->width = width;
    t->height = height;
    t->format = format;
    t->texture = g_device->createTexture(RenderTextureDesc::Texture2D(width, height, 1, format, flags));
    if (!t->texture) {
      t.reset();
      return nullptr;
    }
  }
  return t.get();
}

// After the game resolved the scene's depth (where AO runs): the scene's targets, and its colour
// before the effects for the reactive mask.
void FsrNoteDepth(uint32_t device, HostTexture& depthTarget, HostTexture& resolved) {
  if (!FsrActive() || resolved.format != RenderFormat::R32_FLOAT ||
      resolved.width < HostCoord(1024u, depthTarget.halfScale)) {
    return;
  }
  HostTexture* color = GetSurface(guest::Load32(device + guest::device::kRenderTargets), false);
  if (!color || color->samples != RenderSampleCount::COUNT_1 || color->halfScale != depthTarget.halfScale) {
    return;
  }
  g_fsrScene = {color, &depthTarget};
  g_fsrResolvedDepth = &resolved;
  g_fsrDepthFrame = g_frameCount;
  if (HostTexture* opaque = FsrTexture(g_fsrOpaque, color->width, color->height, color->format,
                                       RenderTextureFlag::RENDER_TARGET)) {
    Transition(*color, RenderTextureLayout::COPY_SOURCE);
    Transition(*opaque, RenderTextureLayout::COPY_DEST);
    RenderBox box(0, 0, int32_t(color->width), int32_t(color->height));
    CommandList()->copyTextureRegion(RenderTextureCopyLocation::Subresource(opaque->texture.get()),
                                     RenderTextureCopyLocation::Subresource(color->texture.get()), 0, 0, 0, &box);
  }
}

// The pipeline that draws an object's motion: its vertex shader, fsr_object_ps into R16G16_FLOAT (if motion)
// and the characters' mask R8_UNORM as the second target (if mask; with characters, written only by
// skinned draws), no depth target (the scene's depth is compared in the shader), no blending.
RenderPipeline* FsrObjectPipeline(PipelineKey key, RenderShader* vertexShader, bool characters, bool motion,
                                  bool mask) {
  key.pixelShader = kFsrObjectPixelShader;
  key.colorFormats[0] = uint32_t(RenderFormat::R16G16_FLOAT);
  key.colorFormats[1] = uint32_t(characters ? RenderFormat::R8_UNORM : RenderFormat::UNKNOWN);
  key.colorFormats[2] = key.colorFormats[3] = uint32_t(RenderFormat::UNKNOWN);
  key.depthFormat = uint32_t(RenderFormat::UNKNOWN);
  key.samples = uint32_t(RenderSampleCount::COUNT_1);
  key.blendControls[0] = 0x00010001;  // (ONE, ZERO)
  key.blendControls[1] = characters ? 0x00010001 : 0;
  key.blendControls[2] = key.blendControls[3] = 0;
  key.colorMask = (motion ? 0x3 : 0) | (characters && mask ? 0x10 : 0);
  key.alphaTest = 0;
  key.alphaToCoverage = 0;
  key.depthBias = 0;
  key.slopeDepthBias = 0;
  const uint64_t hash = XXH3_64bits(&key, sizeof(key));
  auto [it, added] = g_fsrObjectPipelines.try_emplace(hash);
  FsrObjectPipelineSlot& entry = it->second;
  if (added) {
    if (!vertexShader || !g_fsrObjectShader) {
      return nullptr;
    }
    RenderShader* pixelShader = g_fsrObjectShader.get();
    entry.making = std::async(std::launch::async, [key, vertexShader, pixelShader] {
      auto made = MakePipeline(key, vertexShader, pixelShader);
      if (!made) {
        REXLOG_WARN("video: FSR: no object motion pipeline for vs {:016X}", key.vertexShader);
      }
      return made;
    });
    return nullptr;
  }
  if (entry.making.valid() && entry.making.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    entry.pipeline = entry.making.get();
  }
  return entry.pipeline.get();
}

// The objects that moved on their own since the last frame drawn again into motion (after the camera's).
// current / previous: the view-projections (rows); params: the camera pass's (viewport, depth, sizes).
uint32_t FsrDrawObjects(HostTexture& motion, HostTexture* characters, const double (&current)[16],
                        const double (&previous)[16], const float (&params)[28], bool reset, uint32_t& masked) {
  masked = 0;
  std::unordered_multimap<uint64_t, std::array<float, 16>> last;
  const bool objects = g_fsrObjectsFrame == g_frameCount;
  if (objects) {
    for (const FsrObjectDraw& o : g_fsrObjects) {
      std::array<float, 16> m;
      std::memcpy(m.data(), o.m, sizeof(o.m));
      last.emplace(o.id, m);
    }
  }
  double inverseCurrent[16], inversePrevious[16];
  const bool usable = objects && !reset && FsrObjectMotionOn() && g_fsrLastObjectsFrame + 1 == g_frameCount &&
                      Invert4(current, inverseCurrent) && Invert4(previous, inversePrevious);
  std::swap(last, g_fsrLastObjects);  // (last: the previous frame's now)
  g_fsrLastObjectsFrame = g_frameCount;
  if (!objects) {
    return 0;
  }
  float topWords[16];
  for (int i = 0; i < 16; i++) topWords[i] = float(current[i]);
  uint32_t drawn = 0;
  const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (FsrObjectDraw& o : g_fsrObjects) {
    const bool mask = characters && o.skinned;
    // Its motion: the static world's is the camera's; new this frame, nothing to go by.
    float reprojectionWords[16];
    const bool moved = usable && std::memcmp(o.m, topWords, sizeof(topWords)) != 0 && [&] {
      auto [from, to] = last.equal_range(o.id);
      if (from == to) {
        return false;
      }
      // The nearest of last frame's draws of this kind.
      const std::array<float, 16>* best = nullptr;
      double bestDistance = 0;
      for (auto it = from; it != to; ++it) {
        double d = 0;
        for (int i = 0; i < 16; i++) d += std::fabs(double(it->second[i]) - double(o.m[i]));
        if (!best || d < bestDistance) best = &it->second, bestDistance = d;
      }
      double mc[16], mp[16];
      for (int i = 0; i < 16; i++) mc[i] = o.m[i], mp[i] = (*best)[i];
      // Its world now and then (inverse(view-projection) x c0..c3): moved only if that changed.
      double worldNow[16], worldThen[16];
      Multiply4(inverseCurrent, mc, worldNow);
      Multiply4(inversePrevious, mp, worldThen);
      double change = 0, size = 0;
      for (int i = 0; i < 16; i++) {
        change = std::max(change, std::fabs(worldNow[i] - worldThen[i]));
        size = std::max(size, std::fabs(worldNow[i]));
      }
      if (change <= 1e-4 * std::max(size, 1.0)) {
        return false;
      }
      double inverseObject[16], reprojection[16];
      if (!Invert4(mc, inverseObject)) {
        return false;
      }
      Multiply4(mp, inverseObject, reprojection);
      for (int i = 0; i < 16; i++) reprojectionWords[i] = float(reprojection[i]);
      return true;
    }();
    if (!moved && !mask) {
      continue;
    }
    RenderPipeline* pipeline = FsrObjectPipeline(o.key, o.vertexShader, characters != nullptr, moved, mask);
    if (!pipeline) {
      continue;
    }
    float objectParams[28];
    std::memcpy(objectParams, params, sizeof(objectParams));
    std::memcpy(objectParams, moved ? reprojectionWords : identity, sizeof(identity));
    objectParams[27] = FsrCharacterMaskValue();
    Upload upload = Allocate(sizeof(objectParams), 16);
    std::memcpy(upload.data, objectParams, sizeof(objectParams));
    DrawRecord r = o.record;
    r.pipeline = pipeline;
    r.targets[0] = &motion;
    r.targets[1] = characters;
    r.targets[2] = r.targets[3] = nullptr;
    r.targetCount = characters ? 2 : 1;
    r.depth = nullptr;
    r.blendConstants = false;
    r.pillarLeft = r.pillarRight = 0;
    r.memExport = false;
    r.interpIndex = -1;
    r.scissor = RenderRect(std::clamp(r.scissor.left, 0, int32_t(motion.width)),
                           std::clamp(r.scissor.top, 0, int32_t(motion.height)),
                           std::clamp(r.scissor.right, 0, int32_t(motion.width)),
                           std::clamp(r.scissor.bottom, 0, int32_t(motion.height)));
    r.pushConstants[1] = upload.address;
    SubmitDraw(r);
    drawn += moved;
    masked += mask;
  }
  return drawn;
}

// FSR on the resolved scene colour (g_fsrPending), in place.
void RunFsr() {
  FsrSwapBack();  // (one left from a frame without a Swap)
  HostTexture* dest = std::exchange(g_fsrPending, nullptr);
  HostTexture* stretchTo = std::exchange(g_fsrPendingStretch, nullptr);
  // (no FSR after all: the scene stretched there as the resolve would have done)
  struct StretchAnyway {
    HostTexture* from;
    HostTexture* to;
    ~StretchAnyway() {
      if (from && to) {
        Transition(*from, RenderTextureLayout::SHADER_READ);
        StretchCopy(*from, *to, RenderRect(0, 0, int32_t(from->width), int32_t(from->height)),
                    RenderRect(0, 0, int32_t(to->width), int32_t(to->height)));
        Transition(*to, RenderTextureLayout::SHADER_READ);
      }
    }
  } stretchAnyway{dest, stretchTo};
  if (!dest || g_fsrPendingFrame != g_frameCount || !FsrActive() || g_fsrDepthFrame != g_frameCount ||
      !g_fsrResolvedDepth || !g_fsrMotionShader || g_fsrMatrixFrame != g_frameCount || !g_fsrMatrixCount) {
    return;
  }
  const AoProjection& p = g_aoProjection;
  if (p.depth != g_fsrScene.depth || p.frame != g_frameCount) {
    return;
  }
  HostTexture& depth = *g_fsrResolvedDepth;
  const uint32_t width = dest->width, height = dest->height;
  if (depth.width < width || depth.height < height) {
    return;
  }
  // This frame's view-projection: the c0..c3 drawn most.
  const FsrMatrix* top = &g_fsrMatrices[0];
  for (uint32_t i = 1; i < g_fsrMatrixCount; i++) {
    if (g_fsrMatrices[i].count > top->count) top = &g_fsrMatrices[i];
  }
  double current[16];
  for (int i = 0; i < 16; i++) {
    current[i] = std::bit_cast<float>(rex::byte_swap(top->words[i]));
  }
  double inverse[16];
  bool reset = g_fsrPreviousFrame + 1 != g_frameCount || g_fsrPreviousSize[0] != width ||
               g_fsrPreviousSize[1] != height || !Invert4(current, inverse);
  float reprojection[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  double previous[16];
  std::memcpy(previous, g_fsrPrevious, sizeof(previous));
  if (!reset) {
    double product[16];
    Multiply4(previous, inverse, product);
    for (int i = 0; i < 16; i++) reprojection[i] = float(product[i]);
  }
  std::memcpy(g_fsrPrevious, current, sizeof(current));
  {  // test: how often the history is thrown away, and why
    static uint32_t calls = 0, resets = 0, gaps = 0, sizes = 0, same = 0;
    calls++, resets += reset, gaps += g_fsrPreviousFrame + 1 != g_frameCount,
        same += g_fsrPreviousFrame == g_frameCount,
        sizes += g_fsrPreviousSize[0] != width || g_fsrPreviousSize[1] != height;
    if (calls == 120) {
      REXLOG_INFO("video: FSR test: of 120 runs {} reset ({} frame gaps, {} twice in a frame, {} size changes), "
                  "{} with the draws a frame number behind",
                  resets, gaps, same, sizes, g_fsrDrawnMismatch);
      g_fsrDrawnMismatch = 0;
      calls = resets = gaps = sizes = same = 0;
    }
  }
  g_fsrPreviousFrame = g_frameCount;
  g_fsrPreviousSize[0] = width, g_fsrPreviousSize[1] = height;

  HostTexture* motion = FsrTexture(g_fsrMotion, width, height, RenderFormat::R16G16_FLOAT,
                                   RenderTextureFlag::RENDER_TARGET);
  HostTexture* reactive = FsrTexture(g_fsrReactive, width, height, RenderFormat::R8_UNORM,
                                     RenderTextureFlag::STORAGE);
  // Output at the render scale (the guest size back from the scene's host one, then up).
  const uint32_t guestWidth = (width * 2 + dest->halfScale - 1) / dest->halfScale;
  const uint32_t guestHeight = (height * 2 + dest->halfScale - 1) / dest->halfScale;
  const uint32_t outputScale = std::max(dest->halfScale, g_resolutionScale);
  const uint32_t outputWidth = HostCoord(guestWidth, outputScale);
  const uint32_t outputHeight = HostCoord(guestHeight, outputScale);
  HostTexture* output =
      FsrTexture(g_fsrOutput, outputWidth, outputHeight, dest->format,
                 RenderTextureFlag::STORAGE | RenderTextureFlag::RENDER_TARGET);
  if (output) {
    output->halfScale = outputScale;
    SetDescriptor(*output);
  }
  RenderPipeline* pipeline = AoPipeline(4, g_fsrMotionShader.get(), RenderFormat::R16G16_FLOAT,
                                        RenderSampleCount::COUNT_1);
  SetDescriptor(depth);
  if (!motion || !reactive || !output || !output->descriptor || !pipeline || !depth.descriptor) {
    return;
  }
  const float guestPerHost = 2.0f / float(g_fsrScene.depth->halfScale);
  float params[28] = {};
  std::memcpy(params, reprojection, sizeof(reprojection));
  params[16] = p.vpXScale, params[17] = p.vpXOffset, params[18] = p.vpYScale, params[19] = p.vpYOffset;
  params[20] = p.zScale, params[21] = p.zOffset, params[22] = guestPerHost;
  params[23] = std::bit_cast<float>(depth.descriptor);
  params[24] = float(depth.width), params[25] = float(depth.height);
  params[26] = FsrMotionView() || g_fsrTestZeroMotion ? 1.0f : 0.0f;
  Upload upload = Allocate(sizeof(params), 16);
  std::memcpy(upload.data, params, sizeof(params));
  Transition(depth, RenderTextureLayout::SHADER_READ);
  DrawAoPass(pipeline, *motion, width, height, upload.address, depth.descriptor, 0);
  // The characters' mask, cleared, filled with the objects' motion (FsrDrawObjects).
  HostTexture* characters =
      (FsrCharacterMaskMode() && FsrObjectMotionOn()) || (FsrEffects().on && g_fsrEffectsShader)
          ? FsrTexture(g_fsrCharacters, width, height, RenderFormat::R8_UNORM, RenderTextureFlag::RENDER_TARGET)
          : nullptr;
  if (characters) {
    BindFramebuffer(characters, nullptr);
    CommandList()->clearColor(0, RenderColor(0.0f, 0.0f, 0.0f, 0.0f));
  }
  uint32_t masked = 0;
  const uint32_t objects =
      g_fsrTestZeroMotion ? 0 : FsrDrawObjects(*motion, characters, current, previous, params, reset, masked);
  if (characters) {
    Transition(*characters, RenderTextureLayout::SHADER_READ);
  }

  Transition(*motion, RenderTextureLayout::SHADER_READ);
  Transition(*dest, RenderTextureLayout::SHADER_READ);
  const bool opaque = g_fsrOpaque && g_fsrOpaque->format == dest->format && g_fsrOpaque->width >= width &&
                      g_fsrOpaque->height >= height;
  if (opaque) {
    Transition(*g_fsrOpaque, RenderTextureLayout::SHADER_READ);
  }
  // The effects' mask into the characters' (FsrEffects).
  if (characters && opaque && FsrEffects().on) {
    SetDescriptor(*dest);
    SetDescriptor(*g_fsrOpaque);
    RenderPipeline* effects = AoPipeline(5, g_fsrEffectsShader.get(), RenderFormat::R8_UNORM,
                                         RenderSampleCount::COUNT_1);
    if (effects && dest->descriptor && g_fsrOpaque->descriptor) {
      const FsrEffectsMask& fx = FsrEffects();
      const float values[8] = {fx.threshold, fx.gain, fx.max, fx.radius, float(width), float(height), 0, 0};
      Upload fxUpload = Allocate(sizeof(values), 16);
      std::memcpy(fxUpload.data, values, sizeof(values));
      DrawAoPass(effects, *characters, width, height, fxUpload.address, dest->descriptor,
                 g_fsrOpaque->descriptor);
      Transition(*characters, RenderTextureLayout::SHADER_READ);
    }
  }
  Transition(*reactive, RenderTextureLayout::GENERAL);
  Transition(*output, RenderTextureLayout::GENERAL);

  gbmp::fsr::Inputs in;
  in.color = dest->texture.get();
  in.opaque = opaque ? g_fsrOpaque->texture.get() : nullptr;
  in.depth = depth.texture.get();
  in.motion = motion->texture.get();
  in.reactive = reactive->texture.get();
  in.reactiveMode = g_fsrTestReactive >= 0 ? g_fsrTestReactive : kFsrReactiveMode;
  in.characters = characters ? characters->texture.get() : nullptr;
  in.charactersReactive = FsrCharacterMaskMode() == 2;
  in.depthInverted = g_fsrTestInverted != 0;
  in.debugView = g_fsrTestDebug == 1;
  in.debugRed = g_fsrTestDebug == 2;
  in.output = output->texture.get();
  in.renderWidth = width;
  in.renderHeight = height;
  in.outputWidth = outputWidth;
  in.outputHeight = outputHeight;
  // (as the draws had it: the frame number may have moved on since the scene was drawn)
  g_fsrDrawnMismatch += g_fsrDrawnFrame != g_frameCount;
  in.jitterX = g_fsrDrawnJitter[0] * g_fsrJitterSign[0];
  in.jitterY = g_fsrDrawnJitter[1] * g_fsrJitterSign[1];
  ReadFsrJitterFile();
  const auto now = std::chrono::steady_clock::now();
  in.frameMs = std::clamp(std::chrono::duration<float, std::milli>(now - g_fsrLastRun).count(), 1.0f, 100.0f);
  g_fsrLastRun = now;
  in.reset = reset;
  in.sharpness = std::clamp(g_fsrSharpness.load(std::memory_order_relaxed), 0.0f, 1.0f);
  // z_clip = k * w + m: near where it is 0, far where z / w reaches 1
  in.cameraNear = p.k != 0.0f ? std::max(-p.m / p.k, 0.01f) : 0.25f;
  in.cameraFar = p.k > 1.0f ? std::max(p.m / (1.0f - p.k), in.cameraNear * 2.0f) : 1.0e6f;
  in.fovY = 2.0f * std::atan(1.0f / std::max(p.ys, 0.01f));
  CommandList();  // (the frame's list begun)
  g_boundFramebuffer = nullptr;  // (FSR ends the render pass)
  static uint64_t logged = 0;
  if (logged++ % 600 == 0) {
    REXLOG_INFO("video: FSR {}x{} -> {}x{} (mode {}) jitter {:.3f} {:.3f}, near {:.3f} far {:.1f} fov {:.3f}, "
                "view-projection from {} of {} kinds, {} of {} object draws moved, {} in the characters' mask{}{}",
                width, height, outputWidth, outputHeight, g_fsrMode.load(), in.jitterX, in.jitterY, in.cameraNear,
                in.cameraFar, in.fovY, top->count, g_fsrMatrixCount, objects,
                g_fsrObjectsFrame == g_frameCount ? g_fsrObjects.size() : 0, masked, reset ? ", reset" : "",
                opaque ? ", reactive" : "");
  }
  // GBMP_FSR_MASK_VIEW=1: the characters' mask shown instead of the scene (red), to see what it covers.
  static const bool maskView = std::getenv("GBMP_FSR_MASK_VIEW") != nullptr;
  if (FsrMotionView() || (maskView && characters)) {
    // (the motion target / the mask over the resolved colour, no FSR: StretchCopy as for a resolve)
    HostTexture& shown = maskView && characters ? *characters : *motion;
    Transition(shown, RenderTextureLayout::SHADER_READ);
    SetDescriptor(shown);
    if (shown.descriptor) {
      StretchCopy(shown, *dest, RenderRect(0, 0, int32_t(width), int32_t(height)),
                  RenderRect(0, 0, int32_t(width), int32_t(height)));
    }
    return;
  }
  if (!g_fsrTestSkip) {
    in.fsr4 = g_upscaler.load(std::memory_order_relaxed) == 2;
    OnRenderThread([in](RenderCommandList* list) {
      const bool dlss = UpscalerDlss() && gbmp::dlss::Dispatch(g_device.get(), list, in);
      g_upscalerRan.store(dlss ? 1 : 0, std::memory_order_relaxed);
      if (gbmp::dlss::TakeTestShot()) g_screenshotRequest = true;
      if (!dlss) {
        gbmp::fsr::Dispatch(g_device.get(), list, in);
      }
    });
  }
  stretchAnyway.to = nullptr;
  if (stretchTo && stretchTo->width == output->width && stretchTo->height == output->height) {
    FsrSwap(*stretchTo, *output);
    g_fsrSwapped = stretchTo;
  } else if (stretchTo) {
    Transition(*output, RenderTextureLayout::SHADER_READ);
    StretchCopy(*output, *stretchTo, RenderRect(0, 0, int32_t(output->width), int32_t(output->height)),
                RenderRect(0, 0, int32_t(stretchTo->width), int32_t(stretchTo->height)));
    Transition(*stretchTo, RenderTextureLayout::SHADER_READ);
  } else {
    FsrSwap(*dest, *output);
    g_fsrSwapped = dest;
  }
}

// Before a draw, clear or resolve that works on other targets than the scene's: FSR, if waiting.
void FsrBefore(const HostTexture* target, const HostTexture* depth) {
  if (g_fsrPending && target != g_fsrScene.color && !(!target && depth == g_fsrScene.depth)) {
    RunFsr();
  }
}

// gbmp: the draw worker's recording compares only the constant registers the current shaders read
// (BeginRecord). Draw publishes, per guest shader object, the 4-register groups its float constant
// mask touches, with the address of its microcode (an object reused for another shader has other
// microcode: the recording then compares every register, as before it was published again).
struct ConstantGroups {
  uint32_t code;    // the object's microcode address when published
  uint64_t groups;  // bit g: registers 4g..4g+3 are read
};
std::mutex g_constantGroupsMutex;
std::unordered_map<uint32_t, ConstantGroups> g_constantGroups;  // (under its mutex) by shader object

uint32_t ShaderCodeAddress(uint32_t object, bool pixel) {
  return guest::Load32(object + (pixel ? 24 : 32));
}

uint64_t ConstantGroupsOf(const uint64_t (&mask)[4]) {
  uint64_t groups = 0;
  for (uint32_t g = 0; g < 64; g++) {
    if ((mask[g / 16] >> ((g % 16) * 4)) & 0xF) {
      groups |= 1ull << g;
    }
  }
  return groups;
}

bool DrawWorkerEnabled();

void PublishConstantGroups(uint32_t object, bool pixel, const GuestShader* shader) {
  if (!object || !shader || !shader->entry || !DrawWorkerEnabled()) {
    return;
  }
  uint32_t code = ShaderCodeAddress(object, pixel);
  static std::unordered_map<uint32_t, uint32_t> published;  // (the drawing thread's) object -> code
  auto it = published.find(object);
  if (it != published.end() && it->second == code) {
    return;
  }
  published[object] = code;
  std::lock_guard lock(g_constantGroupsMutex);
  g_constantGroups[object] = {code, ConstantGroupsOf(shader->entry->floatConstantMask)};
}

void Draw(uint32_t device, uint32_t primitive, uint32_t startVertex, uint32_t count,
          bool indexed, uint32_t startIndex, const InlineData* inlineData = nullptr) {
  StageTimer timer(Stage::kDraw);
  BeginFrame();
  auto findShader = [](uint32_t object) -> GuestShader* {
    auto it = g_guestShaders.find(object);
    return it != g_guestShaders.end() ? it->second.get() : nullptr;
  };
  GuestShader* vs = findShader(guest::Load32(device + guest::device::kVertexShader));
  GuestShader* ps = findShader(guest::Load32(device + guest::device::kPixelShader));
  if (!vs) {  // gbmp
    vs = IdentifyShaderObject(guest::Load32(device + guest::device::kVertexShader), false);
  }
  if (!ps) {
    ps = IdentifyShaderObject(guest::Load32(device + guest::device::kPixelShader), true);
  }
  RenderShader* vertexShader = vs ? GetHostShader(*vs) : nullptr;
  RenderShader* pixelShader = ps ? GetHostShader(*ps) : nullptr;
  PublishConstantGroups(guest::Load32(device + guest::device::kVertexShader), false, vs);  // gbmp
  PublishConstantGroups(guest::Load32(device + guest::device::kPixelShader), true, ps);
  // No pixel shader: a depth-only draw (Z prepass, shadow casters).
  bool depthOnly = guest::Load32(device + guest::device::kPixelShader) == 0;
  if (!vertexShader || (!pixelShader && !depthOnly) || count == 0) {
    // gbmp: why draws are left out (logged once a second, DrawSkipReport)
    NoteDrawSkip(!vs ? 0 : !vertexShader ? 1 : count == 0 ? 7 : !ps ? 2 : 3,
                 vs && vs->entry ? vs->entry->hash : 0);
    return;
  }

  // Bound color targets from 0 up, while they match target 0's shape (one
  // framebuffer).
  HostTexture* targets[4] = {};
  uint32_t targetCount = 0;
  for (uint32_t i = 0; i < 4; i++) {
    HostTexture* surface =
        GetSurface(guest::Load32(device + guest::device::kRenderTargets + i * 4), false);
    if (!surface || (i > 0 && (surface->width != targets[0]->width ||
                               surface->height != targets[0]->height ||
                               surface->samples != targets[0]->samples))) {
      break;
    }
    targets[targetCount++] = surface;
  }
  HostTexture* target = targets[0];
  HostTexture* depth = GetSurface(guest::Load32(device + guest::device::kDepthStencil), true);
  if (!target && !depth) {
    NoteDrawSkip(4, 0);
    return;
  }
  // A framebuffer's attachments may differ in size (the area is the
  // smallest); samples must match.
  // (or scales: a tiny target is drawn at 1x, see GetSurface)
  if (target && depth && (depth->width < target->width || depth->height < target->height ||
                          target->samples != depth->samples || target->halfScale != depth->halfScale)) {
    depth = nullptr;
  }
  FsrBefore(target, depth);  // gbmp: FSR on the resolved scene before the first pass elsewhere
  const bool fsrScene = (target && target == g_fsrScene.color) || (depth && depth == g_fsrScene.depth);

  // Shaders that write memory (bit 5 of the entry's mask, set by
  // XenosRecomp) must run even when nothing is rasterized.
  bool memExport = (vs->entry->specConstantsMask & 0x20) != 0;
  reg::PA_SU_SC_MODE_CNTL mode;
  mode.value = Register(device, 0x2205);
  bool rectList = xenos::PrimitiveType(primitive) == xenos::PrimitiveType::kRectangleList;
  if (rectList) {
    mode.cull_front = 0;  // Xenia never culls rectangle lists
    mode.cull_back = 0;
  }
  if (mode.cull_front && mode.cull_back) {
    if (!memExport) {
      NoteDrawSkip(5, 0);
      return;
    }
    mode.cull_front = 0;
    mode.cull_back = 0;
  }

  // Shared constants.
  SharedConstants shared = {};
  for (auto& indices : shared.textureIndices) {
    for (auto& index : indices) {
      index = DESCRIPTOR_NULL_2D;
    }
  }
  shared.textureIndices[1][0] = DESCRIPTOR_NULL_3D;
  for (uint32_t i = 0; i < 32; i++) {
    shared.textureIndices[1][i] = DESCRIPTOR_NULL_3D;
    shared.textureIndices[2][i] = DESCRIPTOR_NULL_CUBE;
    shared.samplerIndices[i] = SAMPLER_LINEAR_CLAMP;
  }
  for (uint32_t i = 0; i < 8; i++) {
    shared.booleans[i] = guest::Load32(device + 0x2780 + i * 4);
  }
  // Textures: the fetch constants (24 bytes each) of the slots the shaders sample.
  bool widenHeader = false;  // the Options header, ours: a wider picture
  bool movieQuad = false;    // samples a movie's frame (movie.h)
  uint32_t textureSlots = vs->entry->textureSlotMask | (ps ? ps->entry->textureSlotMask : 0);
  uint32_t indexBase = 0, indexWidth = 0, indexHeight = 0;  // slot 0's, an 8-bit picture
  // (NG2_TEST_TOGGLE_LOG: each sampled texture's descriptor and memory, below)
  uint32_t hudTexture = 0, hudTextureSize = 0;  // gbmp: the first sampled texture (GBMP_HUD_LOG)
  std::vector<uint32_t> textureRecords;
  for (uint32_t slot = 0; slot < 32; slot++) {
    if (!(textureSlots & (1u << slot))) {
      continue;
    }
    if ((guest::Load32(device + 0x480 + slot * 24) & 3) !=
        uint32_t(xenos::FetchConstantType::kTexture)) {
      continue;
    }
    xenos::xe_gpu_texture_fetch_t fetch;
    uint32_t* dwords = &fetch.dword_0;
    for (uint32_t i = 0; i < 6; i++) {
      dwords[i] = guest::Load32(device + 0x480 + slot * 24 + i * 4);
    }
    uint32_t descriptor = GetTexture(fetch);
    if (slot == 0 && fetch.format == xenos::TextureFormat::k_8) {
      indexBase = uint32_t(fetch.base_address) << 12;
      indexWidth = fetch.size_2d.width + 1, indexHeight = fetch.size_2d.height + 1;
    }
    if (!hudTexture) {
      hudTexture = uint32_t(fetch.base_address) << 12;
      hudTextureSize = (fetch.size_2d.width + 1) << 16 | (fetch.size_2d.height + 1);
    }
    movieQuad |= inlineData && movie::IsFrameTexture(uint32_t(fetch.base_address) << 12);
    widenHeader |= (uint32_t(fetch.base_address) << 12) == g_menuHeader.base &&
                   g_menuHeader.widthScale != 1.0f;
    if (slot == kBloomSlot && ps &&
        (ps->entry->hash == kToneMapPixelShader || ps->entry->hash == kCompositePixelShader)) {
      descriptor = AdjustBloom(fetch, descriptor);
    }
    {
      static const bool toggleLog = [] {
        const char* v = std::getenv("NG2_TEST_TOGGLE_LOG");
        return v && *v == '1';
      }();
      if (toggleLog) {
        uint32_t texBase = (uint32_t(fetch.base_address) << 12) & 0x1FFFFFFF;
        uint32_t bytes = std::min<uint32_t>(4u << 10, GUEST_MEMORY_SIZE - texBase);
        uint64_t h = XXH3_64bits(guest::Physical(texBase), bytes);
        textureRecords.insert(textureRecords.end(),
                              {0x4000u | slot, descriptor, uint32_t(h), uint32_t(h >> 32), texBase});
      }
    }
    // gbmp test aid: NG2_DEBUG_FIND_TEX=<format>:<w>x<h>: the draws sampling such a texture, logged once each.
    if (static const char* find = std::getenv("NG2_DEBUG_FIND_TEX"); find) {
      static uint32_t ff = 0, fw = 0, fh = 0;
      static const bool parsed = std::sscanf(find, "%u:%ux%u", &ff, &fw, &fh) == 3;
      if (parsed && uint32_t(fetch.format) == ff && fetch.size_2d.width + 1 == fw &&
          fetch.size_2d.height + 1 == fh) {
        static std::unordered_set<uint64_t> seenFind;
        uint64_t key = (vs ? vs->entry->hash : 0) ^ (ps ? ps->entry->hash * 3 : 0) ^ (uint64_t(slot) << 59) ^
                       (uint64_t(fetch.base_address) << 20);
        if (seenFind.insert(key).second && seenFind.size() < 200) {
          REXLOG_INFO("video: find tex: vs {:016X} ps {:016X} slot {} base {:#x} mips {}-{} filter {}{}{} "
                      "lodbias {} aniso {} colorcontrol {:#x} alpharef {}",
                      vs ? vs->entry->hash : 0, ps ? ps->entry->hash : 0, slot,
                      uint32_t(fetch.base_address) << 12, uint32_t(fetch.mip_min_level),
                      uint32_t(fetch.mip_max_level), uint32_t(fetch.min_filter), uint32_t(fetch.mag_filter),
                      uint32_t(fetch.mip_filter), int32_t(fetch.lod_bias), uint32_t(fetch.aniso_filter),
                      Register(device, 0x2202), RegisterFloat(device, 0x210E));
        }
      }
    }
    if (fetch.size_2d.width + 1 == 16 && fetch.size_2d.height + 1 == 16) {  // gbmp: light probes are 16x16
      static std::unordered_set<uint32_t> seen16;
      uint32_t kind = uint32_t(fetch.format) | uint32_t(fetch.tiled) << 8 | uint32_t(fetch.endianness) << 9 |
                      uint32_t(fetch.dimension) << 12 | uint32_t(fetch.swizzle) << 16;
      if (seen16.insert(kind).second && seen16.size() < 32) {
        REXLOG_INFO("video: 16x16 texture: format {} tiled {} endian {} dim {} swizzle {:#o} exp {} base {:#x} "
                    "mips {}-{} packed {} slot {} ps {}",
                    uint32_t(fetch.format), uint32_t(fetch.tiled), uint32_t(fetch.endianness),
                    uint32_t(fetch.dimension), uint32_t(fetch.swizzle), int32_t(fetch.exp_adjust),
                    uint32_t(fetch.base_address) << 12, uint32_t(fetch.mip_min_level),
                    uint32_t(fetch.mip_max_level), uint32_t(fetch.packed_mips), slot, ps ? 1 : 0);
      }
    }
    {  // gbmp: each format / sign combination the game binds, once (signed fetches are ignored here)
      static std::unordered_set<uint32_t> seenSigns;
      uint32_t signs = uint32_t(fetch.sign_x) | uint32_t(fetch.sign_y) << 2 | uint32_t(fetch.sign_z) << 4 |
                       uint32_t(fetch.sign_w) << 6;
      if (signs && seenSigns.insert(uint32_t(fetch.format) << 8 | signs).second) {
        REXLOG_INFO("video: texture format {} bound with signs x{} y{} z{} w{} (swizzle {:#o}, {}x{}, ps {})",
                    uint32_t(fetch.format), uint32_t(fetch.sign_x), uint32_t(fetch.sign_y),
                    uint32_t(fetch.sign_z), uint32_t(fetch.sign_w), uint32_t(fetch.swizzle),
                    fetch.size_2d.width + 1, fetch.size_2d.height + 1, ps ? 1 : 0);
      }
    }
    if (Tracing()) {
      TraceLog("  tex {} fmt {} {}x{} base {:#x} tiled {} endian {} dim {} sign {}{}{}{} "
                  "swizzle {:#o} exp {} clamp {}{}{} mips {:#x} {}-{} filter {}{}{} lodbias {} aniso {} grad {}{} -> {}",
                  slot, uint32_t(fetch.format), fetch.size_2d.width + 1,
                  fetch.size_2d.height + 1, uint32_t(fetch.base_address) << 12,
                  uint32_t(fetch.tiled), uint32_t(fetch.endianness), uint32_t(fetch.dimension),
                  uint32_t(fetch.sign_x), uint32_t(fetch.sign_y), uint32_t(fetch.sign_z),
                  uint32_t(fetch.sign_w), uint32_t(fetch.swizzle), int32_t(fetch.exp_adjust),
                  uint32_t(fetch.clamp_x), uint32_t(fetch.clamp_y), uint32_t(fetch.clamp_z),
                  uint32_t(fetch.mip_address) << 12, uint32_t(fetch.mip_min_level),
                  uint32_t(fetch.mip_max_level), uint32_t(fetch.min_filter),
                  uint32_t(fetch.mag_filter), uint32_t(fetch.mip_filter), int32_t(fetch.lod_bias),
                  uint32_t(fetch.aniso_filter), int32_t(fetch.grad_exp_adjust_h),
                  int32_t(fetch.grad_exp_adjust_v), descriptor);
    }
    if (descriptor && fetch.dimension == xenos::DataDimension::kCube) {  // gbmp: a cube view
      shared.textureIndices[2][slot] = descriptor;
      shared.samplerIndices[slot] = GetSampler(fetch, false);
    } else if (descriptor) {
      shared.textureIndices[0][slot] = descriptor;  // 2D
      shared.textureIndices[3][slot] = descriptor;  // 1D (sampled as Nx1 2D)
      shared.samplerIndices[slot] =
          GetSampler(fetch, REXCVAR_GET(smooth_normal_maps) && ps && (ps->normalMapSlots >> slot & 1));
    }
  }
  // gbmp: a draw with the GB2 shoulder patch's diffuse takes the jumpsuit mask cut for it (gb2patch).
  if (gb2patch::g_fixedDescriptor && gb2patch::g_diffuseDescriptor && gb2patch::g_maskDescriptor) {
    bool gb2 = false;
    for (uint32_t slot = 0; slot < 32; slot++) {
      gb2 |= shared.textureIndices[0][slot] == gb2patch::g_diffuseDescriptor;
    }
    for (uint32_t slot = 0; gb2 && slot < 32; slot++) {
      if (shared.textureIndices[0][slot] == gb2patch::g_maskDescriptor) {
        shared.textureIndices[0][slot] = gb2patch::g_fixedDescriptor;
        shared.textureIndices[3][slot] = gb2patch::g_fixedDescriptor;
      }
    }
  }
  // The title menu's labels are 8-bit pictures looked up in a 256x1 palette
  // (slot 1). RECOMP SETTINGS, ours in place of the Marketplace label, is made
  // of the menu atlas's letters, so it takes the atlas's palette, drawn
  // before it in the frame: with the label's own, whose alphas differ, its
  // glow came out as a dark speckled box (#66).
  if (indexWidth == 520 && indexHeight == 990 && (textureSlots & 2)) {
    g_menuAtlasPalette = shared.textureIndices[0][1];
    g_menuAtlasPaletteFrame = g_frameCount;
  } else if (indexBase && indexBase == g_menuLabelBase && (textureSlots & 2) &&
             g_menuAtlasPalette && g_menuAtlasPaletteFrame == g_frameCount) {
    shared.textureIndices[0][1] = g_menuAtlasPalette;
    shared.textureIndices[3][1] = g_menuAtlasPalette;
  }
  // The header is a quad of inline vertices (position first) made each
  // frame: wider by as much as the picture, from its left edge.
  reg::RB_COLORCONTROL colorControl;
  colorControl.value = Register(device, 0x2202);
  shared.alphaThreshold = RegisterFloat(device, 0x210E);
  shared.alphaFunc = uint32_t(colorControl.alpha_func);
  shared.guestMemoryBase = g_guestMemoryAddress;
  for (uint32_t i = 0; i < 96; i++) {
    shared.vertexFetch[i][0] = guest::Load32(device + 0x480 + i * 8);
    shared.vertexFetch[i][1] = guest::Load32(device + 0x480 + i * 8 + 4);
  }
  if (inlineData) {
    // Inline data is stream 0; D3D puts its fetch constant in the command
    // stream, not in the device.
    shared.vertexFetch[95][0] = PhysicalAddress(inlineData->vertexAddress) |
                                uint32_t(xenos::FetchConstantType::kVertex);
    shared.vertexFetch[95][1] = ((inlineData->vertexBytes / 4) << 2) |
                                uint32_t(xenos::Endian::k8in32);
  }

  // Declared vertex elements, from the vertex declaration.
  // Pixel shaders can fetch vertex data too.
  uint32_t fetchMask[3];
  for (int i = 0; i < 3; i++) {
    fetchMask[i] = vs->entry->vertexFetchMask[i] | (ps ? ps->entry->vertexFetchMask[i] : 0);
  }
  uint32_t declaration = guest::Load32(device + guest::device::kDeclaration);
  if (declaration && !vs->elements.empty()) {
    uint32_t declCount = guest::Load32(declaration + 24);
    for (size_t slot = 0; slot < vs->elements.size() && slot < 16; slot++) {
      auto [usage, usageIndex] = vs->elements[slot];
      for (uint32_t e = 0; e < declCount && e < 64; e++) {
        uint32_t element = declaration + 52 + e * 12;
        uint32_t streamOffset = guest::Load32(element);
        uint32_t type = guest::Load32(element + 4);
        uint32_t usageWord = guest::Load32(element + 8);
        if (((usageWord >> 16) & 0xFF) != usage || ((usageWord >> 8) & 0xFF) != usageIndex) {
          continue;
        }
        uint32_t stream = streamOffset >> 16;
        uint32_t offset = streamOffset & 0xFFFF;
        uint32_t stride = (inlineData && stream == 0)
                              ? inlineData->stride / 4
                              : guest::Virtual(device + guest::device::kStreamStrides + stream)[0];
        uint32_t fetchSlot = 95 - std::min(stream, 95u);
        shared.vertexElements[slot][0] = fetchSlot;
        shared.vertexElements[slot][1] = offset / 4;
        shared.vertexElements[slot][2] = stride;
        shared.vertexElements[slot][3] = ElementFlags(type);
        fetchMask[fetchSlot / 32] |= 1u << (fetchSlot % 32);
        break;
      }
    }
  }

  // gbmp: the gold overlay of charged ghosts (XenosRecomp patch 0006): its pixel shader multiplies its
  // alpha by fetch slot 31's texture at declared element 15, the texture and texture coordinates of the
  // ghost's first pass (an alpha-only pass, slot 0 = the mesh's cut-out texture) of the same mesh this
  // frame: without them the cards of its torn clothes and tail are gold edge to edge.
  GhostGoldMask(vs, ps, shared, Register(device, 0x2201));  // (RB_BLENDCONTROL0)

  // Vertex data the shader reads (inline data is synced when it has been
  // written).
  uint32_t interpBoneAddress = 0, interpBoneSize = 0;  // the bone palette (NG2_INTERP)
  // Which mesh this is (NG2_INTERP): its vertex and index data and range, the
  // same a frame on whatever the camera did (0: inline data, not known).
  uint64_t interpMesh = 0, interpMeshAlt = 0;
  if (!inlineData && InterpEnabled()) {
    interpMesh = (uint64_t(startVertex) << 32 | count) * 0x9E3779B97F4A7C15ull ^ startIndex;
    if (indexed) {
      if (uint32_t indexBuffer = guest::Load32(device + guest::device::kIndexBuffer)) {
        interpMesh = interpMesh * 0x100000001B3ull ^ guest::Load32(indexBuffer + 24);
        interpMeshAlt = interpMesh;
      }
    }
  }
  for (uint32_t i = 0; i < (inlineData ? 95u : 96u); i++) {
    if (!(fetchMask[i / 32] & (1u << (i % 32)))) {
      continue;
    }
    uint32_t word0 = shared.vertexFetch[i][0];
    uint32_t word1 = shared.vertexFetch[i][1];
    if ((word0 & 3) != uint32_t(xenos::FetchConstantType::kVertex)) {
      continue;
    }
    uint32_t address = word0 & 0xFFFFFFFC;
    uint32_t size = word1 & 0x3FFFFFC;  // size in dwords at bit 2: bytes
    if (interpMesh && i != 94) {
      interpMesh = (interpMesh ^ (uint64_t(i) << 32 | address)) * 0x100000001B3ull;
    }
    if (size && size <= (16u << 20)) {
      SyncGuestMemory(address & 0x1FFFFFFF, size, false, i == 94);
      if (i == 94) {
        interpBoneAddress = address & 0x1FFFFFFF;
        interpBoneSize = size;
      }
    }
  }

  // Viewport: hardware transform, or positions in pixels.
  reg::PA_CL_VTE_CNTL vte;
  vte.value = Register(device, 0x2206);
  HostTexture* sizeSource = target ? target : depth;
  float targetWidth = float(sizeSource->width);
  float targetHeight = float(sizeSource->height);
  // The guest's viewport is in guest pixels; the target has scale host
  // pixels for each.
  float scale = ScaleOf(sizeSource->halfScale);
  shared.resolutionScale = scale;
  // D3D's pixel centers (PA_SU_VTX_CNTL.pix_center 0) are at integer
  // coordinates: shift everything by half a guest pixel, as Xenia does, or
  // full-screen passes sample between texels and blurs drift.
  reg::PA_SU_VTX_CNTL vtxControl;
  vtxControl.value = Register(device, 0x2302);
  float halfPixel = REXCVAR_GET(half_pixel_offset) &&
                            vtxControl.pix_center == xenos::PixelCenter::kD3DZero
                        ? 0.5f
                        : 0.0f;
  RenderViewport viewport(0.0f, 0.0f, targetWidth, targetHeight, 0.0f, 1.0f);
  if (vte.vport_x_scale_ena) {
    float xScale = RegisterFloat(device, 0x210F) * scale;
    float xOffset = RegisterFloat(device, 0x2110) * scale;
    float yScale = RegisterFloat(device, 0x2111) * scale;
    float yOffset = RegisterFloat(device, 0x2112) * scale;
    float zScale = RegisterFloat(device, 0x2113), zOffset = RegisterFloat(device, 0x2114);
    viewport = RenderViewport(xOffset - std::fabs(xScale), yOffset - std::fabs(yScale),
                              2.0f * std::fabs(xScale), 2.0f * std::fabs(yScale),
                              // Window z = zOffset + z * zScale, as on Xenos: a
                              // negative scale (reversed depth) stays reversed,
                              // which Vulkan allows (minDepth > maxDepth).
                              zOffset, zOffset + zScale);
    // The host viewport is always top-down with positive sizes. D3D's usual
    // negative Y scale is what -fvk-invert-y (on every translated vertex
    // shader) expects; mirror only the unusual signs.
    shared.ndcTransform[0] = xScale < 0 ? -1.0f : 1.0f;
    shared.ndcTransform[1] = yScale < 0 ? 1.0f : -1.0f;
    // The half pixel moves the geometry, not the viewport (which clips): as
    // Xenia's ndc_offset. A host pixel is 1/|scale| in NDC; y is negated by
    // the shaders' -fvk-invert-y after this transform.
    if (xScale != 0.0f && yScale != 0.0f) {
      shared.ndcTransform[2] = halfPixel * scale / std::fabs(xScale);
      shared.ndcTransform[3] = -halfPixel * scale / std::fabs(yScale);
      // gbmp: FSR's sub-pixel jitter (host pixels; +y down, as ffx-api's projection offset)
      if (fsrScene && FsrActive()) {
        float jx, jy;
        FsrJitter(jx, jy);
        jx *= g_fsrJitterDraw, jy *= g_fsrJitterDraw;
        g_fsrDrawnJitter[0] = jx, g_fsrDrawnJitter[1] = jy, g_fsrDrawnFrame = g_frameCount;
        shared.ndcTransform[2] += jx / std::fabs(xScale);
        shared.ndcTransform[3] -= jy / std::fabs(yScale);
      }
    }
  } else {
    // Window coordinates (guest pixels): map them to NDC over the target.
    shared.ndcTransform[0] = 2.0f * scale / targetWidth;
    shared.ndcTransform[1] = -2.0f * scale / targetHeight;
    shared.ndcTransform[2] = -1.0f + halfPixel * shared.ndcTransform[0];
    shared.ndcTransform[3] = 1.0f + halfPixel * shared.ndcTransform[1];
  }

  // Float constants, little-endian.
  Upload vsConstants = Allocate(256 * 16);
  if (g_traceConstants) {
    std::fwrite(guest::Virtual(device + 0x780), 1, 256 * 16, g_traceConstants);
    if (g_tracePsConstants) {
      std::fwrite(guest::Virtual(device + 0x1780), 1, 224 * 16, g_tracePsConstants);
    }
  }
  Upload psConstants = Allocate(224 * 16);
  const uint32_t* vsSource = reinterpret_cast<const uint32_t*>(guest::Virtual(device + 0x780));
  const uint32_t* psSource = reinterpret_cast<const uint32_t*>(guest::Virtual(device + 0x1780));
  // Only the registers the shader reads (the rest of the block is never read).
  auto copyConstants = [](uint8_t* out, const uint32_t* source, const uint64_t (&mask)[4],
                          uint32_t registers) {
    auto* dest = reinterpret_cast<uint32_t*>(out);
    for (uint32_t word = 0; word < 4; word++) {
      for (uint64_t bits = mask[word]; bits; bits &= bits - 1) {
        uint32_t r = word * 64 + uint32_t(__builtin_ctzll(bits));
        if (r >= registers) {
          break;
        }
        for (uint32_t c = 0; c < 4; c++) {
          dest[r * 4 + c] = rex::byte_swap(source[r * 4 + c]);
        }
      }
    }
  };
  // gbmp test switch GBMP_NR_ALLCONSTANTS=1: every register, whatever the shader's mask says.
  static const bool allConstants = std::getenv("GBMP_NR_ALLCONSTANTS") != nullptr;
  static const uint64_t kAll[4] = {~0ull, ~0ull, ~0ull, ~0ull};
  copyConstants(vsConstants.data, vsSource, allConstants ? kAll : vs->entry->floatConstantMask, 256);
  if (ps) {
    copyConstants(psConstants.data, psSource, allConstants ? kAll : ps->entry->floatConstantMask, 224);
  }
  ApplyInlineConstants(device, vsConstants.data, ps ? psConstants.data : nullptr);  // gbmp
  if (ps) GhostGoldThreshold(shared, psConstants.data);  // gbmp: the ghosts' gold overlay
  if (ps) LogPostFx(ps->entry->hash, psConstants.data, shared.vertexElements[15][2] != 0);  // gbmp: GBMP_POSTFX_LOG
  if (target && (AoActive() || FsrActive())) {  // gbmp: the scene's projection, for AO and FSR
    CaptureAoProjection(device, depth, vs->entry->floatConstantMask, vsSource);
  }
  const bool fsrDepth = depth && depth == g_fsrScene.depth && FsrActive();
  if (fsrDepth) {  // gbmp: FSR's view-projection
    CaptureFsrMatrix(vs->entry->floatConstantMask, vsSource);
  }
  int32_t interpIndex = -1;
  if (InterpEnabled()) {
    const HostTexture* shape = target ? target : depth;
    uint64_t group = vs->entry->hash * 0x9E3779B97F4A7C15ull ^ (ps ? ps->entry->hash : 0) * 31 ^
                     (uint64_t(shape->width) << 40) ^ (uint64_t(shape->height) << 16) ^
                     uint64_t(shape->format) ^ (target ? 0 : 1ull << 63);
    // gbmp: the constants as drawn, the bones written into the command buffer included (MergeInline...)
    const uint32_t* vsCaptured = MergeInlineConstants(vsSource, 0);
    const uint32_t* psCaptured = ps ? MergeInlineConstants(psSource, 256) : nullptr;
    interpIndex = CaptureInterpDraw(group, vsCaptured, vs->entry->floatConstantMask, psCaptured,
                                    ps ? &ps->entry->floatConstantMask : nullptr);
    InterpDraw& captured = InterpCaptured(interpIndex);
    captured.boneAddress = interpBoneAddress;
    captured.boneSize = interpBoneSize;
    captured.mesh = interpMesh;
    captured.meshAlt = interpMesh ? interpMeshAlt : 0;
  }

  Upload sharedUpload = Allocate(sizeof(shared));
  std::memcpy(sharedUpload.data, &shared, sizeof(shared));

  // NG2_TEST_TOGGLE_LOG=1 (#21): draws whose shader constants switch between
  // two sets of values from frame to frame, logged with what differs.
  static const bool toggleLog = [] {
    const char* v = std::getenv("NG2_TEST_TOGGLE_LOG");
    return v && *v == '1';
  }();
  if (toggleLog) {
    struct Seen {
      std::vector<std::pair<uint64_t, std::vector<uint32_t>>> values;  // the last two sets
      std::vector<uint64_t> history;  // the last 8 frames'
      uint64_t frame = 0;
      bool logged = false;
    };
    static std::unordered_map<uint64_t, Seen> seen;
    static std::unordered_map<uint64_t, int> occurrences;
    static uint64_t occurrenceFrame = ~0ull;
    if (occurrenceFrame != g_frameCount) {
      occurrences.clear();
      occurrenceFrame = g_frameCount;
    }
    uint64_t base = vs->entry->hash * 31 + (ps ? ps->entry->hash : 0) * 7 + count;
    uint64_t key = base * 131 + occurrences[base]++;
    std::vector<uint32_t> now;
    auto collect = [&](const uint8_t* data, const uint64_t (&mask)[4], uint32_t registers, uint32_t tag) {
      const auto* words = reinterpret_cast<const uint32_t*>(data);
      for (uint32_t word = 0; word < 4; word++) {
        for (uint64_t bits = mask[word]; bits; bits &= bits - 1) {
          uint32_t r = word * 64 + uint32_t(__builtin_ctzll(bits));
          if (r >= registers) break;
          now.push_back(tag | r);
          for (uint32_t c = 0; c < 4; c++) now.push_back(words[r * 4 + c]);
        }
      }
    };
    collect(vsConstants.data, vs->entry->floatConstantMask, 256, 0);
    if (ps) collect(psConstants.data, ps->entry->floatConstantMask, 224, 0x1000);
    now.insert(now.end(), textureRecords.begin(), textureRecords.end());
    // Render state: the blend/depth/raster registers (tag 0x8000 | register).
    for (uint32_t r = 0x2100; r < 0x2115; r++) now.insert(now.end(), {0x8000u | r, Register(device, r), 0, 0, 0});
    for (uint32_t r = 0x2200; r < 0x220C; r++) now.insert(now.end(), {0x8000u | r, Register(device, r), 0, 0, 0});
    // The vertex data each fetch slot reads, as the guest memory holds it now
    // (tag 0x2000 | slot, the hash's two halves, address, size).
    for (uint32_t i = 0; i < 96u; i++) {
      if (!(fetchMask[i / 32] & (1u << (i % 32)))) continue;
      uint32_t word0 = shared.vertexFetch[i][0], word1 = shared.vertexFetch[i][1];
      if ((word0 & 3) != uint32_t(xenos::FetchConstantType::kVertex)) continue;
      uint32_t address = (word0 & 0xFFFFFFFC) & 0x1FFFFFFF, size = word1 & 0x3FFFFFC;
      if (!size || size > (16u << 20) || uint64_t(address) + size > GUEST_MEMORY_SIZE) continue;
      uint64_t h = XXH3_64bits(guest::Physical(address), size);
      now.push_back(0x2000 | i);
      now.push_back(uint32_t(h));
      now.push_back(uint32_t(h >> 32));
      now.push_back(address);
      now.push_back(size);
    }
    Seen& s = seen[key];
    if (s.frame + 1 != g_frameCount) {
      s.history.clear();
    }
    uint64_t h = XXH3_64bits(now.data(), now.size() * 4);
    if (s.values.size() < 2 || (s.values[0].first != h && s.values[1].first != h)) {
      if (s.values.size() == 2) s.values.erase(s.values.begin());
      s.values.push_back({h, now});
    }
    s.history.push_back(h);
    if (s.history.size() > 8) s.history.erase(s.history.begin());
    if (!s.logged && s.history.size() == 8) {
      std::unordered_set<uint64_t> distinct(s.history.begin(), s.history.end());
      int switches = 0;
      for (size_t i = 1; i < s.history.size(); i++) switches += s.history[i] != s.history[i - 1];
      // A, B, A: one frame unlike the ones either side (a single-frame glitch
      // as well as a steady flip-flop).
      size_t n = s.history.size();
      bool aba = s.history[n - 1] == s.history[n - 3] && s.history[n - 2] != s.history[n - 1];
      (void)distinct;
      if (aba && switches >= 2 && s.values.size() == 2) {
        s.logged = true;
        const auto& va = s.values[0].second;
        const auto& vb = s.values[1].second;
        std::string diff;
        for (size_t i = 0; i + 4 < va.size() && i + 4 < vb.size(); i += 5) {
          bool same = true;
          for (int c = 1; c <= 4; c++) same = same && va[i + c] == vb[i + c];
          if (!same && (va[i] & 0x8000)) {
            diff += fmt::format(" register {:#x}: {:#x} / {:#x}", va[i] & 0x7FFF, va[i + 1], vb[i + 1]);
          } else if (!same && (va[i] & 0x4000)) {
            diff += fmt::format(" texture slot {} at {:#x}: {}", va[i] & 0xFFF, va[i + 4],
                                va[i + 1] != vb[i + 1] ? fmt::format("descriptor {} / {}", va[i + 1], vb[i + 1])
                                                       : std::string("memory changed"));
          } else if (!same && (va[i] & 0x2000)) {
            diff += fmt::format(" vertex slot {} at {:#x}, {} bytes, changed", va[i] & 0xFFF, va[i + 3], va[i + 4]);
          } else if (!same) {
            float fa[4], fb[4];
            std::memcpy(fa, &va[i + 1], 16);
            std::memcpy(fb, &vb[i + 1], 16);
            diff += fmt::format(" {}c{}: {:.5g},{:.5g},{:.5g},{:.5g} / {:.5g},{:.5g},{:.5g},{:.5g}",
                                va[i] & 0x1000 ? "ps " : "vs ", va[i] & 0xFFF, fa[0], fa[1], fa[2], fa[3],
                                fb[0], fb[1], fb[2], fb[3]);
          }
        }
        REXLOG_INFO("toggle: vs {:016X} ps {:016X} count {} ({} switches in 8 frames):{}", vs->entry->hash,
                    ps ? ps->entry->hash : 0, count, switches, diff);
      }
    }
    s.frame = g_frameCount;
  }

  // Index data (converted to little-endian).
  uint32_t drawCount = count;
  std::optional<RenderIndexBufferView> indexView;
  auto primitiveType = xenos::PrimitiveType(primitive);
  if (inlineData && indexed) {
    // Indices arrive later (FlushPendingDraw).
  } else if (indexed) {
    uint32_t indexBuffer = guest::Load32(device + guest::device::kIndexBuffer);
    if (!indexBuffer) {
      return;
    }
    bool wide = guest::Load32(indexBuffer) & 0x80000000;
    uint32_t address = PhysicalAddress(guest::Load32(indexBuffer + 24));
    uint32_t indexSize = wide ? 4 : 2;
    bool quads = primitiveType == xenos::PrimitiveType::kQuadList;
    Upload indices = Allocate(std::max<uint64_t>(ConvertedIndexBytes(count, wide, quads), 4), 16);
    const uint8_t* source = guest::Physical(address + startIndex * indexSize);
    drawCount = ConvertIndices(indices.data, source, count, wide, quads);
    indexView = RenderIndexBufferView(RenderBufferReference(indices.buffer, indices.offset),
                                      drawCount * indexSize,
                                      wide ? RenderFormat::R32_UINT : RenderFormat::R16_UINT);
  } else if (primitiveType == xenos::PrimitiveType::kQuadList) {
    // Quads become two triangles each.
    uint32_t quads = count / 4;
    Upload indices = Allocate(uint64_t(quads) * 6 * 4, 16);
    auto* data = reinterpret_cast<uint32_t*>(indices.data);
    for (uint32_t q = 0; q < quads; q++) {
      uint32_t v = startVertex + q * 4;
      uint32_t* out = data + q * 6;
      out[0] = v; out[1] = v + 1; out[2] = v + 2;
      out[3] = v; out[4] = v + 2; out[5] = v + 3;
    }
    drawCount = quads * 6;
    indexView = RenderIndexBufferView(RenderBufferReference(indices.buffer, indices.offset),
                                      drawCount * 4, RenderFormat::R32_UINT);
    indexed = true;
    startVertex = 0;
  }

  PipelineKey key = {};
  key.vertexShader = vs->entry->hash;
  key.pixelShader = ps ? ps->entry->hash : 1;  // 0 is the debug shader's
  key.primitive = primitive;
  for (uint32_t i = 0; i < 4; i++) {
    key.colorFormats[i] =
        uint32_t(i < targetCount ? targets[i]->format : RenderFormat::UNKNOWN);
  }
  key.depthFormat = uint32_t(depth ? depth->format : RenderFormat::UNKNOWN);
  key.samples = uint32_t(sizeSource->samples);
  g_drawGuestMsaa = sizeSource->guestMsaa;  // gbmp: for ListPipeline
  static constexpr uint32_t kBlendControls[4] = {0x2201, 0x2209, 0x220A, 0x220B};
  for (uint32_t i = 0; i < targetCount; i++) {
    key.blendControls[i] = Register(device, kBlendControls[i]);
  }
  // A target the pixel shader doesn't write keeps its contents.
  uint32_t written = 0;
  for (uint32_t i = 0; i < 4; i++) {
    written |= (ps && (ps->colorOutputs >> i & 1)) ? 0xFu << (i * 4) : 0;
  }
  key.colorMask = Register(device, 0x2104) & written & ((1u << (targetCount * 4)) - 1);
  key.depthControl = Register(device, 0x2200);
  key.stencilMasks = Register(device, 0x210D);
  key.cull = mode.value & 0x7;
  key.clipDisabled = (Register(device, 0x2204) >> 16) & 1;  // PA_CL_CLIP_CNTL.clip_disable
  PolygonOffset(device, mode, primitive, ScaleOf(sizeSource->halfScale), key.depthBias,
                key.slopeDepthBias);
  key.alphaTest = colorControl.alpha_test_enable;
  key.alphaToCoverage = ps && colorControl.alpha_to_mask_enable;  // needs a fragment shader
  // A cut-out (alpha tested against a reference well above 0) drawn
  // multisampled: its pixel shader runs once per sample (cutout_msaa), so
  // each sample takes its own texture read and test and MSAA smooths its
  // edges as it does geometry's, instead of each pixel all in or out (a far
  // fence's wires broke up and crawled). Only these draws pay the extra
  // shading; their depth-only passes too, so a later depth-equal color pass
  // finds the same samples. A reference near 0 ("any alpha at all", mostly
  // blended effects) keeps the plain test: its edges don't show. (Measured:
  // foliage tests at 0.25; a Mission 1 fight with ninpo had 17 multisampled
  // alpha tests, all effects, none at 1/16 or above.)
  if (key.alphaTest && !key.alphaToCoverage && ps && key.samples > 1 &&
      (uint32_t(colorControl.alpha_func) == 4 || uint32_t(colorControl.alpha_func) == 6) &&
      shared.alphaThreshold >= 0.1f && CutoutMsaa(ps->entry)) {
    key.alphaTest = 2;
  }
  // =all colors the skinned draws only (bones in fetch slot 94): other
  // shaders include full-screen passes that would cover them.
  bool skinned = (vs->entry->vertexFetchMask[2] >> 30) & 1;
  // =rigid: the unskinned ones instead, small draws only (not full-screen
  // passes or level geometry).
  static const char* highlight = std::getenv("NG2_DEBUG_HIGHLIGHT");
  bool rigid = highlight && std::strcmp(highlight, "rigid") == 0;
  bool all = highlight && std::strcmp(highlight, "all") == 0;
  if (Highlighted(vs->entry->hash) &&
      (rigid ? !skinned && count > 6 && count < 3000 : skinned || !all) &&
      [&] {  // NG2_DEBUG_EXCLUDE=<hash>,<hash>: never these (full-screen passes)
        static const char* exclude = std::getenv("NG2_DEBUG_EXCLUDE");
        return !exclude || !std::strstr(exclude, fmt::format("{:016X}", vs->entry->hash).c_str());
      }()) {
    key.pixelShader = 0;  // the debug shader's pipelines
    pixelShader = g_debugShader.get();
    DebugColor(vs->entry->hash, reinterpret_cast<SharedConstants*>(sharedUpload.data)->debugColor);
  }
  // NG2_DEBUG_SKIP=<vs hash prefix | ps:<ps hash prefix>>[:<count>],...: those draws aren't made (to
  // find what a picture is made of); NG2_DEBUG_SKIP_BLINK=1: only 3 s of every 6.
  if (static const char* skip = std::getenv("NG2_DEBUG_SKIP"); skip && [&] {
        static const bool blink = std::getenv("NG2_DEBUG_SKIP_BLINK") != nullptr;
        if (blink) {
          static const auto start = std::chrono::steady_clock::now();
          auto secs = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count();
          if ((secs / 3) % 2 == 0) {
            return false;
          }
        }
        std::string hash = fmt::format("{:016X}", vs->entry->hash);
        // ("ps:<prefix>": by the pixel shader's hash instead)
        std::string psHash = ps ? fmt::format("ps:{:016X}", ps->entry->hash) : std::string();
        std::string list = skip;
        for (size_t at = 0; at <= list.size();) {
          size_t end = list.find(',', at);
          if (end == std::string::npos) end = list.size();
          std::string entry = list.substr(at, end - at);
          size_t colon = entry.find(':', entry.rfind("ps:", 0) == 0 ? 3 : 0);
          std::string prefix = entry.substr(0, colon);
          const std::string& against = prefix.rfind("ps:", 0) == 0 ? psHash : hash;
          if (!prefix.empty() && against.compare(0, prefix.size(), prefix) == 0 &&
              (colon == std::string::npos || std::strtoul(entry.c_str() + colon + 1, nullptr, 10) == count)) {
            return true;
          }
          at = end + 1;
        }
        return false;
      }()) {
    return;
  }
  RenderPipeline* pipeline = GetPipeline(key, vertexShader, pixelShader);
  if (!pipeline) {
    NoteDrawSkip(6, 0);
    return;
  }
  NoteDrawSkip(8, 0);  // drawn

  if (Tracing()) {
    for (size_t slot = 0; slot < vs->elements.size(); slot++) {
      TraceLog("  element {} usage {}/{}: fetch {} offset {} stride {} flags {:#x}", slot,
                  vs->elements[slot].first, vs->elements[slot].second,
                  shared.vertexElements[slot][0], shared.vertexElements[slot][1],
                  shared.vertexElements[slot][2], shared.vertexElements[slot][3]);
    }
    TraceLog("  fetch95 {:08x} {:08x} fetch94 {:08x} {:08x} vs container {:#x} ps container {:#x}",
                shared.vertexFetch[95][0], shared.vertexFetch[95][1], shared.vertexFetch[94][0],
                shared.vertexFetch[94][1], vs->container,
                ps ? ps->container : 0);
    TraceLog("draw prim {} count {} indexed {} vs {:016X} ps {:016X} target {}x{} fmt {} "
                "targets {} mask {:#x} blend {:#x} depth {:#x} vte {:#x} vp {} {} {} {} "
                "base {} indx_offset {:#x} min/max {:#x}/{:#x} colorcontrol {:#x} bools {:08x} "
                "bias {} {} cull {} depthfmt {} depthtex {:x} scissor {} {} {} {} {} key {:016X} "
                "vport {:#x} {:#x} {:#x} {:#x} {:#x} {:#x} z {} {} clip {:#x} mode {:#x} vtx {:#x} {:#x} {:#x} viz {:#x}",
                primitive, count, indexed, vs->entry->hash, ps ? ps->entry->hash : 0,
                sizeSource->width, sizeSource->height, uint32_t(sizeSource->format), targetCount,
                key.colorMask, key.blendControls[0], key.depthControl, vte.value, viewport.x, viewport.y,
                viewport.width, viewport.height, startVertex, Register(device, 0x2102),
                Register(device, 0x2101), Register(device, 0x2100), colorControl.value,
                shared.booleans[4], key.depthBias, key.slopeDepthBias, key.cull, key.depthFormat,
                reinterpret_cast<uintptr_t>(depth), guest::Load32(device + kScissorEnable),
                int32_t(guest::Load32(device + kScissorRect)), int32_t(guest::Load32(device + kScissorRect + 4)),
                int32_t(guest::Load32(device + kScissorRect + 8)), int32_t(guest::Load32(device + kScissorRect + 12)),
                XXH3_64bits(&key, sizeof(key)), Register(device, 0x210F), Register(device, 0x2110),
                Register(device, 0x2111), Register(device, 0x2112), Register(device, 0x2113),
                Register(device, 0x2114), viewport.minDepth, viewport.maxDepth, Register(device, 0x2204),
                Register(device, 0x2205), Register(device, 0x2300), Register(device, 0x2301),
                Register(device, 0x2302), Register(device, 0x2293));
    if (!g_drawStack.empty()) {
      TraceLog("  stack {}", g_drawStack);
    }
    // The constants the shaders read, in full (with a hash of each set), to see
    // what changes between frames.
    auto readConstants = [](const uint8_t* data, const uint64_t (&mask)[4], uint32_t registers,
                            bool full) {
      const auto* words = reinterpret_cast<const uint32_t*>(data);
      std::vector<uint32_t> used;
      std::string text;
      for (uint32_t word = 0; word < 4; word++) {
        for (uint64_t bits = mask[word]; bits; bits &= bits - 1) {
          uint32_t r = word * 64 + uint32_t(__builtin_ctzll(bits));
          if (r >= registers) {
            break;
          }
          for (uint32_t c = 0; c < 4; c++) {
            used.push_back(words[r * 4 + c]);
          }
          if (full) {
            float f[4];
            std::memcpy(f, words + r * 4, sizeof(f));
            text += fmt::format(" c{}={:.5g},{:.5g},{:.5g},{:.5g}", r, f[0], f[1], f[2], f[3]);
          }
        }
      }
      return std::make_pair(XXH3_64bits(used.data(), used.size() * 4), text);
    };
    auto vsc = readConstants(vsConstants.data, vs->entry->floatConstantMask, 256, true);
    auto psc = ps ? readConstants(psConstants.data, ps->entry->floatConstantMask, 224, true)
                  : std::make_pair(uint64_t(0), std::string());
    TraceLog("  consts vs {:016x} ps {:016x}{} |{}", vsc.first, psc.first, psc.second, vsc.second);
  }
  DrawRecord record;
  record.pipeline = pipeline;
  for (uint32_t i = 0; i < targetCount; i++) {
    record.blendConstants |= UsesBlendConstants(key.blendControls[i]);
  }
  if (record.blendConstants) {
    for (uint32_t i = 0; i < 4; i++) {
      uint32_t bits = Register(device, 0x2105 + i);
      std::memcpy(&record.blendColor[i], &bits, sizeof(bits));
    }
  }
  record.vertexShader = vs->entry->hash;
  record.pixelShader = ps ? ps->entry->hash : 0;
  record.memExport = memExport;
  record.interpIndex = interpIndex;
  g_frameMemExport |= memExport;
  std::copy(targets, targets + targetCount, record.targets);
  record.targetCount = targetCount;
  record.depth = depth;
  record.viewport = viewport;
  record.scissor = RenderRect(0, 0, int32_t(targetWidth), int32_t(targetHeight));
  // The game's scissor (D3D's SetScissorRect, while D3DRS_SCISSORTESTENABLE
  // is set) in guest pixels: the HUD clips gauges with it.
  if (guest::Load32(device + kScissorEnable)) {
    auto edge = [&](uint32_t offset, float limit) {
      // (rounded as HostCoord: half pixels down)
      float at = std::floor(float(int32_t(guest::Load32(device + kScissorRect + offset))) * scale);
      return int32_t(std::clamp(at, 0.0f, limit));
    };
    int32_t left = edge(0, targetWidth), top = edge(4, targetHeight);
    // An inverted rect clips everything, as an empty one.
    record.scissor = RenderRect(left, top, std::max(left, edge(8, targetWidth)),
                                std::max(top, edge(12, targetHeight)));
  }
  bool hudScissorOn = false;
  if (g_hudTarget && target == g_hudTarget) {
    static const bool hudLog = std::getenv("GBMP_HUD_LOG") != nullptr;
    if (hudLog) {
      static std::unordered_set<uint64_t> seen;
      const uint64_t key = XXH3_64bits_withSeed(&hudTexture, 4, (vs->entry->hash * 31) ^ (ps ? ps->entry->hash : 0));
      if (seen.insert(key).second) {
        REXLOG_INFO("gbmp-hud: vs {:016X} ps {:016X} tex {:08X} {}x{} prim {} count {} inline {} vp {} {} {} {}",
                    vs->entry->hash, ps ? ps->entry->hash : 0, hudTexture, hudTextureSize >> 16,
                    hudTextureSize & 0xFFFF, primitive, count, inlineData != nullptr, record.viewport.x,
                    record.viewport.y, record.viewport.width, record.viewport.height);
      }
    }
    const float sx = aspect::SqueezeX();
    // (a scissor over the whole screen clips nothing: as none)
    hudScissorOn =
        guest::Load32(device + kScissorEnable) != 0 &&
        !(int32_t(guest::Load32(device + kScissorRect)) <= 0 && int32_t(guest::Load32(device + kScissorRect + 4)) <= 0 &&
          int32_t(guest::Load32(device + kScissorRect + 8)) >= 1280 &&
          int32_t(guest::Load32(device + kScissorRect + 12)) >= 720);
    if (sx != 1.0f) {
      const float cx = targetWidth * 0.5f;
      if (ps && ps->entry->hash == kGogglesFramePixelShader) {
        record.pillarLeft = int32_t(std::floor(cx - cx * sx));
        record.pillarRight = int32_t(std::ceil(cx + cx * sx));
      }
      record.viewport.x = cx + (record.viewport.x - cx) * sx;
      record.viewport.width *= sx;
      // (the game's scissor with its pieces; none or the whole screen: the whole target, so labels the
      // wider view puts past the game's 1280 pixels, and full-screen overlays, are not cut)
      if (hudScissorOn) {
        record.scissor.left = int32_t(std::floor(cx + (float(record.scissor.left) - cx) * sx));
        record.scissor.right = int32_t(std::ceil(cx + (float(record.scissor.right) - cx) * sx));
      }
    }
  }
  record.pushConstants[0] = vsConstants.address;
  record.pushConstants[1] = psConstants.address;
  record.pushConstants[2] = sharedUpload.address;
  record.indexed = indexed;
  record.indexView = indexView;
  record.drawCount = drawCount;
  record.startVertex = startVertex;
  if (inlineData) {
    g_pendingDraw = PendingDraw{std::move(record), *inlineData,
                                widenHeader ? g_menuHeader.widthScale : 1.0f, movieQuad};
    g_pendingDraw->hud = g_hudTarget && target == g_hudTarget;
    g_pendingDraw->hudScissor = hudScissorOn;
    g_pendingDraw->hudPrimitive = primitive;
    g_pendingDraw->hudPs = ps ? ps->entry->hash : 0;
  } else {
    SubmitDraw(record);
    // gbmp: FSR: a draw into the scene's depth that writes it, with c0..c3: drawn again for its own motion
    // (FsrDrawObjects) if it moved
    if (fsrDepth && !memExport && (key.depthControl & 0x6) == 0x6 && (vs->entry->floatConstantMask[0] & 0xF) == 0xF &&
        FsrObjectMotionOn()) {
      FsrNoteObject(record, key, vertexShader, vsSource, shared.vertexFetch[95][0], count,
                    FsrSkinned(vs->entry->floatConstantMask));
    }
  }
  // gbmp: the final composite: FXAA / CAS on its target before the HUD, once it is drawn. It is an
  // inline draw (BeginVertices: the game writes its vertices after the call), so it is drawn at the
  // next hooked call (FlushPendingDraw) and the passes follow it there. (Flushing it here drew it with
  // the last frame's vertices: the picture's colours changed whenever CAS or FXAA was on.)
  if (ps && ps->entry->hash == kFinalCompositePixelShader && target) {
    g_hudTarget = target;
  }
  if (ps && ps->entry->hash == kFinalCompositePixelShader && target && PostActive()) {
    if (inlineData && g_pendingDraw) {
      g_pendingDraw->postTarget = target;
    } else {
      RunPostEffects(*target);
    }
  }
}

// Present ---------------------------------------------------------------------

// F7's pictures: the front buffer copied to a readback buffer, written once
// the GPU is done with it (at the next present).
struct TracePicture {
  std::unique_ptr<RenderBuffer> buffer;
  uint64_t size = 0;
  std::string path;
  uint32_t width = 0, height = 0, rowWidth = 0;
  RenderFormat format = RenderFormat::UNKNOWN;
  bool pending = false;
};
TracePicture g_tracePicture;

// gbmp: F12's picture: the front buffer (after the post effects, before the overlays) copied to a
// readback buffer in the frame's command list, read once that frame's fence has been waited for (its
// slot used again, NUM_FRAMES presents later: no wait of its own), then written on a thread of its own.
struct ScreenshotCopy {
  std::unique_ptr<RenderBuffer> buffer;
  uint64_t size = 0;
  uint32_t width = 0, height = 0, rowWidth = 0;
  bool wide = false;
  bool pending = false;
  uint32_t frame = 0;          // the slot its copy was recorded in
  uint32_t presentsLeft = 0;   // until that slot has been waited for
};
ScreenshotCopy g_screenshot;

void ScreenshotFrame(HostTexture* frontBuffer) {
  ScreenshotCopy& shot = g_screenshot;
  if (shot.pending) {
    if (shot.presentsLeft > 0) shot.presentsLeft--;
    if (shot.presentsLeft == 0 && !g_commandListPending[shot.frame]) {
      shot.pending = false;
      const uint32_t texel = shot.wide ? 8 : 4;
      const auto* data = static_cast<const uint8_t*>(shot.buffer->map());
      if (data) {
        std::vector<uint8_t> pixels(data, data + size_t(shot.rowWidth) * shot.height * texel);
        shot.buffer->unmap();
        gbmp::nr::SaveScreenshot(std::move(pixels), shot.width, shot.height, shot.rowWidth, shot.wide, g_gammaCpu);
      }
    }
    return;  // (F12 again while one is on its way: ignored)
  }
  if (!g_screenshotRequest.exchange(false) || !gbmp::nr::ScreenshotsEnabled()) {
    return;
  }
  if (!frontBuffer || frontBuffer->samples != RenderSampleCount::COUNT_1 ||
      (frontBuffer->format != RenderFormat::R8G8B8A8_UNORM && frontBuffer->format != RenderFormat::R16G16B16A16_UNORM)) {
    REXLOG_WARN("video: no screenshot: the front buffer is {}", frontBuffer ? "not a plain colour picture" : "missing");
    return;
  }
  const bool wide = frontBuffer->format == RenderFormat::R16G16B16A16_UNORM;
  const uint32_t rowWidth = (frontBuffer->width + 63) & ~63u;
  const uint64_t size = uint64_t(rowWidth) * frontBuffer->height * (wide ? 8 : 4);
  if (!shot.buffer || shot.size < size) {
    shot.buffer = g_device->createBuffer(RenderBufferDesc::ReadbackBuffer(size));
    shot.size = shot.buffer ? size : 0;
  }
  if (!shot.buffer) return;
  shot.width = frontBuffer->width, shot.height = frontBuffer->height;
  shot.rowWidth = rowWidth, shot.wide = wide;
  Transition(*frontBuffer, RenderTextureLayout::COPY_SOURCE);
  CommandList()->copyTextureRegion(
      RenderTextureCopyLocation::PlacedFootprint(shot.buffer.get(), frontBuffer->format, frontBuffer->width,
                                                 frontBuffer->height, 1, rowWidth),
      RenderTextureCopyLocation::Subresource(frontBuffer->texture.get()));
  shot.pending = true;
  shot.frame = g_frame;
  shot.presentsLeft = NUM_FRAMES;
}

// One in four pixels each way, as a PPM.
void WriteTracePicture() {
  TracePicture& picture = g_tracePicture;
  picture.pending = false;
  bool wide = picture.format == RenderFormat::R16G16B16A16_UNORM;
  uint32_t texel = wide ? 8 : 4;
  const auto* data = static_cast<const uint8_t*>(picture.buffer->map());
  FILE* file = data ? std::fopen(picture.path.c_str(), "wb") : nullptr;
  if (file) {
    // NG2_TRACE_PICTURE_STEP=<n>: every n-th pixel kept (4; 1 for the whole picture)
    static const uint32_t kStep = [] {
      const char* v = std::getenv("NG2_TRACE_PICTURE_STEP");
      return v ? uint32_t(std::clamp(std::atoi(v), 1, 16)) : 4u;
    }();
    uint32_t width = picture.width / kStep, height = picture.height / kStep;
    fmt::print(file, "P6\n{} {}\n255\n", width, height);
    std::vector<uint8_t> row(width * 3);
    for (uint32_t y = 0; y < height; y++) {
      for (uint32_t x = 0; x < width; x++) {
        const uint8_t* at = data + (size_t(y * kStep) * picture.rowWidth + x * kStep) * texel;
        for (uint32_t c = 0; c < 3; c++) {
          row[x * 3 + c] = wide ? at[c * 2 + 1] : at[c];  // the high byte of a 16-bit channel
        }
      }
      std::fwrite(row.data(), 1, row.size(), file);
    }
    std::fclose(file);
  }
  if (data) {
    picture.buffer->unmap();
  }
}

// F7's memory: every readable mapping inside guest memory, as records of
// <guest address u32><size u32><bytes>, zstd-compressed, for finding what the
// game held in the traced frame. The mappings come from /proc/self/maps on
// Linux and VirtualQuery on Windows.
void WriteTraceMemory(const std::string& path) {
  uintptr_t low = reinterpret_cast<uintptr_t>(guest::Virtual(0));
  uintptr_t high = low + 0x100000000ull;
  FILE* file = std::fopen(path.c_str(), "wb");
  if (!file) {
    return;
  }
  ZSTD_CCtx* zstd = ZSTD_createCCtx();
  ZSTD_CCtx_setParameter(zstd, ZSTD_c_compressionLevel, 1);
  std::vector<uint8_t> out(ZSTD_CStreamOutSize());
  auto write = [&](const void* data, size_t size, ZSTD_EndDirective end) {
    ZSTD_inBuffer in{data, size, 0};
    size_t left;
    do {
      ZSTD_outBuffer o{out.data(), out.size(), 0};
      left = ZSTD_compressStream2(zstd, &o, &in, end);
      std::fwrite(out.data(), 1, o.pos, file);
    } while (!ZSTD_isError(left) && (in.pos < in.size || (end == ZSTD_e_end && left)));
  };
  // One readable range [a, b), clipped to guest memory, in records of up to 16 MB.
  auto range = [&](uintptr_t a, uintptr_t b) {
    uintptr_t start = std::max<uintptr_t>(a, low), end = std::min<uintptr_t>(b, high);
    for (uintptr_t at = start; at < end; at += 0x1000000) {
      uint32_t header[2] = {uint32_t(at - low), uint32_t(std::min<uintptr_t>(end - at, 0x1000000))};
      write(header, sizeof(header), ZSTD_e_continue);
      write(reinterpret_cast<const void*>(at), header[1], ZSTD_e_continue);
    }
  };
#if defined(_WIN32)
  for (uintptr_t at = low; at < high;) {
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof(info))) {
      break;
    }
    uintptr_t end = reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize;
    constexpr DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                                PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    bool readable = info.State == MEM_COMMIT && !(info.Protect & PAGE_GUARD) && (info.Protect & kReadable);
    if (readable) {
      range(at, end);
    }
    at = std::max(end, at + 0x1000);
  }
#else
  FILE* maps = std::fopen("/proc/self/maps", "r");
  char line[512];
  while (maps && std::fgets(line, sizeof(line), maps)) {
    unsigned long a = 0, b = 0;
    char perms[8] = {};
    if (std::sscanf(line, "%lx-%lx %7s", &a, &b, perms) == 3 && perms[0] == 'r') {
      range(a, b);
    }
  }
  if (maps) {
    std::fclose(maps);
  }
#endif
  write(nullptr, 0, ZSTD_e_end);
  std::fclose(file);
  ZSTD_freeCCtx(zstd);
}

// The trace's start, end and pictures, at each present.
void TraceFrame(HostTexture* frontBuffer) {
  if (g_tracePicture.pending) {
    WaitForGPU();
    WriteTracePicture();
  }
  bool opened = false;
  if (g_traceRequest.exchange(false) && !g_traceFile) {
    opened = true;
    const char* home = std::getenv("HOME");
#if defined(_WIN32)
    if (!home) {
      home = std::getenv("USERPROFILE");  // (C:\Users\<you>; HOME is rarely set there)
    }
#endif
    for (int n = 1; n < 1000 && !g_traceFile; n++) {
      g_traceDir = fmt::format("{}/ng2-trace-{}", home ? home : ".", n);
      std::error_code error;
      if (std::filesystem::create_directory(g_traceDir, error)) {
        g_traceFile = std::fopen((g_traceDir + "/draws.txt").c_str(), "w");
      }
    }
    const char* frames = std::getenv("NG2_TRACE_FRAMES");
    g_traceLeft = frames ? std::max(std::atoi(frames), 1) : 60;
    g_traceFrames = 0;
    REXLOG_INFO("video: tracing {} frames to {}", g_traceLeft, g_traceDir);
    if (g_traceFile && !std::getenv("NG2_TRACE_NOMEMORY") && !TracePicturesOnly()) {
      WriteTraceMemory(fmt::format("{}/memory-{}.zst", g_traceDir, g_frameCount));
      g_traceConstants = std::fopen(fmt::format("{}/vs-constants-{}.bin", g_traceDir, g_frameCount).c_str(), "wb");
      if (TraceAllConstants()) {
        g_tracePsConstants = std::fopen(fmt::format("{}/ps-constants-{}.bin", g_traceDir, g_frameCount).c_str(), "wb");
      }
    }
  } else if (g_traceConstants && !TraceAllConstants()) {
    std::fclose(g_traceConstants);  // the first frame's only
    g_traceConstants = nullptr;
  }
  if (!g_traceFile) {
    return;
  }
  TraceLog("present frame {}", g_frameCount);
  std::fflush(g_traceFile);  // quitting doesn't flush stdio
  static const int pictureEvery = [] {  // NG2_TRACE_PICTURES=<n>: a picture every n frames (10)
    const char* v = std::getenv("NG2_TRACE_PICTURES");
    return v ? std::max(std::atoi(v), 0) : 10;  // (0: none)
  }();
  if (pictureEvery > 0 && g_traceFrames++ % pictureEvery == 0 && frontBuffer && frontBuffer->samples == RenderSampleCount::COUNT_1 &&
      (frontBuffer->format == RenderFormat::R8G8B8A8_UNORM ||
       frontBuffer->format == RenderFormat::R16G16B16A16_UNORM)) {
    TracePicture& picture = g_tracePicture;
    uint32_t texel = frontBuffer->format == RenderFormat::R16G16B16A16_UNORM ? 8 : 4;
    uint32_t rowWidth = (frontBuffer->width + 63) & ~63u;
    uint64_t size = uint64_t(rowWidth) * frontBuffer->height * texel;
    if (!picture.buffer || picture.size < size) {
      picture.buffer = g_device->createBuffer(RenderBufferDesc::ReadbackBuffer(size));
      picture.size = picture.buffer ? size : 0;
    }
    if (picture.buffer) {  // (none if it couldn't be made: no picture this time)
      picture.path = fmt::format("{}/frame-{}.ppm", g_traceDir, g_frameCount);
      picture.width = frontBuffer->width, picture.height = frontBuffer->height;
      picture.rowWidth = rowWidth, picture.format = frontBuffer->format;
      Transition(*frontBuffer, RenderTextureLayout::COPY_SOURCE);
      CommandList()->copyTextureRegion(
          RenderTextureCopyLocation::PlacedFootprint(picture.buffer.get(), frontBuffer->format,
                                                     frontBuffer->width, frontBuffer->height, 1,
                                                     rowWidth),
          RenderTextureCopyLocation::Subresource(frontBuffer->texture.get()));
      picture.pending = true;
    }
  }
  // The frame starting now is traced: the count drops at the presents that end traced frames.
  if (!opened && --g_traceLeft <= 0) {
    std::fclose(g_traceFile);
    g_traceFile = nullptr;
    for (FILE** f : {&g_traceConstants, &g_tracePsConstants}) {
      if (*f) {
        std::fclose(*f);
        *f = nullptr;
      }
    }
    REXLOG_INFO("video: trace done: {}", g_traceDir);
  }
}

// A bitmap overlay (the menu, the FPS counter) on the GPU: made at its size, uploaded when its serial
// changed. Before the frame's render pass (it records a copy).
HostTexture* UploadOverlay(std::unique_ptr<HostTexture>& texture, const std::vector<uint8_t>& rgba, uint32_t width,
                           uint32_t height, uint64_t serial, uint64_t& uploaded) {
  if (rgba.empty() || !width || !height) {
    return nullptr;
  }
  if (texture && (texture->width != width || texture->height != height)) {
    g_garbage[g_frame].push_back(std::move(texture));
  }
  if (!texture) {
    texture = std::make_unique<HostTexture>();
    texture->width = width;
    texture->height = height;
    texture->format = RenderFormat::R8G8B8A8_UNORM;
    texture->texture =
        g_device->createTexture(RenderTextureDesc::Texture2D(width, height, 1, RenderFormat::R8G8B8A8_UNORM));
    if (!texture->texture) {
      texture.reset();
      return nullptr;
    }
    SetDescriptor(*texture);
    uploaded = 0;
  }
  if (uploaded != serial) {
    uploaded = serial;
    uint32_t rowBytes = width * 4;
    uint32_t pitch = (rowBytes + 255) & ~255u;
    Upload upload = AllocateCopySource(uint64_t(pitch) * height, 512);
    for (uint32_t y = 0; y < height; y++) {
      std::memcpy(upload.data + uint64_t(y) * pitch, rgba.data() + uint64_t(y) * rowBytes, rowBytes);
    }
    Transition(*texture, RenderTextureLayout::COPY_DEST);
    CommandList()->copyTextureRegion(
        RenderTextureCopyLocation::Subresource(texture->texture.get()),
        RenderTextureCopyLocation::PlacedFootprint(upload.buffer, RenderFormat::R8G8B8A8_UNORM, width, height, 1,
                                                   pitch / 4, upload.offset));
  }
  Transition(*texture, RenderTextureLayout::SHADER_READ);
  return texture->descriptor ? texture.get() : nullptr;
}

// gbmp: the FPS counter in the window's top-right corner (gbmp.nr_fps, the F8 menu's check box): the
// game's frames a second (presents) and their average time, over half a second.
std::atomic<bool> g_fpsShown{true};
// gbmp: the peers' round trips under the counter (the F8 menu's Ping check box, saved as ping).
std::atomic<bool> g_pingShown{true};
struct FpsCounter {
  std::chrono::steady_clock::time_point since{};
  uint32_t frames = 0;
  int32_t fps10 = -1;    // frames a second x 10, as shown
  int32_t ms10 = 0;      // ms a frame x 10
  uint32_t scale = 0;
  std::vector<uint8_t> rgba;
  uint32_t width = 0, height = 0;
  uint64_t serial = 0, uploaded = 0;
  std::unique_ptr<HostTexture> texture;
  int32_t x = 0, y = 0;
  // gbmp: one row per peer with game traffic: gamertag and round trip (gbmp_transport PeerPings).
  std::vector<gbmp::net::PeerPing> pings;
};
FpsCounter g_fps;
constexpr int32_t kFpsWidth = 150, kFpsHeight = 30, kPingWidth = 210, kPingRow = 20, kPingRowsMax = 7;
std::atomic<int32_t> g_fpsHeightUnits{kFpsHeight};  // the counter's height (unscaled), for the F8 menu under it

bool SamePings(const std::vector<gbmp::net::PeerPing>& a, const std::vector<gbmp::net::PeerPing>& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); i++)
    if (a[i].name != b[i].name || a[i].ms != b[i].ms) return false;
  return true;
}

void RenderFpsBitmap(FpsCounter& counter) {
  const int32_t s = int32_t(counter.scale);
  const int32_t rows = int32_t(std::min<size_t>(counter.pings.size(), kPingRowsMax));
  const int32_t w = (rows ? kPingWidth : kFpsWidth) * s, h = (kFpsHeight + rows * kPingRow + (rows ? 4 : 0)) * s;
  g_fpsHeightUnits = kFpsHeight + rows * kPingRow + (rows ? 4 : 0);
  BITMAPINFO info = {};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = w;
  info.bmiHeader.biHeight = -h;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
  if (!bitmap || !bits) {
    if (dc) DeleteDC(dc);
    return;
  }
  HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
  RECT all = {0, 0, w, h};
  HBRUSH brush = CreateSolidBrush(RGB(22, 22, 28));
  FillRect(dc, &all, brush);
  DeleteObject(brush);
  auto makeFont = [&](int32_t size, int weight) {
    return CreateFontW(-size * s, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
  };
  HFONT big = makeFont(18, FW_SEMIBOLD), smallFont = makeFont(13, FW_NORMAL);
  HGDIOBJ oldFont = SelectObject(dc, big);
  SetBkMode(dc, TRANSPARENT);
  const int32_t fps = (counter.fps10 + 5) / 10;
  const COLORREF color = fps >= 55 ? RGB(120, 230, 130) : fps >= 30 ? RGB(240, 210, 90) : RGB(250, 110, 100);
  wchar_t text[32];
  swprintf(text, 32, L"%d FPS", fps);
  SetTextColor(dc, color);
  TextOutW(dc, 10 * s, 4 * s, text, int(wcslen(text)));
  if (LightAtlasMode() == 2) {
    swprintf(text, 32, L"atlas %s", g_lightAtlasBlinkScaled.load() ? L"2x" : L"1x");
  } else {
    swprintf(text, 32, L"%.1f ms", counter.ms10 / 10.0);
  }
  SelectObject(dc, smallFont);
  SetTextColor(dc, RGB(190, 190, 200));
  SIZE size = {};
  GetTextExtentPoint32W(dc, text, int(wcslen(text)), &size);
  TextOutW(dc, w - 10 * s - size.cx, 8 * s, text, int(wcslen(text)));
  // gbmp: peers' round trips, one row each: gamertag left, ms right (green / yellow / red).
  for (int32_t r = 0; r < rows; r++) {
    const gbmp::net::PeerPing& p = counter.pings[size_t(r)];
    const int32_t y = (kFpsHeight + 2 + r * kPingRow) * s;
    std::wstring name(p.name.begin(), p.name.end());
    SetTextColor(dc, RGB(200, 200, 210));
    TextOutW(dc, 10 * s, y, name.c_str(), int(name.size()));
    if (p.ms < 0) {
      swprintf(text, 32, L"-- ms");
      SetTextColor(dc, RGB(150, 150, 160));
    } else {
      if (p.ms < 1) swprintf(text, 32, L"<1 ms"); else swprintf(text, 32, L"%d ms", p.ms);
      SetTextColor(dc, p.ms < 80 ? RGB(120, 230, 130) : p.ms < 150 ? RGB(240, 210, 90) : RGB(250, 110, 100));
    }
    GetTextExtentPoint32W(dc, text, int(wcslen(text)), &size);
    TextOutW(dc, w - 10 * s - size.cx, y, text, int(wcslen(text)));
  }
  GdiFlush();
  counter.width = uint32_t(w);
  counter.height = uint32_t(h);
  counter.rgba.resize(size_t(w) * h * 4);
  const uint8_t* source = static_cast<const uint8_t*>(bits);
  for (size_t i = 0; i < size_t(w) * h; i++) {
    counter.rgba[i * 4 + 0] = source[i * 4 + 2];
    counter.rgba[i * 4 + 1] = source[i * 4 + 1];
    counter.rgba[i * 4 + 2] = source[i * 4 + 0];
    counter.rgba[i * 4 + 3] = 210;
  }
  SelectObject(dc, oldFont);
  SelectObject(dc, oldBitmap);
  DeleteObject(big);
  DeleteObject(smallFont);
  DeleteObject(bitmap);
  DeleteDC(dc);
  counter.serial++;
}

// Called once a frame at present: counts it; the counter on the GPU when it is shown, else null.
HostTexture* FpsTexture(uint32_t swapWidth, uint32_t swapHeight) {
  FpsCounter& counter = g_fps;
  auto now = std::chrono::steady_clock::now();
  if (counter.since.time_since_epoch().count() == 0) {
    counter.since = now;
  }
  counter.frames++;
  double elapsed = std::chrono::duration<double>(now - counter.since).count();
  bool changed = false;
  if (elapsed >= 0.5) {
    int32_t fps10 = int32_t(std::lround(double(counter.frames) / elapsed * 10.0));
    int32_t ms10 = int32_t(std::lround(elapsed * 1000.0 / double(counter.frames) * 10.0));
    changed = fps10 / 10 != counter.fps10 / 10 || ms10 != counter.ms10;
    std::vector<gbmp::net::PeerPing> pings;
    if (g_pingShown.load()) pings = gbmp::net::PeerPings();
    if (!SamePings(pings, counter.pings)) {
      counter.pings = std::move(pings);
      changed = true;
    }
    counter.fps10 = fps10;
    counter.ms10 = ms10;
    counter.frames = 0;
    counter.since = now;
  }
  if (!g_fpsShown.load() || !g_device || !swapWidth || !swapHeight || counter.fps10 < 0) {
    return nullptr;
  }
  uint32_t scale = std::max(1u, swapHeight / 720);
  counter.x = std::max(0, int32_t(swapWidth) - int32_t(((counter.pings.empty() ? kFpsWidth : kPingWidth) + 16) * scale));
  counter.y = int32_t(16 * scale);
  static int atlasShown = -1;  // (blink: the label changes with it)
  if (LightAtlasMode() == 2 && atlasShown != g_lightAtlasBlinkScaled.load()) {
    atlasShown = g_lightAtlasBlinkScaled.load();
    changed = true;
  }
  if (changed || scale != counter.scale || counter.rgba.empty()) {
    counter.scale = scale;
    RenderFpsBitmap(counter);
  }
  return UploadOverlay(counter.texture, counter.rgba, counter.width, counter.height, counter.serial,
                       counter.uploaded);
}

// gbmp: while the listed pipelines (the seed) are still being made in the background, after the first second
// (with the driver's cache warm they take a fraction of one): a notice at the bottom left with the count, so
// the stutter of a first start after an update or a new driver is explained. Gone when the last is made.
struct ShaderNotice {
  uint32_t made = 0, total = 0;  // as drawn
  uint32_t scale = 0;
  std::chrono::steady_clock::time_point checked{};
  bool shown = false;
  std::vector<uint8_t> rgba;
  uint32_t width = 0, height = 0;
  uint64_t serial = 0, uploaded = 0;
  std::unique_ptr<HostTexture> texture;
  int32_t x = 0, y = 0;
};
ShaderNotice g_shaderNotice;
constexpr int32_t kNoticeWidth = 420, kNoticeHeight = 46;

void RenderShaderNoticeBitmap(ShaderNotice& n) {
  const int32_t s = int32_t(n.scale);
  const int32_t w = kNoticeWidth * s, h = kNoticeHeight * s;
  BITMAPINFO info = {};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = w;
  info.bmiHeader.biHeight = -h;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
  if (!bitmap || !bits) {
    if (dc) DeleteDC(dc);
    return;
  }
  HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
  RECT all = {0, 0, w, h};
  HBRUSH brush = CreateSolidBrush(RGB(22, 22, 28));
  FillRect(dc, &all, brush);
  DeleteObject(brush);
  // A progress line along the bottom edge.
  const int32_t done = n.total ? int32_t(int64_t(w) * n.made / n.total) : 0;
  RECT bar = {0, h - 3 * s, done, h};
  brush = CreateSolidBrush(RGB(86, 156, 255));
  FillRect(dc, &bar, brush);
  DeleteObject(brush);
  auto makeFont = [&](int32_t size, int weight) {
    return CreateFontW(-size * s, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
  };
  HFONT big = makeFont(15, FW_SEMIBOLD), smallFont = makeFont(12, FW_NORMAL);
  HGDIOBJ oldFont = SelectObject(dc, big);
  SetBkMode(dc, TRANSPARENT);
  wchar_t text[96];
  swprintf(text, 96, L"Preparing shaders  %u / %u", n.made, n.total);
  SetTextColor(dc, RGB(235, 235, 240));
  TextOutW(dc, 10 * s, 5 * s, text, int(wcslen(text)));
  SelectObject(dc, smallFont);
  SetTextColor(dc, RGB(170, 170, 180));
  const wchar_t* note = L"Once after an update or a new video driver: short stutters until done";
  TextOutW(dc, 10 * s, 24 * s, note, int(wcslen(note)));
  GdiFlush();
  n.width = uint32_t(w);
  n.height = uint32_t(h);
  n.rgba.resize(size_t(w) * h * 4);
  const uint8_t* source = static_cast<const uint8_t*>(bits);
  for (size_t i = 0; i < size_t(w) * h; i++) {
    n.rgba[i * 4 + 0] = source[i * 4 + 2];
    n.rgba[i * 4 + 1] = source[i * 4 + 1];
    n.rgba[i * 4 + 2] = source[i * 4 + 0];
    n.rgba[i * 4 + 3] = 220;
  }
  SelectObject(dc, oldFont);
  SelectObject(dc, oldBitmap);
  DeleteObject(big);
  DeleteObject(smallFont);
  DeleteObject(bitmap);
  DeleteDC(dc);
  n.serial++;
}

// Once a frame at present: the notice on the GPU while the background making lasts, else null.
HostTexture* ShaderNoticeTexture(uint32_t swapWidth, uint32_t swapHeight) {
  ShaderNotice& n = g_shaderNotice;
  const auto now = std::chrono::steady_clock::now();
  if (now - n.checked >= std::chrono::milliseconds(250)) {  // the count, four times a second
    n.checked = now;
    uint32_t left = 0, total = 0;
    std::chrono::steady_clock::time_point start;
    {
      std::lock_guard lock(g_pipelineWorkers.mutex);
      left = uint32_t(g_earlyBatch.size());
      total = g_earlyBatchCount;
      start = g_earlyBatchStart;
    }
    const bool show = left != 0 && total != 0 && now - start >= std::chrono::seconds(1);
    const uint32_t made = total - std::min(left, total);
    if (show != n.shown || made != n.made || total != n.total) {
      n.shown = show;
      n.made = made;
      n.total = total;
      n.rgba.clear();  // drawn again
    }
  }
  if (!n.shown || !g_device || !swapWidth || !swapHeight) {
    return nullptr;
  }
  const uint32_t scale = std::max(1u, swapHeight / 720);
  n.x = int32_t(16 * scale);
  n.y = std::max(0, int32_t(swapHeight) - int32_t((kNoticeHeight + 16) * scale));
  if (scale != n.scale || n.rgba.empty()) {
    n.scale = scale;
    RenderShaderNoticeBitmap(n);
  }
  return UploadOverlay(n.texture, n.rgba, n.width, n.height, n.serial, n.uploaded);
}

// gbmp: achievement toasts (gbmp::nr::PushAchievementToast, from the SDK's unlock notification on the
// unlocking thread), one after another, with the unlock sound, for kToastSeconds each. toast_bitmap.cpp
// draws and places them (the SDK's slide toast or a PS3 trophy notification); the picture is drawn again
// every frame while it animates, then once more at rest.
// Several unlocks at once come one by one with a 1 s pause between them.
std::mutex g_toastMutex;
// Each with the time it may be shown: an unlock shows up a little after it happens (as on the consoles),
// 1 s with the Xbox 360 look, 3 s with the PS3 one.
struct QueuedToast {
  gbmp::nr::ToastText text;
  std::chrono::steady_clock::time_point due;
};
std::deque<QueuedToast> g_toastQueue;
struct ToastOverlay {
  bool active = false;
  std::chrono::steady_clock::time_point shownAt{};
  gbmp::nr::ToastText text;
  float scale = 0.0f;
  bool atRest = false;  // the picture drawn after the animation
  std::vector<uint8_t> rgba;
  uint32_t width = 0, height = 0;
  uint64_t serial = 0, uploaded = 0;
  std::unique_ptr<HostTexture> texture;
  int32_t x = 0, y = 0;
  uint32_t shownHeight = 0;  // rows above the window's bottom edge
  std::chrono::steady_clock::time_point nextAt{};  // the next toast not before this
};
ToastOverlay g_toast;
constexpr int64_t kToastGapMs = 1000;  // pause between two toasts

HostTexture* ToastTexture(uint32_t swapWidth, uint32_t swapHeight) {
  ToastOverlay& t = g_toast;
  const auto now = std::chrono::steady_clock::now();
  if (t.active && std::chrono::duration<float>(now - t.shownAt).count() >= gbmp::nr::kToastSeconds) {
    t.active = false;
    t.nextAt = now + std::chrono::milliseconds(kToastGapMs);
  }
  if (!t.active) {
    std::lock_guard lock(g_toastMutex);
    if (g_toastQueue.empty() || now < t.nextAt || now < g_toastQueue.front().due) {
      return nullptr;
    }
    t.text = std::move(g_toastQueue.front().text);
    g_toastQueue.pop_front();
    t.active = true;
    t.shownAt = now;
    t.scale = 0.0f;  // draw again
    gbmp::nr::PlayToastSound(t.text);
  }
  if (!g_device || !swapWidth || !swapHeight) {
    return nullptr;
  }
  const float age = std::chrono::duration<float>(now - t.shownAt).count();
  const float scale = float(swapHeight) / 720.0f;
  const bool animating = gbmp::nr::ToastAnimating(t.text, age);
  if (scale != t.scale || t.rgba.empty() || animating || !t.atRest) {
    t.scale = scale;
    t.atRest = !animating;
    if (!gbmp::nr::RenderToastBitmap(t.text, scale, animating ? age : gbmp::nr::kToastRestAge, t.rgba, t.width,
                                     t.height)) {
      t.active = false;
      return nullptr;
    }
    t.serial++;
  }
  if (!gbmp::nr::PlaceToast(t.text, age, swapWidth, swapHeight, t.width, t.height, t.x, t.y) ||
      t.y >= int32_t(swapHeight)) {
    return nullptr;
  }
  t.shownHeight = std::min(t.height, uint32_t(int32_t(swapHeight) - t.y));
  return UploadOverlay(t.texture, t.rgba, t.width, t.height, t.serial, t.uploaded);
}

// gbmp: the F8 menu's choices kept between starts, in <exe dir>\GBReconnected_graphics.toml (UseGraphicsFile).
// Read at the start over the gbmp.nr_* defaults (not over those given on the command line), written
// whenever the menu changes something (a slider when it is let go).
std::filesystem::path g_graphicsFile;
// gbmp: the frame limit (60; 30 only from the command line), applied by the handler nr_window.cpp gives (the engine's own lock,
// gbmp.native_hz, or gbmp.render_fps with decouple).
std::atomic<int32_t> g_frameLimit{60};
std::function<void(int32_t)> g_frameLimitHandler;

constexpr const char* kAspectNames[] = {"16:9", "21:9", "32:9", "window"};
// gbmp: V-Sync (the present_mode cvar: gbmp.nr_present_mode, the F8 menu): Vulkan's Immediate, FIFO, Mailbox and
// FIFO relaxed. The game's speed does not depend on it (the engine's own 60 Hz lock).
constexpr const char* kPresentModeNames[] = {"off", "on", "mailbox", "adaptive"};
// The modes the display's surface offers (bits; set once the swapchain is there). FIFO always is.
std::atomic<uint32_t> g_presentModesOffered{0xF};
// The mode in use: the chosen one, or FIFO where it isn't offered.
int32_t EffectivePresentMode() {
  const int32_t mode = std::clamp(REXCVAR_GET(present_mode), 0, 3);
  return g_presentModesOffered.load(std::memory_order_relaxed) >> mode & 1 ? mode : 1;
}

void SaveGraphicsFile() {
  if (g_graphicsFile.empty()) {
    return;
  }
  std::string text = fmt::format(
      "# gbmp graphics options, written by the F8 menu. --gbmp.nr_* options on the command line win over these.\n"
      "ao = {}\nao_quality = {}\nao_strength = {:.2f}\ncas = {}\ncas_sharpness = {:.2f}\n"
      "fxaa = {}\nfxaa_quality = {}\nsmaa = {}\nsmaa_quality = {}\nmsaa = {}\nmsaa_samples = {}\n"
      "fsr = {}\nupscaler = \"{}\"\ndlss_preset = \"{}\"\nfsr_sharpness = {:.2f}\n"
      "sharpness_dlaa_e = {:.2f}\nsharpness_dlaa_k = {:.2f}\nsharpness_fsr3 = {:.2f}\nsharpness_fsr4 = {:.2f}\n"
      "aspect = \"{}\"\nhud = \"{}\"\nrender_scale = {:g}\nvsync = \"{}\"\nfps = {}\nping = {}\n",
      g_aoOn.load(), std::clamp(g_aoQuality.load(), 1, 3), g_aoStrength.load(), g_casOn.load(),
      g_casSharpness.load(), g_fxaaOn.load(), std::clamp(g_fxaaQuality.load(), 1, 3), g_smaaOn.load(),
      std::clamp(g_smaaQuality.load(), 1, 3),
      REXCVAR_GET(antialiasing) >= 2, g_msaaSamples.load(), g_fsrOn.load(),
      kUpscalerNames[std::clamp(g_upscaler.load(), 0, 2)], gbmp::dlss::PresetLetter() == 'E' ? "E" : "K",
      g_fsrSharpness.load(), g_typeSharpness[0].load(), g_typeSharpness[1].load(), g_typeSharpness[2].load(),
      g_typeSharpness[3].load(),
      kAspectNames[gbmp::aspect::Mode()],
      g_hudEdges.load() ? "edges" : "16:9", ScaleOf(RenderScaleHalves()),
      kPresentModeNames[EffectivePresentMode()], g_fpsShown.load(), g_pingShown.load());
  std::filesystem::path temp = g_graphicsFile;
  temp += ".tmp";
  FILE* file = std::fopen(temp.string().c_str(), "wb");
  if (!file) {
    REXLOG_WARN("video: could not write {}", g_graphicsFile.string());
    return;
  }
  std::fwrite(text.data(), 1, text.size(), file);
  std::fclose(file);
  std::error_code error;
  std::filesystem::rename(temp, g_graphicsFile, error);
  if (error) {
    REXLOG_WARN("video: could not write {}: {}", g_graphicsFile.string(), error.message());
  }
}

void LoadGraphicsFile(const std::filesystem::path& path, uint32_t keep) {
  g_graphicsFile = path;
  // The frame limit: always 60 (the engine's 60 Hz lock) unless the command line set one, with or without this
  // file (the game started without the launcher, which writes it first). The menu's 30 is gone (2026-12-11), an
  // old file's frame_limit = 30 is not taken.
  if (!(keep & kKeepFrameLimit)) {
    g_frameLimit = 60;
    if (g_frameLimitHandler) {
      g_frameLimitHandler(60);
    }
  }
  FILE* file = std::fopen(path.string().c_str(), "rb");
  if (!file) {
    return;  // (none yet: the defaults)
  }
  std::string text;
  char buffer[1024];
  for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), file)) > 0;) {
    text.append(buffer, n);
  }
  std::fclose(file);
  std::unordered_map<std::string, std::string> values;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(start, end - start);
    start = end + 1;
    size_t equals = line.find('=');
    if (line.empty() || line[0] == '#' || equals == std::string::npos) continue;
    auto trim = [](std::string s) {
      size_t a = s.find_first_not_of(" \t\r\"");
      size_t b = s.find_last_not_of(" \t\r\"");
      return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    values[trim(line.substr(0, equals))] = trim(line.substr(equals + 1));
  }
  auto flag = [&](const char* key, bool fallback) {
    auto it = values.find(key);
    return it == values.end() ? fallback : it->second == "true" || it->second == "1";
  };
  auto number = [&](const char* key, double fallback) {
    auto it = values.find(key);
    return it == values.end() ? fallback : std::atof(it->second.c_str());
  };
  if (!(keep & kKeepAo)) {
    g_aoOn = flag("ao", g_aoOn.load());
    g_aoQuality = std::clamp(int32_t(number("ao_quality", g_aoQuality.load())), 1, 3);
    g_aoStrength = float(std::clamp(number("ao_strength", g_aoStrength.load()), 0.0, 1.0));
  }
  if (!(keep & kKeepCas)) {
    g_casOn = flag("cas", g_casOn.load());
    g_casSharpness = float(std::clamp(number("cas_sharpness", g_casSharpness.load()), 0.0, 1.0));
  }
  if (!(keep & kKeepFxaa)) {
    g_fxaaOn = flag("fxaa", g_fxaaOn.load());
    g_fxaaQuality = std::clamp(int32_t(number("fxaa_quality", g_fxaaQuality.load())), 1, 3);
  }
  if (!(keep & kKeepSmaa)) {
    g_smaaOn = flag("smaa", g_smaaOn.load());
    g_smaaQuality = std::clamp(int32_t(number("smaa_quality", g_smaaQuality.load())), 1, 3);
  }
  if (!(keep & kKeepMsaa)) {
    int32_t samples = int32_t(number("msaa_samples", g_msaaSamples.load()));
    samples = samples >= 4 ? 4 : 2;  // (8x is no longer offered: too heavy for most)
    g_msaaSamples = samples;
    REXCVAR_SET(antialiasing, flag("msaa", REXCVAR_GET(antialiasing) >= 2) ? samples : 0);
  }
  if (!(keep & kKeepFps)) {
    g_fpsShown = flag("fps", g_fpsShown.load());
  }
  if (!(keep & kKeepFsr)) {  // gbmp
    g_fsrOn = flag("fsr", g_fsrOn.load());
    for (int32_t type = 0; type < 3; type++) {
      if (values.count("upscaler") && values["upscaler"] == kUpscalerNames[type]) g_upscaler = type;
    }
    if (values.count("dlss_preset")) {
      gbmp::dlss::SetPreset(values["dlss_preset"] == "E" ? 'E' : 'K');
    }
    for (int32_t type = 0; type < 4; type++) {  // (each type's own, else its default)
      const std::string key = std::string("sharpness_") + kNeuralTypeNames[type];
      g_typeSharpness[type] = float(std::clamp(number(key.c_str(), kNeuralSharpnessDefaults[type]), 0.0, 1.0));
    }
    g_fsrSharpness = g_typeSharpness[NeuralType()].load();
  }
  g_pingShown = flag("ping", g_pingShown.load());
  if (!(keep & kKeepAspect) && values.count("aspect")) {
    for (int mode = 0; mode < 4; mode++) {
      if (values["aspect"] == kAspectNames[mode]) gbmp::aspect::SetMode(mode);
    }
  }
  if (values.count("hud")) {
    g_hudEdges = values["hud"] != "16:9";
  }
  if (!(keep & kKeepScale) && values.count("render_scale")) {
    REXCVAR_SET(render_scale, std::clamp(number("render_scale", 1.0), 1.0, 8.0));
  }
  if (!(keep & kKeepPresentMode) && values.count("vsync")) {
    for (int32_t mode : {0, 1, 3}) {  // ("mailbox", saved by 1.2.0's menu: On)
      if (values["vsync"] == kPresentModeNames[mode]) REXCVAR_SET(present_mode, mode);
    }
  }
  REXLOG_INFO("video: graphics options from {}: AO {} q{} {:.2f}, CAS {} {:.2f}, FXAA {} q{}, SMAA {} q{}, MSAA {}, "
              "FPS {}",
              path.string(), g_aoOn.load(), g_aoQuality.load(), g_aoStrength.load(), g_casOn.load(),
              g_casSharpness.load(), g_fxaaOn.load(), g_fxaaQuality.load(), g_smaaOn.load(), g_smaaQuality.load(),
              REXCVAR_GET(antialiasing),
              g_fpsShown.load());
  // FXAA, SMAA, MSAA: one at a time (MSAA kept first, then SMAA).
  if ((g_fxaaOn.load() || g_smaaOn.load()) && REXCVAR_GET(antialiasing) >= 2) {
    g_fxaaOn = false;
    g_smaaOn = false;
    REXLOG_INFO("video: FXAA / SMAA and MSAA both on: MSAA kept");
  }
  if (g_fxaaOn.load() && g_smaaOn.load()) {
    g_fxaaOn = false;
    REXLOG_INFO("video: FXAA and SMAA both on: SMAA kept");
  }
  if (g_fsrOn.load() && (g_fxaaOn.load() || g_smaaOn.load() || REXCVAR_GET(antialiasing) >= 2)) {
    g_fxaaOn = false;
    g_smaaOn = false;
    REXCVAR_SET(antialiasing, 0);
    REXLOG_INFO("video: FSR on: FXAA, SMAA and MSAA off");
  }
  REXLOG_INFO("video: frame limit {}, render scale {}, aspect {}", g_frameLimit.load(), ScaleOf(RenderScaleHalves()),
              kAspectNames[gbmp::aspect::Mode()]);
}

// gbmp: the F8 graphics menu -----------------------------------------------------------
// A small panel in the window's top-right corner (the top-left is where overlays such as RivaTuner's
// sit; under the FPS counter when it is shown): ambient occlusion (on, strength 0-1, quality), CAS
// sharpening (on, sharpness 0-1), FXAA for old / integrated GPUs (on, quality), SMAA (on, quality),
// MSAA (on, 2x / 4x: the antialiasing cvar, applied at the next frame by RunSwap's
// ApplyRenderScale; FXAA, SMAA and MSAA are one at a time: the one on locks the others, grey), the aspect ratio (16:9 / 21:9: gbmp_aspect.cpp, the window made that
// shape), the render scale (x1 720p .. x3 2160p, or 1680x720 .. 5120x2160 at 21:9: the render_scale cvar, applied
// like MSAA at the next frame), the FPS counter (on). F8 (gbmp_hotkeys) opens and closes it. The mouse works on it (polled:
// GetAsyncKeyState / GetCursorPos, no window procedure involved) and so do the keys: Up / Down choose
// a row, Left / Right change it, Enter / Space toggle. Only while this process's window is in front.
// The panel is drawn with GDI into a bitmap when something on it changes, uploaded as a texture and
// blended over the picture at present. Changes are kept in GBReconnected_graphics.toml.
enum class MenuRowKind { kCheck, kSlider, kChoice, kHeader };  // (a header: a group's title, no value)
struct MenuRow {
  const wchar_t* label;
  MenuRowKind kind;
  int32_t parent;  // the check row that turns this one on (-1: none)
  const wchar_t* choices[4];
  int32_t mark;         // a slider's mark: its default, 0-100
  const wchar_t* note;  // a check box's note after On / Off, in small type
  uint32_t excludedBy;  // check rows (bits) that, on, turn this one off and lock it (0: none)
};
// Rows: 0 AO, 1 strength, 2 quality, 3 CAS, 4 sharpness, 5 anti-aliasing (a header), 6 FXAA, 7 quality, 8 SMAA,
// 9 quality, 10 MSAA, 11 samples, 12 neural AA (at native resolution), 13 its type (DLAA E / DLAA K /
// FSR 3.1.6 / FSR 4), 14 its sharpness, 15 aspect ratio, 16 HUD (at a wider aspect: edges / 16:9 area),
// 17 resolution (render scale), 18 V-Sync (present_mode: 0 off, 1 on = FIFO, 3 Adaptive;
// Mailbox is not in the menu: at 60 fps it does nothing On does not), 19 FPS
// counter, 20 ping (under the counter). (No frame limit row: always 60.)
constexpr uint32_t kRowAa = 5, kRowFxaa = 6, kRowSmaa = 8, kRowMsaa = 10, kRowFsr = 12;
constexpr MenuRow kMenuRows[] = {
    {L"Ambient occlusion", MenuRowKind::kCheck, -1, {}, 0, nullptr, 0},
    {L"Strength", MenuRowKind::kSlider, 0, {}, 30, nullptr, 0},
    {L"Quality", MenuRowKind::kChoice, 0, {L"Low", L"Medium", L"High"}, 0, nullptr, 0},
    {L"Sharpening (CAS)", MenuRowKind::kCheck, -1, {}, 0, nullptr, 0},
    {L"Sharpness", MenuRowKind::kSlider, 3, {}, 50, nullptr, 0},
    // FXAA, SMAA, MSAA and FSR: one at a time (the one on turns the others off and locks them)
    {L"Anti-aliasing", MenuRowKind::kHeader, -1, {}, 0, L"one type at a time", 0},
    {L"FXAA", MenuRowKind::kCheck, kRowAa, {}, 0, L"for old / integrated GPUs",
     1u << kRowSmaa | 1u << kRowMsaa | 1u << kRowFsr},
    {L"Quality", MenuRowKind::kChoice, kRowFxaa, {L"Low", L"Medium", L"High"}, 0, nullptr, 0},
    {L"SMAA", MenuRowKind::kCheck, kRowAa, {}, 0, L"sharper edges than FXAA",
     1u << kRowFxaa | 1u << kRowMsaa | 1u << kRowFsr},
    {L"Quality", MenuRowKind::kChoice, kRowSmaa, {L"Low", L"Medium", L"High"}, 0, nullptr, 0},
    {L"MSAA", MenuRowKind::kCheck, kRowAa, {}, 0, nullptr, 1u << kRowFxaa | 1u << kRowSmaa | 1u << kRowFsr},
    {L"Samples", MenuRowKind::kChoice, kRowMsaa, {L"2x", L"4x"}, 0, nullptr, 0},
    {L"Neural AA", MenuRowKind::kCheck, kRowAa, {}, 0, L"Extremely taxing in 4K. Better disable if it lags",
     1u << kRowFxaa | 1u << kRowSmaa | 1u << kRowMsaa},
    {L"Type", MenuRowKind::kChoice, kRowFsr, {L"DLAA E", L"DLAA K", L"FSR 3.1.6", L"FSR 4"}, 0, nullptr, 0},
    {L"Sharpness", MenuRowKind::kSlider, kRowFsr, {}, 20, nullptr, 0},
    {L"Aspect ratio", MenuRowKind::kChoice, -1, {L"16:9", L"21:9"}, 0, nullptr, 0},
    {L"HUD", MenuRowKind::kChoice, 15, {L"Edges", L"16:9"}, 0, nullptr, 0},
    {L"Resolution", MenuRowKind::kChoice, -1, {L"720p", L"1080p", L"1440p", L"2160p"}, 0, nullptr, 0},
    {L"V-Sync", MenuRowKind::kChoice, -1, {L"Off", L"On", L"Adaptive"}, 0, nullptr, 0},
    {L"FPS counter", MenuRowKind::kCheck, -1, {}, 0, nullptr, 0},
    {L"Ping", MenuRowKind::kCheck, 19, {}, 0, L"other players", 0},
};
constexpr int32_t kRowAspect = 15, kRowHud = 16, kRowScale = 17, kRowPresent = 18, kRowFps = 19, kRowPing = 20;
constexpr int32_t kMenuRowCount = int32_t(std::size(kMenuRows));
// The Type row's value: 0 DLAA E, 1 DLAA K (DLSS's CNN and transformer models), 2 FSR 3.1.6, 3 FSR 4.
int32_t MenuTypeOf(int32_t value) { return std::max(value - 1, 0); }  // -> g_upscaler
int32_t MenuChoiceCount(const MenuRow& row) { return row.choices[3] ? 4 : row.choices[2] ? 3 : 2; }
// FSR 3.1.6 worth running on this GPU: not on weak integrated ones. Measured on Intel Iris Xe (2026-12-11):
// 720p 60 -> 42 fps, 1080p 44 -> 26 fps. Off on every Intel integrated GPU and on AMD integrated ones with
// fewer than 12 compute units (Vega 3..11, about Iris Xe's speed); Radeon 680M/780M/890M/8060S and any
// discrete GPU keep it.
bool Fsr3WorthIt(plume::RenderDevice* device) {
  auto* vk = static_cast<plume::VulkanDevice*>(device);
  VkPhysicalDeviceProperties props = {};
  vkGetPhysicalDeviceProperties(vk->physicalDevice, &props);
  if (props.deviceType != VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {
    return true;
  }
  if (props.vendorID == 0x8086) {  // Intel
    REXLOG_INFO("video: FSR 3.1.6 off in the menu: integrated Intel GPU ('{}')", props.deviceName);
    return false;
  }
  if (props.vendorID != 0x1002) {  // (other integrated GPUs, NVIDIA's included: kept)
    return true;
  }
  uint32_t count = 0;
  vkEnumerateDeviceExtensionProperties(vk->physicalDevice, nullptr, &count, nullptr);
  std::vector<VkExtensionProperties> extensions(count);
  vkEnumerateDeviceExtensionProperties(vk->physicalDevice, nullptr, &count, extensions.data());
  bool coreProperties = false;
  for (const VkExtensionProperties& e : extensions) {
    coreProperties |= std::strcmp(e.extensionName, VK_AMD_SHADER_CORE_PROPERTIES_EXTENSION_NAME) == 0;
  }
  if (!coreProperties) {
    return true;  // (unknown size: kept)
  }
  VkPhysicalDeviceShaderCorePropertiesAMD core = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CORE_PROPERTIES_AMD};
  VkPhysicalDeviceProperties2 props2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
  props2.pNext = &core;
  vkGetPhysicalDeviceProperties2(vk->physicalDevice, &props2);
  const uint32_t units = core.shaderEngineCount * core.shaderArraysPerEngineCount * core.computeUnitsPerShaderArray;
  REXLOG_INFO("video: integrated AMD GPU '{}', {} compute units: FSR 3.1.6 {}", props.deviceName, units,
              units >= 12 || units == 0 ? "kept" : "off in the menu");
  return units >= 12 || units == 0;
}
// What this GPU runs of the neural AA types (asked once, when the menu first opens): bit 0 DLSS (an RTX GPU
// with NGX), bit 1 FSR 4 (the AMD library offers it here), bit 2 FSR 3.1.6 (not a weak integrated GPU);
// -1 not asked yet. A type it doesn't run is grey in the Type row and can't be chosen; with none, the whole
// Neural AA row is grey. Chosen before (a copied options file): another one it runs, or neural AA off.
std::atomic<int32_t> g_neuralSupport{-1};
void EnsureNeuralSupport() {
  if (g_neuralSupport.load() >= 0 || !g_device) {
    return;
  }
  const bool dlss = gbmp::dlss::Available(g_device.get());
  const bool fsr3 = Fsr3WorthIt(g_device.get());
  const bool fsr4 = fsr3 && gbmp::fsr::Fsr4Supported(g_device.get());
  g_neuralSupport = (dlss ? 1 : 0) | (fsr4 ? 2 : 0) | (fsr3 ? 4 : 0);
  const int32_t type = NeuralType();
  if ((type <= 1 && dlss) || (type == 2 && fsr3) || (type == 3 && fsr4)) {
    return;
  }
  if (fsr3 || dlss) {
    REXLOG_INFO("video: neural AA type {} not run by this GPU: {} instead", kNeuralTypeNames[type],
                fsr3 ? "FSR 3.1.6" : "DLAA K");
    g_upscaler = fsr3 ? 1 : 0;
    if (!fsr3) gbmp::dlss::SetPreset('K');
    g_fsrSharpness = g_typeSharpness[fsr3 ? 2 : 1].load();
  } else if (g_fsrOn.load()) {
    REXLOG_INFO("video: neural AA off: no type of it for this GPU");
    g_fsrOn = false;
  }
}
bool NeuralAaUnavailable() {
  const int32_t support = g_neuralSupport.load();
  return support >= 0 && (support & 5) == 0;
}
// The V-Sync row's choices as present_mode values, and the row's place of the mode in use (Mailbox: On).
constexpr int32_t kMenuPresentModes[] = {0, 1, 3};
int32_t MenuPresentIndex() {
  const int32_t mode = EffectivePresentMode();
  return mode == 3 ? 2 : mode == 0 ? 0 : 1;
}
bool MenuChoiceEnabled(int32_t row, int32_t i) {
  if (row == kRowPresent) {
    return (g_presentModesOffered.load(std::memory_order_relaxed) >> kMenuPresentModes[std::clamp(i, 0, 2)] & 1) != 0;
  }
  const int32_t support = g_neuralSupport.load();
  if (row != kRowFsr + 1 || support < 0) return true;
  return i <= 1 ? (support & 1) != 0 : i == 3 ? (support & 2) != 0 : (support & 4) != 0;
}
// The resolution row's scales (render_scale) and the nearest one's index for the current scale.
constexpr double kMenuScales[] = {1.0, 1.5, 2.0, 3.0};
// The resolution row's labels at 21:9 (the screens of that class at each scale).
constexpr const wchar_t* kMenuWideScales[] = {L"1680x720", L"2560x1080", L"3440x1440", L"5120x2160"};
int32_t MenuScaleIndex() {
  const uint32_t halves = RenderScaleHalves();
  return halves <= 2 ? 0 : halves == 3 ? 1 : halves <= 5 ? 2 : 3;
}

struct MenuValues;
bool MenuRowLocked(const MenuValues& values, int32_t row);
void FitWindowToAspect(float aspect);


// Every row's value: a check 0 / 1, a slider 0-100, a choice 0-2.
struct MenuValues {
  int32_t v[kMenuRowCount] = {};
  bool operator==(const MenuValues&) const = default;
};

// A row locked by its exclusive partner being on (or its parent locked): drawn grey, takes no input.
// How far a row is indented: one step for each row it hangs from.
int32_t MenuRowDepth(int32_t row) {
  int32_t depth = 0;
  for (int32_t p = kMenuRows[row].parent; p >= 0; p = kMenuRows[p].parent) depth++;
  return depth;
}
// A row's parent turns it on (a header's rows are always on).
bool MenuParentOn(const MenuValues& values, int32_t row) {
  const int32_t p = kMenuRows[row].parent;
  return p < 0 || kMenuRows[p].kind == MenuRowKind::kHeader || values.v[p] != 0;
}

bool MenuRowLocked(const MenuValues& values, int32_t row) {
  const MenuRow& r = kMenuRows[row];
  if (row == kRowFsr && NeuralAaUnavailable()) {
    return true;  // (no type of it for this GPU)
  }
  for (int32_t other = 0; other < kMenuRowCount; other++) {
    if ((r.excludedBy >> other & 1) && values.v[other] != 0) {
      return true;
    }
  }
  return r.parent >= 0 && MenuRowLocked(values, r.parent);
}

// A choice's label (the resolution row's at 21:9: the screen sizes).
const wchar_t* MenuChoiceLabel(const MenuValues& values, int32_t row, int32_t i) {
  return row == kRowScale && values.v[kRowAspect] ? kMenuWideScales[i] : kMenuRows[row].choices[i];
}

MenuValues ReadMenuValues() {
  MenuValues m;
  m.v[0] = g_aoOn.load();
  m.v[1] = int32_t(std::lround(g_aoStrength.load() * 100.0f));
  m.v[2] = std::clamp(g_aoQuality.load(), 1, 3) - 1;
  m.v[3] = g_casOn.load();
  m.v[4] = int32_t(std::lround(g_casSharpness.load() * 100.0f));
  m.v[6] = g_fxaaOn.load();
  m.v[7] = std::clamp(g_fxaaQuality.load(), 1, 3) - 1;
  m.v[8] = g_smaaOn.load();
  m.v[9] = std::clamp(g_smaaQuality.load(), 1, 3) - 1;
  m.v[10] = REXCVAR_GET(antialiasing) >= 2;
  int32_t samples = g_msaaSamples.load();
  m.v[11] = samples >= 4 ? 1 : 0;
  m.v[kRowFsr] = g_fsrOn.load();
  m.v[kRowFsr + 1] = NeuralType();
  m.v[kRowFsr + 2] = int32_t(std::lround(g_fsrSharpness.load() * 100.0f));
  m.v[kRowAspect] = gbmp::aspect::Mode() == 1;
  m.v[kRowHud] = !g_hudEdges.load();
  m.v[kRowScale] = MenuScaleIndex();
  m.v[kRowPresent] = MenuPresentIndex();
  m.v[kRowFps] = g_fpsShown.load();
  m.v[kRowPing] = g_pingShown.load();
  return m;
}

void WriteMenuValues(const MenuValues& m) {
  g_aoOn = m.v[0] != 0;
  g_aoStrength = float(m.v[1]) / 100.0f;
  g_aoQuality = m.v[2] + 1;
  g_casOn = m.v[3] != 0;
  g_casSharpness = float(m.v[4]) / 100.0f;
  g_fxaaOn = m.v[6] != 0;
  g_fxaaQuality = m.v[7] + 1;
  g_smaaOn = m.v[8] != 0;
  g_smaaQuality = m.v[9] + 1;
  g_fsrOn = m.v[kRowFsr] != 0;  // (the scene's scale follows at the next Swap: ApplyRenderScale)
  // Another type chosen: the slider takes that type's value; else the slider's value is the type's.
  const int32_t type = std::clamp(m.v[kRowFsr + 1], 0, 3);
  if (type != NeuralType()) {
    g_upscaler = MenuTypeOf(type);
    if (type <= 1) gbmp::dlss::SetPreset(type == 0 ? 'E' : 'K');
  } else {
    g_typeSharpness[type] = float(m.v[kRowFsr + 2]) / 100.0f;
  }
  g_fsrSharpness = g_typeSharpness[type].load();
  g_fpsShown = m.v[kRowFps] != 0;
  g_pingShown = m.v[kRowPing] != 0;
  g_hudEdges = m.v[kRowHud] == 0;
  if (m.v[kRowAspect] != int32_t(gbmp::aspect::Mode() == 1)) {
    gbmp::aspect::SetMode(m.v[kRowAspect] ? 1 : 0);
    FitWindowToAspect(m.v[kRowAspect] ? 64.0f / 27.0f : 16.0f / 9.0f);
  }
  if (m.v[kRowScale] != MenuScaleIndex()) {
    SetRenderScale(kMenuScales[std::clamp(m.v[kRowScale], 0, 3)]);  // (RunSwap: ApplyRenderScale)
  }
  if (m.v[kRowPresent] != MenuPresentIndex()) {
    REXCVAR_SET(present_mode, kMenuPresentModes[std::clamp(m.v[kRowPresent], 0, 2)]);  // (RunSwap: the swapchain made again)
  }
  int32_t samples = m.v[11] == 1 ? 4 : 2;
  g_msaaSamples = samples;
  int32_t antialiasing = m.v[10] ? samples : 0;
  if (REXCVAR_GET(antialiasing) != antialiasing) {
    REXCVAR_SET(antialiasing, antialiasing);  // (RunSwap: ApplyRenderScale, targets made again)
  }
}

struct MenuView {
  MenuValues values;
  int32_t selected = 0;
  float scale = 0;
  int32_t upscalerRan = -1;  // (the neural AA note: drawn again when what runs changes)
  char fsrVersion = 0;
  bool operator==(const MenuView&) const = default;
};
struct AoMenu {
  int32_t selected = 0;
  int32_t dragging = -1;  // the slider row being dragged
  bool buttonWas = false;
  bool keysWere[6] = {};
  MenuView drawn;
  std::vector<uint8_t> rgba;
  uint32_t width = 0, height = 0;
  uint64_t serial = 0, uploaded = 0;
  std::unique_ptr<HostTexture> texture;
  int32_t x = 0, y = 0;  // top-left in swapchain pixels
};
AoMenu g_aoMenu;
std::unique_ptr<RenderPipeline> g_aoMenuPipeline;

// Layout in units (x the menu's scale): rows from y 44, 34 tall; controls from x 160.
constexpr int32_t kMenuWidth = 520, kMenuTop = 44, kMenuRowHeight = 34;
constexpr int32_t kMenuHeight = kMenuTop + kMenuRowCount * kMenuRowHeight + 10;
constexpr int32_t kMenuControlX = 160, kMenuSliderWidth = 150, kMenuButtonWidth = 64, kMenuButtonStep = 68;
// A choice row's buttons: four are narrower to fit the panel.
int32_t MenuButtonWidth(const MenuRow& row) { return MenuChoiceCount(row) > 3 ? 74 : kMenuButtonWidth; }
int32_t MenuButtonStep(const MenuRow& row) { return MenuChoiceCount(row) > 3 ? 78 : kMenuButtonStep; }
int32_t MenuRowY(int32_t row) { return kMenuTop + row * kMenuRowHeight; }

void RenderMenuBitmap(const MenuView& view, AoMenu& menu) {
  const float s = view.scale;  // (not whole at some heights: the panel is fitted to the screen)
  auto px = [&](int32_t units) { return int32_t(std::lround(units * s)); };
  const int32_t w = px(kMenuWidth), h = px(kMenuHeight);
  BITMAPINFO info = {};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = w;
  info.bmiHeader.biHeight = -h;  // top-down
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
  if (!bitmap || !bits) {
    if (dc) DeleteDC(dc);
    return;
  }
  HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
  auto fill = [&](int32_t x, int32_t y, int32_t width, int32_t height, COLORREF color) {
    RECT r = {px(x), px(y), std::max(px(x + width), px(x) + 1), std::max(px(y + height), px(y) + 1)};
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &r, brush);
    DeleteObject(brush);
  };
  auto makeFont = [&](int32_t size, int weight) {
    return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
  };
  HFONT titleFont = makeFont(17, FW_SEMIBOLD), normalFont = makeFont(15, FW_NORMAL);
  HFONT boldFont = makeFont(15, FW_SEMIBOLD), smallFont = makeFont(12, FW_NORMAL);
  HGDIOBJ oldFont = SelectObject(dc, normalFont);
  SetBkMode(dc, TRANSPARENT);
  auto text = [&](int32_t x, int32_t y, const wchar_t* t, HFONT font, COLORREF color) {
    SelectObject(dc, font);
    SetTextColor(dc, color);
    TextOutW(dc, px(x), px(y), t, int(wcslen(t)));
  };
  auto textWidth = [&](const wchar_t* t, HFONT font) {
    SIZE size = {};
    SelectObject(dc, font);
    GetTextExtentPoint32W(dc, t, int(wcslen(t)), &size);
    return int32_t(std::lround(size.cx / s));
  };
  const COLORREF background = RGB(22, 22, 28), rowSelected = RGB(44, 46, 58), accent = RGB(86, 156, 255);
  const COLORREF white = RGB(235, 235, 240), grey = RGB(150, 150, 160), dark = RGB(70, 72, 84);
  const COLORREF line = RGB(48, 50, 60);

  fill(0, 0, kMenuWidth, kMenuHeight, background);
  fill(0, 0, kMenuWidth, 3, accent);
  text(16, 12, L"Graphics", titleFont, white);
  text(kMenuWidth - 16 - textWidth(L"F8 to close", smallFont), 16, L"F8 to close", smallFont, grey);
  fill(6, MenuRowY(view.selected), kMenuWidth - 12, kMenuRowHeight, rowSelected);

  for (int32_t row = 0; row < kMenuRowCount; row++) {
    const MenuRow& r = kMenuRows[row];
    const int32_t y = MenuRowY(row);
    const int32_t value = view.values.v[row];
    const bool locked = MenuRowLocked(view.values, row);
    const bool active = !locked && MenuParentOn(view.values, row);
    const COLORREF labelColor = active ? white : grey;
    if (((r.kind == MenuRowKind::kCheck || r.kind == MenuRowKind::kHeader) && row > 0 && r.parent < 0) ||
        row == kRowAspect) {  // (the aspect ratio: after the anti-aliasing group)
      fill(12, y, kMenuWidth - 24, 1, line);  // a line between the groups
    }
    const int32_t depth = MenuRowDepth(row);
    // The upscaler's second note line: what the chosen type is (and for which GPUs).
    wchar_t ranNote[96] = {};
    if (row == kRowFsr) {
      const int32_t type = std::clamp(view.values.v[kRowFsr + 1], 0, 3);
      swprintf(ranNote, 96, L"%ls", NeuralAaUnavailable() ? L"Not for integrated GPUs"
                                    : type == 0           ? L"DLSS preset E for RTX 20/30"
                                    : type == 1 ? L"DLSS preset K for RTX 40/50"
                                    : type == 2 ? L"FSR 3.1.6"
                                                : L"FSR 4 for RX 7000/9000");
    }
    text(16 + depth * 14, y + 7, r.label, depth == 0 || r.kind == MenuRowKind::kCheck ? boldFont : normalFont,
         labelColor);
    if (r.kind == MenuRowKind::kHeader) {
      text(kMenuControlX, y + 10, r.note, smallFont, grey);
    } else if (r.kind == MenuRowKind::kCheck) {
      const COLORREF box = locked ? dark : value ? accent : dark;
      fill(kMenuControlX, y + 8, 18, 18, box);
      fill(kMenuControlX + 2, y + 10, 14, 14, locked ? background : value ? accent : background);
      if (value) {
        for (int32_t i = 0; i < 4; i++) fill(kMenuControlX + 3 + i, y + 16 + i, 2, 2, white);
        for (int32_t i = 0; i < 7; i++) fill(kMenuControlX + 7 + i, y + 19 - i, 2, 2, white);
      }
      text(kMenuControlX + 28, y + 7, value ? L"On" : L"Off", normalFont, value && !locked ? white : grey);
      if (r.note && ranNote[0]) {  // (two lines: the row's note, then the upscaler's)
        text(kMenuControlX + 62, y + 2, r.note, smallFont, grey);
        text(kMenuControlX + 62, y + 17, ranNote, smallFont, grey);
      } else if (r.note) {
        text(kMenuControlX + 62, y + 10, r.note, smallFont, grey);
      }
    } else if (r.kind == MenuRowKind::kSlider) {
      int32_t knob = kMenuControlX + value * kMenuSliderWidth / 100;
      fill(kMenuControlX, y + 16, kMenuSliderWidth, 3, dark);
      fill(kMenuControlX, y + 16, knob - kMenuControlX, 3, active ? accent : grey);
      const int32_t mark = row == kRowFsr + 2 ? int32_t(std::lround(
                                                     kNeuralSharpnessDefaults[std::clamp(view.values.v[kRowFsr + 1], 0, 3)] * 100.0f))
                                               : r.mark;
      fill(kMenuControlX + mark * kMenuSliderWidth / 100, y + 12, 1, 11, grey);  // the default
      fill(knob - 5, y + 10, 10, 15, active ? white : grey);
      wchar_t number[16];
      swprintf(number, 16, L"%.2f", value / 100.0);
      text(kMenuControlX + kMenuSliderWidth + 12, y + 7, number, normalFont, labelColor);
    } else {
      for (int32_t i = 0; i < MenuChoiceCount(r); i++) {
        int32_t bx = kMenuControlX + i * MenuButtonStep(r);
        bool chosen = value == i;
        const bool enabled = MenuChoiceEnabled(row, i);  // (grey: not run by this GPU)
        fill(bx, y + 4, MenuButtonWidth(r), 26, chosen ? (active ? accent : grey) : enabled ? dark : background);
        const wchar_t* label = MenuChoiceLabel(view.values, row, i);
        int32_t tw = textWidth(label, normalFont);
        text(bx + (MenuButtonWidth(r) - tw) / 2, y + 7, label, normalFont,
             chosen ? RGB(255, 255, 255) : enabled ? labelColor : RGB(85, 85, 95));
      }
    }
  }

  GdiFlush();
  menu.width = uint32_t(w);
  menu.height = uint32_t(h);
  menu.rgba.resize(size_t(w) * h * 4);
  const uint8_t* source = static_cast<const uint8_t*>(bits);
  for (size_t i = 0; i < size_t(w) * h; i++) {
    menu.rgba[i * 4 + 0] = source[i * 4 + 2];
    menu.rgba[i * 4 + 1] = source[i * 4 + 1];
    menu.rgba[i * 4 + 2] = source[i * 4 + 0];
    menu.rgba[i * 4 + 3] = 235;
  }
  SelectObject(dc, oldFont);
  SelectObject(dc, oldBitmap);
  DeleteObject(titleFont);
  DeleteObject(normalFont);
  DeleteObject(boldFont);
  DeleteObject(smallFont);
  DeleteObject(bitmap);
  DeleteDC(dc);
  menu.serial++;
}

// This process's window in front: it, else null.
HWND OwnForegroundWindow() {
  HWND w = GetForegroundWindow();
  DWORD pid = 0;
  if (w) GetWindowThreadProcessId(w, &pid);
  return w && pid == GetCurrentProcessId() ? w : nullptr;
}

// The menu's input (mouse and keys), while it is open.
void PollMenu(uint32_t swapWidth, uint32_t swapHeight, float scale) {
  AoMenu& menu = g_aoMenu;
  HWND window = OwnForegroundWindow();
  auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
  if (!window) {
    menu.buttonWas = false;
    menu.dragging = -1;
    return;
  }
  MenuValues values = ReadMenuValues();
  const MenuValues before = values;

  // Mouse: client pixels to swapchain pixels to menu units.
  POINT point = {};
  RECT client = {};
  GetCursorPos(&point);
  ScreenToClient(window, &point);
  GetClientRect(window, &client);
  float px = float(point.x) * float(swapWidth) / float(std::max<LONG>(client.right, 1));
  float py = float(point.y) * float(swapHeight) / float(std::max<LONG>(client.bottom, 1));
  float ux = (px - float(menu.x)) / scale, uy = (py - float(menu.y)) / scale;
  int32_t hoverRow = ux >= 0 && ux < kMenuWidth && uy >= kMenuTop
                         ? int32_t((uy - float(kMenuTop)) / float(kMenuRowHeight)) : -1;
  if (hoverRow >= kMenuRowCount || (hoverRow >= 0 && kMenuRows[hoverRow].kind == MenuRowKind::kHeader)) hoverRow = -1;
  bool button = down(VK_LBUTTON);
  if (button && !menu.buttonWas && hoverRow >= 0 && MenuRowLocked(values, hoverRow)) {
    menu.selected = hoverRow;  // (locked: selected, not changed)
  } else if (button && !menu.buttonWas && hoverRow >= 0) {
    const MenuRow& r = kMenuRows[hoverRow];
    menu.selected = hoverRow;
    if (r.kind == MenuRowKind::kCheck) {
      values.v[hoverRow] = !values.v[hoverRow];
    } else if (r.kind == MenuRowKind::kSlider) {
      if (ux >= kMenuControlX - 8 && ux <= kMenuControlX + kMenuSliderWidth + 8) menu.dragging = hoverRow;
    } else {
      for (int32_t i = 0; i < MenuChoiceCount(r); i++) {
        float bx = float(kMenuControlX + i * MenuButtonStep(r));
        if (ux >= bx && ux < bx + MenuButtonWidth(r) && MenuChoiceEnabled(hoverRow, i)) values.v[hoverRow] = i;
      }
    }
  }
  const bool released = !button && menu.dragging >= 0;  // a slider let go: its value saved
  if (!button) menu.dragging = -1;
  if (menu.dragging >= 0) {
    float v = std::clamp((ux - float(kMenuControlX)) / float(kMenuSliderWidth), 0.0f, 1.0f);
    values.v[menu.dragging] = int32_t(std::lround(v * 20.0f)) * 5;
  }
  menu.buttonWas = button;

  // Keys (on press): Up, Down, Left, Right, Enter, Space.
  static constexpr int kKeys[6] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_SPACE};
  for (int i = 0; i < 6; i++) {
    bool now = down(kKeys[i]);
    if (now && !menu.keysWere[i]) {
      for (int32_t move = i == 0 ? kMenuRowCount - 1 : i == 1 ? 1 : 0; move;) {  // (headers skipped)
        menu.selected = (menu.selected + move) % kMenuRowCount;
        if (kMenuRows[menu.selected].kind != MenuRowKind::kHeader) break;
      }
      int32_t step = i == 2 ? -1 : i == 3 ? 1 : 0;
      int32_t& v = values.v[menu.selected];
      if (MenuRowLocked(values, menu.selected)) {
        menu.keysWere[i] = now;
        continue;
      }
      switch (kMenuRows[menu.selected].kind) {
        case MenuRowKind::kCheck:
          if (step || i >= 4) v = !v;
          break;
        case MenuRowKind::kSlider:
          v = std::clamp(v + step * 5, 0, 100);
          break;
        case MenuRowKind::kChoice:
          // (the next one this GPU runs, past grey ones)
          for (int32_t next = v + step; step && next >= 0 && next < MenuChoiceCount(kMenuRows[menu.selected]);
               next += step) {
            if (MenuChoiceEnabled(menu.selected, next)) {
              v = next;
              break;
            }
          }
          break;
        case MenuRowKind::kHeader:
          break;
      }
    }
    menu.keysWere[i] = now;
  }
  if (released && values == before) {
    SaveGraphicsFile();
  }
  // FXAA, SMAA, MSAA: one turned on turns the others off (they can't be turned on while it is: locked).
  for (int32_t row = 0; row < kMenuRowCount; row++) {
    if (!values.v[row] || before.v[row]) continue;
    for (int32_t other = 0; other < kMenuRowCount; other++) {
      if (kMenuRows[row].excludedBy >> other & 1) values.v[other] = 0;
    }
  }
  if (!(values == before)) {
    WriteMenuValues(values);
    if (menu.dragging < 0) {
      SaveGraphicsFile();
      REXLOG_INFO("video: menu: AO {} {:.2f} q{}, CAS {} {:.2f}, FXAA {} q{}, SMAA {} q{}, MSAA {} {}x, neural AA {} {} "
                  "{:.2f}, aspect {}, scale {}, V-Sync {}, FPS {}",
                  values.v[0], values.v[1] / 100.0, values.v[2] + 1, values.v[3], values.v[4] / 100.0,
                  values.v[6], values.v[7] + 1, values.v[8], values.v[9] + 1, values.v[10], 2 << values.v[11],
                  values.v[kRowFsr], kNeuralTypeNames[std::clamp(values.v[kRowFsr + 1], 0, 3)], g_fsrSharpness.load(),  // (the type's own: the slider shows it next frame)
                  values.v[kRowAspect] ? "21:9" : "16:9", kMenuScales[std::clamp(values.v[kRowScale], 0, 3)],
                  kPresentModeNames[kMenuPresentModes[std::clamp(values.v[kRowPresent], 0, 2)]], values.v[kRowFps]);
    }
  }
}

// The menu on the GPU when it is open (its input polled, its bitmap redrawn when it changed), else
// null. Before the frame's render pass (it records a copy).
HostTexture* AoMenuTexture(uint32_t swapWidth, uint32_t swapHeight) {
  AoMenu& menu = g_aoMenu;
  EnsureNeuralSupport();  // (once, at the first frame: which neural AA types this GPU runs)
  if (!g_aoMenuOpen.load() || !g_device || !swapWidth || !swapHeight) {
    menu.dragging = -1;
    return nullptr;
  }
  // Whole steps of 720 lines (1 at 1080p, 2 at 1440p, 3 at 2160p), but never taller than the screen: the
  // panel (734 units) under the FPS counter and ping rows needs 790-870 units, more than 720, so at 1440p
  // and 2160p a whole step ran off the bottom; there (and in a 720p window) it is scaled down to fit.
  const int32_t topUnits = 16 + (g_fpsShown.load() ? g_fpsHeightUnits.load() + 8 : 0);  // below the FPS counter
  const float fit = float(swapHeight) / float(topUnits + kMenuHeight + 16);
  const float scale = std::min(float(std::max(1u, swapHeight / 720)), fit);
  menu.x = std::max(0, int32_t(swapWidth) - int32_t(std::lround((kMenuWidth + 16) * scale)));
  menu.y = int32_t(std::lround(topUnits * scale));
  PollMenu(swapWidth, swapHeight, scale);
  MenuView view;
  view.values = ReadMenuValues();
  view.selected = menu.selected;
  view.scale = scale;
  view.upscalerRan = g_upscalerRan.load(std::memory_order_relaxed);
  view.fsrVersion = gbmp::fsr::ProviderName()[0];
  if (!(view == menu.drawn) || menu.rgba.empty()) {
    menu.drawn = view;
    RenderMenuBitmap(view, menu);
  }
  return UploadOverlay(menu.texture, menu.rgba, menu.width, menu.height, menu.serial, menu.uploaded);
}

// Full-screen movies (the attract trailer): the movie stand-in
// (src/movie) decodes them and hands each frame over; the presenter shows
// the latest while frames keep coming, instead of the game's picture.
std::mutex g_movieMutex;
std::vector<uint8_t> g_movieRGBA;  // the latest frame, RGBA8
uint32_t g_movieWidth = 0, g_movieHeight = 0;
uint64_t g_movieSerial = 0;
std::chrono::steady_clock::time_point g_movieTime;
std::unique_ptr<HostTexture> g_movieTexture;
uint64_t g_movieUploaded = 0;
constexpr auto kMovieShown = std::chrono::milliseconds(250);

// The latest movie frame on the GPU, or null when no movie is showing.
// Before the frame's render pass (it records a copy).
HostTexture* MovieTexture() {
  std::lock_guard lock(g_movieMutex);
  if (!g_movieSerial || std::chrono::steady_clock::now() - g_movieTime > kMovieShown) {
    return nullptr;
  }
  if (!g_movieTexture || g_movieTexture->width != g_movieWidth ||
      g_movieTexture->height != g_movieHeight) {
    if (g_movieTexture) {
      g_garbage[g_frame].push_back(std::move(g_movieTexture));
    }
    g_movieTexture = std::make_unique<HostTexture>();
    g_movieTexture->width = g_movieWidth;
    g_movieTexture->height = g_movieHeight;
    g_movieTexture->format = RenderFormat::R8G8B8A8_UNORM;
    g_movieTexture->texture = g_device->createTexture(
        RenderTextureDesc::Texture2D(g_movieWidth, g_movieHeight, 1, RenderFormat::R8G8B8A8_UNORM));
    if (!g_movieTexture->texture) {
      g_movieTexture.reset();
      return nullptr;
    }
    SetDescriptor(*g_movieTexture);
    g_movieUploaded = 0;
  }
  if (g_movieUploaded != g_movieSerial) {
    g_movieUploaded = g_movieSerial;
    uint32_t rowBytes = g_movieWidth * 4;
    uint32_t pitch = (rowBytes + 255) & ~255u;
    Upload upload = AllocateCopySource(uint64_t(pitch) * g_movieHeight, 512);
    for (uint32_t y = 0; y < g_movieHeight; y++) {
      std::memcpy(upload.data + uint64_t(y) * pitch, g_movieRGBA.data() + uint64_t(y) * rowBytes,
                  rowBytes);
    }
    Transition(*g_movieTexture, RenderTextureLayout::COPY_DEST);
    CommandList()->copyTextureRegion(
        RenderTextureCopyLocation::Subresource(g_movieTexture->texture.get()),
        RenderTextureCopyLocation::PlacedFootprint(upload.buffer, RenderFormat::R8G8B8A8_UNORM,
                                                   g_movieWidth, g_movieHeight, 1, pitch / 4,
                                                   upload.offset));
  }
  Transition(*g_movieTexture, RenderTextureLayout::SHADER_READ);
  return g_movieTexture.get();
}

// NG2_INTERP_SHOTS=<dir> (a debug aid, #131): when <dir>/go appears, every
// picture shown for the next NG2_INTERP_SHOTS_FRAMES (6) frames, the pictures
// between and the frames' own, is copied as it is blitted and written to
// <dir>/shot-<frame>-<k>.ppm (k: the picture between's number, 9 the frame's
// own) some frames later, whole. To compare a picture between with the
// frames around it.
struct InterpShot {
  std::unique_ptr<RenderBuffer> buffer;
  std::string path;
  uint32_t width = 0, height = 0, rowWidth = 0;
  RenderFormat format = RenderFormat::UNKNOWN;
};
std::vector<InterpShot> g_interpShots;
std::atomic<int> g_interpShotsLeft{0};  // frames still to take
uint64_t g_interpShotsWriteAt = 0;  // the frame they are written at
const char* InterpShotsDir() {
  static const char* dir = std::getenv("NG2_INTERP_SHOTS");
  return dir && *dir ? dir : nullptr;
}
void TakeInterpShot(RenderCommandList* l, HostTexture* front, int k) {
  if (g_interpShotsLeft <= 0 || !front || front->samples != RenderSampleCount::COUNT_1 ||
      (front->format != RenderFormat::R8G8B8A8_UNORM && front->format != RenderFormat::R16G16B16A16_UNORM)) {
    return;
  }
  InterpShot shot;
  uint32_t texel = front->format == RenderFormat::R16G16B16A16_UNORM ? 8 : 4;
  shot.rowWidth = (front->width + 63) & ~63u;
  shot.width = front->width, shot.height = front->height, shot.format = front->format;
  shot.buffer = g_device->createBuffer(
      RenderBufferDesc::ReadbackBuffer(uint64_t(shot.rowWidth) * front->height * texel));
  if (!shot.buffer) {
    return;
  }
  shot.path = fmt::format("{}/shot-{}-{}.ppm", InterpShotsDir(), g_frameCount, k);
  l->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
              RenderTextureBarrier(front->texture.get(), RenderTextureLayout::COPY_SOURCE));
  l->copyTextureRegion(RenderTextureCopyLocation::PlacedFootprint(shot.buffer.get(), front->format, front->width,
                                                                  front->height, 1, shot.rowWidth),
                       RenderTextureCopyLocation::Subresource(front->texture.get()));
  l->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
              RenderTextureBarrier(front->texture.get(), RenderTextureLayout::SHADER_READ));
  g_interpShots.push_back(std::move(shot));
}
void WriteInterpShots() {
  for (auto& shot : g_interpShots) {
    bool wide = shot.format == RenderFormat::R16G16B16A16_UNORM;
    uint32_t texel = wide ? 8 : 4;
    const auto* data = static_cast<const uint8_t*>(shot.buffer->map());
    FILE* file = data ? std::fopen(shot.path.c_str(), "wb") : nullptr;
    if (file) {
      fmt::print(file, "P6\n{} {}\n255\n", shot.width, shot.height);
      std::vector<uint8_t> row(shot.width * 3);
      for (uint32_t y = 0; y < shot.height; y++) {
        for (uint32_t x = 0; x < shot.width; x++) {
          const uint8_t* at = data + (size_t(y) * shot.rowWidth + x) * texel;
          for (uint32_t c = 0; c < 3; c++) {
            row[x * 3 + c] = wide ? at[c * 2 + 1] : at[c];
          }
        }
        std::fwrite(row.data(), 1, row.size(), file);
      }
      std::fclose(file);
    }
    if (data) {
      shot.buffer->unmap();
    }
  }
  REXLOG_INFO("video: interp shots: {} pictures written to {}", g_interpShots.size(), InterpShotsDir());
  g_interpShots.clear();
}

int32_t g_showEvery = 1;  // gbmp: SetShowEvery

void Present(HostTexture* frontBuffer) {
  StageTimer timer(Stage::kPresent);
  {
    static uint32_t lastTicks = 0;
    uint32_t ticks = guest::Load32(0x84C55B50);
    if (lastTicks) {
      uint32_t d = ticks - lastTicks;
      if (d == 0) {
        g_framesNoTick++;
      } else if (d >= 2 && d < 600) {  // (not a load or a pause)
        g_framesManyTicks++;
      }
    }
    lastTicks = ticks;
  }
  auto* commandList = CommandList();
  FinishGuestMemory();
  // NG2_TRACE_FILE=<file>: as F7 when the file appears (for test runs).
  static const char* traceFile = std::getenv("NG2_TRACE_FILE");
  if (traceFile && g_frameCount % 30 == 0 && !g_traceFile) {
    std::error_code error;
    if (std::filesystem::remove(traceFile, error)) {
      g_traceRequest = true;
    }
  }
  if (InterpShotsDir()) {
    if (g_interpShotsLeft > 0 && --g_interpShotsLeft == 0) {
      g_interpShotsWriteAt = g_frameCount + 30;
    } else if (g_interpShotsWriteAt && g_frameCount >= g_interpShotsWriteAt) {
      g_interpShotsWriteAt = 0;
      WriteInterpShots();
    } else if (!g_interpShotsLeft && !g_interpShotsWriteAt && g_interpShotRequest.exchange(false)) {
      g_interpShotsLeft = 12;  // (F8: 12 frames, this one first)
      REXLOG_INFO("video: interp shots: F8 at frame {}", g_frameCount);
    } else if (g_frameCount % 30 == 0 && !g_interpShotsLeft && !g_interpShotsWriteAt) {
      // (NG2_INTERP_SHOTS_EVERY=<s>: by itself every so many seconds of frames)
      static const int every = [] {
        const char* v = std::getenv("NG2_INTERP_SHOTS_EVERY");
        return v ? std::max(std::atoi(v), 0) * 60 : 0;
      }();
      std::error_code error;
      if ((every && g_frameCount % uint64_t(every) == 0) ||
          std::filesystem::remove(fmt::format("{}/go", InterpShotsDir()), error)) {
        const char* frames = std::getenv("NG2_INTERP_SHOTS_FRAMES");
        g_interpShotsLeft = std::clamp(frames ? std::atoi(frames) : 6, 1, 12);
      }
    }
  }
  // NG2_TEST_WAIT_GPU=1: the CPU waits for the GPU at each present, as F7's
  // pictures make it (a test for races between the two).
  static const bool waitGpu = [] {
    const char* v = std::getenv("NG2_TEST_WAIT_GPU");
    return v && *v == '1';
  }();
  if (waitGpu) {
    WaitForGPU();
  }
  // The display's rate (SDL's, from the UI thread) for the display clock's
  // refreshes a frame, asked for every 5 s: a 120 Hz switch shows up.
  {
    static int64_t rateAskedAt = 0;
    if (int64_t now = SteadyNs(); now - rateAskedAt > 5'000'000'000) {
      rateAskedAt = now;
      RequestDisplayRate();
    }
  }
  ScreenshotFrame(frontBuffer);
  if (g_traceFile || g_traceRequest || g_tracePicture.pending) {
    TraceFrame(frontBuffer);
  } else if (Tracing()) {
    TraceLog("present frame {}", g_frameCount);
  }

  // Takes effect through a resize. vsync = false from older settings means
  // off until present_mode is set.
  int32_t mode = REXCVAR_GET(present_mode);
  if (rex::cvar::GetFlagSource("present_mode") == rex::cvar::Source::kDefault &&
      !REXCVAR_GET(vsync)) {
    mode = 0;
  }
  // gbmp: the frame limit 30 shows each picture twice, held to the monitor's pace by FIFO's wait: always FIFO.
  if (g_presentTwice.load(std::memory_order_relaxed)) {
    mode = 1;
  }
  g_lateFramesAtOnce.store(mode != 1 && EffectivePresentMode() != 1, std::memory_order_relaxed);

  // On the game thread: what reads its memory or the textures' layouts.
  HostTexture* movie = MovieTexture();
  // gbmp: the FPS counter and the F8 menu, over the picture
  HostTexture* fpsCounter = g_swapChain ? FpsTexture(g_swapChain->getWidth(), g_swapChain->getHeight()) : nullptr;
  const uint32_t fpsDescriptor = fpsCounter ? fpsCounter->descriptor : 0;
  const int32_t fpsX = g_fps.x, fpsY = g_fps.y;
  const uint32_t fpsWidth = fpsCounter ? fpsCounter->width : 0, fpsHeight = fpsCounter ? fpsCounter->height : 0;
  HostTexture* toast = g_swapChain ? ToastTexture(g_swapChain->getWidth(), g_swapChain->getHeight()) : nullptr;
  const uint32_t toastDescriptor = toast ? toast->descriptor : 0;
  const int32_t toastX = g_toast.x, toastY = g_toast.y;
  const uint32_t toastWidth = toast ? toast->width : 0, toastHeight = toast ? g_toast.shownHeight : 0;
  HostTexture* aoMenu = g_swapChain ? AoMenuTexture(g_swapChain->getWidth(), g_swapChain->getHeight()) : nullptr;
  const uint32_t aoMenuDescriptor = aoMenu ? aoMenu->descriptor : 0;
  const int32_t aoMenuX = g_aoMenu.x, aoMenuY = g_aoMenu.y;
  const uint32_t aoMenuWidth = aoMenu ? aoMenu->width : 0, aoMenuHeight = aoMenu ? aoMenu->height : 0;
  HostTexture* notice = g_swapChain ? ShaderNoticeTexture(g_swapChain->getWidth(), g_swapChain->getHeight()) : nullptr;
  const uint32_t noticeDescriptor = notice ? notice->descriptor : 0;
  const int32_t noticeX = g_shaderNotice.x, noticeY = g_shaderNotice.y;
  const uint32_t noticeWidth = notice ? notice->width : 0, noticeHeight = notice ? notice->height : 0;
  if (frontBuffer) {
    Transition(*frontBuffer, RenderTextureLayout::SHADER_READ);
  }
  HostTexture* source = movie && movie->descriptor ? movie : frontBuffer;
  uint32_t sourceDescriptor = source ? source->descriptor : 0;
  float aspect = source && source == movie ? float(movie->width) / float(movie->height)
                                           : PresentAspect();
  uint32_t gamma = g_gammaTable ? g_gammaTable->descriptor : 0u;
  uint32_t frame = g_frame;
  // gbmp: SetShowEvery(n) - only every n-th frame is shown (the others are drawn and submitted, not
  // presented): the comparison window as the console's 30 fps beside the game at 60.
  const bool skipShow = g_showEvery > 1 && g_frameCount % uint64_t(g_showEvery) != 0;
  // The pictures between the last frame and this one (NG2_INTERP); not for a
  // movie the presenter draws itself.
  // Made on their own thread while the game goes on to its next frame (in a
  // crowd it took up to 15 ms of the game's 16); the render thread waits for
  // them before drawing them.
  std::shared_future<std::shared_ptr<InterpFrames>> interpJob;
  const bool interpWanted = source == frontBuffer && sourceDescriptor;
  std::vector<CarriedTexture> carried;
  PictureLayouts layouts;
  if (InterpEnabled()) {
    interpJob = StartInterpBuild(frame, g_frameCount, SteadyNs());
    carried = TakeCarried();
    layouts.Take();
  }
  g_logOps = false;
  OpArena* frameLog = &g_frameLogs[frame];
  g_boundFramebuffer = nullptr;
  g_recording = false;
  (void)commandList;
  // The prologue's copies done before the frame's commands read the memory.
  bool prologue = g_prologueOpen[frame];
  if (prologue) {
    g_prologueOpen[frame] = false;
    auto* list = g_prologueLists[frame].get();
    list->barriers(RenderBarrierStage::GRAPHICS | RenderBarrierStage::COPY,
                   RenderBufferBarrier(g_guestMemory.get(),
                                       RenderBufferAccess::READ | RenderBufferAccess::WRITE));
    list->end();
  }
  // The frame's submit: the prologue first, once.
  auto submit = [frame, prologue](RenderCommandList* list, RenderCommandSemaphore** waits,
                                  uint32_t waitCount, RenderCommandSemaphore** signals,
                                  uint32_t signalCount) mutable {
    const RenderCommandList* lists[2] = {g_prologueLists[frame].get(), list};
    if (prologue && PrologueMode() == 2) {
      g_queue->executeCommandLists(lists, 1, nullptr, 0, nullptr, 0, nullptr);
      prologue = false;
    }
    g_queue->executeCommandLists(prologue ? lists : lists + 1, prologue ? 2u : 1u, waits,
                                 waitCount, signals, signalCount, g_commandFences[frame].get());
    prologue = false;
  };

  // The frame's pad read (NG2_LATENCY_LOG), to its present.
  int64_t inputNs = g_handedInputNs.exchange(0);
  // GPU timing: the present pass's start and the frame's end (written below,
  // with the real list).
  uint32_t presentMark = AllocGpuMark(GpuMark::kPresentStart);
  uint32_t endMark = AllocGpuMark(GpuMark::kFrameEnd);  // (each written once: see the resize path)
  // The swapchain's part, with the frame's real command list.
  OnRenderThread([=](RenderCommandList* list) mutable {
    // (render thread timing, NG2_INTERP: what a frame's pictures waited on)
    static int64_t jobWaitNs = 0, jobWaitMaxNs = 0, replayNs = 0, replayMaxNs = 0, roomWaitNs = 0,
                   roomWaitMaxNs = 0;
    int64_t jobStart = SteadyNs();
    // (NG2_PROFILE, once a second: this thread's time and the present's parts)
    struct PresentParts {
      int64_t whole = 0, build = 0, record = 0, room = 0, acquire = 0, submit = 0, logAt = 0;
      uint32_t frames = 0;
    };
    static PresentParts parts;
    struct PartsTimed {
      int64_t start;
      ~PartsTimed() {
        int64_t end = SteadyNs();
        parts.whole += end - start;
        parts.frames++;
        if (!parts.logAt) {
          parts.logAt = end;
        }
        if (end - parts.logAt >= 1'000'000'000 && g_profile.enabled) {
          double s = double(end - parts.logAt) / 1e9;
          REXLOG_INFO("video: render commands thread: busy {:.0f} ms a second ({} frames); presents {:.0f} ms: "
                      "waiting for the build {:.0f}, recording pictures {:.0f}, waiting for the presenter {:.0f}, "
                      "acquiring images {:.0f}, submitting {:.0f}",
                      double(g_renderBusyNs.exchange(0)) / 1e6 / s, parts.frames, double(parts.whole) / 1e6 / s,
                      double(parts.build) / 1e6 / s, double(parts.record) / 1e6 / s, double(parts.room) / 1e6 / s,
                      double(parts.acquire) / 1e6 / s, double(parts.submit) / 1e6 / s);
          parts = PresentParts{};
          parts.logAt = end;
        }
      }
    } partsTimed{jobStart};
    std::shared_ptr<InterpFrames> interp = interpJob.valid() ? interpJob.get() : nullptr;
    parts.build += SteadyNs() - jobStart;
    if (interpJob.valid()) {
      int64_t took = SteadyNs() - jobStart;
      jobWaitNs += took;
      jobWaitMaxNs = std::max(jobWaitMaxNs, took);
    }
    if (!interpWanted) {
      interp.reset();
    }
    static int32_t loggedMode = -1;
    // NG2_INTERP: the presenter shows a picture each refresh itself; mailbox
    // presents don't block (a FIFO present in full screen may wait for the
    // screen holding the queue, and the frame's submit with it).
    if (InterpEnabled() && mode != 0) {
      mode = 2;
    }
    // gbmp: Adaptive by presents that choose their mode, where the driver has them (AdaptiveShowsAtOnce).
    // NG2_ADAPTIVE_SWITCH=0: Vulkan's own, to compare.
    static const bool switchAllowed = !TestSwitch("NG2_ADAPTIVE_SWITCH", "0");
    const bool adaptiveSwitch =
        static_cast<plume::VulkanSwapChain*>(g_swapChain.get())->setPresentModeSwitch(mode == 3 && switchAllowed);
    g_adaptiveSwitch.store(adaptiveSwitch, std::memory_order_relaxed);
    bool supported = g_swapChain->setPresentMode(RenderPresentMode(adaptiveSwitch ? 1 : std::clamp(mode, 0, 3)));
    if (mode != loggedMode) {
      loggedMode = mode;
      REXLOG_INFO("video: present mode {}{}{}", mode, supported ? "" : " not supported, FIFO instead",
                  adaptiveSwitch ? " (FIFO, late frames Immediate)" : mode == 3 ? " (the driver has no choice of mode per frame)" : "");
    }
    g_swapChainValid &= !g_swapChain->needsResize();
    if (!g_swapChainValid) {
      // Finish what was recorded, then rebuild the swapchain: here without
      // the thread, else by the game thread once the GPU is idle.
      WriteGpuMark(list, frame, presentMark);
      WriteGpuMark(list, frame, endMark);
      presentMark = endMark = UINT32_MAX;  // (without the thread the list goes on below)
      list->end();
      submit(list, nullptr, 0, nullptr, 0);
      if (RenderThreadEnabled()) {
        g_resizeRequested = true;
        FrameSubmitted();
        return;
      }
      g_commandListPending[frame] = true;
      WaitForGPU();
      g_swapChainFramebuffers.clear();
      g_swapChainValid = g_swapChain->resize();
      SetInterpPictureCap();
      LogSwapChainSize();
      list->begin();
    }

    // (waits that keep timing out: a compositor that doesn't report the
    // screen, as a hidden window may; Low is left off
    // for 5 s then, and tried again)
    static int timeouts = 0;
    static auto pausedUntil = std::chrono::steady_clock::time_point{};
    if (g_swapChainValid && REXCVAR_GET(input_latency) == 1 && !GamescopeUntimed() && !interp &&
        std::chrono::steady_clock::now() >= pausedUntil) {
      // Low leaves a frame one refresh to be ready, and a scene whose frames
      // take about that long shows many of them twice for minutes (#36,
      // #46: 20-30% of the frames). While frames repeat, one frame is left
      // queued, as Standard does, and Low comes back once they stop for a
      // while. NG2_TEST_LOW_ADAPT=0 keeps the plain wait.
      // A scene that stays heavy would have Low return and relax every few
      // seconds, a latency step each time: a relaxation soon after a return
      // holds twice as long as the last, up to a minute.
      static const bool adapt = !TestSwitch("NG2_TEST_LOW_ADAPT", "0");
      static bool relaxed = false;
      static auto relaxedUntil = std::chrono::steady_clock::time_point{};
      static auto returnedAt = std::chrono::steady_clock::time_point{};
      static std::chrono::seconds hold{5};
      auto now = std::chrono::steady_clock::now();
      int repeating = g_repeatsLastSecond.load();
      if (adapt && repeating >= 3) {
        if (!relaxed) {
          relaxed = true;
          bool soon = returnedAt != std::chrono::steady_clock::time_point{} &&
                      now - returnedAt < std::chrono::seconds(15);
          hold = soon ? std::min(hold * 2, std::chrono::seconds(60)) : std::chrono::seconds(5);
          g_swapChain->setMaxFrameLatency(2);
          int count = ++g_lowRelaxations;
          if (count <= 5) {
            REXLOG_INFO("video: Input Latency Low: {} frames stayed an extra refresh in the last "
                        "second, one frame queued for {} s", repeating, hold.count());
          }
        }
        relaxedUntil = std::max(relaxedUntil, now + hold);
      } else if (relaxed && now >= relaxedUntil && repeating == 0) {
        relaxed = false;
        returnedAt = now;
        g_swapChain->setMaxFrameLatency(1);
        if (g_lowRelaxations <= 5) {
          REXLOG_INFO("video: Input Latency Low: frames no longer repeat, no frame queued again");
        }
      }
      auto start = std::chrono::steady_clock::now();
      g_swapChain->wait();
      bool timedOut = std::chrono::steady_clock::now() - start > std::chrono::milliseconds(90);
      timeouts = timedOut ? timeouts + 1 : 0;
      if (timeouts == 3) {
        static bool logged = false;
        if (!logged) {
          logged = true;
          REXLOG_WARN("video: the waits for the screen time out (a hidden window?): Input Latency Low "
                      "paused for 5 s at a time while they do");
        }
        timeouts = 0;
        pausedUntil = std::chrono::steady_clock::now() + std::chrono::seconds(5);
      }
    }

    // The frame's picture into a swapchain image: index and the semaphore
    // its acquire signals.
    int shotPicture = -1;  // (NG2_INTERP_SHOTS: which picture the next blit is)
    auto blit = [&](RenderCommandList* l, uint32_t index) {
      g_swapChainFramebuffers.resize(g_swapChain->getTextureCount());
      RenderTexture* target = g_swapChain->getTexture(index);
      auto& framebuffer = g_swapChainFramebuffers[index];
      if (!framebuffer) {
        const RenderTexture* attachments[] = {target};
        RenderFramebufferDesc desc;
        desc.colorAttachments = attachments;
        desc.colorAttachmentsCount = 1;
        framebuffer = g_device->createFramebuffer(desc);
      }
      l->barriers(RenderBarrierStage::GRAPHICS,
                     RenderTextureBarrier(target, RenderTextureLayout::COLOR_WRITE));
      l->setFramebuffer(framebuffer.get());
      l->clearColor(0, RenderColor(0.0f, 0.0f, 0.0f, 1.0f));

      if (sourceDescriptor) {
        // Fit the guest picture into the window at the chosen aspect ratio
        // (src/aspect.cpp: the game draws for it, into its 16:9 targets); a
        // movie at its own.
        float windowWidth = float(g_swapChain->getWidth());
        float windowHeight = float(g_swapChain->getHeight());
        ng2::aspect::SetWindowShape(g_swapChain->getWidth(), g_swapChain->getHeight());
        // (the scale the final picture needs: the game's picture, at its aspect
        // ratio, fitted in the window; not a movie's, whose own shape would
        // flip it)
        float gameAspect = PresentAspect();
        float fitWidth = std::min(windowWidth, windowHeight * gameAspect);
        float fitHeight = std::min(windowHeight, windowWidth / gameAspect);
        // (in halves: a 1080p window takes 1.5x, 1920x1080)
        g_windowScale.store(
            std::max(2u, uint32_t(std::ceil(std::max(fitWidth / 1280.0f, fitHeight / 720.0f) *
                                                2.0f -
                                            0.02f))),
            std::memory_order_relaxed);
        float width = std::floor(std::min(windowWidth, windowHeight * aspect));
        float height = std::floor(std::min(windowHeight, windowWidth / aspect));
        RenderViewport viewport((windowWidth - width) / 2, (windowHeight - height) / 2, width,
                                height);
        RenderRect scissor(0, 0, int32_t(windowWidth), int32_t(windowHeight));
        uint32_t constants[3] = {sourceDescriptor, SAMPLER_LINEAR_CLAMP, gamma};
        l->setGraphicsPipelineLayout(g_pipelineLayout.get());
        l->setPipeline(g_presentPipeline.get());
        l->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 0);
        l->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 1);
        l->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 2);
        l->setGraphicsDescriptorSet(g_samplerDescriptorSet.get(), 3);
        l->setGraphicsPushConstants(0, constants, 0, sizeof(constants));
        l->setViewports(&viewport, 1);
        l->setScissors(&scissor, 1);
        l->drawInstanced(3, 1, 0, 0);
      }
      auto drawOverlay = [&](uint32_t descriptor, int32_t x, int32_t y, uint32_t width, uint32_t height) {
        if (!descriptor || !g_aoMenuPipeline) {
          return;
        }
        RenderViewport viewport{float(x), float(y), float(width), float(height)};
        RenderRect scissor(x, y, x + int32_t(width), y + int32_t(height));
        int32_t constants[3] = {int32_t(descriptor), -x, -y};
        l->setGraphicsPipelineLayout(g_pipelineLayout.get());
        l->setPipeline(g_aoMenuPipeline.get());
        l->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 0);
        l->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 1);
        l->setGraphicsDescriptorSet(g_textureDescriptorSet.get(), 2);
        l->setGraphicsDescriptorSet(g_samplerDescriptorSet.get(), 3);
        l->setGraphicsPushConstants(0, constants, 0, sizeof(constants));
        l->setViewports(&viewport, 1);
        l->setScissors(&scissor, 1);
        l->drawInstanced(3, 1, 0, 0);
      };
      drawOverlay(fpsDescriptor, fpsX, fpsY, fpsWidth, fpsHeight);
      drawOverlay(noticeDescriptor, noticeX, noticeY, noticeWidth, noticeHeight);
      drawOverlay(toastDescriptor, toastX, toastY, toastWidth, toastHeight);
      drawOverlay(aoMenuDescriptor, aoMenuX, aoMenuY, aoMenuWidth, aoMenuHeight);
      if (shotPicture >= 0 && source == frontBuffer) {
        TakeInterpShot(l, frontBuffer, shotPicture);
      }
      l->barriers(RenderBarrierStage::GRAPHICS,
                     RenderTextureBarrier(target, RenderTextureLayout::PRESENT));
    };

    // Images in the order they are shown: the pictures between, then the
    // frame's (drawn first: its commands have run).
    constexpr uint32_t kMaxPictures = kInterpMaxPictures;
    // A slow screen's partial frame: the last picture again, not shown (the
    // last full frame's pictures are still being shown by the clock).
    // Too few images for a picture besides the frame's own: shown alone, as
    // with interpolation off (an acquire would wait for an image that only a
    // present behind it frees).
    const uint32_t spare = SpareImages();
    const bool starved = spare < 2;
    if (interp && starved) {
      static bool warned = false;
      if (!warned) {
        warned = true;
        REXLOG_WARN("video: interp: the swapchain has {} images ({} its least): no pictures between",
                    g_swapChain->getTextureCount(), g_swapChain->getMinTextureCount());
      }
    }
    const bool hide = skipShow || (!starved && interp && interp->partial && (interp->slow || interp->paced));
    const bool ownHidden = hide || (!starved && interp && interp->paced && !interp->ownShown);
    // The pictures waiting for their time hurried out only when an acquire
    // could otherwise wait for an image that only their present frees: the
    // images not yet presented and those taken this frame near all the
    // swapchain's, less the display's own (hurried each frame, the last
    // frame's last picture came early: a stutter in a turn). In exclusive
    // full screen the display holds no more than that. Elsewhere a
    // compositor (gamescope, DWM) keeps images of its own: hurried when the
    // images held pass what an acquire is sure to return with (SpareImages),
    // and an acquire that waits all the same (an image taken whose release
    // waited for a present behind its own drawing stood the GPU still, the
    // Steam Deck: 40 s) has the presenter show what waits at once
    // (g_acquireWaitingNs). (Each frame hurried the last one's out before
    // its first acquire there before: the last picture of most frames a few
    // milliseconds early, at times on top of the one before it.) Not under
    // gamescope, the compositor of the Steam Deck's stall: each frame there
    // still hurries the last one's out before its first acquire.
    const bool exclusive = g_swapChain->isFullScreenExclusive();
    auto hurryIfShort = [&](uint32_t taken) {
      if (hide || !InterpEnabled()) {
        return;
      }
      const size_t held = g_presenter.Pending() + taken;
      if (exclusive        ? held + 3 > g_swapChain->getTextureCount()
          : UnderGamescope() ? taken == 0
                             : held + 1 > spare) {
        g_presenter.Hurry();
      }
    };
    // An acquire of interpolation's, timed for the presenter's watch (not in
    // exclusive full screen, which the hurry above keeps whole).
    auto acquire = [&](RenderCommandSemaphore* semaphore, uint32_t* index) {
      const bool watch = InterpEnabled() && !hide && !exclusive && !UnderGamescope();
      if (watch) {
        g_acquireWaitingNs.store(SteadyNs(), std::memory_order_relaxed);
      }
      bool ok = g_swapChain->acquireTexture(semaphore, index);
      if (watch) {
        g_acquireWaitingNs.store(0, std::memory_order_relaxed);
      }
      return ok;
    };
    uint32_t indices[kMaxPictures] = {};
    uint32_t pictures = 0;
    uint32_t frameIndex = 0;
    // Each picture between in a list and submit of its own, before the
    // frame's (so its drawing's end is its own, and what the next frame finds
    // is the frame's): the frame's commands again, its draws part of the way
    // from the last frame's. Recorded first, one after another (plume keeps
    // each texture's and buffer's layout and stages on the object itself:
    // lists recorded at once raced on them, for wrong barriers), before
    // waiting for the presenter to have room.
    size_t recorded = 0;
    if (g_swapChainValid && interp) {
      // (with the frame's own image, no more than the swapchain spares)
      recorded = std::min<size_t>({interp->phases.size(), kMaxPictures - 1, size_t(spare > 1 ? spare - 1 : 0)});
      int64_t replayStart = SteadyNs();
      auto record = [&](size_t k) {
        layouts.BeforeRecord();
        if (k == 0) {
          SaveCarried(g_interpLists[frame][k].get(), carried);
          layouts.BackToStart(g_interpLists[frame][k].get());  // (SaveCarried leaves them as the frame ends)
        }
        g_replayConstants = &interp->phases[k];
        g_replayCopies = k < interp->copies.size() ? &interp->copies[k] : nullptr;
        frameLog->RunKeep(g_interpLists[frame][k].get());
        g_replayConstants = nullptr;
        g_replayCopies = nullptr;
        if (k == 0) {
          layouts.NoteEnd();
        }
      };
      for (size_t k = 0; k < recorded; k++) {
        if (!g_interpAcquire[frame][k]) {
          g_interpAcquire[frame][k] = g_device->createCommandSemaphore();
          g_interpLists[frame][k] = g_queue->createCommandList();
          g_interpFences[frame][k].fence = g_device->createCommandFence();
        }
        g_interpFences[frame][k].Wait();  // (its last drawing done: the list is free)
        g_interpLists[frame][k]->begin();
      }
      for (size_t k = 0; k < recorded; k++) {
        record(k);
      }
      int64_t took = SteadyNs() - replayStart;
      parts.record += took;
      replayNs += took;
      replayMaxNs = std::max(replayMaxNs, took);
    }
    // At most a frame's pictures waiting to be shown (the swapchain's images
    // last; plume's acquire lets go of the swapchain between short waits).
    int64_t roomWaited = 0;  // (this frame's wait for room in the presenter)
    if ((interp || InterpEnabled()) && !hide) {
      int64_t roomStart = SteadyNs();
      g_presenter.WaitFor(3);
      int64_t took = SteadyNs() - roomStart;
      roomWaited = took;
      parts.room += took;
      roomWaitNs += took;
      roomWaitMaxNs = std::max(roomWaitMaxNs, took);
      if (g_presenter.failed.exchange(false)) {
        g_swapChainValid = false;
      }
    }
    // The game's frame interval, from these presents (the pictures between are spread over it).
    static int64_t lastPresentNs = 0;
    static double intervalNs = 1e9 / 60.0;
    int64_t presentNs = SteadyNs();
    if (lastPresentNs) {
      double gap = double(presentNs - lastPresentNs);
      if (gap > 5e6 && gap < 70e6) {
        intervalNs += (gap - intervalNs) * 0.1;
      }
    }
    lastPresentNs = presentNs;
    auto growSemaphores = [] {
      while (g_renderSemaphores.size() < g_swapChain->getTextureCount()) {
        g_renderSemaphores.push_back(g_device->createCommandSemaphore());
      }
    };
    RenderCommandSemaphore* signalSemaphores[kMaxPictures] = {};
    PictureFence* doneFences[kMaxPictures] = {};
    if (g_swapChainValid && interp) {
      if (prologue && PrologueMode()) {
        // (before the pictures, which read that memory; the frame's submit
        // runs it too: copies of the same memory)
        const RenderCommandList* lists[] = {g_prologueLists[frame].get()};
        g_queue->executeCommandLists(lists, 1);
      }
      // The presenter behind (this frame waited for room there: pictures
      // come as fast as it shows them, so what waits stays waiting): this
      // frame's pictures between left out, and it catches up by one.
      // (paced frames only: a slow screen's pictures are spread by the clock, and wait there)
      const bool behind = interp->paced && roomWaited > 4'000'000;
      if (behind) {
        static uint64_t count = 0;
        if (++count <= 10 || count % 600 == 0) {
          REXLOG_INFO("video: interp: the presenter is behind ({:.1f} ms waited for room): a frame's pictures "
                      "between left out ({} times)", double(roomWaited) / 1e6, count);
        }
      }
      size_t k = 0;
      for (; k < recorded && !behind; k++) {
        auto& semaphore = g_interpAcquire[frame][k];
        auto& interpList = g_interpLists[frame][k];
        auto& fence = g_interpFences[frame][k];
        uint32_t index = 0;
        int64_t acquireStart = SteadyNs();
        hurryIfShort(pictures);
        if (!acquire(semaphore.get(), &index)) {
          break;
        }
        NoteAcquire(SteadyNs() - acquireStart);
        parts.acquire += SteadyNs() - acquireStart;
        growSemaphores();
        layouts.AtEnd();  // (the lists recorded since moved plume's idea of them on)
        shotPicture = int(k);
        blit(interpList.get(), index);
        RestoreCarried(interpList.get(), carried);  // (the next picture, or the frame, starts from them)
        layouts.BackToStart(interpList.get());
        interpList->end();
        RenderCommandSemaphore* wait = semaphore.get();
        RenderCommandSemaphore* signal = g_renderSemaphores[index].get();
        const RenderCommandList* lists[] = {interpList.get()};
        g_queue->executeCommandLists(lists, 1, &wait, 1, &signal, 1, fence.fence.get());
        fence.Submitted();
        indices[pictures] = index;
        signalSemaphores[pictures] = signal;
        doneFences[pictures] = &fence;
        pictures++;
      }
      for (; k < recorded; k++) {
        g_interpLists[frame][k]->end();  // (recorded, not shown: no image)
      }
      layouts.AtEnd();
    } else if (recorded) {
      for (size_t k = 0; k < recorded; k++) {
        g_interpLists[frame][k]->end();
      }
    }
    if (g_swapChainValid && !ownHidden) {
      hurryIfShort(pictures);
      int64_t acquireStart = SteadyNs();
      g_swapChainValid = acquire(g_acquireSemaphores[frame].get(), &frameIndex);
      if (InterpEnabled()) {
        NoteAcquire(SteadyNs() - acquireStart);
      }
      g_blockedNs = SteadyNs() - acquireStart;  // (the present's wait is added below)
      parts.acquire += SteadyNs() - acquireStart;
    }
    growSemaphores();
    if (g_swapChainValid) {
      WriteGpuMark(list, frame, presentMark);
      if (!ownHidden) {
        shotPicture = 9;
        blit(list, frameIndex);
      }
    }
    WriteGpuMark(list, frame, endMark);

    list->end();
    if (g_swapChainValid && !hide && (!ownHidden || pictures)) {
      static int64_t submitNs = 0, submitMaxNs = 0;
      if (!ownHidden) {
        RenderCommandSemaphore* waits[] = {g_acquireSemaphores[frame].get()};
        RenderCommandSemaphore* signals[] = {g_renderSemaphores[frameIndex].get()};
        int64_t submitStart = SteadyNs();
        submit(list, waits, 1, signals, 1);
        int64_t took = SteadyNs() - submitStart;
        parts.submit += took;
        submitNs += took;
        submitMaxNs = std::max(submitMaxNs, took);
        indices[pictures] = frameIndex;
        signalSemaphores[pictures] = signals[0];
        pictures++;
      } else {
        submit(list, nullptr, 0, nullptr, 0);  // (its pictures between only)
      }
      FrameSubmitted();
      static uint64_t presents = 0;
      if (InterpEnabled() && interp && interp->paced && !starved) {
        // Each at its time on the display's grid.
        int64_t readyNs = SteadyNs();
        // The time to make them, without the wait for room in the presenter:
        // that wait comes of the pictures' own times, and counted here it
        // fed itself (a queue once full put every frame's pictures later,
        // which kept it full: the render thread waiting 15 ms a frame, the
        // pictures 30 ms behind, for the rest of the session).
        int64_t lag = std::max<int64_t>(readyNs - interp->presentNs - roomWaited, 0);
        int64_t kept = g_interpReadyLagNs.load();
        g_interpReadyLagNs = lag > kept ? lag : kept - (kept - lag) / 64;  // (the slowest, let go slowly)
        static uint64_t late = 0, shownPaced = 0;
        for (uint32_t i = 0; i < pictures; i++) {
          // (the frame's own takes the last time, with fewer pictures made
          // than asked for too: the images left)
          int64_t at = i + 1 == pictures && !ownHidden && !interp->times.empty() ? interp->times.back()
                       : i < interp->times.size()                                 ? interp->times[i]
                                                                                  : readyNs;
          late += at < readyNs;
          shownPaced++;
          g_presenter.Push({indices[i], signalSemaphores[i], at, presents, doneFences[i], inputNs,
                            uint8_t((i == 0 ? 1 : 0) | (i + 1 == pictures ? 2 : 0)), true});
        }
        if (shownPaced >= 6000) {
          REXLOG_INFO("video: interp: paced by the display ({:.2f} Hz, a picture each {} refresh): {} of {} "
                      "pictures ready after their time; made {:.1f} ms after the present at most lately",
                      1e9 / double(std::max<int64_t>(InterpRefreshNs(), 1)), InterpDivider(), late, shownPaced,
                      double(g_interpReadyLagNs.load()) / 1e6);
          late = shownPaced = 0;
        }
      } else if (InterpEnabled() && interp && !starved) {
        // One at a time, a part of the frame interval apart (Presenter); a
        // slow screen's evenly over the time since its last full frame, the
        // first at once.
        int64_t firstNs = SteadyNs();
        const bool timed = interp && interp->slow && !interp->partial && pictures > 1;
        // A slow screen's: one after another a spacing apart, on from the
        // last frame's (the game's frames come unevenly, 26 then 41 ms), the
        // first no sooner than now.
        static int64_t slowNext = 0;
        int64_t spacing = 0;
        if (timed) {
          spacing = interp->spacingNs ? interp->spacingNs : interp->spanNs / pictures;
          if (slowNext > firstNs + 4 * interp->spanNs || slowNext + 4 * interp->spanNs < firstNs) {
            slowNext = firstNs;  // (a new screen, or far off)
          }
          while (slowNext < firstNs) {
            slowNext += spacing;
          }
        }
        for (uint32_t i = 0; i < pictures; i++) {
          int64_t at = timed ? slowNext : firstNs + int64_t(intervalNs * (i + 1) / pictures);
          if (timed) {
            slowNext += spacing;
          }
          g_presenter.Push({indices[i], signalSemaphores[i], at, presents, doneFences[i], inputNs,
                            uint8_t((i == 0 ? 1 : 0) | (i + 1 == pictures ? 2 : 0)), timed});
        }
      } else {
        // (no pictures: autopause, a cut. Shown at once as with interpolation
        // off, after any still waiting: through the presenter it came a whole
        // frame later, and where the GPU took 10 ms a frame the game ran at 51)
        if (InterpEnabled()) {
          g_presenter.WaitFor(0);
        }
        EvenOutPresent();
        int64_t presentStart = SteadyNs();
        static_cast<plume::VulkanSwapChain*>(g_swapChain.get())
            ->setPresentImmediate(g_adaptiveSwitch.load(std::memory_order_relaxed) && AdaptiveShowsAtOnce());
        g_swapChainValid = g_swapChain->present(indices[0], &signalSemaphores[0], 1);
        if (g_swapChainValid) {
          g_picturesPresented.fetch_add(1, std::memory_order_relaxed);
        }
        // gbmp: the frame limit 30: the same picture once more (the next refresh), FIFO pacing the game.
        if (g_swapChainValid && g_presentTwice.load(std::memory_order_relaxed) && !InterpEnabled() &&
            !ownHidden) {
          auto& repeatList = g_repeatLists[frame];
          auto& repeatFence = g_repeatFences[frame];
          auto& repeatAcquire = g_repeatAcquire[frame];
          if (!repeatList) {
            repeatList = g_queue->createCommandList();
            repeatFence = g_device->createCommandFence();
            repeatAcquire = g_device->createCommandSemaphore();
          }
          if (g_repeatPending[frame]) {
            g_queue->waitForCommandFence(repeatFence.get());
            g_repeatPending[frame] = false;
          }
          uint32_t repeatIndex = 0;
          if (acquire(repeatAcquire.get(), &repeatIndex)) {
            growSemaphores();
            repeatList->begin();
            shotPicture = -1;
            blit(repeatList.get(), repeatIndex);
            repeatList->end();
            RenderCommandSemaphore* wait = repeatAcquire.get();
            RenderCommandSemaphore* signal = g_renderSemaphores[repeatIndex].get();
            const RenderCommandList* lists[] = {repeatList.get()};
            g_queue->executeCommandLists(lists, 1, &wait, 1, &signal, 1, repeatFence.get());
            g_repeatPending[frame] = true;
            g_swapChainValid = g_swapChain->present(repeatIndex, &signal, 1);
          } else {
            g_swapChainValid = false;
          }
        }
        // A full FIFO queue blocks the acquire (AMD, Mesa) or the present
        // (NVIDIA): either counts.
        if (g_blockedNs + SteadyNs() - presentStart >= 1'500'000) {
          g_acquireFreeRun.store(0, std::memory_order_relaxed);
        } else if (g_acquireFreeRun.load(std::memory_order_relaxed) < 1000) {
          g_acquireFreeRun.fetch_add(1, std::memory_order_relaxed);
        }
        // (timed at the present itself, on the thread that makes it)
        ReportPresentGaps(std::chrono::steady_clock::now());
        if (inputNs) {
          NotePadToPresent(SteadyNs() - inputNs, 0);
          NotePadToPresent(SteadyNs() - inputNs, 1);
        }
      }
      if (++presents == 600 && !InterpEnabled()) {
        presents = 0;  // (the stats below are interpolation's)
      }
      if (presents == 600) {
        uint64_t shown = g_presenter.presented.exchange(0);  // (once: the order arguments are read in isn't set)
        REXLOG_INFO("video: interp: {} pictures shown for 600 frames; present {:.2f} ms each (max "
                    "{:.1f}), the frame's submit {:.2f} ms (max {:.1f})",
                    shown,
                    double(g_presenter.presentNs.exchange(0)) / 1e6 / double(std::max<uint64_t>(shown, 1)),
                    double(g_presenter.presentMaxNs.exchange(0)) / 1e6, double(submitNs) / 600e6,
                    double(submitMaxNs) / 1e6);
        submitNs = submitMaxNs = 0;
        presents = 0;
        REXLOG_INFO("video: interp: render thread ms a frame: waiting for the build {:.2f} (max {:.1f}), "
                    "recording the pictures {:.2f} (max {:.1f}), waiting for the presenter {:.2f} (max {:.1f})",
                    double(jobWaitNs) / 600e6, double(jobWaitMaxNs) / 1e6, double(replayNs) / 600e6,
                    double(replayMaxNs) / 1e6, double(roomWaitNs) / 600e6, double(roomWaitMaxNs) / 1e6);
        jobWaitNs = jobWaitMaxNs = replayNs = replayMaxNs = roomWaitNs = roomWaitMaxNs = 0;
      }
      ReportLatency();
      if (inputNs && !InterpEnabled()) {
        if (uint64_t id = g_swapChain->getPresentId()) {
          std::lock_guard lock(g_taggedMutex);
          g_tagged[id % 64] = {id, inputNs, SteadyNs()};
        }
      }
    } else {
      submit(list, nullptr, 0, nullptr, 0);
      FrameSubmitted();
    }
  });
  g_commandListPending[frame] = true;
  g_submitTicket[frame] = ++g_framesQueued;
  if (RenderThreadEnabled()) {
    g_renderThread.Send();
  }
  g_frame = (g_frame + 1) % FrameSlots();
  g_frameCount++;
  // The frame before this one waited for here, when it read back resolves:
  // they are in guest memory before the game's next frame starts, every frame
  // alike. Applied only at the slot's next use (that frame's first draw, which
  // the game's logic may run before or after), the game read last frame's
  // values some frames and older ones others: the brightness it reads back
  // wavered (the shop's door and paper panels flickering, #21 and others), and
  // so did what it reads for objects' animation (chests, #87). The GPU is one
  // frame behind at most then, where it was two.
  // Not with frame interpolation (three slots): the previous frame's job there
  // includes its pictures and their room in the presenter, and waiting for it
  // cost the game frames (54.8 fps at worst against 60 in a Chapter 1 fight at
  // 120 Hz). NG2_READBACK_SYNC=0 leaves them to the slot's next use, as before
  // 0.5.65; =1 waits with interpolation too.
  static const int readbackSync = [] {
    const char* v = std::getenv("NG2_READBACK_SYNC");
    return v && *v == '0' ? 0 : v && *v == '1' ? 2 : 1;
  }();
  if (readbackSync == 2 || (readbackSync == 1 && !InterpEnabled())) {
    uint32_t slots = FrameSlots();
    uint32_t previous = (g_frame + slots - 2) % slots;  // (g_frame is the next frame's slot now)
    if (g_commandListPending[previous] && ResolveReadbacksQueued(previous)) {
      WaitForFrame(previous, false);  // (not toward a drain request)
    }
  }
}

// Setup -----------------------------------------------------------------------

// The refresh of the display mode the window is on: at the start, and again
// when the window goes to another display or its mode changes (the Steam
// Deck's refresh slider): the pictures were paced by the first one's for the
// whole run wherever the display's own clock isn't measured steady.
void ReadModeRefresh(SDL_Window* window) {
  int64_t refresh = 0;
  if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window))) {
    if (mode->refresh_rate > 20.0f) {
      refresh = int64_t(1e9 / double(mode->refresh_rate));
      static std::atomic<int64_t> logged{0};
      if (logged.exchange(refresh) != refresh) {
        REXLOG_INFO("video: display mode {:.2f} Hz", mode->refresh_rate);
      }
    }
  }
  // NG2_INTERP_REFRESH=<Hz>: interpolation paced as for that display (tests).
  if (const char* v = std::getenv("NG2_INTERP_REFRESH"); v && std::atof(v) > 20.0) {
    refresh = int64_t(1e9 / std::atof(v));
  }
  if (refresh) {
    g_modeRefreshNs = refresh;
  }
}

bool SDLCALL WatchDisplayMode(void*, SDL_Event* event) {
  if (event->type == SDL_EVENT_WINDOW_DISPLAY_CHANGED || event->type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED) {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    if (windows && count > 0) {
      ReadModeRefresh(windows[0]);
    }
    SDL_free(windows);
  }
  return true;
}

#if defined(_WIN32)
// gbmp: the window to present to (the comparison window of nr/nr_window.cpp), instead of the game's SDL
// window, which the SDK's Xenos plugin keeps presenting to.
HWND g_targetWindow = nullptr;
#endif

bool GetRenderWindow(RenderWindow& renderWindow) {
#if defined(_WIN32)
  if (g_targetWindow) {
    renderWindow = g_targetWindow;
    REXLOG_INFO("video: Win32 window (gbmp comparison window)");
    return true;
  }
#endif
  int count = 0;
  SDL_Window** windows = SDL_GetWindows(&count);
  SDL_Window* window = (windows && count > 0) ? windows[0] : nullptr;
  SDL_free(windows);
  if (!window) {
    REXLOG_ERROR("video: no SDL window");
    return false;
  }
  ReadModeRefresh(window);
#if defined(__linux__)
  SDL_PropertiesID props = SDL_GetWindowProperties(window);
  if (auto* surface = static_cast<wl_surface*>(
          SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr))) {
    renderWindow.waylandSurface = surface;
    renderWindow.waylandDisplay = static_cast<wl_display*>(
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr));
    renderWindow.userData = window;
    renderWindow.getSize = [](void* userData, uint32_t* width, uint32_t* height) {
      int w = 0, h = 0;
      SDL_GetWindowSizeInPixels(static_cast<SDL_Window*>(userData), &w, &h);
      *width = uint32_t(w);
      *height = uint32_t(h);
    };
    REXLOG_INFO("video: Wayland window");
    return true;
  }
  renderWindow.display = static_cast<Display*>(
      SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr));
  renderWindow.window =
      static_cast<Window>(SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
  if (!renderWindow.display || !renderWindow.window) {
    REXLOG_ERROR("video: unsupported SDL video driver '{}'",
                 SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?");
    return false;
  }
  REXLOG_INFO("video: X11 window");
  return true;
#elif defined(_WIN32)
  renderWindow = static_cast<HWND>(SDL_GetPointerProperty(
      SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
  if (!renderWindow) {
    REXLOG_ERROR("video: the SDL window has no HWND");
    return false;
  }
  REXLOG_INFO("video: Win32 window");
  return true;
#else
  REXLOG_ERROR("video: unsupported platform");
  return false;
#endif
}

std::unique_ptr<RenderShader> CreateShader(const uint8_t* data, size_t size) {
  return g_device->createShader(data, size, "main", RenderShaderFormat::SPIRV);
}

void CreatePipelines() {
  // Texture heap bound to sets 0-2 (2D, 3D, cube views), sampler heap to set
  // 3, push constants: three buffer addresses (vertex, pixel, shared).
  RenderDescriptorSetBuilder textureSetBuilder;
  textureSetBuilder.begin();
  textureSetBuilder.addTexture(0, TEXTURE_DESCRIPTOR_COUNT);
  textureSetBuilder.end(true, TEXTURE_DESCRIPTOR_COUNT);
  g_textureDescriptorSet = textureSetBuilder.create(g_device.get());

  RenderDescriptorSetBuilder samplerSetBuilder;
  samplerSetBuilder.begin();
  samplerSetBuilder.addSampler(0, SAMPLER_DESCRIPTOR_COUNT);
  samplerSetBuilder.end(true, SAMPLER_DESCRIPTOR_COUNT);
  g_samplerDescriptorSet = samplerSetBuilder.create(g_device.get());

  RenderPipelineLayoutBuilder layoutBuilder;
  layoutBuilder.begin(false, true);
  layoutBuilder.addDescriptorSet(textureSetBuilder);
  layoutBuilder.addDescriptorSet(textureSetBuilder);
  layoutBuilder.addDescriptorSet(textureSetBuilder);
  layoutBuilder.addDescriptorSet(samplerSetBuilder);
  layoutBuilder.addPushConstant(0, 4, PUSH_CONSTANT_SIZE,
                                RenderShaderStageFlag::VERTEX | RenderShaderStageFlag::PIXEL);
  layoutBuilder.end();
  g_pipelineLayout = layoutBuilder.create(g_device.get());

  // Blank textures for unbound slots.
  for (uint32_t i = 0; i < DESCRIPTOR_FIRST_FREE; i++) {
    RenderTextureDesc desc;
    desc.width = 1;
    desc.height = 1;
    desc.depth = 1;
    desc.mipLevels = 1;
    desc.format = RenderFormat::R8_UNORM;
    RenderTextureViewDesc viewDesc;
    viewDesc.format = desc.format;
    // NG2_DEBUG_WHITE_TEXTURES=1: unbound textures read as white, to see
    // geometry before textures work.
    static const bool white = [] {
      const char* v = std::getenv("NG2_DEBUG_WHITE_TEXTURES");
      return v && v[0] == '1';
    }();
    RenderSwizzle blank = white ? RenderSwizzle::ONE : RenderSwizzle::ZERO;
    viewDesc.componentMapping = RenderComponentMapping(blank, blank, blank, blank);
    viewDesc.mipLevels = 1;
    if (i == DESCRIPTOR_NULL_3D) {
      desc.dimension = RenderTextureDimension::TEXTURE_3D;
      desc.arraySize = 1;
      viewDesc.dimension = RenderTextureViewDimension::TEXTURE_3D;
    } else if (i == DESCRIPTOR_NULL_CUBE) {
      desc.dimension = RenderTextureDimension::TEXTURE_2D;
      desc.arraySize = 6;
      desc.flags = RenderTextureFlag::CUBE;
      viewDesc.dimension = RenderTextureViewDimension::TEXTURE_CUBE;
    } else {
      desc.dimension = RenderTextureDimension::TEXTURE_2D;
      desc.arraySize = 1;
      viewDesc.dimension = RenderTextureViewDimension::TEXTURE_2D;
    }
    g_nullTextures[i].texture = g_device->createTexture(desc);
    g_nullTextures[i].layout = RenderTextureLayout::UNKNOWN;
    g_nullTexturesReady = false;
    if (!g_nullTextures[i].texture) {
      REXLOG_ERROR("video: can't make a 1-pixel texture: no video memory");
      std::_Exit(1);
    }
    g_nullTextureViews[i] = g_nullTextures[i].texture->createTextureView(viewDesc);
    g_textureDescriptorSet->setTexture(i, g_nullTextures[i].texture.get(),
                                       RenderTextureLayout::SHADER_READ,
                                       g_nullTextureViews[i].get());
  }

  RenderSamplerDesc samplerDesc;
  samplerDesc.minFilter = RenderFilter::LINEAR;
  samplerDesc.magFilter = RenderFilter::LINEAR;
  samplerDesc.addressU = RenderTextureAddressMode::CLAMP;
  samplerDesc.addressV = RenderTextureAddressMode::CLAMP;
  samplerDesc.addressW = RenderTextureAddressMode::CLAMP;
  g_linearClampSampler = g_device->createSampler(samplerDesc);
  g_samplerDescriptorSet->setSampler(SAMPLER_LINEAR_CLAMP, g_linearClampSampler.get());

  g_fullscreenShader = CreateShader(g_fullscreen_vs, g_fullscreen_vs_size);
  g_presentShader = CreateShader(g_present_ps, g_present_ps_size);
  RenderGraphicsPipelineDesc desc;
  desc.pipelineLayout = g_pipelineLayout.get();
  desc.vertexShader = g_fullscreenShader.get();
  desc.pixelShader = g_presentShader.get();
  desc.renderTargetFormat[0] = BACKBUFFER_FORMAT;
  desc.renderTargetBlend[0] = RenderBlendDesc::Copy();
  desc.renderTargetCount = 1;
  g_presentPipeline = g_device->createGraphicsPipeline(desc);

  g_rectListShader = CreateShader(g_rect_list_gs, g_rect_list_gs_size);
  g_copyShader = CreateShader(g_copy_ps, g_copy_ps_size);
  {  // gbmp: the F8 menu, blended over the picture
    RenderGraphicsPipelineDesc menuDesc;
    menuDesc.pipelineLayout = g_pipelineLayout.get();
    menuDesc.vertexShader = g_fullscreenShader.get();
    menuDesc.pixelShader = g_copyShader.get();
    menuDesc.renderTargetFormat[0] = BACKBUFFER_FORMAT;
    menuDesc.renderTargetBlend[0] = RenderBlendDesc::AlphaBlend();
    menuDesc.renderTargetCount = 1;
    g_aoMenuPipeline = g_device->createGraphicsPipeline(menuDesc);
  }
  g_copy7e3Shader = CreateShader(g_copy_7e3_ps, g_copy_7e3_ps_size);
  g_copy7e3MsShader = CreateShader(g_copy_7e3_ms_ps, g_copy_7e3_ms_ps_size);
  g_scaleShader = CreateShader(g_scale_ps, g_scale_ps_size);
  g_stretchShader = CreateShader(g_stretch_ps, g_stretch_ps_size);
  g_debugShader = CreateShader(g_debug_ps, g_debug_ps_size);
  g_aoDebugShader = CreateShader(g_ao_debug_ps, g_ao_debug_ps_size);
  g_aoShader = CreateShader(g_ao_ps, g_ao_ps_size);
  g_fsrMotionShader = CreateShader(g_fsr_motion_ps, g_fsr_motion_ps_size);  // gbmp
  g_fsrObjectShader = CreateShader(g_fsr_object_ps, g_fsr_object_ps_size);
  g_fsrEffectsShader = CreateShader(g_fsr_effects_ps, g_fsr_effects_ps_size);
  g_aoApplyShader = CreateShader(g_ao_apply_ps, g_ao_apply_ps_size);
  g_casShader = CreateShader(g_cas_ps, g_cas_ps_size);
  g_fxaaShader = CreateShader(g_fxaa_ps, g_fxaa_ps_size);
  g_smaaEdgeShader = CreateShader(g_smaa_edge_ps, g_smaa_edge_ps_size);
  g_smaaWeightShaders[0] = CreateShader(g_smaa_weight_low_ps, g_smaa_weight_low_ps_size);
  g_smaaWeightShaders[1] = CreateShader(g_smaa_weight_medium_ps, g_smaa_weight_medium_ps_size);
  g_smaaWeightShaders[2] = CreateShader(g_smaa_weight_high_ps, g_smaa_weight_high_ps_size);
  g_smaaBlendShader = CreateShader(g_smaa_blend_ps, g_smaa_blend_ps_size);
  g_depthCopyShader = CreateShader(g_depth_copy_ps, g_depth_copy_ps_size);
  g_depthCopyMsShader = CreateShader(g_depth_copy_ms_ps, g_depth_copy_ms_ps_size);

  g_guestMemory = g_device->createBuffer(RenderBufferDesc::DefaultBuffer(
      GUEST_MEMORY_SIZE, RenderBufferFlag::CONSTANT | RenderBufferFlag::STORAGE));
  if (!g_guestMemory) {
    REXLOG_ERROR("video: no room on the GPU for the game's memory ({} MB)", GUEST_MEMORY_SIZE >> 20);
    std::_Exit(1);
  }
  g_guestMemoryAddress = g_guestMemory->getDeviceAddress();
  g_guestMemoryShadow = static_cast<uint8_t*>(std::calloc(GUEST_MEMORY_SIZE, 1));
}

}  // namespace

// As F7: the trace starts at the next present (the pad script's "trace").
void RequestTrace() {
  g_traceRequest = true;
}

bool IsNativeRenderer() {
  // The native renderer unless NG2_RENDERER=xenos (the SDK's GPU emulation,
  // to compare with).
  static const bool native = [] {
    const char* renderer = std::getenv("NG2_RENDERER");
    return !renderer || std::strcmp(renderer, "xenos") != 0;
  }();
  return native;
}

// The display clock (Frame Pacing Auto, native_gpu.cpp) -------------------
//
// A thread looks every millisecond whether the next present has reached the
// screen (VK_KHR_present_wait, without waiting: the swapchain's calls are
// serialized) and notes when it did: a refresh of the display, to about a
// millisecond. From those
// the display's period (as many refreshes as our frames take) and its last
// refresh, once steady for two seconds. It counts the frames that stayed up
// an extra refresh too (a repeat, the drift between the guest's vblank timer
// and the display, or a slow frame).
// (below: the rate of the display the window is on, as SDL reports it)
extern std::atomic<double> g_displayModeHz;
void RequestDisplayRate();

namespace {
std::atomic<int64_t> g_displayRefreshNs{0}, g_displayPeriodNs{0};
std::atomic<bool> g_displaySteady{false}, g_displayRun{false};
// (left to run at exit if the device isn't destroyed, as the other workers)
std::thread* g_displayThread = nullptr;


bool LatencyLogOn() {
  static const bool on = [] {
    const char* v = std::getenv("NG2_LATENCY_LOG");
    return v && v[0] == '1';
  }();
  return on;
}

// (the display clock's thread)
void NoteInputToScreen(int64_t inputNs, int64_t presentNs, int64_t shownNs) {
  static double toPresent = 0, toScreen = 0, worst = 0, best = 1e9;
  static uint64_t count = 0;
  static int64_t logAt = 0;
  double screen = double(shownNs - inputNs) / 1e6;
  toPresent += double(presentNs - inputNs) / 1e6, toScreen += screen, count++;
  worst = std::max(worst, screen), best = std::min(best, screen);
  if (!logAt) {
    logAt = shownNs;
  }
  if (shownNs - logAt > 10'000'000'000 && count) {
    REXLOG_INFO("latency pad to present {:.1f} ms, pad to screen {:.1f} ms (best {:.1f}, worst "
                "{:.1f}; {} frames; present to screen {:.1f})",
                toPresent / double(count), toScreen / double(count), best, worst, count,
                (toScreen - toPresent) / double(count));
    toPresent = toScreen = worst = 0, best = 1e9, count = 0, logAt = shownNs;
  }
}

void DisplayClockThread() {
  uint64_t next = 0;
  int64_t last = 0, runStart = 0, logAt = 0;
  uint64_t runUnits = 0, uneven = 0, repeats = 0, frames = 0;
  uint64_t windowUnits = 0, windowUneven = 0;
  bool steady = false;
  int steadyChanges = 0;
  uint64_t secondRepeats = 0;
  int64_t secondStart = 0;
  double period = 1e9 / 60.0;
  // Refreshes a frame takes: 1 near 60 Hz; on a 120 or 240 Hz panel 2 or 4,
  // from SDL's rate, so frames are counted in the panel's own refreshes (the
  // gaps rounded to 60 Hz units read 61 Hz on a 120 Hz laptop panel, and Auto
  // never locked). 144-170 Hz, which 60 doesn't divide, stays at 1, as before.
  int every = 1;
  while (g_displayRun.load()) {
    // (the rate is asked for from the presents, every 5 s: see Present)
    if (double hz = g_displayModeHz.load(); hz > 0) {
      int n = std::clamp(int(hz / 60.0 + 0.5), 1, 4);
      if (n > 1 && std::abs(hz / n - 60.0) > 1.2) {
        n = 1;
      }
      if (n != every) {
        every = n;
        period = 1e9 / (60.0 * every);
        last = 0;  // (measured afresh, below)
        REXLOG_INFO("video: display clock counts {} refreshes a frame ({:.2f} Hz display)", every, hz);
      }
    }
    RenderSwapChain* swapChain = g_swapChain.get();
    uint64_t id = swapChain ? swapChain->getPresentId() : 0;
    if (!id) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      continue;
    }
    if (!next || next > id + 1) {
      next = id;
    }
    if (next > id) {
      std::this_thread::sleep_for(std::chrono::microseconds(500));
      continue;
    }
    int shown = swapChain->pollPresent(next);
    if (shown <= 0) {
      if (shown < 0 || id - next > 4) {
        next = id + 1;  // an earlier swapchain's (or an error), or far behind: the next one
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      continue;
    }
    int64_t t = SteadyNs();
    // (present timing: when it was shown, not when the poll saw it)
    // (gamescope reports a frame once its flip is set, a few ms before the
    // refresh it goes out at: times up to 50 ms ahead taken)
    if (int64_t shownNs = swapChain->getPresentTime(next);
        shownNs > 0 && shownNs <= t + 50'000'000 && shownNs > t - 250'000'000) {
      // (how late the reports come, logged every 10 s: negative, early)
      static double lateSum = 0, lateWorst = -1e9;
      static int lateCount = 0;
      static int64_t lateLogAt = 0;
      double late = double(t - shownNs) / 1e6;
      lateSum += late, lateWorst = std::max(lateWorst, late), lateCount++;
      if (!lateLogAt) {
        lateLogAt = t;
      } else if (t - lateLogAt > 10'000'000'000) {
        REXLOG_INFO("video: present timing reports came {:.1f} ms after the frame was shown (latest {:.1f}; {})",
                    lateSum / lateCount, lateWorst, lateCount);
        lateSum = 0, lateWorst = -1e9, lateCount = 0, lateLogAt = t;
      }
      t = shownNs;
    }
    {
      std::lock_guard lock(g_taggedMutex);
      TaggedPresent& tag = g_tagged[next % 64];
      if (tag.id == next && tag.inputNs) {
        NoteInputToScreen(tag.inputNs, tag.presentNs, t);
        tag.id = 0;
      }
    }
    next++;
    int64_t dt = t - last;
    if (!last || dt > 250'000'000) {
      runStart = t, runUnits = 0, uneven = 0;
      windowUnits = 0, windowUneven = 0, steady = false;
      secondRepeats = 0, secondStart = t;  // (a stall: not a second of repeats)
      g_repeatsLastSecond.store(0);
      g_displaySteady.store(false);
    } else if (dt > period / 4) {  // (another present shown at the same refresh: none)
      // (k refreshes; a frame not a whole number of frame periods is off time)
      uint64_t k = std::max<uint64_t>(1, uint64_t(double(dt) / period + 0.5));
      double residual = double(dt) - double(k) * period;
      // Off time: over a fifth of a refresh away, but at least 1.2 ms (shown
      // times come from a loop that polls every millisecond: at 240 Hz a fifth
      // is less than that).
      uint64_t off = std::abs(residual) > std::max(period * 0.2, 1.2e6) || k % every ? 1 : 0;
      uint64_t extra = k >= uint64_t(every) ? k / every - 1 : 0;
      uneven += off, windowUneven += off;
      repeats += extra, frames++;
      secondRepeats += extra;
      runUnits += k, windowUnits += k;
      if (runUnits >= 60u * every) {
        period = double(t - runStart) / double(runUnits);
      }
      // Steady: fewer than 1 in 10 refreshes off their expected time, judged
      // over the first 5 s, then over each 5 s; once steady, lost only past
      // 1 in 4 (a busy GPU makes the reports jitter, #46: judged over the
      // whole run, steady was lost for good after a while, and Frame Pacing
      // Auto went back to the guest's own timer, which drifts from the display;
      // with 1 in 20 to start, a display reporting 4-5% off took minutes).
      bool was = steady;
      if (runUnits < 300) {
        steady = runUnits >= 120 && uneven * 10 < runUnits;
      } else if (windowUnits >= 300) {
        steady = steady ? windowUneven * 4 <= windowUnits : windowUneven * 10 < windowUnits;
        if (steady != was && steadyChanges < 20) {
          steadyChanges++;
          REXLOG_INFO("video: display clock {} ({} of {} refreshes off time)",
                      steady ? "steady again" : "no longer steady", windowUneven, windowUnits);
        }
        windowUnits = 0, windowUneven = 0;
      }
      // Not the display's refreshes when the rate measured isn't the display
      // mode's: with variable refresh (G-SYNC, FreeSync) the screen shows each
      // frame as it comes, so these are the game's own frame times, steady
      // near 60 Hz on a 144 Hz panel. Frame Pacing Auto locked the guest's
      // vblanks to them and the game ran away from itself, up to 68 fps
      // (#153). Not under gamescope, whose reported rate isn't always the
      // panel's.
      bool ownFrames = false;
      if (double hz = g_displayModeHz.load(); steady && hz > 0 && runUnits >= 60u * every && !UnderGamescope()) {
        // (against the nearest whole number of the measured rate: a 360 Hz
        // panel, counted one frame at a time, measures a real 60 Hz)
        double measured = 1e9 / period;
        double n = std::max(1.0, std::floor(hz / measured + 0.5));
        ownFrames = std::abs(measured * n - hz) > hz * 0.03;
        static bool logged = false;
        if (ownFrames && !logged) {
          logged = true;
          REXLOG_INFO("video: display clock follows the game's frames ({:.2f} Hz on a {:.2f} Hz display: variable "
                      "refresh?): not taken as the display's refreshes",
                      measured, hz);
        }
      }
      g_displayPeriodNs.store(int64_t(period));  // (a refresh: the lock takes every few)
      g_displayRefreshNs.store(t);
      g_displaySteady.store(steady && !ownFrames);
    }
    last = t;
    if (t - secondStart > 1'000'000'000) {
      g_repeatsLastSecond.store(secondStart ? int(secondRepeats) : 0);
      secondRepeats = 0, secondStart = t;
    }
    if (t - logAt > 10'000'000'000) {
      if (logAt) {
        int relaxations = g_lowRelaxations.load();
        uint32_t noTick = g_framesNoTick.exchange(0), manyTicks = g_framesManyTicks.exchange(0);
        REXLOG_INFO("video: display {:.3f} Hz{}, {} frames shown, {} stayed an extra refresh{}{}",
                    1e9 / period, g_displaySteady.load() ? " (steady)" : "", frames, repeats,
                    relaxations ? fmt::format(", Low queued a frame {} times", relaxations) : "",
                    noTick || manyTicks
                        ? fmt::format("; game frames with no tick {}, with 2 or more {}", noTick, manyTicks)
                        : "");
      }
      logAt = t, frames = 0, repeats = 0;
    }
  }
}
}  // namespace

void NoteInputRead() {
  if (LatencyLogOn()) {
    g_inputNs.store(SteadyNs());
  }
}

void NoteFrameTaken() {
  if (LatencyLogOn()) {
    g_handedInputNs.store(g_inputNs.load());
  }
}

// The Windows display clock's report (win_display.cpp), where there is no
// VK_KHR_present_wait: the monitor's vblanks, not our frames, so no counts.
void ReportWindowsVblank(int64_t vblankNs, int64_t periodNs, bool steady) {
  g_displayPeriodNs.store(periodNs);
  g_displayRefreshNs.store(vblankNs);
  g_displaySteady.store(steady && periodNs > 0);
}

// The display's refresh: measured (VK_KHR_present_wait) when steady, else
// the display mode's; 0 not known.
int64_t InterpRefreshNs() {
  int64_t last = 0, period = 0;
  if (DisplayRefresh(&last, &period)) {
    return period;
  }
  return g_modeRefreshNs.load();
}

int64_t ModeRefreshNs() {
  return g_modeRefreshNs.load();
}

InterpUpload AllocateInterpUpload(uint32_t slot, uint64_t size, uint64_t alignment) {
  Upload upload = AllocateFrom(g_interpUploads[slot], size, alignment);
  return {upload.buffer, upload.offset, upload.data, upload.address};
}

bool UsesRenderThread() {
  return RenderThreadEnabled();
}

// gbmp: the display clock's last vblank and measured period even when it isn't judged steady (the DXGI
// clock gives up for good on a refresh it takes for variable; the frame limit's lock only needs a grid).
bool DisplayRefreshAny(int64_t* lastNs, int64_t* periodNs) {
  int64_t last = g_displayRefreshNs.load(), period = g_displayPeriodNs.load();
  if (!last || period < 4'000'000 || period > 50'000'000 || SteadyNs() - last > 250'000'000) {
    return false;
  }
  *lastNs = last, *periodNs = period;
  return true;
}

bool DisplayRefresh(int64_t* lastNs, int64_t* periodNs) {
  int64_t last = g_displayRefreshNs.load(), period = g_displayPeriodNs.load();
  if (!g_displaySteady.load() || !last || !period || SteadyNs() - last > 250'000'000) {
    return false;
  }
  *lastNs = last, *periodNs = period;
  return true;
}

// Under gamescope (the Steam Deck's Game Mode, or a game run through it):
// it reports a frame reaching the screen at uneven times, a few ms either way,
// so the two settings that go by those reports misbehave there. Input Latency
// Low (each frame waits until the last is shown) made the frames come in
// pairs, 6 then 28 ms apart, and Frame Pacing Auto (the guest's vblanks on the
// reported refreshes) made them uneven: there they act as Standard and Timer.
bool DrainRequested() {
  return g_drainRequest.exchange(false, std::memory_order_relaxed);
}

// The rate of the display the window is on, as SDL reports it (0 unknown):
// sampled on the UI thread (SDL's display queries belong there), asked for
// every 5 s from the vsync thread (the window may move to another display).
rex::ui::WindowedAppContext* g_appContext = nullptr;
std::atomic<double> g_displayModeHz{0.0};
std::atomic<bool> g_displayModeQueued{false};
std::atomic<bool> g_presentDrainCheck{false};  // off before the swapchain goes

void NoteDrawStack(const std::string& stack) {
  g_drawStack = stack;
}

void SetAppContext(rex::ui::WindowedAppContext* context) {
  g_appContext = context;
}

void RequestDisplayRate() {
  if (!g_appContext || g_displayModeQueued.exchange(true)) {
    return;
  }
  g_appContext->CallInUIThreadDeferred([] {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    SDL_Window* window = (windows && count > 0) ? windows[0] : nullptr;
    SDL_free(windows);
    const SDL_DisplayMode* mode =
        window ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)) : nullptr;
    g_displayModeHz.store(mode ? double(mode->refresh_rate) : 0.0);
    g_displayModeQueued.store(false);
  });
}

// gbmp: a window (not full screen, not maximized) made the aspect's shape at its height, on the UI thread (the
// F8 menu's aspect ratio; declared with the menu, in its unnamed namespace).
namespace {
void FitWindowToAspect(float aspect) {
  if (!g_appContext) {
    return;
  }
  g_appContext->CallInUIThreadDeferred([aspect] {
    int count = 0;
    SDL_Window** windows = SDL_GetWindows(&count);
    SDL_Window* window = (windows && count > 0) ? windows[0] : nullptr;
    SDL_free(windows);
    if (!window || (SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED))) {
      return;
    }
    int w = 0, h = 0;
    SDL_GetWindowSize(window, &w, &h);
    if (h > 0) {
      SDL_SetWindowSize(window, int(std::lround(h * aspect)), h);
    }
  });
}
}  // namespace

bool PresentQueueDrained() {
  // (FIFO as created, not Mailbox, which never blocks; not Low, which empties
  // the queue on purpose; a display near 60 Hz: a faster one or a variable
  // one never holds a frame at 60 fps, so there's nothing to refill)
  if (!g_presentDrainCheck.load() || !REXCVAR_GET(vsync) || REXCVAR_GET(input_latency) == 1 ||
      UnderGamescope() || !g_swapChain->isVsyncEnabled() ||
      g_acquireFreeRun.load(std::memory_order_relaxed) < 30) {
    return false;
  }
  static int64_t askedNs = 0;
  int64_t now = SteadyNs();
  if (!askedNs || now - askedNs > 5'000'000'000) {
    askedNs = now;
    RequestDisplayRate();
  }
  double rate = g_displayModeHz.load();
  return rate >= 59.0 && rate <= 61.0;
}

bool UnderGamescope() {
  static const bool under = [] {
    const char* v = std::getenv("GAMESCOPE_WAYLAND_DISPLAY");
    bool yes = v && v[0];
    if (yes) {
      REXLOG_INFO("video: under gamescope");
    }
    return yes;
  }();
  return under;
}

// Under gamescope, where present_wait reports when gamescope took a frame,
// not when it was shown: Input Latency Low needs the shown times, which
// VK_EXT_present_timing gives where gamescope offers it (SteamOS 3.10; on a
// Deck in Game Mode, pad to screen 71 -> 55 ms while Low holds). Without it
// Low acts as Standard. Frame Pacing Auto acts as Timer under gamescope
// (NG2_TEST_GAMESCOPE_AUTO=1 lets it run), but Low there locks the vblanks to
// the display itself (LowLocksVblanks).
bool GamescopeUntimed() {
  if (!UnderGamescope()) {
    return false;
  }
  // (NG2_TEST_UNTIMED=1: as without it, the shown times still measured)
  static const bool untimedTest = TestSwitch("NG2_TEST_UNTIMED", "1");
  // (from the vblank thread too: g_presentDrainCheck is cleared before the
  // swapchain goes, as for PresentQueueDrained)
  if (!g_presentDrainCheck.load() || !g_swapChain) {
    return true;  // (not known yet: logged once there is one)
  }
  const bool timed = g_swapChain->hasPresentTiming() && !untimedTest;
  static std::atomic<int> logged{-1};
  if (logged.exchange(timed ? 1 : 0) != (timed ? 1 : 0)) {
    REXLOG_INFO("video: under gamescope {}; Frame Pacing Auto acts as Timer",
                timed ? "with present timing: Input Latency Low on (it locks the vblanks to the display)"
                      : "without present timing: Input Latency Low acts as Standard");
  }
  return !timed;
}

// Input Latency Low under gamescope with present timing: the guest's vblanks
// on the display's refreshes, half a refresh after them, whichever Frame
// Pacing is set. Each frame there waits until the last is shown, which
// gamescope reports a few ms before its refresh: a vblank near that moment
// (the guest timer drifting by, about every 8 minutes at 59.998 Hz, or Auto's
// 5%) made the game's steps land on the presents' edge for minutes, up to 18
// frames a second without a step and as many with two. Half a refresh after
// it they never did (4-minute runs on a Deck: 25% still did).
bool LowLocksVblanks() {
  return REXCVAR_GET(input_latency) == 1 && UnderGamescope() && !GamescopeUntimed() && !InterpEnabled();
}

int64_t DisplayClockNow() {
  return SteadyNs();
}

bool CreateHostDevice() {
  std::lock_guard lock(g_mutex);
  g_resolutionScale = RenderScaleHalves();
  g_finalScale = g_resolutionScale;  // (until the window's size is known: ApplyRenderScale)
  g_sceneScale = g_resolutionScale;  // gbmp (FSR's lower one from the first ApplyRenderScale)
  g_antialiasing = AntialiasingSetting();
  RenderWindow renderWindow{};
  if (!GetRenderWindow(renderWindow)) {
    return false;
  }
#if defined(_WIN32)
  g_logWindow = renderWindow;
#endif

  g_interface = CreateVulkanInterface();
  if (!g_interface) {
    REXLOG_ERROR("video: Vulkan is not available");
    return false;
  }
  // gbmp: gbmp.nr_gpu, a part of the adapter's name (case-insensitive): the first device whose name holds it.
  std::string preferred;
  for (const std::string& name : g_interface->getDeviceNames()) {
    REXLOG_INFO("video: Vulkan device available: '{}'", name);
    auto lower = [](std::string v) {
      for (char& c : v) c = char(std::tolower(uint8_t(c)));
      return v;
    };
    if (preferred.empty() && !g_preferredDevice.empty() && lower(name).find(lower(g_preferredDevice)) != std::string::npos) {
      preferred = name;
    }
  }
  if (!g_preferredDevice.empty() && preferred.empty()) {
    REXLOG_WARN("video: no Vulkan device named like '{}': the default one", g_preferredDevice);
  }
  g_device = g_interface->createDevice(preferred);
  if (!g_device) {
    REXLOG_ERROR("video: no usable Vulkan device");
    return false;
  }
  REXLOG_INFO("video: Vulkan device '{}'", g_device->getDescription().name);
  {
    const char* v = std::getenv("NG2_PROLOGUE");
    g_prologueMode = v ? std::clamp(std::atoi(v), 0, 2) : 0;
    if (g_prologueMode) {
      REXLOG_INFO("video: guest memory copies before the frame ({})",
                  g_prologueMode == 2 ? "own submit" : "in the frame's submit");
    }
  }

  g_queue = g_device->createCommandQueue(RenderCommandListType::DIRECT);
  for (size_t i = 0; i < NUM_FRAMES; i++) {
    g_commandLists[i] = g_queue->createCommandList();
    g_prologueLists[i] = g_queue->createCommandList();
    g_prologueOpen[i] = false;
    g_commandFences[i] = g_device->createCommandFence();
    g_acquireSemaphores[i] = g_device->createCommandSemaphore();
  }

  g_swapChain = g_queue->createSwapChain(renderWindow, SwapChainImages(), BACKBUFFER_FORMAT, 1);
  g_swapChain->setAcquireInShortWaits(InterpEnabled());  // (see SwitchInterp)
  // VK_EXT_present_timing under gamescope (GamescopeUntimed); NG2_PRESENT_TIMING=0
  // never, =1 everywhere it's offered (for tests).
  static const int presentTiming = [] {
    const char* v = std::getenv("NG2_PRESENT_TIMING");
    return v && (v[0] == '0' || v[0] == '1') ? v[0] - '0' : -1;
  }();
  const bool timing = presentTiming >= 0 ? presentTiming == 1 : UnderGamescope();
  if (timing && g_device->getCapabilities().presentTiming) {
    g_swapChain->setPresentTiming(true);
  }
  if (UpdateExclusiveMode() || (timing && g_device->getCapabilities().presentTiming)) {
    g_swapChain->resize();  // (made again with them)
  }
  REXLOG_INFO("video: present timing {}", g_swapChain->hasPresentTiming() ? "on"
              : g_device->getCapabilities().presentTiming ? (timing ? "not offered by the surface" : "off")
                                                          : "not offered by the device");
  SetInterpPictureCap();
  LogSwapChainSize();
  g_presentDrainCheck.store(g_swapChain != nullptr);
  // NG2_TEST_DXGI_CLOCK=1 (Windows): the DXGI display clock even with present_wait.
  static const bool forceDxgi = [] {
#if defined(_WIN32)
    const char* v = std::getenv("NG2_TEST_DXGI_CLOCK");
    return v && v[0] == '1';
#else
    return false;
#endif
  }();
  if (g_device->getCapabilities().presentWait && !forceDxgi) {
    g_displayRun.store(true);
    g_displayThread = new std::thread([] {
#if defined(__linux__)
      pthread_setname_np(pthread_self(), "Display Clock");
#endif
      DisplayClockThread();
    });
    // The game exits without DestroyHostDevice, so at exit the thread was still polling g_swapChain while
    // the static destructors freed it (access violation on closing the game). An atexit handler registered
    // now runs before the destructors of the statics made earlier (g_swapChain included): stop it there.
    static const bool atExit = [] {
      std::atexit([] {
        g_displayRun.store(false);
        if (g_displayThread && g_displayThread->joinable()) {
          g_displayThread->join();
        }
      });
      return true;
    }();
    (void)atExit;
  }
#if defined(_WIN32)
  else {
    // (no present_wait, as on AMD's Windows driver: the monitor's vblanks from DXGI)
    g_displayRun.store(true);
    if (StartWindowsDisplayClock(renderWindow, &g_displayRun, SteadyNs, ReportWindowsVblank)) {
      REXLOG_INFO("video: display clock from the monitor's vblanks (DXGI)");
    } else {
      g_displayRun.store(false);
    }
  }
#endif
  SDL_AddEventWatch(WatchTraceKey, nullptr);
  SDL_AddEventWatch(WatchDisplayMode, nullptr);
  // (whether the GPU can do Input Latency Low, not the setting: logged as both, #78)
  REXLOG_INFO("video: Input Latency Low supported (waits for the screen): {}; set to {}",
              g_device->getCapabilities().presentWait ? "yes" : "no (VK_KHR_present_wait missing)",
              REXCVAR_GET(input_latency) == 1 ? "Low" : "Standard");
  REXLOG_INFO("video: vertex shaders round toward zero: {}",
              RoundTowardZero()                          ? "yes"
              : g_device->getCapabilities().roundingModeRTZ ? "no (NG2_RTZ=0)"
                                                            : "no (the GPU can't)");
  // plume always returns an object; one that failed (no surface, no present
  // support, format not offered) has no images.
  if (!g_swapChain || g_swapChain->getTextureCount() == 0) {
    REXLOG_ERROR("video: cannot create the swapchain");
    return false;
  }
  g_swapChain->setVsyncEnabled(true);
  {  // gbmp: the V-Sync modes the surface offers (the F8 menu's others are grey)
    const auto* swapChain = static_cast<plume::VulkanSwapChain*>(g_swapChain.get());
    const auto& offered = swapChain->supportedPresentModes;
    auto has = [&](VkPresentModeKHR m) { return std::find(offered.begin(), offered.end(), m) != offered.end(); };
    g_presentModesOffered = (has(VK_PRESENT_MODE_IMMEDIATE_KHR) ? 1u : 0u) | 2u |
                            (has(VK_PRESENT_MODE_MAILBOX_KHR) ? 4u : 0u) |
                            (has(VK_PRESENT_MODE_FIFO_RELAXED_KHR) || swapChain->hasPresentModeSwitch() ? 8u : 0u);
    REXLOG_INFO("video: V-Sync {} (offered: on{}{}{})", kPresentModeNames[EffectivePresentMode()],
                has(VK_PRESENT_MODE_IMMEDIATE_KHR) ? ", off" : "", has(VK_PRESENT_MODE_MAILBOX_KHR) ? ", mailbox" : "",
                swapChain->hasPresentModeSwitch() ? ", adaptive" : has(VK_PRESENT_MODE_FIFO_RELAXED_KHR) ? ", adaptive (FIFO relaxed)" : "");
  }
  g_swapChainValid = !g_swapChain->needsResize();
  LogSwapChainSize();

  CreatePipelines();
  StartPipelineWorkers();
  MakeListedPipelines();
  return true;
}

void ShowMovieFrame(const uint8_t* const planes[3], const uint32_t pitches[3], uint32_t width,
                    uint32_t height) {
  if (!width || !height) {
    return;
  }
  // BT.601, limited range (WMV / VC-1), converted outside the lock.
  static thread_local std::vector<uint8_t> rgba;
  rgba.resize(size_t(width) * height * 4);
  for (uint32_t y = 0; y < height; y++) {
    const uint8_t* lumaRow = planes[0] + size_t(y) * pitches[0];
    const uint8_t* uRow = planes[1] + size_t(y / 2) * pitches[1];
    const uint8_t* vRow = planes[2] + size_t(y / 2) * pitches[2];
    uint8_t* out = rgba.data() + size_t(y) * width * 4;
    for (uint32_t x = 0; x < width; x++) {
      float luma = 1.164f * (float(lumaRow[x]) - 16.0f);
      float u = float(uRow[x / 2]) - 128.0f, v = float(vRow[x / 2]) - 128.0f;
      auto clamp8 = [](float f) { return uint8_t(std::clamp(f + 0.5f, 0.0f, 255.0f)); };
      out[x * 4 + 0] = clamp8(luma + 1.596f * v);
      out[x * 4 + 1] = clamp8(luma - 0.392f * u - 0.813f * v);
      out[x * 4 + 2] = clamp8(luma + 2.017f * u);
      out[x * 4 + 3] = 255;
    }
  }
  std::lock_guard lock(g_movieMutex);
  g_movieWidth = width, g_movieHeight = height;
  g_movieRGBA.swap(rgba);
  g_movieSerial++;
  g_movieTime = std::chrono::steady_clock::now();
}

void KeepMovieShown() {
  std::lock_guard lock(g_movieMutex);
  g_movieTime = std::chrono::steady_clock::now();
}

void MarkFrameStart() {
  g_frameStartNs = std::chrono::steady_clock::now().time_since_epoch().count();
}

bool RecordInlineShaderConstants(uint32_t first, uint32_t count, uint32_t address);  // (draw worker)

void OnInlineShaderConstants(uint32_t first, uint32_t count, uint32_t address) {
  if (!RecordInlineShaderConstants(first, count, address)) {
    RunInlineShaderConstants(first, count, address);
  }
}

void SetAmbientOcclusion(int32_t quality, double strength) {
  g_aoOn = quality > 0;
  g_aoQuality = quality > 0 ? std::clamp(quality, 1, 3) : 2;
  g_aoStrength = float(std::clamp(strength, 0.0, 1.0));
}

void SetPostEffects(bool cas, double sharpness, int32_t fxaa, int32_t smaa, int32_t msaa) {
  g_casOn = cas;
  g_casSharpness = float(std::clamp(sharpness, 0.0, 1.0));
  g_fxaaOn = fxaa > 0;
  g_fxaaQuality = fxaa > 0 ? std::clamp(fxaa, 1, 3) : 2;
  g_smaaOn = smaa > 0;
  g_smaaQuality = smaa > 0 ? std::clamp(smaa, 1, 3) : 2;
  int32_t samples = msaa >= 8 ? 8 : msaa >= 4 ? 4 : msaa >= 2 ? 2 : 0;
  if (samples) {
    g_fxaaOn = false;  // (FXAA, SMAA, MSAA: one at a time, MSAA kept, then SMAA)
    g_smaaOn = false;
  }
  if (g_smaaOn.load()) {
    g_fxaaOn = false;
  }
  g_msaaSamples = samples ? samples : 4;  // (off: the menu's choice stays at 4x)
  REXCVAR_SET(antialiasing, samples);
}

void UseGraphicsFile(const std::filesystem::path& path, uint32_t keep) {
  LoadGraphicsFile(path, keep);
}

void SetFrameLimit(int32_t fps, std::function<void(int32_t)> apply) {
  g_frameLimit = fps <= 30 ? 30 : 60;
  g_frameLimitHandler = std::move(apply);
}

void SetPresentMode(int32_t mode) {
  REXCVAR_SET(present_mode, std::clamp(mode, 0, 3));
}

bool LateFramesAtOnce() { return g_lateFramesAtOnce.load(std::memory_order_relaxed); }

void SetPresentTwice(bool on) {
  g_presentTwice.store(on, std::memory_order_relaxed);
}

}  // namespace ng2::video
namespace gbmp::nr {
void PushAchievementToast(ToastText toast) {
  std::lock_guard lock(ng2::video::g_toastMutex);
  const auto delay = std::chrono::milliseconds(toast.playstation ? 3000 : 1000);
  if (ng2::video::g_toastQueue.size() < 16) {
    ng2::video::g_toastQueue.push_back({std::move(toast), std::chrono::steady_clock::now() + delay});
  }
}
}  // namespace gbmp::nr
namespace ng2::video {

void SetFsr(bool on, int32_t mode, double sharpness) {
  g_fsrOn = on;
  (void)mode;  // (neural AA runs at native resolution only)
  if (sharpness >= 0.0) {  // (given on the command line: for every type; else each type's default)
    g_fsrSharpness = float(std::clamp(sharpness, 0.0, 1.0));
    for (auto& value : g_typeSharpness) value = g_fsrSharpness.load();
  } else {
    g_fsrSharpness = g_typeSharpness[NeuralType()].load();
  }
}

void SetFpsCounter(bool shown) {
  g_fpsShown = shown;
}

bool AoMenuOpen() {
  return g_aoMenuOpen.load();
}

void ToggleAoMenu() {
  bool open = !g_aoMenuOpen.load();
  g_aoMenuOpen = open;
  REXLOG_INFO("video: AO menu {} (F8)", open ? "open" : "closed");
}

void SetShowEvery(int32_t n) {
  g_showEvery = std::max(n, 1);
}

void SetInterpolation(int32_t mode) {
  REXCVAR_SET(frame_interpolation, mode);
}

void SetDrawWorker(bool on);  // (after the worker)

void SetSyncPipelines(bool on) {
  REXCVAR_SET(async_pipelines, !on);
}

void SetRenderScale(double scale) {
  REXCVAR_SET(render_scale, scale);
}

void SetPreferredDevice(const std::string& name) {
  g_preferredDevice = name;
}

void SetWritesGuestMemory(bool on) {
  g_writesGuestMemory = on;
}

void RunTilingExtent(uint32_t width, uint32_t height) {
  g_tilingWidth = width;
  g_tilingHeight = height;
}

void SetTargetWindow(void* window) {
#if defined(_WIN32)
  g_targetWindow = static_cast<HWND>(window);
#endif
}

void SetPipelineListPath(const std::filesystem::path& path) {
  g_pipelineListPath = path;
}

void StopDrawWorker();

namespace {

// Resolves the CPU reads ------------------------------------------------------
// The game decides some things from pictures it resolves to small textures and
// then reads on the CPU: a lens flare's visibility is 3600 points drawn into a
// 3x3 target with additive blending (each adds where the scene's depth leaves
// it in view), resolved, and summed by the CPU (#65). Resolves only write host
// textures, so small resolve destinations are also copied into a readback
// buffer and written into guest memory, in the texture's own layout (tiling,
// endianness), once the GPU has finished the frame: at the wait for the frame
// slot, two frames later. At a render scale above 1 a guest texel covers
// scale x scale host texels: float ones are added (counts of points, one host
// pixel each), normalized ones averaged (pictures). The resolved texture's
// memory hash is refreshed so the GPU keeps reading the host texture.
// NG2_RESOLVE_READBACK=0 turns this off.
struct ResolveReadbackItem {
  uint32_t address = 0;  // guest physical, the texture's base
  xenos::xe_gpu_texture_fetch_t fetch{};
  TextureFormatInfo info;
  uint32_t width = 0, height = 0;  // guest texels
  uint32_t halfScale = 2;
  uint32_t rowWidth = 0;  // host texels a row of the readback spans
  RenderFormat format = RenderFormat::UNKNOWN;
  const RenderBuffer* buffer = nullptr;
  uint64_t offset = 0;  // into the buffer
  bool toGuest = true;    // written into guest memory (else only dumped)
  std::string dumpPath;   // F7 trace: the host texels written raw to this file
};
struct ResolveReadback {
  std::unique_ptr<RenderBuffer> buffer;
  std::vector<std::unique_ptr<RenderBuffer>> retired;  // outgrown this frame: still read by its copies
  uint64_t capacity = 0, used = 0;
  std::vector<ResolveReadbackItem> items;
};
ResolveReadback g_resolveReadbacks[NUM_FRAMES];
// Resolves up to 64x64 are read back (the brightness chain, the lens flare's
// 3x3). Not by texel count: Chapter 9's opening resolves an 80x45 picture of
// the screen, and with it read back the game waits on it forever (#73).
constexpr uint32_t kReadbackSide = 64;

bool ResolveReadbackOn() {
  static const bool on = !TestSwitch("NG2_RESOLVE_READBACK", "0");
  return on;
}

float HalfToFloat(uint16_t h) {
  uint32_t sign = uint32_t(h & 0x8000) << 16, exponent = (h >> 10) & 0x1F, mantissa = h & 0x3FF;
  uint32_t bits;
  if (exponent == 0) {
    if (mantissa == 0) {
      bits = sign;
    } else {  // subnormal
      exponent = 1;
      while (!(mantissa & 0x400)) {
        mantissa <<= 1;
        exponent--;
      }
      mantissa &= 0x3FF;
      bits = sign | ((exponent + 112) << 23) | (mantissa << 13);
    }
  } else if (exponent == 31) {
    bits = sign | 0x7F800000 | (mantissa << 13);
  } else {
    bits = sign | ((exponent + 112) << 23) | (mantissa << 13);
  }
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}

uint16_t FloatToHalf(float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, 4);
  uint32_t sign = (bits >> 16) & 0x8000;
  int32_t exponent = int32_t((bits >> 23) & 0xFF) - 127 + 15;
  uint32_t mantissa = bits & 0x7FFFFF;
  if (((bits >> 23) & 0xFF) == 0xFF) {  // inf or NaN
    return uint16_t(sign | 0x7C00 | (mantissa ? 0x200 : 0));
  }
  if (exponent >= 31) {
    return uint16_t(sign | 0x7C00);  // too large: infinity
  }
  if (exponent <= 0) {
    if (exponent < -10) {
      return uint16_t(sign);
    }
    mantissa |= 0x800000;
    uint32_t shift = uint32_t(14 - exponent);
    uint32_t half = mantissa >> shift;
    if ((mantissa >> (shift - 1)) & 1) {
      half++;  // round half up
    }
    return uint16_t(sign | half);
  }
  uint32_t half = uint32_t(exponent << 10) | (mantissa >> 13);
  if (mantissa & 0x1000) {
    half++;  // round half up (may carry into the exponent, correctly)
  }
  return uint16_t(sign | half);
}

// One guest texel's bytes (before the endian swap) from its host texels.
void CombineReadbackTexels(const ResolveReadbackItem& item, const uint8_t* data, uint32_t x,
                           uint32_t y, uint8_t* out) {
  const uint32_t bytes = item.info.bytesPerBlock, half = item.halfScale;
  auto at = [&](uint32_t hx, uint32_t hy) {
    return data + item.offset + (uint64_t(hy) * item.rowWidth + hx) * bytes;
  };
  if (half == 2) {
    std::memcpy(out, at(x, y), bytes);
    return;
  }
  // The guest texel's host texels (at a half scale, 1 or 2 each way).
  const uint32_t x0 = HostCoord(x, half), x1 = std::max(HostCoord(x + 1, half), x0 + 1);
  const uint32_t y0 = HostCoord(y, half), y1 = std::max(HostCoord(y + 1, half), y0 + 1);
  const uint32_t count = (x1 - x0) * (y1 - y0);
  switch (item.format) {
    case RenderFormat::R32_FLOAT:
    case RenderFormat::R32G32_FLOAT:
    case RenderFormat::R32G32B32A32_FLOAT: {
      float sum[4] = {};
      for (uint32_t hy = y0; hy < y1; hy++) {
        for (uint32_t hx = x0; hx < x1; hx++) {
          const uint8_t* texel = at(hx, hy);
          for (uint32_t c = 0; c < bytes / 4; c++) {
            float v;
            std::memcpy(&v, texel + c * 4, 4);
            sum[c] += v;
          }
        }
      }
      std::memcpy(out, sum, bytes);
      return;
    }
    case RenderFormat::R16_FLOAT:
    case RenderFormat::R16G16_FLOAT:
    case RenderFormat::R16G16B16A16_FLOAT: {
      float sum[4] = {};
      for (uint32_t hy = y0; hy < y1; hy++) {
        for (uint32_t hx = x0; hx < x1; hx++) {
          const uint8_t* texel = at(hx, hy);
          for (uint32_t c = 0; c < bytes / 2; c++) {
            uint16_t h;
            std::memcpy(&h, texel + c * 2, 2);
            sum[c] += HalfToFloat(h);
          }
        }
      }
      for (uint32_t c = 0; c < bytes / 2; c++) {
        uint16_t h = FloatToHalf(sum[c]);
        std::memcpy(out + c * 2, &h, 2);
      }
      return;
    }
    case RenderFormat::R8_UNORM:
    case RenderFormat::R8G8_UNORM:
    case RenderFormat::R8G8B8A8_UNORM: {
      for (uint32_t c = 0; c < bytes; c++) {
        uint32_t sum = 0;
        for (uint32_t hy = y0; hy < y1; hy++) {
          for (uint32_t hx = x0; hx < x1; hx++) {
            sum += at(hx, hy)[c];
          }
        }
        out[c] = uint8_t((sum + count / 2) / count);
      }
      return;
    }
    case RenderFormat::R16_UNORM:
    case RenderFormat::R16G16_UNORM:
    case RenderFormat::R16G16B16A16_UNORM: {
      for (uint32_t c = 0; c < bytes / 2; c++) {
        uint32_t sum = 0;
        for (uint32_t hy = y0; hy < y1; hy++) {
          for (uint32_t hx = x0; hx < x1; hx++) {
            uint16_t v;
            std::memcpy(&v, at(hx, hy) + c * 2, 2);
            sum += v;
          }
        }
        uint16_t v = uint16_t((sum + count / 2) / count);
        std::memcpy(out + c * 2, &v, 2);
      }
      return;
    }
    default:
      std::memcpy(out, at(x0, y0), bytes);  // the first host texel
      return;
  }
}

// Records the copy of a small resolve destination into this frame's readback
// buffer, to be written into guest memory when the frame is done.
void QueueResolveReadback(uint32_t address, const xenos::xe_gpu_texture_fetch_t& fetch,
                          HostTexture& dest) {
  if (!ResolveReadbackOn() || !dest.texture || dest.halfScale == 0) {
    return;
  }
  uint32_t width = fetch.size_2d.width + 1, height = fetch.size_2d.height + 1;
  // An F7 trace also writes the small resolves (up to 512x512: a shadow map, a reflection,
  // a ripple map) as the GPU holds them, into its folder.
  // (NG2_TRACE_RESOLVE_MAX=<side>: bigger ones too, the scene's copies)
  static const uint32_t dumpSide = [] {
    const char* v = std::getenv("NG2_TRACE_RESOLVE_MAX");
    return v ? uint32_t(std::strtoul(v, nullptr, 10)) : 512u;
  }();
  bool dump = g_traceFile && !g_traceDir.empty() && Tracing() && width && height && width <= dumpSide &&
              height <= dumpSide;
  bool toGuest = width && height && width <= kReadbackSide && height <= kReadbackSide;
  if (!toGuest && !dump) {
    return;
  }
  TextureFormatInfo info = GetTextureFormatInfo(fetch.format);
  // (a texel at least the endian swap's word: the swap is done per texel)
  uint32_t swapWord = fetch.endianness == xenos::Endian::k8in16 ? 2
                      : fetch.endianness == xenos::Endian::kNone ? 1 : 4;
  if (toGuest && (info.format == RenderFormat::UNKNOWN || info.blockSize != 1 ||
                  info.bytesPerBlock != RenderFormatSize(dest.format) || info.bytesPerBlock > 16 ||
                  info.bytesPerBlock < swapWord)) {
    static std::unordered_set<uint32_t> reported;
    if (reported.insert(uint32_t(fetch.format)).second) {
      REXLOG_INFO("video: resolves to texture format {} aren't read back for the CPU",
                  uint32_t(fetch.format));
    }
    toGuest = false;
    if (!dump) {
      return;
    }
  }
  if (!toGuest) {
    info.bytesPerBlock = RenderFormatSize(dest.format);
  }
  ResolveReadback& r = g_resolveReadbacks[g_frame];
  uint32_t rowWidth = (dest.width + 63) & ~63u;
  uint64_t size = uint64_t(rowWidth) * dest.height * info.bytesPerBlock;
  if (toGuest && size > (1u << 20)) {
    toGuest = false;  // (as without a trace: too big to be one the game reads back)
    if (!dump) {
      return;
    }
  }
  if (size > (dumpSide > 512 ? 160u << 20 : 16u << 20)) {
    return;  // (a trace's dump: up to 16 MB; with NG2_TRACE_RESOLVE_MAX, a scene's copy at 4x)
  }
  uint64_t offset = (r.used + 511) & ~511ull;
  if (!r.buffer || offset + size > r.capacity) {
    // A bigger buffer: the old one stays until this frame's copies into it
    // have been read (the copies recorded so far point at it).
    uint64_t capacity = std::max<uint64_t>(offset + size, std::max<uint64_t>(r.capacity * 2, 64 << 10));
    auto buffer = g_device->createBuffer(RenderBufferDesc::ReadbackBuffer(capacity));
    if (!buffer) {
      return;
    }
    if (r.buffer) {
      r.retired.push_back(std::move(r.buffer));
    }
    r.buffer = std::move(buffer);
    r.capacity = capacity;
    offset = 0;
  }
  Transition(dest, RenderTextureLayout::COPY_SOURCE);
  CommandList()->copyTextureRegion(
      RenderTextureCopyLocation::PlacedFootprint(r.buffer.get(), dest.format, dest.width,
                                                 dest.height, 1, rowWidth, offset),
      RenderTextureCopyLocation::Subresource(dest.texture.get()));
  ResolveReadbackItem item;
  item.address = address, item.fetch = fetch, item.info = info;
  item.width = width, item.height = height, item.halfScale = dest.halfScale, item.rowWidth = rowWidth;
  item.format = dest.format, item.buffer = r.buffer.get(), item.offset = offset;
  item.toGuest = toGuest;
  if (dump) {
    static uint32_t n = 0;
    item.dumpPath = fmt::format("{}/resolve-{}-{:03}-{:08x}-{}x{}-host{}.raw", g_traceDir, g_frameCount,
                                n++, address, dest.width, dest.height, uint32_t(dest.format));
  }
  r.items.push_back(item);
  r.used = offset + size;
  if (!toGuest) {
    return;
  }
  static std::unordered_set<uint64_t> logged;
  if (logged.insert(uint64_t(address) << 32 | width << 16 | height).second) {
    REXLOG_INFO("video: resolve {}x{} texture format {} at {:#x} read back for the CPU", width,
                height, uint32_t(fetch.format), address);
  }
}

// Writes one read-back resolve into guest memory, in the texture's layout.
void WriteResolveReadback(const ResolveReadbackItem& item, const uint8_t* data) {
  const uint32_t bytes = item.info.bytesPerBlock;
  TextureLayout layout = GetTextureLayout(item.fetch, item.info, item.width, item.height);
  const LevelLayout& level = layout.levels[0];
  if (uint64_t(item.address) + level.start + level.size > GUEST_MEMORY_SIZE) {
    return;
  }
  // Not over memory the CPU has changed since the resolve (freed and reused,
  // a texture loaded there): that is the game's now, and the resolved host
  // texture is already stale.
  if (auto it = g_resolvedMemory.find(item.address); it != g_resolvedMemory.end()) {
    if (it->second.stale || ResolvedMemoryHash(item.address, it->second.size) != it->second.hash) {
      return;
    }
  }
  uint8_t* out = guest::Physical(item.address) + level.start;
  uint32_t bppLog2 = uint32_t(std::countr_zero(bytes));
  uint8_t texel[16];
  for (uint32_t y = 0; y < item.height; y++) {
    for (uint32_t x = 0; x < item.width; x++) {
      CombineReadbackTexels(item, data, x, y, texel);
      EndianSwap(texel, bytes, item.fetch.endianness);
      int64_t offset;
      if (item.fetch.tiled) {
        offset = TiledOffset2D(int32_t(x + level.offsetX), int32_t(y + level.offsetY),
                               level.pitchBlocks, bppLog2);
      } else {
        offset = (int64_t(y + level.offsetY) * level.pitchBlocks + (x + level.offsetX)) * bytes;
      }
      if (offset >= 0 && uint64_t(offset) + bytes <= level.size) {
        std::memcpy(out + offset, texel, bytes);
      }
    }
  }
  // The CPU didn't write this memory: the resolved host texture stays current.
  if (auto it = g_resolvedMemory.find(item.address); it != g_resolvedMemory.end()) {
    it->second.hash = ResolvedMemoryHash(item.address, it->second.size);
  }
}

// Resolves of that frame slot waiting to be read back (its fence not yet waited for).
bool ResolveReadbacksQueued(uint32_t frame) {
  return !g_resolveReadbacks[frame].items.empty();
}

// After the frame's fence: its read-back resolves into guest memory.
bool g_writesGuestMemory = false;  // gbmp: SetWritesGuestMemory (primary mode only)

void ApplyResolveReadbacks(uint32_t frame) {
  ResolveReadback& r = g_resolveReadbacks[frame];
  if (!r.items.empty()) {
    const RenderBuffer* mapped = nullptr;
    const uint8_t* data = nullptr;
    for (const ResolveReadbackItem& item : r.items) {
      if (item.buffer != mapped) {
        if (data) {
          const_cast<RenderBuffer*>(mapped)->unmap();
        }
        mapped = item.buffer;
        data = static_cast<const uint8_t*>(const_cast<RenderBuffer*>(mapped)->map());
      }
      // gbmp: beside the Xenos emulation (the comparison window) the emulation writes guest memory; the
      // native renderer must not (it would race the emulated GPU's results).
      if (data && item.toGuest && g_writesGuestMemory) {
        WriteResolveReadback(item, data);
      }
      if (data && !item.dumpPath.empty()) {
        if (FILE* f = std::fopen(item.dumpPath.c_str(), "wb")) {
          uint32_t bytes = RenderFormatSize(item.format);
          for (uint32_t y = 0; y < HostCoord(item.height, item.halfScale); y++) {
            std::fwrite(data + item.offset + uint64_t(y) * item.rowWidth * bytes, bytes,
                        HostCoord(item.width, item.halfScale), f);
          }
          std::fclose(f);
        }
      }
    }
    if (data) {
      const_cast<RenderBuffer*>(mapped)->unmap();
    }
    r.items.clear();
  }
  r.retired.clear();
  r.used = 0;
}

}  // namespace

void DestroyHostDevice() {
  g_presentDrainCheck.store(false);
  StopDrawWorker();
  if (g_displayThread) {
    g_displayRun.store(false);
    g_displayThread->join();
    delete g_displayThread;
    g_displayThread = nullptr;
  }
  g_displayRun.store(false);  // (the Windows display clock's thread, detached, stops too)
  std::lock_guard lock(g_mutex);
  if (g_queue) {
    if (g_recording) {
      OnRenderThread([](RenderCommandList* list) { list->end(); });
      g_recording = false;
    }
    WaitForGPU();
    if (RenderThreadEnabled()) {
      g_renderThread.Stop();
    }
  }
  g_presenter.Stop();  // (its presents use the swapchain and queue)
  StopPipelineWorkers();
  g_pipelines.clear();
  g_guestShaders.clear();
  g_hostShaders.clear();
  g_textures.clear();
  for (auto& garbage : g_garbage) {
    garbage.clear();
  }
  for (auto& readback : g_resolveReadbacks) {
    readback = ResolveReadback();
  }
  g_samplers.clear();
  for (auto& allocator : g_uploads) {
    allocator.chunks.clear();
  }
  for (auto& allocator : g_copyUploads) {
    allocator.chunks.clear();
  }
  ReleaseInterpResources();
  g_guestMemory.reset();
  g_frameRanges.clear();
  std::free(g_guestMemoryShadow);
  g_guestMemoryShadow = nullptr;
  g_guestMemoryRanges.clear();
  g_resolveTemps.clear();
  g_copyPipelines.clear();
  g_aoPipelines.clear();
  g_aoTexture.reset();
  gbmp::fsr::Shutdown(g_device.get());  // gbmp
  gbmp::dlss::Shutdown(g_device.get());
  g_fsrOpaque.reset();
  g_fsrMotion.reset();
  g_fsrReactive.reset();
  g_fsrOutput.reset();
  g_fsrMotionShader.reset();
  g_fsrObjectShader.reset();
  g_fsrEffectsShader.reset();
  for (auto& [hash, entry] : g_fsrObjectPipelines) {
    if (entry.making.valid()) entry.making.wait();
  }
  g_fsrObjectPipelines.clear();
  g_fsrObjects.clear();
  g_fsrPending = nullptr;
  g_fsrSwapped = nullptr;
  g_fsrResolvedDepth = nullptr;
  g_aoMenuPipeline.reset();
  g_aoMenu.texture.reset();
  g_fps.texture.reset();
  g_postPipelines.clear();
  g_postTemps[0].reset();
  g_postTemps[1].reset();
  g_casShader.reset();
  g_fxaaShader.reset();
  g_smaaEdgeShader.reset();
  for (auto& shader : g_smaaWeightShaders) shader.reset();
  g_smaaBlendShader.reset();
  g_smaaArea.reset();
  g_smaaSearch.reset();
  g_smaaEdges.reset();
  g_smaaWeights.reset();
  g_aoDebugShader.reset();
  g_aoShader.reset();
  g_aoApplyShader.reset();
  g_copyShader.reset();
  g_copy7e3Shader.reset();
  g_copy7e3MsShader.reset();
  g_scaleShader.reset();
  g_stretchShader.reset();
  g_reducedBloom.reset();
  g_rectListShader.reset();
  g_framebuffers.clear();
  g_surfaces.clear();
  g_gammaTable.reset();
  g_movieTexture.reset();
  g_movieUploaded = 0;
  g_lastResolve.clear();
  g_resolveScratch.clear();
  g_resolvedTextures.clear();
  g_resolvedMemory.clear();
  g_presentPipeline.reset();
  g_presentShader.reset();
  g_fullscreenShader.reset();
  for (auto& view : g_nullTextureViews) {
    view.reset();
  }
  for (auto& texture : g_nullTextures) {
    texture.texture.reset();
  }
  g_linearClampSampler.reset();
  g_pipelineLayout.reset();
  g_samplerDescriptorSet.reset();
  g_textureDescriptorSet.reset();
  g_swapChainFramebuffers.clear();
  g_swapChain.reset();
  for (size_t i = 0; i < NUM_FRAMES; i++) {
    g_commandLists[i].reset();
    g_prologueLists[i].reset();
    g_prologueOpen[i] = false;
    g_commandFences[i].reset();
    g_acquireSemaphores[i].reset();
  }
  g_renderSemaphores.clear();
  for (GpuTiming& t : g_gpuTiming) {  // (before the device: they belong to it)
    t.pool.reset();
    t.count = 0;
    t.kinds.clear();
  }
  g_queue.reset();
  g_device.reset();
  g_interface.reset();
}

// D3D hooks -------------------------------------------------------------------

void RunClear(uint32_t device, uint32_t rectCount, const int32_t (*rects)[4], uint32_t flags,
             uint32_t color, float z, uint32_t stencil) {
  std::lock_guard lock(g_mutex);
  if (!g_device) {
    return;
  }
  FlushPendingDraw();
  BeginFrame();
  HostTexture* target = GetSurface(guest::Load32(device + guest::device::kRenderTargets), false);
  HostTexture* depth = GetSurface(guest::Load32(device + guest::device::kDepthStencil), true);
  FsrBefore(target, depth);  // gbmp
  // 360 flags: 0x1-0x8 render targets 0-3, 0x10 Z, 0x20 stencil.
  bool clearColor = (flags & 0x1) && target;
  bool clearDepth = (flags & 0x10) && depth;
  bool clearStencil = (flags & 0x20) && depth;
  if (Tracing()) {
    TraceLog("clear flags {:#x} rects {} target {:x} {}x{} depth {:x} {}x{} z {} stencil {}", flags, rectCount,
             reinterpret_cast<uintptr_t>(target), target ? target->width : 0, target ? target->height : 0,
             reinterpret_cast<uintptr_t>(depth), depth ? depth->width : 0, depth ? depth->height : 0, z, stencil);
    for (uint32_t i = 0; i < rectCount && rects; i++) {
      TraceLog("  rect {} {} {} {} color {:08x} scissor {}", rects[i][0], rects[i][1], rects[i][2], rects[i][3], color,
               guest::Load32(device + kScissorEnable));
    }
  }
  if (!clearColor && !(flags & 0xE) && !clearDepth && !clearStencil) {
    return;
  }
  if (!target && !depth) {
    return;  // targets 1-3 without 0: rects can't be clipped; not seen
  }
  // Attachments of different shapes can't share a framebuffer.
  bool together = target && depth && target->width == depth->width &&
                  target->height == depth->height && target->samples == depth->samples;

  // Rects clipped to the target; with rects given but none usable, nothing
  // to clear.
  int32_t limitX = int32_t(target ? target->width : depth->width);
  int32_t limitY = int32_t(target ? target->height : depth->height);
  uint32_t half = target ? target->halfScale : depth->halfScale;  // guest to host pixels
  // As D3D's Clear, within the scissor while the game has it on (a whole
  // target clear then clears the scissor's rect).
  // (the guest size back from the host one: HostCoord rounds half pixels down)
  int32_t guestX = int32_t((uint32_t(limitX) * 2 + half - 1) / half);
  int32_t guestY = int32_t((uint32_t(limitY) * 2 + half - 1) / half);
  int32_t clip[4] = {0, 0, guestX, guestY};
  bool scissor = guest::Load32(device + kScissorEnable) != 0;
  if (scissor) {
    for (uint32_t k = 0; k < 4; k++) {
      int32_t edge = int32_t(guest::Load32(device + kScissorRect + 4 * k));
      clip[k] = k < 2 ? std::max(clip[k], edge) : std::min(clip[k], edge);
    }
  }
  const int32_t (*sources)[4] = rects;
  uint32_t sourceCount = rectCount;
  const int32_t whole[1][4] = {{0, 0, guestX, guestY}};
  if (!rectCount && scissor) {
    sources = whole, sourceCount = 1;
  }
  std::vector<RenderRect> clearRects;
  for (uint32_t i = 0; i < sourceCount; i++) {
    // Clamped in guest pixels first: huge rects would overflow when scaled.
    RenderRect rect(HostCoord(std::clamp(sources[i][0], clip[0], std::max(clip[0], clip[2])), half),
                    HostCoord(std::clamp(sources[i][1], clip[1], std::max(clip[1], clip[3])), half),
                    HostCoord(std::clamp(sources[i][2], clip[0], std::max(clip[0], clip[2])), half),
                    HostCoord(std::clamp(sources[i][3], clip[1], std::max(clip[1], clip[3])), half));
    if (rect.right > rect.left && rect.bottom > rect.top) {
      clearRects.push_back(rect);
    }
  }
  if (sourceCount && clearRects.empty()) {
    return;
  }
  const RenderRect* rectData = clearRects.empty() ? nullptr : clearRects.data();
  uint32_t rectDataCount = uint32_t(clearRects.size());

  RenderColor value(float((color >> 16) & 0xFF) / 255.0f, float((color >> 8) & 0xFF) / 255.0f,
                    float(color & 0xFF) / 255.0f, float(color >> 24) / 255.0f);
  if (clearColor) {
    BindFramebuffer(target, together ? depth : nullptr);
    CommandList()->clearColor(0, value, rectData, rectDataCount);
  }
  if (clearDepth || clearStencil) {
    if (!(clearColor && together)) {
      BindFramebuffer(nullptr, depth);
    }
    // The rects within the depth buffer too: it can be smaller than the
    // color target they were clipped to, and a clear outside its
    // attachment is invalid (a driver may fault).
    std::vector<RenderRect> depthRects;
    for (const RenderRect& r : clearRects) {
      RenderRect d(std::min(r.left, int32_t(depth->width)), std::min(r.top, int32_t(depth->height)),
                   std::min(r.right, int32_t(depth->width)), std::min(r.bottom, int32_t(depth->height)));
      if (d.right > d.left && d.bottom > d.top) {
        depthRects.push_back(d);
      }
    }
    if (clearRects.empty() || !depthRects.empty()) {
      CommandList()->clearDepthStencil(clearDepth, clearStencil, z, stencil & 0xFF,
                                       depthRects.empty() ? nullptr : depthRects.data(),
                                       uint32_t(depthRects.size()));
    }
  }
  for (uint32_t i = 1; i < 4; i++) {
    HostTexture* other =
        (flags & (1u << i))
            ? GetSurface(guest::Load32(device + guest::device::kRenderTargets + i * 4), false)
            : nullptr;
    if (other && (!rectDataCount || (other->width == uint32_t(limitX) &&
                                     other->height == uint32_t(limitY)))) {
      BindFramebuffer(other, nullptr);
      CommandList()->clearColor(0, value, rectData, rectDataCount);
    }
  }
}

void RunResolve(uint32_t device, uint32_t flags, uint32_t sourceRect, uint32_t destTexture,
               uint32_t destPoint, uint32_t clearColor, float clearZ, uint32_t clearStencil) {
  std::lock_guard lock(g_mutex);
  StageTimer timer(Stage::kResolve);
  if (!g_device) {
    return;
  }
  FlushPendingDraw();
  BeginFrame();
  struct ResolveSpan {
    ResolveSpan() { MarkGpu(GpuMark::kResolveStart); }
    ~ResolveSpan() { MarkGpu(GpuMark::kResolveEnd); }
  } resolveSpan;
  if (destTexture) {
    // (texture objects hold CPU virtual addresses; the memo's fetch constants physical)
    ForgetFrameTextures(PhysicalAddress(uint32_t(ReadTextureFetch(destTexture).base_address) << 12));
  }
  uint32_t source = flags & 7;
  bool depth = source == 4;
  uint32_t surface = depth ? guest::Load32(device + guest::device::kDepthStencil)
                           : guest::Load32(device + guest::device::kRenderTargets + source * 4);
  HostTexture* target = GetSurface(surface, depth);
  FsrBefore(depth ? nullptr : target, depth ? target : nullptr);  // gbmp
  if (Tracing()) {
    TraceLog("resolve flags {:#x} from {} to {:#x}", flags,
                target ? fmt::format("{}x{} fmt {}", target->width, target->height,
                                     uint32_t(target->format))
                       : std::string("none"),
                destTexture ? uint32_t(ReadTextureFetch(destTexture).base_address) << 12 : 0u);
  }

  if (target && destTexture) {
    auto fetch = ReadTextureFetch(destTexture);
    uint32_t address = PhysicalAddress(uint32_t(fetch.base_address) << 12);
    HostTexture* dest = GetResolveDestination(address, fetch, target->halfScale);
    // gbmp: a destination kept at a higher scale than the source's (GetResolveDestination): resolved
    // at the source's scale into a scratch texture of its size, then that rect stretched into it.
    HostTexture* stretchTo = nullptr;
    if (dest && dest->halfScale != target->halfScale) {
      const uint32_t scratchWidth = HostCoord(fetch.size_2d.width + 1, target->halfScale);
      const uint32_t scratchHeight = HostCoord(fetch.size_2d.height + 1, target->halfScale);
      auto& scratch = g_resolveScratch[uint64_t(dest->format) << 40 | uint64_t(scratchWidth) << 20 | scratchHeight];
      if (!scratch) {
        scratch = std::make_unique<HostTexture>();
        scratch->halfScale = target->halfScale;
        scratch->width = scratchWidth;
        scratch->height = scratchHeight;
        scratch->format = dest->format;
        scratch->texture = g_device->createTexture(RenderTextureDesc::Texture2D(
            scratchWidth, scratchHeight, 1, dest->format, RenderTextureFlag::RENDER_TARGET));
        if (scratch->texture) {
          SetDescriptor(*scratch);
        }
      }
      if (scratch->texture && scratch->descriptor) {
        stretchTo = dest;
        dest = scratch.get();
      } else {
        dest = nullptr;
      }
    }
    if (dest) {
      NoteCarriedWrite(dest);
      int32_t x1 = 0, y1 = 0, x2 = int32_t(target->width), y2 = int32_t(target->height);
      if (sourceRect) {
        x1 = guest::LoadS32(sourceRect);
        y1 = guest::LoadS32(sourceRect + 4);
        x2 = guest::LoadS32(sourceRect + 8);
        y2 = guest::LoadS32(sourceRect + 12);
      }
      uint32_t dx = destPoint ? guest::Load32(destPoint) : 0;
      uint32_t dy = destPoint ? guest::Load32(destPoint + 4) : 0;
      // Guest pixels to the targets' host pixels.
      if (sourceRect) {
        uint32_t half = target->halfScale;
        x1 = HostCoord(x1, half), y1 = HostCoord(y1, half);
        x2 = HostCoord(x2, half), y2 = HostCoord(y2, half);
      }
      dx = HostCoord(dx, target->halfScale), dy = HostCoord(dy, target->halfScale);
      if (dx < dest->width && dy < dest->height) {
        x1 = std::max(x1, 0);
        y1 = std::max(y1, 0);
        x2 = std::min({x2, int32_t(target->width), x1 + int32_t(dest->width - dx)});
        y2 = std::min({y2, int32_t(target->height), y1 + int32_t(dest->height - dy)});
      } else {
        x2 = x1;
      }
      if (depth && dest->format != RenderFormat::R32_FLOAT) {
        static bool warned = false;
        if (!warned) {
          warned = true;
          REXLOG_WARN("video: depth resolved into texture format {}, not converted",
                      uint32_t(fetch.format));
        }
      }
      if (x2 > x1 && y2 > y1 && (depth || target->float7e3 || dest->format != target->format)) {
        ResolveByDraw(*target, *dest, x1, y1, x2, y2, dx, dy, depth);
        // gbmp: the scene's depth resolved whole, in place: ambient occlusion
        if (depth && x1 == 0 && y1 == 0 && dx == 0 && dy == 0) {
          RunAmbientOcclusion(device, *target, *dest);
          FsrNoteDepth(device, *target, *dest);  // gbmp: FSR's depth, the scene's targets
        }
        // gbmp: the scene's colour resolved for the post processing: FSR before the next pass elsewhere
        // (at the scene's own scale only: a destination kept at a larger one is stretched into)
        if (!depth && target == g_fsrScene.color && g_fsrDepthFrame == g_frameCount && FsrActive() &&
            dest->halfScale == target->halfScale) {
          g_fsrPending = dest;
          g_fsrPendingFrame = g_frameCount;
          g_fsrPendingStretch = stretchTo;
        }
      } else if (x2 > x1 && y2 > y1) {
        if (target->samples != RenderSampleCount::COUNT_1) {
          Transition(*target, RenderTextureLayout::RESOLVE_SOURCE);
          Transition(*dest, RenderTextureLayout::RESOLVE_DEST);
          RenderRect rect(x1, y1, x2, y2);
          CommandList()->resolveTextureRegion(dest->texture.get(), dx, dy, target->texture.get(),
                                              &rect);
        } else {
          Transition(*target, RenderTextureLayout::COPY_SOURCE);
          Transition(*dest, RenderTextureLayout::COPY_DEST);
          RenderBox box(x1, y1, x2, y2);
          CommandList()->copyTextureRegion(
              RenderTextureCopyLocation::Subresource(dest->texture.get()),
              RenderTextureCopyLocation::Subresource(target->texture.get()), dx, dy, 0, &box);
        }
      }
      const bool whole = dx == 0 && dy == 0 && x2 - x1 == int32_t(dest->width) && y2 - y1 == int32_t(dest->height);
      if (stretchTo && x2 > x1 && y2 > y1 && g_fsrPending == dest && g_fsrPendingStretch == stretchTo) {
        dest = stretchTo;  // gbmp: FSR's output goes there (RunFsr), not this scene stretched
      } else if (stretchTo && x2 > x1 && y2 > y1) {
        NoteCarriedWrite(stretchTo);
        const uint32_t from = dest->halfScale, to = stretchTo->halfScale;
        auto rescale = [&](int32_t v) { return int32_t((int64_t(v) * to + from / 2) / from); };
        RenderRect fromRect(int32_t(dx), int32_t(dy), int32_t(dx) + (x2 - x1), int32_t(dy) + (y2 - y1));
        RenderRect toRect(rescale(fromRect.left), rescale(fromRect.top),
                          std::min(rescale(fromRect.right), int32_t(stretchTo->width)),
                          std::min(rescale(fromRect.bottom), int32_t(stretchTo->height)));
        StretchCopy(*dest, *stretchTo, fromRect, toRect);
        Transition(*stretchTo, RenderTextureLayout::SHADER_READ);
        dest = stretchTo;
      }
      // Small destinations wholly written go back to guest memory too, for
      // the CPU (depth doesn't: its texture holds floats, not the 24_8 the
      // CPU would read).
      if (!depth && whole) {
        QueueResolveReadback(address, fetch, *dest);
      }
    }
  }

  // Optional clears after the copy: 0x100 render target, 0x200 depth/stencil.
  // gbmp: under predicated tiling the console clears only the tile in EDRAM; our targets hold the whole
  // tiled area, so the clear keeps to the resolved rect (else the next tile's resolve reads a cleared
  // target: the right half of every match frame was the clear colour).
  RenderRect tileRect;
  const RenderRect* clearRects = nullptr;
  if (g_tilingWidth && sourceRect && target) {
    uint32_t half = target->halfScale;
    tileRect = RenderRect(HostCoord(guest::LoadS32(sourceRect), half), HostCoord(guest::LoadS32(sourceRect + 4), half),
                          HostCoord(guest::LoadS32(sourceRect + 8), half),
                          HostCoord(guest::LoadS32(sourceRect + 12), half));
    clearRects = &tileRect;
  }
  if ((flags & 0x100) && target && !depth) {
    BindFramebuffer(target, nullptr);
    float rgba[4] = {};
    for (uint32_t i = 0; clearColor && i < 4; i++) {
      rgba[i] = guest::LoadFloat(clearColor + i * 4);
    }
    CommandList()->clearColor(0, RenderColor(rgba[0], rgba[1], rgba[2], rgba[3]), clearRects, clearRects ? 1 : 0);
  }
  if (flags & 0x200) {
    HostTexture* depthTarget =
        depth ? target : GetSurface(guest::Load32(device + guest::device::kDepthStencil), true);
    if (depthTarget) {
      BindFramebuffer(nullptr, depthTarget);
      CommandList()->clearDepthStencil(true, true, clearZ, clearStencil & 0xFF, clearRects, clearRects ? 1 : 0);
    }
  }
}

// A pixel shader's normal-map sampler slots, from its constant table
// (D3DXSHADER_CONSTANTTABLE after a size word, at the container's +16;
// 20-byte constant infos, offsets from the table): samplers named
// NormalSampler or BumpSampler.
uint32_t NormalMapSlots(uint32_t container) {
  constexpr uint16_t kSamplerSet = 3;
  constexpr uint32_t kTableHeader = 28, kInfoSize = 20, kNameMax = 32;
  uint32_t offset = guest::Load32(container + 16);
  uint32_t size = offset ? guest::Load32(container + offset) : 0;  // (the table's, after it)
  if (!offset || offset > 0x10000 || size < kTableHeader || size > 0x10000) {
    return 0;
  }
  uint32_t table = container + offset + 4;
  uint32_t constants = guest::Load32(table + 12);
  uint32_t infos = guest::Load32(table + 16);
  if (constants > 256 || infos + uint64_t(constants) * kInfoSize > size) {
    return 0;
  }
  uint32_t slots = 0;
  for (uint32_t i = 0; i < constants; i++) {
    uint32_t info = table + infos + i * kInfoSize;
    uint32_t nameAt = guest::Load32(info);
    if (guest::Load16(info + 4) != kSamplerSet || nameAt >= size) {
      continue;
    }
    const char* chars = reinterpret_cast<const char*>(guest::Virtual(table + nameAt));
    std::string_view name(chars, strnlen(chars, std::min(kNameMax, size - nameAt)));
    uint32_t index = guest::Load16(info + 6);
    if ((name == "NormalSampler" || name == "BumpSampler") && index < 32) {
      slots |= 1u << index;
    }
  }
  return slots;
}

void CreateShaderLocked(uint32_t object, uint32_t container, bool pixel, uint64_t knownHash);

void RunCreateShader(uint32_t object, uint32_t container, bool pixel, uint64_t knownHash) {
  std::lock_guard lock(g_mutex);
  CreateShaderLocked(object, container, pixel, knownHash);
}

// gbmp: a shader object the draw finds on the device that no hook reported (set by code that writes the
// device directly): identified from the XG object itself, the container's header copy (VS +872, PS +40;
// word 1 its size, word 2 the microcode's) and the microcode's address (VS +32, PS +24). (g_mutex held)
namespace {  // (the same anonymous namespace as the forward declaration's)
GuestShader* IdentifyShaderObject(uint32_t object, bool pixel) {
  if (!object) {
    return nullptr;
  }
  uint32_t header = object + (pixel ? 40 : 872);
  uint32_t headerSize = guest::Load32(header + 4), codeSize = guest::Load32(header + 8);
  uint32_t code = guest::Load32(object + (pixel ? 24 : 32));
  if (headerSize < 36 || headerSize > 0x10000 || codeSize == 0 || codeSize > 0x40000 || !code) {
    return nullptr;
  }
  std::vector<uint8_t> bytes(size_t(headerSize) + codeSize);
  std::memcpy(bytes.data(), guest::Virtual(header), headerSize);
  std::memcpy(bytes.data() + headerSize, code < 0x20000000u ? guest::Physical(code) : guest::Virtual(code), codeSize);
  CreateShaderLocked(object, header, pixel, XXH3_64bits(bytes.data(), bytes.size()));
  auto it = g_guestShaders.find(object);
  return it != g_guestShaders.end() ? it->second.get() : nullptr;
}
}  // namespace

void CreateShaderLocked(uint32_t object, uint32_t container, bool pixel, uint64_t knownHash) {
  if (!g_device || !object || !container) {
    return;
  }
  // gbmp: knownHash, when the container is not contiguous in guest memory (a shader object's header copy
  // with its microcode elsewhere: nr/nr_window.cpp hashes the two); container then points at the header.
  uint32_t size = guest::Load32(container + 4) + guest::Load32(container + 8);
  uint64_t hash = knownHash ? knownHash : XXH3_64bits(guest::Virtual(container), size);
  auto shader = std::make_unique<GuestShader>();
  shader->container = container;
  shader->entry = FindShaderCacheEntry(hash);
  if (!shader->entry) {
    REXLOG_WARN("video: {} shader {:016X} at {:#x} is not in the shader cache",
                pixel ? "pixel" : "vertex", hash, container);
  }
  if (pixel) {
    uint32_t header = container + guest::Load32(container + 24);
    shader->colorOutputs = guest::Load32(header + 28) & 0xF;
    shader->normalMapSlots = NormalMapSlots(container);
  } else {
    // Declared vertex elements (address, usage, usage index) in container order.
    uint32_t header = container + guest::Load32(container + 24);
    uint32_t base = guest::Load32(header + 24);
    uint32_t count = guest::Load32(header + 28);
    for (uint32_t i = 0; i < count && i < 16; i++) {
      uint32_t element = guest::Load32(header + 36 + (base + i) * 4);
      shader->elements.emplace_back(uint8_t((element >> 12) & 0xF), uint8_t((element >> 16) & 0xF));
    }
  }
  g_guestShaders[object] = std::move(shader);
}

void RunDraw(uint32_t device, uint32_t primitive, uint32_t startVertex, uint32_t count,
            bool indexed, uint32_t startIndex) {
  std::lock_guard lock(g_mutex);
  if (!g_device) {
    return;
  }
  FlushPendingDraw();
  Draw(device, primitive, startVertex, count, indexed, startIndex);
}

void RunBeginVertices(uint32_t device, uint32_t primitive, uint32_t vertexCount, uint32_t stride,
                     uint32_t vertexData) {
  std::lock_guard lock(g_mutex);
  if (!g_device || !vertexData) {
    return;
  }
  FlushPendingDraw();
  InlineData data;
  data.vertexAddress = vertexData;
  data.vertexBytes = vertexCount * stride;
  data.stride = stride;
  Draw(device, primitive, 0, vertexCount, false, 0, &data);
}

void RunBeginIndexedVertices(uint32_t device, uint32_t primitive, uint32_t baseVertex,
                            uint32_t vertexCount, uint32_t indexCount, bool wideIndices,
                            uint32_t stride, uint32_t indexData, uint32_t vertexData) {
  std::lock_guard lock(g_mutex);
  if (!g_device || !vertexData || !indexData) {
    return;
  }
  FlushPendingDraw();
  InlineData data;
  data.vertexAddress = vertexData;
  data.vertexBytes = vertexCount * stride;
  data.stride = stride;
  data.indexAddress = indexData;
  data.indexCount = indexCount;
  data.quadList = xenos::PrimitiveType(primitive) == xenos::PrimitiveType::kQuadList;
  data.wideIndices = wideIndices;
  Draw(device, primitive, baseVertex, indexCount, true, 0, &data);
}

// The display's gamma table, as D3D's SetGammaRamp leaves it at dev+0x3A8C:
// 256 16-bit entries for red, then green, then blue (DC_LUT_SEQ_COLOR, low
// 6 bits zero), already adjusted for the display gamma the kernel reports
// (VdGetCurrentDisplayGamma, BT.709). The console applies it on scan-out, as
// Xenia's presenter does; even an identity game ramp darkens the picture.
// Kept as a 256x1 texture for the present shader.
void UpdateGammaTable(uint32_t device) {
  // With a 10-bit front buffer (D3DFORMAT 0x28280136 at dev+0x3518) D3D keeps
  // the same bytes as 128 PWL {base, delta} pairs instead: not handled yet.
  if (guest::Load32(device + guest::device::kFrontFormat) == 0x28280136) {
    g_gammaCpu.clear();
    if (g_gammaTable) {
      g_garbage[g_frame].push_back(std::move(g_gammaTable));  // a frame may still read it
    }
    return;
  }
  uint16_t table[3][256];
  bool any = false;
  for (uint32_t c = 0; c < 3; c++) {
    for (uint32_t i = 0; i < 256; i++) {
      table[c][i] = guest::Load16(device + guest::device::kGamma + (c * 256 + i) * 2);
      any |= table[c][i] != 0;
    }
  }
  if (!any) {
    return;  // not set up yet: present unchanged
  }
  uint64_t hash = XXH3_64bits(table, sizeof(table));
  if (g_gammaTable && hash == g_gammaTableHash) {
    return;
  }
  g_gammaTableHash = hash;
  g_gammaCpu.assign(&table[0][0], &table[0][0] + 3 * 256);
  if (!g_gammaTable) {
    g_gammaTable = std::make_unique<HostTexture>();
    g_gammaTable->width = 256;
    g_gammaTable->height = 1;
    g_gammaTable->format = RenderFormat::R16G16B16A16_UNORM;
    g_gammaTable->texture = g_device->createTexture(
        RenderTextureDesc::Texture2D(256, 1, 1, RenderFormat::R16G16B16A16_UNORM));
    if (!g_gammaTable->texture) {
      g_gammaTable.reset();  // (none: the picture without its gamma)
      return;
    }
    SetDescriptor(*g_gammaTable);
  }
  Upload upload = AllocateCopySource(256 * 8, 16);
  auto* texels = reinterpret_cast<uint16_t*>(upload.data);
  for (uint32_t i = 0; i < 256; i++) {
    // 10-bit values in the high bits: 1023 << 6 must read as 1.0.
    for (uint32_t c = 0; c < 3; c++) {
      texels[i * 4 + c] = uint16_t(table[c][i] | (table[c][i] >> 10));
    }
    texels[i * 4 + 3] = 0xFFFF;
  }
  Transition(*g_gammaTable, RenderTextureLayout::COPY_DEST);
  CommandList()->copyTextureRegion(
      RenderTextureCopyLocation::Subresource(g_gammaTable->texture.get()),
      RenderTextureCopyLocation::PlacedFootprint(upload.buffer, RenderFormat::R16G16B16A16_UNORM,
                                                 256, 1, 1, 256, upload.offset));
  Transition(*g_gammaTable, RenderTextureLayout::SHADER_READ);
}

// gbmp: NG2_SCALE_LIGHT_ATLAS=blink: between frames, every second, the light atlas's targets made again
// at the other scale (1x on even seconds, the render scale on odd ones); logged, and the FPS counter says
// which ("atlas 1x" / "atlas 2x").
void BlinkLightAtlas() {
  if (LightAtlasMode() != 2) {
    return;
  }
  const int want = int((SteadyNs() / 1'000'000'000) & 1);
  if (want == g_lightAtlasBlinkScaled.load()) {
    return;
  }
  WaitForGPU();
  uint32_t dropped = 0;
  for (auto it = g_surfaces.begin(); it != g_surfaces.end();) {
    if (!LightAtlasKey(it->first.width, it->first.height)) {
      ++it;
      continue;
    }
    const HostTexture* texture = it->second.get();
    if (auto temp = g_resolveTemps.find(texture); temp != g_resolveTemps.end()) {
      g_descriptors.Free(temp->second->descriptor);
      g_resolveTemps.erase(temp);
    }
    ForgetTexture(texture);
    g_descriptors.Free(it->second->descriptor);
    it = g_surfaces.erase(it);
    dropped++;
  }
  g_lightAtlasBlinkScaled = want;
  REXLOG_INFO("video: light atlas {} ({} targets made again)", want ? "scaled" : "1x", dropped);
}

// A new render_scale or antialiasing, between frames: the render targets are
// made again at the new size and sample count (their contents start over).
void ApplyRenderScale() {
  uint32_t scale = RenderScaleHalves();
  uint32_t samples = AntialiasingSetting();
  uint32_t finalScale = FinalScaleFor(scale);
  uint32_t sceneScale = FsrSceneScaleFor(scale);  // gbmp
  if (scale == g_resolutionScale && samples == g_antialiasing && finalScale == g_finalScale &&
      sceneScale == g_sceneScale) {
    return;
  }
  if (scale == g_resolutionScale && samples == g_antialiasing && sceneScale == g_sceneScale) {
    // Only the final picture's (the window crossed a size): its targets alone.
    WaitForGPU();
    for (auto it = g_surfaces.begin(); it != g_surfaces.end();) {
      if (!FinalTarget(it->first.width, it->first.height)) {
        ++it;
        continue;
      }
      const HostTexture* texture = it->second.get();
      if (auto temp = g_resolveTemps.find(texture); temp != g_resolveTemps.end()) {
        g_descriptors.Free(temp->second->descriptor);
        g_resolveTemps.erase(temp);
      }
      ForgetTexture(texture);
      g_descriptors.Free(it->second->descriptor);
      it = g_surfaces.erase(it);
    }
    g_finalScale = finalScale;
    REXLOG_INFO("video: final picture at {}", ScaleOf(finalScale));
    return;
  }
  WaitForGPU();
  for (auto& [key, texture] : g_surfaces) {
    g_descriptors.Free(texture->descriptor);
  }
  for (auto& [source, texture] : g_resolveTemps) {
    g_descriptors.Free(texture->descriptor);
  }
  g_framebuffers.clear();
  g_boundFramebuffer = nullptr;
  g_surfaces.clear();
  g_resolveTemps.clear();
  for (auto& [key, texture] : g_resolveScratch) {
    g_garbage[g_frame].push_back(std::move(texture));
  }
  g_resolveScratch.clear();
  // Resolved textures stay (guest memory never got their pixels); each is
  // made again at the new scale by its next resolve (GetResolveDestination).
  const bool newSamples = samples != g_antialiasing;
  FsrSwapBack();  // gbmp
  g_resolutionScale = scale;
  g_sceneScale = sceneScale;
  g_antialiasing = samples;
  g_finalScale = finalScale;
  REXLOG_INFO("video: render scale {}, antialiasing {}, final picture at {}, scene at {}", ScaleOf(scale), samples,
              ScaleOf(finalScale), ScaleOf(sceneScale));
  if (newSamples) {
    // gbmp: the listed pipelines made again in the background for the new sample count, before the
    // draws ask for them one by one (on a slow GPU, Iris Xe, most of the scene was missing for a while
    // after an MSAA change in the F8 menu).
    MakeListedPipelines();
  }
}

void RunSwap(uint32_t device, uint32_t frontBuffer) {
  std::lock_guard lock(g_mutex);
  if (!g_device) {
    return;
  }
  FlushPendingDraw();
  {
    // gbmp: each frame is shown at the shape its 2D was drawn for (squeezed only after the composite). A
    // switch a few frames late stretched the end-of-round screens and the menu to 21:9 for those frames
    // before they snapped to 16:9 (tester, 2026-12-10). Each switch logged.
    static uint32_t run = 0;
    const bool wide = g_hudTarget != nullptr;
    if (wide != g_presentWide.load(std::memory_order_relaxed)) {
      REXLOG_INFO("gbmp-aspect: {} after {} frame(s){}", wide ? "wide" : "16:9", run,
                  wide && g_hudTarget ? fmt::format(" (composite into {}x{})", g_hudTarget->width, g_hudTarget->height)
                                      : std::string());
      run = 0;
      g_presentWide.store(wide, std::memory_order_relaxed);
      gbmp::aspect::SetPictureWide(wide);
    }
    run++;
  }
  g_hudTarget = nullptr;
  HudLayoutFrame();
  gbmp::aspect::NextFrame();
  {
    static auto last = std::chrono::steady_clock::now();
    auto now = std::chrono::steady_clock::now();
    // (GBMP_HUD_BOXES=all: every frame)
    static const bool every = [] {
      const char* v = std::getenv("GBMP_HUD_BOXES");
      return v && std::string_view(v) == "all";
    }();
    g_hudBoxFrame = every || now - last > std::chrono::seconds(5);
    if (g_hudBoxFrame) last = now;
  }
  BeginFrame();
  if (g_fsrPending) {
    RunFsr();  // gbmp: (no pass after the scene's resolve)
  }
  FsrSwapBack();  // gbmp: the resolved scene colour its own texture again
  UpdateGammaTable(device);
  HostTexture* front = nullptr;
  if (frontBuffer) {
    auto fetch = ReadTextureFetch(frontBuffer);
    uint32_t address = PhysicalAddress(uint32_t(fetch.base_address) << 12);
    if (auto it = g_resolvedTextures.find(ResolvedKey(address, fetch));
        it != g_resolvedTextures.end()) {
      front = it->second.get();
    } else if (auto last = g_lastResolve.find(address); last != g_lastResolve.end()) {
      front = last->second;
    }
    static bool logged = false;
    if (!logged) {
      logged = true;
      REXLOG_INFO("video: front buffer {:#x} {}", uint32_t(fetch.base_address) << 12,
                  front ? "found" : "not resolved");
    }
  }
  Present(front);
  BlinkLightAtlas();
  ApplyRenderScale();
  ReportProfile();
}


// The draw worker (NG2_DRAW_WORKER=1) ----------------------------------------
//
// The game's render thread only records each Direct3D call: the device's
// 64-byte blocks that changed since the call before (the window 0x480-0x3200
// the drawing reads), the call's arguments, and what it points to that the
// game reuses at once (Clear's and Resolve's rects, the immediate-mode
// vertices). A worker replays the records with the same code (Run*) against
// a mirror of the device in guest memory, so the drawing reads the device as
// before. Guest memory the drawing reads (vertex and index buffers, textures,
// shaders, declarations) is read on the worker, later: the GPU steps
// (native_gpu.cpp) wait for the worker to pass the calls before them, so a
// fence the game waits on to reuse memory passes only once it was drawn, and
// the game is held at most one frame ahead (at Swap). Shader creation drains
// the worker and runs at the call. Edge of Time
// Recompiled's render thread did the same.

namespace {

constexpr uint32_t kWindowBegin = 0x480, kWindowEnd = 0x3200, kBlock = 64;
// The mirror: the device window, Swap's fields (the front buffer's format at
// +0x3518, the gamma table at +0x3A8C, 1536 bytes), then Resolve's rect,
// point and clear color.
constexpr uint32_t kFrontFormat = guest::device::kFrontFormat, kGamma = guest::device::kGamma, kGammaBytes = 1536;
constexpr uint32_t kMirrorRect = 0x4100, kMirrorPoint = 0x4110, kMirrorColor = 0x4120;
// Copies of objects the device points to, which the game may change or free
// right after the call (on the console D3D copies them into the command
// buffer at the call): the index buffer's header, the vertex declaration, a
// resolve's or Swap's texture header. The mirror's pointer is set to the copy.
constexpr uint32_t kIndexBufferField = guest::device::kIndexBuffer, kDeclarationField = guest::device::kDeclaration;
constexpr uint32_t kMirrorIndexBuffer = 0x4140, kIndexBufferBytes = 32;
constexpr uint32_t kMirrorTexture = 0x4180, kTextureBytes = 64;
constexpr uint32_t kMirrorDeclaration = 0x4200, kDeclarationMax = 52 + 64 * 12;
// The 4 render targets' and the depth surface's objects (their fields at +0
// to +40), the same way.
constexpr uint32_t kSurfaceFields = guest::device::kRenderTargets, kSurfaceCount = 5, kSurfaceBytes = 48;
constexpr uint32_t kMirrorSurfaces = 0x4600;
constexpr uint32_t kMirrorSize = 0x4800;
// Immediate-mode data (HUD-sized), a half for each frame, from the game's
// physical memory (the drawing takes its physical address).
constexpr uint32_t kStagingHalf = 2u << 20;

// gbmp: kConstants (inline shader constant loads, values copied at the next draw's call), kTiling
// (the predicated tiling extent), kFlush (a draw's D3D constant flush masks): no device delta, no surfaces.
enum class Rec : uint32_t { kDraw, kInline, kClear, kResolve, kSwap, kConstants, kTiling, kFlush };
struct RecHeader {
  Rec type;
  uint32_t bytes;  // the whole record, this header and the delta included
};
struct DrawArgs {
  uint32_t primitive, start, count, indexed, startIndex;
};
// After the args of draws: the index buffer header (indexed draws), then the
// declaration (its size first, 0: none).
struct InlineArgs {
  uint32_t primitive, baseVertex, vertexCount, count, indexed, wide, stride, vertexBytes,
      indexBytes;
};
struct ClearArgs {
  uint32_t count, flags, color, stencil;
  float z;
  int32_t rects[kMaxClearRects][4];
};
struct ResolveArgs {
  uint32_t flags, texture, hasRect, hasPoint, hasColor, clearStencil;
  float clearZ;
  uint8_t rect[16], point[8], color[16], textureHeader[kTextureBytes];
};
struct SwapArgs {
  uint32_t frontBuffer;
  uint8_t format[4];
  uint8_t gamma[kGammaBytes];
  uint8_t frontHeader[kTextureBytes];
};

struct DrawWorker {
  std::mutex mutex;
  std::condition_variable work_cv, done_cv;
  std::vector<uint8_t> queue;  // (mutex) records not yet taken
  bool waiting = false;        // (mutex) the worker sleeps for work
  bool stop = false;           // (mutex)
  std::thread thread;
  std::atomic<bool> started{false};
  // Records queued / replayed; Swaps queued / replayed.
  std::atomic<uint64_t> queued{0}, done{0};
  // The lowest record count a waiter waits for (~0: none): the worker wakes
  // waiters only once it gets there, not at every record.
  std::atomic<uint64_t> wakeAt{~0ull};
  uint64_t lastSwapRecord = 0;  // (producer) the last Swap's record count

  // The game's render thread's side.
  std::mutex producer;
  std::vector<uint8_t> record;
  uint8_t shadow[kWindowEnd] = {};
  uint32_t device = 0;
  // An immediate-mode draw: its record (the device as at its call) waits for
  // its data, which the game writes after the call.
  struct {
    bool pending = false;
    std::vector<uint8_t> record;
    uint32_t vertexData = 0, vertexBytes = 0, indexData = 0, indexBytes = 0;
    std::thread::id thread;  // the one writing its data
  } inl;
  bool failed = false;  // (producer) no guest memory: the calls run at once
  // gbmp: inline constant loads noted since the last draw (their data is written after the call).
  std::vector<InlineConstantLoad> pendingLoads;
  // gbmp: the constant groups the recording compares (BeginRecord): the shaders' (a cache of
  // g_constantGroups), and those of inline loads sent since the last draw (always compared, so the
  // mirror holds them when the draw notes the loads).
  std::unordered_map<uint32_t, ConstantGroups> constantGroups;
  uint64_t forcedVsGroups = 0, forcedPsGroups = 0;

  // The worker's side: guest memory for the mirror and the staging.
  uint32_t mirror = 0, staging = 0, stagingUsed = 0, stagingHalf = 0;

};
// Never destroyed: an exit without DestroyHostDevice leaves the thread running
// on it.
DrawWorker& g_worker = *new DrawWorker;

// gbmp: set by SetDrawWorker (gbmp.nr_draw_worker) before the first call; NG2_DRAW_WORKER=0/1 overrides.
std::atomic<bool> g_drawWorkerWanted{false};

bool DrawWorkerEnabled() {
  static const int env = [] {
    const char* v = std::getenv("NG2_DRAW_WORKER");
    return v && (v[0] == '0' || v[0] == '1') ? v[0] - '0' : -1;
  }();
  return env >= 0 ? env == 1 : g_drawWorkerWanted.load(std::memory_order_relaxed);
}

uint32_t AllocGuest(uint32_t size) {
  return gbmp::nr::AllocGuestPhysical(size);  // gbmp: nr/guest_alloc.cpp
}

void Put(const void* data, size_t bytes) {
  auto& r = g_worker.record;
  size_t at = r.size();
  r.resize(at + bytes);
  std::memcpy(r.data() + at, data, bytes);
}
template <class T>
void Put(const T& value) {
  Put(&value, sizeof(value));
}

// gbmp: the float constant groups (4 registers, one 64-byte block) a draw needs compared: those its
// vertex and pixel shaders read, plus the ones inline loads wrote since the last draw. All of them
// when a shader is not known yet (or its object holds other microcode now), with frame interpolation
// (it captures whole banks) or with GBMP_NR_FULLDELTA=1.
void DrawConstantGroups(uint32_t device, uint64_t& vsGroups, uint64_t& psGroups) {
  auto& w = g_worker;
  static const bool full = std::getenv("GBMP_NR_FULLDELTA") != nullptr;
  auto lookup = [&](uint32_t object, bool pixel) -> uint64_t {
    if (!object) {
      return 0;  // no pixel shader: a depth-only draw reads no pixel constants
    }
    uint32_t code = ShaderCodeAddress(object, pixel);
    auto it = w.constantGroups.find(object);
    if (it != w.constantGroups.end() && it->second.code == code) {
      return it->second.groups;
    }
    ConstantGroups found{};
    {
      std::lock_guard lock(g_constantGroupsMutex);
      auto shared = g_constantGroups.find(object);
      if (shared == g_constantGroups.end() || shared->second.code != code) {
        return ~0ull;
      }
      found = shared->second;
    }
    w.constantGroups[object] = found;
    return found.groups;
  };
  if (full || InterpEnabled()) {
    vsGroups = psGroups = ~0ull;
  } else {
    vsGroups = lookup(guest::Load32(device + guest::device::kVertexShader), false) | w.forcedVsGroups;
    psGroups = lookup(guest::Load32(device + guest::device::kPixelShader), true) | w.forcedPsGroups;
  }
  w.forcedVsGroups = w.forcedPsGroups = 0;
}

// Starts a record: its header, then the device's changed blocks (gbmp: of the float constants, only
// the groups given; the others keep their last sent copy in the shadow and are sent once a draw needs
// them).
constexpr uint32_t kVsConstantBlock = (0x780 - kWindowBegin) / kBlock;   // 12: VS register 0
constexpr uint32_t kPsConstantBlock = (0x1780 - kWindowBegin) / kBlock;  // 76: PS register 0
void BeginRecord(Rec type, uint32_t device, uint64_t vsGroups = ~0ull, uint64_t psGroups = ~0ull) {
  auto& w = g_worker;
  w.record.clear();
  Put(RecHeader{type, 0});
  if (device != w.device) {
    w.device = device;
    std::memset(w.shadow, 0xA5, sizeof(w.shadow));  // all blocks sent again
    w.shadow[kWindowBegin] ^= 0xFF;
  }
  size_t countAt = w.record.size();
  Put(uint32_t(0));
  uint32_t count = 0;
  const uint8_t* dev = guest::Virtual(device);
  for (uint32_t off = kWindowBegin; off < kWindowEnd; off += kBlock) {
    uint32_t block = (off - kWindowBegin) / kBlock;
    if (block >= kVsConstantBlock && block < kVsConstantBlock + 64) {
      if (!((vsGroups >> (block - kVsConstantBlock)) & 1)) {
        continue;
      }
    } else if (block >= kPsConstantBlock && block < kPsConstantBlock + 64) {
      if (!((psGroups >> (block - kPsConstantBlock)) & 1)) {
        continue;
      }
    }
    if (std::memcmp(dev + off, w.shadow + off, kBlock) == 0) {
      continue;
    }
    std::memcpy(w.shadow + off, dev + off, kBlock);
    Put(off);
    Put(dev + off, kBlock);
    count++;
  }
  std::memcpy(w.record.data() + countAt, &count, 4);
}

// The surfaces' objects, after the delta of draws, clears and resolves.
void PutSurfaces(uint32_t device) {
  for (uint32_t i = 0; i < kSurfaceCount; i++) {
    uint8_t object[kSurfaceBytes] = {};
    uint32_t surface = guest::Load32(device + kSurfaceFields + i * 4);
    if (surface) {
      std::memcpy(object, guest::Virtual(surface), sizeof(object));
    }
    Put(uint32_t(surface != 0));
    Put(object, sizeof(object));
  }
}

void DrawWorkerThread();

// gbmp: a record without the device's delta (kConstants, kTiling).
void BeginPlainRecord(Rec type) {
  auto& w = g_worker;
  w.record.clear();
  Put(RecHeader{type, 0});
  Put(uint32_t(0));  // (no changed blocks)
}

// The worker is used (under the producer lock): started on first use; without
// its guest memory the calls run at once.
bool Recording() {
  auto& w = g_worker;
  if (!DrawWorkerEnabled() || w.failed) {
    return false;
  }
  if (!w.started) {
    // The mirror is only read through virtual addresses: the system heap.
    w.mirror = gbmp::nr::AllocGuestSystem(kMirrorSize);  // gbmp: nr/guest_alloc.cpp
    w.staging = AllocGuest(kStagingHalf * 2);
    if (!w.mirror || !w.staging) {
      REXLOG_WARN("video: draw worker: no guest memory for it, the calls run at once");
      w.failed = true;
      return false;
    }
    REXLOG_INFO("video: draw worker on (mirror {:#x}, staging {:#x})", w.mirror, w.staging);
    w.started = true;
    w.thread = std::thread(DrawWorkerThread);
    // gbmp: the null GPU driver runs a kick's commands (fences the game waits on before it reuses
    // memory a draw reads) once the worker has drawn the calls recorded before the kick.
    gbmp::nr::SetCommandStreamGate(&RecordedCalls, &WaitForRecordedCalls);
  }
  return true;
}

// Hands the record to the worker.
void SendRecord() {
  auto& w = g_worker;
  uint32_t bytes = uint32_t(w.record.size());
  std::memcpy(w.record.data() + offsetof(RecHeader, bytes), &bytes, 4);
  bool wake;
  {
    std::lock_guard lock(w.mutex);
    w.queue.insert(w.queue.end(), w.record.begin(), w.record.end());
    wake = w.waiting;
  }
  w.queued.fetch_add(1, std::memory_order_release);
  if (wake) {
    w.work_cv.notify_one();
  }
}

// An immediate-mode draw's data is written after its call: recorded at the
// next call (or GPU step).
void FlushInline() {
  auto& w = g_worker;
  if (!w.inl.pending) {
    return;
  }
  w.inl.pending = false;
  w.record.swap(w.inl.record);
  Put(guest::Virtual(w.inl.vertexData), w.inl.vertexBytes);
  if (w.inl.indexBytes) {
    Put(guest::Virtual(w.inl.indexData), w.inl.indexBytes);
  }
  SendRecord();
}

// gbmp: the inline constant loads noted since the last draw, their values read now (at the next
// draw's call the game has written them), as one record before the draw's.
void FlushConstantLoads() {
  auto& w = g_worker;
  if (w.pendingLoads.empty()) {
    return;
  }
  BeginPlainRecord(Rec::kConstants);
  Put(uint32_t(w.pendingLoads.size()));
  for (const InlineConstantLoad& load : w.pendingLoads) {
    for (uint32_t r = load.first; r < load.first + load.count && r < 512; r++) {
      (r < 256 ? w.forcedVsGroups : w.forcedPsGroups) |= 1ull << ((r & 255) / 4);
    }
    Put(load.first);
    Put(load.count);
    for (uint32_t i = 0; i < load.count * 4; i++) {
      Put(guest::LoadFloat(load.address + i * 4));
    }
  }
  w.pendingLoads.clear();
  SendRecord();
}

// A draw's copies: the index buffer's header, the vertex declaration.
void PutDrawCopies(uint32_t device, bool indexed) {
  if (indexed) {
    uint32_t ib = guest::Load32(device + kIndexBufferField);
    uint8_t header[kIndexBufferBytes] = {};
    if (ib) {
      std::memcpy(header, guest::Virtual(ib), sizeof(header));
    }
    Put(header, sizeof(header));
  }
  uint32_t declaration = guest::Load32(device + kDeclarationField);
  uint32_t bytes = 0;
  if (declaration) {
    bytes = std::min(52 + std::min(guest::Load32(declaration + 24), 64u) * 12, kDeclarationMax);
  }
  Put(bytes);
  if (bytes) {
    Put(guest::Virtual(declaration), bytes);
  }
}

// Records an immediate-mode draw's call (the device now), sent with its data.
void BeginInline(uint32_t device, const InlineArgs& args, uint32_t vertexData,
                 uint32_t indexData) {
  auto& w = g_worker;
  uint64_t vsGroups, psGroups;
  DrawConstantGroups(device, vsGroups, psGroups);  // gbmp
  BeginRecord(Rec::kInline, device, vsGroups, psGroups);
  PutSurfaces(device);
  Put(args);
  PutDrawCopies(device, false);
  w.inl.record.swap(w.record);
  w.inl.pending = true;
  w.inl.thread = std::this_thread::get_id();
  w.inl.vertexData = vertexData, w.inl.vertexBytes = args.vertexBytes;
  w.inl.indexData = indexData, w.inl.indexBytes = args.indexBytes;
}

void WaitForWorker(uint64_t records) {
  auto& w = g_worker;
  if (w.done.load(std::memory_order_acquire) >= records) {
    return;
  }
  std::unique_lock lock(w.mutex);
  w.done_cv.wait(lock, [&] {
    if (w.done.load(std::memory_order_seq_cst) >= records || w.stop) {
      return true;
    }
    // (lowered under the lock; MarkReplayed resets it under the lock)
    uint64_t at = w.wakeAt.load(std::memory_order_seq_cst);
    while (records < at && !w.wakeAt.compare_exchange_weak(at, records)) {
    }
    return w.done.load(std::memory_order_seq_cst) >= records;
  });
}

// The worker's copy of immediate-mode data, in guest memory.
uint32_t Stage(const uint8_t* data, uint32_t bytes) {
  auto& w = g_worker;
  uint32_t size = (bytes + 255) & ~255u;
  if (!w.staging || size > kStagingHalf) {
    return 0;
  }
  if (w.stagingUsed + size > kStagingHalf) {
    static bool logged = false;
    if (!logged) {
      logged = true;
      REXLOG_WARN("video: draw worker: more than {} MB of immediate-mode data in a frame",
                  kStagingHalf >> 20);
    }
    w.stagingUsed = 0;
  }
  uint32_t address = w.staging + w.stagingHalf * kStagingHalf + w.stagingUsed;
  w.stagingUsed += size;
  std::memcpy(guest::Virtual(address), data, bytes);
  return address;
}

// A record replayed (the steps and the frame limit waiting for it may go).
void MarkReplayed() {
  auto& w = g_worker;
  uint64_t done = w.done.fetch_add(1, std::memory_order_seq_cst) + 1;
  if (done < w.wakeAt.load(std::memory_order_seq_cst)) {
    return;
  }
  {
    std::lock_guard lock(w.mutex);  // (a waiter checks done under it)
    w.wakeAt.store(~0ull, std::memory_order_seq_cst);  // the waiters still short set it again
  }
  w.done_cv.notify_all();
}

// Points the mirror's field at a copy in the mirror.
void PointAt(uint32_t field, uint32_t copy) {
  uint8_t* m = guest::Virtual(g_worker.mirror);
  uint32_t address = rex::byte_swap(g_worker.mirror + copy);
  std::memcpy(m + field, &address, 4);
}

// A draw's copies after its args: the index buffer header, the declaration.
void ApplyDrawCopies(const uint8_t*& at, bool indexed) {
  uint8_t* m = guest::Virtual(g_worker.mirror);
  if (indexed) {
    static constexpr uint8_t kNone[kIndexBufferBytes] = {};
    if (std::memcmp(at, kNone, kIndexBufferBytes) == 0) {
      std::memset(m + kIndexBufferField, 0, 4);  // none at the call
    } else {
      std::memcpy(m + kMirrorIndexBuffer, at, kIndexBufferBytes);
      PointAt(kIndexBufferField, kMirrorIndexBuffer);
    }
    at += kIndexBufferBytes;
  }
  uint32_t bytes;
  std::memcpy(&bytes, at, 4);
  at += 4;
  if (bytes) {
    std::memcpy(m + kMirrorDeclaration, at, bytes);
    PointAt(kDeclarationField, kMirrorDeclaration);
    at += bytes;
  } else {
    std::memset(m + kDeclarationField, 0, 4);
  }
}

void Replay(const uint8_t* p) {
  auto& w = g_worker;
  RecHeader h;
  std::memcpy(&h, p, sizeof(h));
  const RecHeader* header = &h;
  const uint8_t* at = p + sizeof(RecHeader);
  uint32_t count;
  std::memcpy(&count, at, 4);
  at += 4;
  uint8_t* mirror = guest::Virtual(w.mirror);
  for (uint32_t i = 0; i < count; i++) {
    uint32_t off;
    std::memcpy(&off, at, 4);
    std::memcpy(mirror + off, at + 4, kBlock);
    at += 4 + kBlock;
  }
  if (header->type != Rec::kSwap && header->type != Rec::kConstants && header->type != Rec::kTiling &&
      header->type != Rec::kFlush) {
    for (uint32_t i = 0; i < kSurfaceCount; i++) {
      uint32_t present;
      std::memcpy(&present, at, 4);
      uint32_t copy = kMirrorSurfaces + i * kSurfaceBytes;
      std::memcpy(mirror + copy, at + 4, kSurfaceBytes);
      if (present) {
        PointAt(kSurfaceFields + i * 4, copy);
      } else {
        std::memset(mirror + kSurfaceFields + i * 4, 0, 4);
      }
      at += 4 + kSurfaceBytes;
    }
  }
  uint32_t device = w.mirror;
  switch (header->type) {
    case Rec::kDraw: {
      DrawArgs a;
      std::memcpy(&a, at, sizeof(a));
      at += sizeof(a);
      ApplyDrawCopies(at, a.indexed != 0);
      RunDraw(device, a.primitive, a.start, a.count, a.indexed != 0, a.startIndex);
      break;
    }
    case Rec::kInline: {
      InlineArgs a;
      std::memcpy(&a, at, sizeof(a));
      at += sizeof(a);
      ApplyDrawCopies(at, false);
      {
        // The previous immediate-mode draw is uploaded before staging may wrap over it.
        std::lock_guard lock(g_mutex);
        FlushPendingDraw();
      }
      uint32_t vertices = Stage(at, a.vertexBytes);
      uint32_t indices = a.indexBytes ? Stage(at + a.vertexBytes, a.indexBytes) : 0;
      if (!vertices || (a.indexBytes && !indices)) {
        break;
      }
      if (a.indexed) {
        RunBeginIndexedVertices(device, a.primitive, a.baseVertex, a.vertexCount, a.count,
                                a.wide != 0, a.stride, indices, vertices);
      } else {
        RunBeginVertices(device, a.primitive, a.vertexCount, a.stride, vertices);
      }
      break;
    }
    case Rec::kClear: {
      ClearArgs a;
      std::memcpy(&a, at, sizeof(a));
      RunClear(device, a.count, a.rects, a.flags, a.color, a.z, a.stencil);
      break;
    }
    case Rec::kResolve: {
      ResolveArgs a;
      std::memcpy(&a, at, sizeof(a));
      std::memcpy(mirror + kMirrorRect, a.rect, sizeof(a.rect));
      std::memcpy(mirror + kMirrorPoint, a.point, sizeof(a.point));
      std::memcpy(mirror + kMirrorColor, a.color, sizeof(a.color));
      std::memcpy(mirror + kMirrorTexture, a.textureHeader, sizeof(a.textureHeader));
      RunResolve(device, a.flags, a.hasRect ? w.mirror + kMirrorRect : 0,
                 a.texture ? w.mirror + kMirrorTexture : 0,
                 a.hasPoint ? w.mirror + kMirrorPoint : 0,
                 a.hasColor ? w.mirror + kMirrorColor : 0, a.clearZ, a.clearStencil);
      break;
    }
    case Rec::kSwap: {
      SwapArgs a;
      std::memcpy(&a, at, sizeof(a));
      std::memcpy(mirror + kFrontFormat, a.format, sizeof(a.format));
      std::memcpy(mirror + kGamma, a.gamma, sizeof(a.gamma));
      std::memcpy(mirror + kMirrorTexture, a.frontHeader, sizeof(a.frontHeader));
      RunSwap(device, a.frontBuffer ? w.mirror + kMirrorTexture : 0);
      w.stagingHalf ^= 1;
      w.stagingUsed = 0;
      break;
    }
    case Rec::kConstants: {
      uint32_t loads;
      std::memcpy(&loads, at, 4);
      at += 4;
      for (uint32_t i = 0; i < loads; i++) {
        uint32_t first, n;
        std::memcpy(&first, at, 4);
        std::memcpy(&n, at + 4, 4);
        at += 8;
        std::vector<float> values(size_t(n) * 4);
        std::memcpy(values.data(), at, values.size() * 4);
        at += values.size() * 4;
        RunInlineShaderConstantValues(first, n, std::move(values));
      }
      break;
    }
    case Rec::kTiling: {
      uint32_t extent[2];
      std::memcpy(extent, at, sizeof(extent));
      RunTilingExtent(extent[0], extent[1]);
      break;
    }
    case Rec::kFlush: {
      uint64_t masks[2];
      std::memcpy(masks, at, sizeof(masks));
      RunConstantFlush(device, masks[0], masks[1]);
      break;
    }
  }
}

void DrawWorkerThread() {
#if defined(__linux__)
  pthread_setname_np(pthread_self(), "Draw Worker");
#endif
  auto& w = g_worker;
  std::vector<uint8_t> batch;
  for (;;) {
    {
      std::unique_lock lock(w.mutex);
      w.waiting = true;
      w.work_cv.wait(lock, [&] { return !w.queue.empty() || w.stop; });
      w.waiting = false;
      if (w.stop) {
        return;
      }
      batch.swap(w.queue);
    }
    for (size_t at = 0; at < batch.size();) {
      RecHeader header;
      std::memcpy(&header, batch.data() + at, sizeof(header));
      Replay(batch.data() + at);
      at += header.bytes;
      MarkReplayed();
    }
    batch.clear();
  }
}

}  // namespace

// gbmp: an inline constant load noted for the worker (false: no worker, run at once).
bool RecordInlineShaderConstants(uint32_t first, uint32_t count, uint32_t address) {
  std::unique_lock lock(g_worker.producer);
  if (!Recording()) {
    return false;
  }
  FlushInline();
  g_worker.pendingLoads.push_back({first, count, address, {}});
  return true;
}

// gbmp: a draw's D3D constant flush, before the draw call (see RunConstantFlush).
void OnConstantFlush(uint32_t device, uint64_t vsMask, uint64_t psMask) {
  if (!vsMask && !psMask) {
    return;
  }
  std::unique_lock lock(g_worker.producer);
  if (!Recording()) {
    lock.unlock();
    RunConstantFlush(device, vsMask, psMask);
    return;
  }
  FlushInline();
  FlushConstantLoads();
  BeginPlainRecord(Rec::kFlush);
  Put(vsMask);
  Put(psMask);
  SendRecord();
}

void SetTilingExtent(uint32_t width, uint32_t height) {
  std::unique_lock lock(g_worker.producer);
  if (!Recording()) {
    lock.unlock();
    RunTilingExtent(width, height);
    return;
  }
  FlushInline();
  BeginPlainRecord(Rec::kTiling);
  Put(width);
  Put(height);
  SendRecord();
}

void SetDrawWorker(bool on) {
  g_drawWorkerWanted.store(on, std::memory_order_relaxed);
}

void StopDrawWorker() {
  auto& w = g_worker;
  if (!w.started) {
    return;
  }
  {
    std::lock_guard lock(w.mutex);
    w.stop = true;
  }
  w.work_cv.notify_all();
  w.done_cv.notify_all();
  if (w.thread.joinable()) {
    w.thread.join();
  }
}

uint64_t RecordedCalls() {
  if (!DrawWorkerEnabled()) {
    return 0;
  }
  auto& w = g_worker;
  std::lock_guard lock(w.producer);
  if (!w.started) {
    return 0;
  }
  // (only the thread writing a pending immediate-mode draw's data knows it's written)
  if (w.inl.pending && w.inl.thread == std::this_thread::get_id()) {
    FlushInline();
  }
  return w.queued.load(std::memory_order_acquire);
}

void WaitForRecordedCalls(uint64_t records) {
  if (DrawWorkerEnabled() && records) {
    WaitForWorker(records);
  }
}

void OnClear(uint32_t device, uint32_t rectCount, const int32_t (*rects)[4], uint32_t flags,
             uint32_t color, float z, uint32_t stencil) {
  std::unique_lock lock(g_worker.producer);
  if (!Recording()) {
    lock.unlock();
    RunClear(device, rectCount, rects, flags, color, z, stencil);
    return;
  }
  FlushInline();
  ClearArgs a{};
  a.count = std::min(rectCount, kMaxClearRects);
  a.flags = flags, a.color = color, a.stencil = stencil, a.z = z;
  if (rects) {
    std::memcpy(a.rects, rects, a.count * sizeof(a.rects[0]));
  }
  BeginRecord(Rec::kClear, device);
  PutSurfaces(device);
  Put(a);
  SendRecord();
}

void OnResolve(uint32_t device, uint32_t flags, uint32_t sourceRect, uint32_t destTexture,
               uint32_t destPoint, uint32_t clearColor, float clearZ, uint32_t clearStencil) {
  std::unique_lock lock(g_worker.producer);
  if (!Recording()) {
    lock.unlock();
    RunResolve(device, flags, sourceRect, destTexture, destPoint, clearColor, clearZ,
               clearStencil);
    return;
  }
  FlushInline();
  ResolveArgs a{};
  a.flags = flags, a.texture = destTexture, a.clearStencil = clearStencil, a.clearZ = clearZ;
  a.hasRect = sourceRect != 0, a.hasPoint = destPoint != 0, a.hasColor = clearColor != 0;
  if (sourceRect) {
    std::memcpy(a.rect, guest::Virtual(sourceRect), sizeof(a.rect));
  }
  if (destPoint) {
    std::memcpy(a.point, guest::Virtual(destPoint), sizeof(a.point));
  }
  if (clearColor) {
    std::memcpy(a.color, guest::Virtual(clearColor), sizeof(a.color));
  }
  if (destTexture) {
    std::memcpy(a.textureHeader, guest::Virtual(destTexture), sizeof(a.textureHeader));
  }
  BeginRecord(Rec::kResolve, device);
  PutSurfaces(device);
  Put(a);
  SendRecord();
}

void OnSwap(uint32_t device, uint32_t frontBuffer) {
  uint64_t swaps;
  {
    std::unique_lock lock(g_worker.producer);
    if (!Recording()) {
      lock.unlock();
      RunSwap(device, frontBuffer);
      return;
    }
    FlushInline();
    SwapArgs a{};
    a.frontBuffer = frontBuffer;
    std::memcpy(a.format, guest::Virtual(device + kFrontFormat), sizeof(a.format));
    std::memcpy(a.gamma, guest::Virtual(device + kGamma), sizeof(a.gamma));
    if (frontBuffer) {
      std::memcpy(a.frontHeader, guest::Virtual(frontBuffer), sizeof(a.frontHeader));
    }
    BeginRecord(Rec::kSwap, device);
    Put(a);
    uint64_t previous = g_worker.lastSwapRecord;
    SendRecord();
    g_worker.lastSwapRecord = g_worker.queued.load(std::memory_order_relaxed);
    // gbmp: with the frame limit 30 (each picture presented twice) the presents pace the game, as they
    // did on its own thread: wait for this Swap, not the one before (a frame ahead, the game's frame
    // times jumped between ~20 and ~60 ms and 30 fps moved unevenly).
    swaps = g_presentTwice.load(std::memory_order_relaxed) ? g_worker.lastSwapRecord : previous;
  }
  // At most one frame ahead of the worker: the previous Swap replayed (frame limit 30: this one).
  WaitForWorker(swaps);
}

void OnCreateShader(uint32_t object, uint32_t container, bool pixel, uint64_t knownHash) {
  if (DrawWorkerEnabled()) {
    WaitForWorker(RecordedCalls());  // (rare: at loads) the worker idle, then at the call
  }
  RunCreateShader(object, container, pixel, knownHash);
}

void OnDraw(uint32_t device, uint32_t primitive, uint32_t startVertex, uint32_t count,
            bool indexed, uint32_t startIndex) {
  std::unique_lock lock(g_worker.producer);
  if (!Recording()) {
    lock.unlock();
    RunDraw(device, primitive, startVertex, count, indexed, startIndex);
    return;
  }
  StageTimer timer(Stage::kRecord);  // gbmp
  FlushInline();
  FlushConstantLoads();
  uint64_t vsGroups, psGroups;
  DrawConstantGroups(device, vsGroups, psGroups);  // gbmp
  BeginRecord(Rec::kDraw, device, vsGroups, psGroups);
  PutSurfaces(device);
  Put(DrawArgs{primitive, startVertex, count, indexed ? 1u : 0u, startIndex});
  PutDrawCopies(device, indexed);
  SendRecord();
}

void OnBeginVertices(uint32_t device, uint32_t primitive, uint32_t vertexCount, uint32_t stride,
                     uint32_t vertexData) {
  std::unique_lock lock(g_worker.producer);
  if (!Recording()) {
    lock.unlock();
    RunBeginVertices(device, primitive, vertexCount, stride, vertexData);
    return;
  }
  if (!vertexData) {
    return;
  }
  StageTimer timer(Stage::kRecord);  // gbmp
  FlushInline();
  FlushConstantLoads();
  BeginInline(device,
              InlineArgs{primitive, 0, vertexCount, vertexCount, 0, 0, stride, vertexCount * stride, 0},
              vertexData, 0);
}

void OnBeginIndexedVertices(uint32_t device, uint32_t primitive, uint32_t baseVertex,
                            uint32_t vertexCount, uint32_t indexCount, bool wideIndices,
                            uint32_t stride, uint32_t indexData, uint32_t vertexData) {
  std::unique_lock lock(g_worker.producer);
  if (!Recording()) {
    lock.unlock();
    RunBeginIndexedVertices(device, primitive, baseVertex, vertexCount, indexCount, wideIndices,
                            stride, indexData, vertexData);
    return;
  }
  if (!vertexData || !indexData) {
    return;
  }
  StageTimer timer(Stage::kRecord);  // gbmp
  FlushInline();
  FlushConstantLoads();
  BeginInline(device,
              InlineArgs{primitive, baseVertex, vertexCount, indexCount, 1, wideIndices ? 1u : 0u,
                         stride, vertexCount * stride, indexCount * (wideIndices ? 4u : 2u)},
              vertexData, indexData);
}

}  // namespace ng2::video
