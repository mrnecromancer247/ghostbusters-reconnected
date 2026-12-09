// gbmp - aspect ratio of the native renderer's picture (gbmp.aspect).
//
// The game draws for 16:9: the projection (sub_826102E8) takes its aspect from the viewport's pixel rect
// times a pixel aspect correction (sub_8260AA88), which is scaled to the chosen aspect. (The 16:9 float
// 0x820FC8D4 read by the CBaseView virtual sub_82749058 is not used.)
//
// The picture is still drawn into the game's 16:9 targets; the presenter (nr/ng2/gpu/video.cpp, through
// ng2::aspect::Aspect in nr/ng2/stubs.cpp) stretches it to the chosen aspect. The 2D after the final
// composite is squeezed and placed there (edge HUD pieces at the edges, labels at their points).
//
// Only with the native renderer (the emulated path presents 16:9 itself).

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"
#include "nr/nr.h"

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#include <windows.h>

namespace gbmp::aspect {
namespace {

constexpr float kNative = 16.0f / 9.0f;
constexpr float kMax = 32.0f / 9.0f;

std::atomic<uint32_t> g_windowWidth{0}, g_windowHeight{0};
// The mode: 0 16:9, 1 21:9, 2 32:9, 3 window (-1: gbmp.aspect not read yet). The F8 menu and
// GBReconnected_graphics.toml change it while the game runs.
std::atomic<int> g_mode{-1};
// The picture is shown at the chosen aspect (a match: the renderer's final composite drawn); else (menus, lobby,
// loading) it is shown 16:9 with bars, and the game's camera must stay 16:9 too - the main menu's 3D captions
// were squeezed.
std::atomic<bool> g_pictureWide{false};

}  // namespace

int Mode() {
  int mode = g_mode.load(std::memory_order_relaxed);
  if (mode < 0) {
    const std::string setting = gbmp::Settings().aspect.Get();
    mode = setting == "21:9" ? 1 : setting == "32:9" ? 2 : setting == "window" ? 3 : 0;
    int unset = -1;
    g_mode.compare_exchange_strong(unset, mode, std::memory_order_relaxed);
    mode = g_mode.load(std::memory_order_relaxed);
  }
  return mode;
}

void SetPictureWide(bool wide) { g_pictureWide.store(wide, std::memory_order_relaxed); }

void SetMode(int mode) { g_mode.store(std::clamp(mode, 0, 3), std::memory_order_relaxed); }

float Current() {
  if (!gbmp::nr::Enabled()) return kNative;
  // (diagnostic: GBMP_ASPECT_TOGGLE=n - 16:9 every other n seconds, to compare the same camera)
  static const int toggle = [] {
    const char* v = std::getenv("GBMP_ASPECT_TOGGLE");
    return v ? std::atoi(v) : 0;
  }();
  if (toggle > 0 && (GetTickCount64() / (1000ull * toggle)) % 2) return kNative;
  const int mode = Mode();
  if (mode == 1) return 64.0f / 27.0f;
  if (mode == 2) return kMax;
  if (mode == 3) {
    const uint32_t w = g_windowWidth.load(std::memory_order_relaxed);
    const uint32_t h = g_windowHeight.load(std::memory_order_relaxed);
    if (w && h) return std::clamp(float(w) / float(h), kNative, kMax);
  }
  return kNative;
}

// The aspect the game's camera and labels are made for now (16:9 while the picture is shown 16:9).
float Drawn() { return g_pictureWide.load(std::memory_order_relaxed) ? Current() : kNative; }

void SetWindowShape(uint32_t width, uint32_t height) {
  g_windowWidth.store(width, std::memory_order_relaxed);
  g_windowHeight.store(height, std::memory_order_relaxed);
}

// The points the world-to-screen hooks placed (labels over players and ghosts), this frame's and the last
// one's: the renderer keeps 2D near them about the centre, not at a screen edge (a name tag over a player
// near the side is a label, not a HUD piece).
namespace {
struct Point {
  float x, y;
};
std::mutex g_pointsLock;
std::vector<Point> g_points[2];
uint32_t g_pointsFrame = 0;
}  // namespace

void NotePoint(float x, float y) {
  std::lock_guard lock(g_pointsLock);
  auto& points = g_points[g_pointsFrame & 1];
  if (points.size() < 256) points.push_back({x, y});
}

void NextFrame() {
  std::lock_guard lock(g_pointsLock);
  g_pointsFrame++;
  g_points[g_pointsFrame & 1].clear();
}

bool NearPoint(float x0, float x1, float y0, float y1) {
  // (a tag's text is drawn just above its point - a box from y 204 for a point at 224 - and centred on
  // it, a ghost's ring around it; tight, so a HUD piece with a player's tag beside it is not taken for
  // the tag)
  std::lock_guard lock(g_pointsLock);
  for (const auto& points : g_points) {
    for (const Point& p : points) {
      if (p.x >= x0 - 8.0f && p.x <= x1 + 8.0f && p.y >= y0 && p.y <= y1 + 24.0f &&
          std::abs(p.x - (x0 + x1) * 0.5f) < (x1 - x0) * 0.25f + 8.0f) {
        return true;
      }
    }
  }
  return false;
}

void LogPoints() {
  std::lock_guard lock(g_pointsLock);
  for (const Point& p : g_points[g_pointsFrame & 1]) REXLOG_INFO("gbmp-hudbox: point x {:.0f} y {:.0f}", p.x, p.y);
}

}  // namespace gbmp::aspect

// The pixel aspect correction (1 at the console's 1280x720): the projection setup sub_826102E8 and the view
// aspect query sub_8260AB20 multiply the viewport's aspect (its pixel rect, 1280x720) by it; scaled by
// chosen / 16:9. The projection's field of view mode 0 (the game's) writes zoom scales: x = fov * min(1,
// (4/3) / aspect), y = fov * min(aspect, 4/3) - past 4:3 the vertical stays and the horizontal widens, so a
// wider aspect is Hor+ by the game's own rule.
REX_HOOK_RAW(sub_8260AA88) {
  __imp__sub_8260AA88(ctx, base);
  const float aspect = gbmp::aspect::Drawn();
  if (aspect == 16.0f / 9.0f) return;
  ctx.f1.f64 = double(float(ctx.f1.f64) * (aspect * (9.0f / 16.0f)));
  static float logged = 0.0f;
  if (aspect != logged) {
    logged = aspect;
    REXLOG_INFO("gbmp-aspect: projection aspect {:.4f}", aspect);
  }
}

// A world point to the screen (sub_82606F30, sub_82606D00: HUD labels over ghosts and players, the goggles'
// target ring): r4 = out, +20 screen x in the game's 1280x720 pixels (written only when the point is in
// front and inside; centre x at 0x83970CAC). The 2D is squeezed about the centre by 16:9 / aspect for the
// presenter's stretch, so the x is moved out by the inverse: once squeezed it is where the point is in the
// wider 3D. (Not the viewport's own transform: that is the GPU's and narrows the whole picture.)
namespace {
template <auto Original>
void ProjectWider(auto& ctx, uint8_t* base) {
  const float aspect = gbmp::aspect::Drawn();
  if (aspect == 16.0f / 9.0f) {
    Original(ctx, base);
    return;
  }
  auto* x = reinterpret_cast<uint32_t*>(base + ctx.r4.u32 + 20);
  const uint32_t before = *x;
  constexpr uint32_t kUnset = 0xFFFFFFFFu;  // (a NaN: not written by the call)
  *x = kUnset;
  Original(ctx, base);
  if (*x == kUnset) {
    *x = before;
    return;
  }
  const float cx = std::bit_cast<float>(std::byteswap(*reinterpret_cast<uint32_t*>(base + 0x83970CAC)));
  float value = std::bit_cast<float>(std::byteswap(*x));
  value = cx + (value - cx) * (aspect * (9.0f / 16.0f));
  *x = std::byteswap(std::bit_cast<uint32_t>(value));
  // (+24: screen y)
  const float y = std::bit_cast<float>(std::byteswap(*reinterpret_cast<uint32_t*>(base + ctx.r4.u32 + 24)));
  gbmp::aspect::NotePoint(value, y);
}
}  // namespace

REX_HOOK_RAW(sub_82606F30) { ProjectWider<__imp__sub_82606F30>(ctx, base); }
REX_HOOK_RAW(sub_82606D00) { ProjectWider<__imp__sub_82606D00>(ctx, base); }
