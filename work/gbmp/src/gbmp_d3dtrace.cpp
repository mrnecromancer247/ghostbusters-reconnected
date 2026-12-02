// gbmp - native renderer, stage 0: instrumentation of the title's D3D calls. Measures, changes nothing:
// every hook calls the original first and only reads guest memory afterwards.
//
// Addresses (XDK 2.0.7978 D3D block 0x828E9000-0x8292FFFF) and signatures: reports/d3d_map.md. They were
// found by matching ng2recomp's D3D map (XDK 2.0.6683, docs/d3d-map-*.md; ng2recomp is GPL-3.0-or-later,
// (c) gamboozino and contributors) against our generated code, then reading the functions.
//
// Device layout (D3DDevice*, big-endian): below ~11000 it is NG2's / PGR4's (register shadow blocks,
// constants, fetch constants); above, our device is 12 to 16 bytes further on:
//   1152  fetch constants (32 x 6 dwords)      1920  VS float constants   6016  PS float constants
//   10368 RB_SURFACE_INFO (0x2000), RB_COLOR_INFO (0x2001), RB_DEPTH_INFO (0x2002), RB_COLOR1-3_INFO
//   10548 RB_DEPTHCONTROL (0x2200), RB_BLENDCONTROL0 (0x2201), RB_COLORCONTROL (0x2202), ...
//         PA_SU_SC_MODE_CNTL (0x2205), RB_MODECONTROL (0x2208)
//   11824 vertex declaration     12444 index buffer     12448 render targets 0-3     12464 depth/stencil
//   12700 pixel shader           12704 vertex shader
//
// Profiler zones: every engine zone enter/leave calls sub_8263AFE8(id | 0x8000 / id | 0x4000) while the
// title's profiler flag [0x843494D4] is 1. While a trace runs the flag is set and the hook takes the events
// as pass markers (the original is not called then: the title's own buffer is left alone). Zone names:
// tools/fps/zones.pkl, applied by tools/nr/trace_summary.py.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"
#include "nr/nr.h"

#include <rex/logging/log_category.h>
#include <rex/memory/mapped_ptr.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace {

using rex::u32;
using rex::u64;
using rex::u8;

// ---- guest memory --------------------------------------------------------------------------------------

u8* g_base = nullptr;

void SetBase(u8* base) {
  g_base = base;
  gbmp::nr::SetGuestBase(base);
}

bool Readable(u32 a) {
  return a >= 0x10000;
}
// Guest virtual address to host (the 0xE0000000 heap has its own host offset); an address below
// 0x20000000 is taken as physical and read through its 0xA0000000 view.
u8* Ptr(u32 a) {
  if (a < 0x20000000u) a |= 0xA0000000u;
  return rex::memory::GuestPtr<u8*>(g_base, a);
}
u32 Rd32(u32 a) {
  if (!Readable(a)) return 0;
  u32 v;
  std::memcpy(&v, Ptr(a), 4);
  return _byteswap_ulong(v);
}
void Wr32(u32 a, u32 v) {
  v = _byteswap_ulong(v);
  std::memcpy(Ptr(a), &v, 4);
}

// ---- device layout ---------------------------------------------------------------------------------------

constexpr u32 kRegShadow2000 = 10368;  // 0x2000 block
constexpr u32 kRegShadow2200 = 10548;  // 0x2200 block
u32 Reg2000(u32 dev, u32 reg) { return Rd32(dev + kRegShadow2000 + 4 * (reg - 0x2000)); }
u32 Reg2200(u32 dev, u32 reg) { return Rd32(dev + kRegShadow2200 + 4 * (reg - 0x2200)); }
constexpr u32 kDevVertexDecl = 11824;
constexpr u32 kDevIndexBuffer = 12444;
constexpr u32 kDevRenderTargets = 12448;
constexpr u32 kDevDepthStencil = 12464;
constexpr u32 kDevPixelShader = 12700;
constexpr u32 kDevVertexShader = 12704;
constexpr u32 kTextureFetch = 28;  // GPUTEXTURE_FETCH_CONSTANT in a D3D texture

constexpr u32 kProfilerFlag = 0x843494D4;

// ---- state ------------------------------------------------------------------------------------------------

std::mutex g_mutex;
FILE* g_trace = nullptr;  // open while a trace runs
int g_traceLeft = 0;      // frames still to trace
int g_traceIndex = 0;
u32 g_savedProfilerFlag = 0;
bool g_tracing = false;
u64 g_frame = 0;
std::chrono::steady_clock::time_point g_firstFrame;
bool g_autoDone = false;
bool g_f7Was = false;
bool g_inExport = false;
bool g_inTiling = false;

std::unordered_map<u32, u64> g_shaderHash;  // shader object -> container hash
std::unordered_set<u64> g_dumped;

struct Counts {
  u64 frames = 0, draws = 0, inlineDraws = 0, clears = 0, resolves = 0, tilingPasses = 0, tiles = 0,
      exports = 0, exportDraws = 0, rtSets = 0, shaders = 0;
} g_counts;
std::chrono::steady_clock::time_point g_statsStart = std::chrono::steady_clock::now();

std::filesystem::path OutDir() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return std::filesystem::path(path).parent_path() / "d3dtrace";
}

void Line(const char* fmt, ...) {
  if (!g_trace) return;
  va_list args;
  va_start(args, fmt);
  std::vfprintf(g_trace, fmt, args);
  va_end(args);
  std::fputc('\n', g_trace);
}

u64 Fnv1a(const u8* p, size_t n, u64 h = 0xCBF29CE484222325ull) {
  for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
  return h;
}

u64 ShaderOf(u32 object) {
  auto it = g_shaderHash.find(object);
  return it == g_shaderHash.end() ? 0 : it->second;
}

// ---- trace start / frame boundary -----------------------------------------------------------------------

void StartTrace() {
  const int frames = gbmp::Settings().d3d_trace_frames.Get();
  if (frames <= 0 || g_tracing) return;
  std::error_code ec;
  std::filesystem::create_directories(OutDir(), ec);
  const auto path = OutDir() / ("trace_" + std::to_string(++g_traceIndex) + ".txt");
  g_trace = _wfopen(path.c_str(), L"w");
  if (!g_trace) {
    REXLOG_WARN("gbmp-d3d: cannot write {}", path.string());
    return;
  }
  g_tracing = true;
  g_traceLeft = frames;
  g_savedProfilerFlag = Rd32(kProfilerFlag);
  Wr32(kProfilerFlag, 1);
  Line("# gbmp d3d trace v1, %d frames from frame %llu", frames, static_cast<unsigned long long>(g_frame));
  Line("# F frame | Z+/Z- zone id | S kind obj hash size | D/DI draw | C clear | R resolve | RT set | "
       "T+/T- tiling | X+/X- export");
  // The shaders already created, so the summary can name every draw's pair.
  for (const auto& [object, hash] : g_shaderHash) Line("S ? %08X %016llX 0", object, static_cast<unsigned long long>(hash));
  REXLOG_INFO("gbmp-d3d: trace {} started ({} frames) -> {}", g_traceIndex, frames, path.string());
}

void StopTrace() {
  Wr32(kProfilerFlag, g_savedProfilerFlag);
  std::fclose(g_trace);
  g_trace = nullptr;
  g_tracing = false;
  REXLOG_INFO("gbmp-d3d: trace {} done", g_traceIndex);
}

void OnFrame() {
  ++g_frame;
  ++g_counts.frames;
  if (g_frame == 1) g_firstFrame = std::chrono::steady_clock::now();
  if (g_tracing) {
    if (--g_traceLeft <= 0) StopTrace();
  }
  // F7 (this window in front) or the timer starts a trace at a frame boundary.
  const bool f7 = (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
  HWND fg = GetForegroundWindow();
  DWORD pid = 0;
  if (fg) GetWindowThreadProcessId(fg, &pid);
  if (f7 && !g_f7Was && pid == GetCurrentProcessId()) StartTrace();
  g_f7Was = f7;
  const int after = gbmp::Settings().d3d_trace_after_s.Get();
  if (after > 0 && !g_autoDone &&
      std::chrono::steady_clock::now() - g_firstFrame >= std::chrono::seconds(after)) {
    g_autoDone = true;
    StartTrace();
  }
  if (g_tracing) Line("F %llu", static_cast<unsigned long long>(g_frame));

  if (gbmp::Settings().d3d_stats.Get()) {
    const auto now = std::chrono::steady_clock::now();
    const double s = std::chrono::duration<double>(now - g_statsStart).count();
    if (s >= 1.0) {
      const Counts& c = g_counts;
      const double f = c.frames ? static_cast<double>(c.frames) : 1.0;
      REXLOG_INFO("gbmp-d3d: {:.1f} fps | per frame: draws {:.0f} (inline {:.0f}), clears {:.1f}, resolves {:.1f}, "
                  "tiling passes {:.1f} ({:.1f} tiles), exports {:.1f} ({:.1f} draws), RT sets {:.0f} | "
                  "shaders created {}",
                  c.frames / s, c.draws / f, c.inlineDraws / f, c.clears / f, c.resolves / f, c.tilingPasses / f,
                  c.tiles / f, c.exports / f, c.exportDraws / f, c.rtSets / f, c.shaders);
      g_counts = Counts{};
      g_statsStart = now;
    }
  }
}

// The state of a draw, as one line.
void DrawLine(const char* kind, u32 dev, u32 prim, u32 a, u32 b, u32 c) {
  ++g_counts.draws;
  if (g_inExport) ++g_counts.exportDraws;
  if (!g_tracing) return;
  const u32 vs = Rd32(dev + kDevVertexShader), ps = Rd32(dev + kDevPixelShader);
  Line("%s %u %u %u %u vs=%016llX ps=%016llX decl=%08X ib=%08X rt=%08X,%08X,%08X,%08X ds=%08X "
       "surf=%08X col=%08X,%08X,%08X,%08X dep=%08X zc=%08X bl=%08X cc=%08X sc=%08X mc=%08X%s%s",
       kind, prim, a, b, c, static_cast<unsigned long long>(ShaderOf(vs)), static_cast<unsigned long long>(ShaderOf(ps)),
       Rd32(dev + kDevVertexDecl), Rd32(dev + kDevIndexBuffer), Rd32(dev + kDevRenderTargets),
       Rd32(dev + kDevRenderTargets + 4), Rd32(dev + kDevRenderTargets + 8), Rd32(dev + kDevRenderTargets + 12),
       Rd32(dev + kDevDepthStencil), Reg2000(dev, 0x2000), Reg2000(dev, 0x2001), Reg2000(dev, 0x2003),
       Reg2000(dev, 0x2004), Reg2000(dev, 0x2005), Reg2000(dev, 0x2002), Reg2200(dev, 0x2200),
       Reg2200(dev, 0x2201), Reg2200(dev, 0x2202), Reg2200(dev, 0x2205), Reg2200(dev, 0x2208),
       g_inExport ? " export" : "", g_inTiling ? " tiling" : "");
}

// A texture's fetch constant words 0-2 (format, base address, size).
void TextureWords(u32 texture, u32 out[3]) {
  for (int i = 0; i < 3; i++) out[i] = texture ? Rd32(texture + kTextureFetch + 4 * i) : 0;
}

// Shader creation through the engine (rendd3d create VS / PS from a container): r3 the engine's shader
// record (r4 is only its name, for error messages), the container at record +68. Container: +4 header
// size (offset of the microcode), +8 microcode size (sub_828F8BC8 splits it so). The D3D shader object
// the engine allocates lands at record +84.
void OnShaderCreated(u32 record, bool pixel) {
  const u32 container = Rd32(record + 68);
  const u32 object = Rd32(record + 84);
  const u32 header = Rd32(container + 4), code = Rd32(container + 8);
  const u32 size = header + code;
  if (!object || !Readable(container) || size == 0 || size > (1u << 20)) return;
  const u64 hash = Fnv1a(Ptr(container), size);
  gbmp::nr::OnShader(object, container, pixel, 0);
  std::lock_guard lock(g_mutex);
  g_shaderHash[object] = hash;
  ++g_counts.shaders;
  Line("S %s %08X %016llX %u", pixel ? "ps" : "vs", object, static_cast<unsigned long long>(hash), size);
  if (gbmp::Settings().d3d_dump_shaders.Get() && g_dumped.insert(hash).second) {
    std::error_code ec;
    const auto dir = OutDir() / "shaders";
    std::filesystem::create_directories(dir, ec);
    char name[48];
    std::snprintf(name, sizeof(name), "%016llX.%s", static_cast<unsigned long long>(hash), pixel ? "ps" : "vs");
    if (FILE* f = _wfopen((dir / name).c_str(), L"wb")) {
      std::fwrite(Ptr(container), 1, size, f);
      std::fclose(f);
    }
  }
}

// A shader object as set on the device (SetVertexShader / SetPixelShader), identified on first sight:
// the XG object keeps a copy of the container's header (VS at +872, PS at +40; its word 1 is the header
// size, word 2 the microcode size) and the microcode's address (VS +32, PS +24), so header + microcode
// is the container again. Its hash is the FNV-1a of those bytes, as for the engine's create hooks.
void IdentifyShader(u32 object, bool pixel) {
  if (!object || g_shaderHash.count(object)) return;
  const u32 header = object + (pixel ? 40 : 872);
  const u32 hsize = Rd32(header + 4), psize = Rd32(header + 8), code = Rd32(object + (pixel ? 24 : 32));
  if (hsize < 36 || hsize > 0x10000 || psize == 0 || psize > 0x40000 || !code) {
    g_shaderHash[object] = 1;  // (not a container layout we know: counted as one unknown)
    return;
  }
  const u64 hash = Fnv1a(Ptr(code), psize, Fnv1a(Ptr(header), hsize));
  g_shaderHash[object] = hash;
  gbmp::nr::OnShader(object, header, pixel, gbmp::nr::ContainerHash(Ptr(header), hsize, Ptr(code), psize));
  ++g_counts.shaders;
  Line("S %s %08X %016llX %u set", pixel ? "ps" : "vs", object, static_cast<unsigned long long>(hash), hsize + psize);
  if (gbmp::Settings().d3d_dump_shaders.Get() && g_dumped.insert(hash).second) {
    std::error_code ec;
    const auto dir = OutDir() / "shaders";
    std::filesystem::create_directories(dir, ec);
    char name[48];
    std::snprintf(name, sizeof(name), "%016llX.%s", static_cast<unsigned long long>(hash), pixel ? "ps" : "vs");
    if (FILE* f = _wfopen((dir / name).c_str(), L"wb")) {
      std::fwrite(Ptr(header), 1, hsize, f);
      std::fwrite(Ptr(code), 1, psize, f);
      std::fclose(f);
    }
  }
}

}  // namespace

// A draw call flushes the dirty float constant blocks (device+0 VS, +8 PS, 64-bit masks) from the
// device's copy: read before the original clears them (the native renderer drops inline loads there).
void NoteConstantFlush(u32 dev) {
  const u64 vs = (u64(Rd32(dev)) << 32) | Rd32(dev + 4);
  const u64 ps = (u64(Rd32(dev + 8)) << 32) | Rd32(dev + 12);
  gbmp::nr::OnConstantFlush(dev, vs, ps);
}

// ---- hooks ------------------------------------------------------------------------------------------------

// Profiler zone event: r3 = zone id | 0x8000 (enter) or | 0x4000 (leave).
REX_HOOK_RAW(sub_8263AFE8) {
  SetBase(base);
  if (g_tracing) {
    const u32 v = ctx.r3.u32;
    std::lock_guard lock(g_mutex);
    Line("Z%c %u", (v & 0x8000) ? '+' : '-', v & 0x3FFF);
    return;
  }
  __imp__sub_8263AFE8(ctx, base);
}

// D3D Swap(dev, front buffer texture, flags): the frame is done.
REX_HOOK_RAW(sub_82901C50) {
  SetBase(base);
  const u32 front = ctx.r4.u32;
  const u32 dev = ctx.r3.u32;
  __imp__sub_82901C50(ctx, base);
  gbmp::nr::OnSwap(dev, front);
  std::lock_guard lock(g_mutex);
  u32 t[3];
  TextureWords(front, t);
  Line("SWAP front=%08X fmt=%08X,%08X,%08X", front, t[0], t[1], t[2]);
  OnFrame();
}

// DrawIndexedVertices(dev, prim, base vertex, start index, index count).
REX_HOOK_RAW(sub_82906798) {
  SetBase(base);
  const u32 dev = ctx.r3.u32, prim = ctx.r4.u32, baseVertex = ctx.r5.u32, start = ctx.r6.u32, count = ctx.r7.u32;
  NoteConstantFlush(dev);
  __imp__sub_82906798(ctx, base);
  gbmp::nr::OnDraw(dev, prim, baseVertex, count, true, start);
  std::lock_guard lock(g_mutex);
  DrawLine("DI", dev, prim, baseVertex, start, count);
}

// BeginVertices(dev, prim, vertex count, stride) -> vertex memory (the draw happens at EndVertices).
REX_HOOK_RAW(sub_829058F0) {
  SetBase(base);
  const u32 dev = ctx.r3.u32, prim = ctx.r4.u32, count = ctx.r5.u32, stride = ctx.r6.u32;
  NoteConstantFlush(dev);
  __imp__sub_829058F0(ctx, base);
  gbmp::nr::OnBeginVertices(dev, prim, count, stride, ctx.r3.u32);
  std::lock_guard lock(g_mutex);
  ++g_counts.inlineDraws;
  DrawLine("DB", dev, prim, count, stride, 0);
}

// BeginIndexedVertices(dev, prim, base vertex, vertex count, index count, index format, stride, ...).
REX_HOOK_RAW(sub_82905DE0) {
  SetBase(base);
  const u32 dev = ctx.r3.u32, prim = ctx.r4.u32, baseVertex = ctx.r5.u32, vertices = ctx.r6.u32,
            indices = ctx.r7.u32, indexFormat = ctx.r8.u32, stride = ctx.r9.u32, indexOut = ctx.r10.u32,
            vertexOut = Rd32(ctx.r1.u32 + 84);  // (9th argument, on the caller's stack)
  NoteConstantFlush(dev);
  __imp__sub_82905DE0(ctx, base);
  if (ctx.r3.s32 >= 0 && indexOut && vertexOut) {
    gbmp::nr::OnBeginIndexedVertices(dev, prim, baseVertex, vertices, indices, (indexFormat & 4) != 0, stride,
                                     Rd32(indexOut), Rd32(vertexOut));
  }
  std::lock_guard lock(g_mutex);
  ++g_counts.inlineDraws;
  DrawLine("DBI", dev, prim, vertices, indices, stride);
}

// Clear(dev, count, rects, flags, color, f1 z, stencil in r9).
REX_HOOK_RAW(sub_82901280) {
  SetBase(base);
  const u32 count = ctx.r4.u32, flags = ctx.r6.u32, color = ctx.r7.u32, stencil = ctx.r9.u32;
  const double z = ctx.f1.f64;
  const u32 dev = ctx.r3.u32;
  // The rects may be built below the caller's stack pointer, where the call itself writes: copied first
  // (ng2recomp's Clear hook).
  int32_t rects[gbmp::nr::kMaxClearRects][4];
  u32 rectCount = 0;
  if (const u32 at = ctx.r5.u32; at && count) {
    if (count > gbmp::nr::kMaxClearRects) {
      int32_t box[4] = {INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
      for (u32 i = 0; i < count; i++) {
        box[0] = std::min(box[0], int32_t(Rd32(at + 16 * i)));
        box[1] = std::min(box[1], int32_t(Rd32(at + 16 * i + 4)));
        box[2] = std::max(box[2], int32_t(Rd32(at + 16 * i + 8)));
        box[3] = std::max(box[3], int32_t(Rd32(at + 16 * i + 12)));
      }
      std::memcpy(rects[0], box, sizeof(box));
      rectCount = 1;
    } else {
      for (u32 i = 0; i < count; i++)
        for (u32 j = 0; j < 4; j++) rects[i][j] = int32_t(Rd32(at + 16 * i + 4 * j));
      rectCount = count;
    }
  }
  __imp__sub_82901280(ctx, base);
  gbmp::nr::OnClear(dev, rectCount, rects, flags, color, float(z), stencil);
  std::lock_guard lock(g_mutex);
  ++g_counts.clears;
  Line("C n=%u flags=%X color=%08X z=%g stencil=%u rt=%08X ds=%08X col=%08X dep=%08X%s", count, flags, color, z, stencil,
       Rd32(dev + kDevRenderTargets), Rd32(dev + kDevDepthStencil), Reg2000(dev, 0x2001), Reg2000(dev, 0x2002),
       g_inTiling ? " tiling" : "");
}

// Resolve(dev, flags, src rect, dest texture, dest point, level, slice, clear color, f1 z, ...).
REX_HOOK_RAW(sub_82908058) {
  SetBase(base);
  const u32 dev = ctx.r3.u32, flags = ctx.r4.u32, rect = ctx.r5.u32, dest = ctx.r6.u32, point = ctx.r7.u32,
            level = ctx.r8.u32, slice = ctx.r9.u32, clearColor = ctx.r10.u32,
            clearStencil = Rd32(ctx.r1.u32 + 92);  // (10th argument: the float takes the 9th slot)
  const float clearZ = float(ctx.f1.f64);
  __imp__sub_82908058(ctx, base);
  gbmp::nr::OnResolve(dev, flags, rect, dest, point, clearColor, clearZ, clearStencil);
  std::lock_guard lock(g_mutex);
  ++g_counts.resolves;
  if (!g_tracing) return;
  u32 t[3];
  TextureWords(dest, t);
  const u32 r0 = rect ? Rd32(rect) : 0, r1 = rect ? Rd32(rect + 4) : 0, r2 = rect ? Rd32(rect + 8) : 0,
            r3 = rect ? Rd32(rect + 12) : 0;
  Line("R flags=%X rect=%d,%d,%d,%d dest=%08X fetch=%08X,%08X,%08X point=%08X level=%u slice=%u surf=%08X col=%08X "
       "dep=%08X%s",
       flags, r0, r1, r2, r3, dest, t[0], t[1], t[2], point, level, slice, Reg2000(dev, 0x2000), Reg2000(dev, 0x2001),
       Reg2000(dev, 0x2002), g_inTiling ? " tiling" : "");
}

// SetRenderTarget(dev, index, surface): the engine's thunk branches to it.
REX_HOOK_RAW(sub_828F2088) {
  SetBase(base);
  const u32 index = ctx.r4.u32, surface = ctx.r5.u32;
  __imp__sub_828F2088(ctx, base);
  std::lock_guard lock(g_mutex);
  ++g_counts.rtSets;
  Line("RT %u %08X info=%08X,%08X", index, surface, surface ? Rd32(surface + 0x1C) : 0,
       surface ? Rd32(surface + 0x20) : 0);
}

// SetDepthStencilSurface(dev, surface).
REX_HOOK_RAW(sub_828F23D8) {
  SetBase(base);
  const u32 surface = ctx.r4.u32;
  __imp__sub_828F23D8(ctx, base);
  std::lock_guard lock(g_mutex);
  ++g_counts.rtSets;
  Line("RT ds %08X info=%08X,%08X", surface, surface ? Rd32(surface + 0x1C) : 0, surface ? Rd32(surface + 0x20) : 0);
}

// BeginTiling(dev, flags, count, rects, clear color, f1 z, stencil).
REX_HOOK_RAW(sub_82902820) {
  SetBase(base);
  const u32 flags = ctx.r4.u32, count = ctx.r5.u32, rects = ctx.r6.u32;
  u32 extentW = 0, extentH = 0;  // the tiles' extent (the native renderer draws the whole of it at once)
  for (u32 i = 0; i < count && rects; i++) {
    extentW = std::max(extentW, Rd32(rects + 16 * i + 8));
    extentH = std::max(extentH, Rd32(rects + 16 * i + 12));
  }
  gbmp::nr::OnTilingExtent(extentW, extentH);
  __imp__sub_82902820(ctx, base);
  std::lock_guard lock(g_mutex);
  ++g_counts.tilingPasses;
  g_counts.tiles += count;
  g_inTiling = true;
  std::string r;
  for (u32 i = 0; i < count && i < 8 && rects; i++) {
    char b[64];
    std::snprintf(b, sizeof(b), " %d,%d,%d,%d", Rd32(rects + 16 * i), Rd32(rects + 16 * i + 4),
                  Rd32(rects + 16 * i + 8), Rd32(rects + 16 * i + 12));
    r += b;
  }
  Line("T+ flags=%X tiles=%u%s", flags, count, r.c_str());
}

// EndTiling(dev, resolve flags, resolve rects, dest texture, ...): resolves each tile.
REX_HOOK_RAW(sub_82902EB0) {
  SetBase(base);
  const u32 flags = ctx.r4.u32, dest = ctx.r6.u32;
  {
    std::lock_guard lock(g_mutex);
    Line("T- flags=%X dest=%08X", flags, dest);
  }
  __imp__sub_82902EB0(ctx, base);
  gbmp::nr::OnTilingExtent(0, 0);
  std::lock_guard lock(g_mutex);
  g_inTiling = false;
  Line("T. end");
}

// BeginExport(dev, index, resource, flags): memory export (Export_beginXb2ExportFromPixelShader).
REX_HOOK_RAW(sub_829045B0) {
  SetBase(base);
  const u32 index = ctx.r4.u32, resource = ctx.r5.u32, flags = ctx.r6.u32;
  __imp__sub_829045B0(ctx, base);
  std::lock_guard lock(g_mutex);
  ++g_counts.exports;
  g_inExport = true;
  u32 t[3];
  TextureWords(resource, t);
  Line("X+ index=%u resource=%08X words=%08X,%08X,%08X flags=%X", index, resource, t[0], t[1], t[2], flags);
}

// EndExport(dev, ...).
REX_HOOK_RAW(sub_829046B8) {
  SetBase(base);
  __imp__sub_829046B8(ctx, base);
  std::lock_guard lock(g_mutex);
  g_inExport = false;
  Line("X- r4=%08X r5=%08X", ctx.r4.u32, ctx.r5.u32);
}

// Engine: create a vertex shader from a container (rendd3d, record r3, container r4).
REX_HOOK_RAW(sub_826F2698) {
  SetBase(base);
  const u32 record = ctx.r3.u32;
  __imp__sub_826F2698(ctx, base);
  OnShaderCreated(record, false);
}

// Engine: create a pixel shader from a container.
REX_HOOK_RAW(sub_826F27C0) {
  SetBase(base);
  const u32 record = ctx.r3.u32;
  __imp__sub_826F27C0(ctx, base);
  OnShaderCreated(record, true);
}

// SetVertexShader(dev, shader).
REX_HOOK_RAW(sub_828F8E98) {
  SetBase(base);
  const u32 shader = ctx.r4.u32;
  __imp__sub_828F8E98(ctx, base);
  std::lock_guard lock(g_mutex);
  IdentifyShader(shader, false);
}

// SetPixelShader(dev, shader).
REX_HOOK_RAW(sub_828F8C90) {
  SetBase(base);
  const u32 shader = ctx.r4.u32;
  __imp__sub_828F8C90(ctx, base);
  std::lock_guard lock(g_mutex);
  IdentifyShader(shader, true);
}

// Shader constants written straight into the command buffer (sub_8290BB48: dev, r4 0, r5 first register,
// r6 registers -> where the data goes; rendd3d_setMatrixPalette's bone palettes): the native renderer reads
// them at the next draw (the device's copy of the constants never holds them).
REX_HOOK_RAW(sub_8290BB48) {
  SetBase(base);
  const u32 first = ctx.r5.u32, count = ctx.r6.u32;
  __imp__sub_8290BB48(ctx, base);
  if (ctx.r3.u32) gbmp::nr::OnInlineShaderConstants(first, count, ctx.r3.u32);
}
