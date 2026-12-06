// gbmp - aspect ratio of the native renderer's picture (gbmp.aspect).
//
// The game draws for 16:9: the projection (sub_826102E8) takes its aspect from the viewport's pixel rect
// times a pixel aspect correction (sub_8260AA88), which is scaled to the chosen aspect. (The 16:9 float
// 0x820FC8D4 read by the CBaseView virtual sub_82749058 is not used.)
//
// The picture is still drawn into the game's 16:9 targets; the presenter (nr/ng2/gpu/video.cpp, through
// ng2::aspect::Aspect in nr/ng2/stubs.cpp) stretches it to the chosen aspect. 2D (HUD, menus, text) is
// not squeezed yet: it shows stretched (stage 1).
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
#include <cstdlib>

#include <windows.h>

namespace gbmp::aspect {
namespace {

constexpr float kNative = 16.0f / 9.0f;
constexpr float kMax = 32.0f / 9.0f;

std::atomic<uint32_t> g_windowWidth{0}, g_windowHeight{0};

}  // namespace

float Current() {
  if (!gbmp::nr::Enabled()) return kNative;
  // (diagnostic: GBMP_ASPECT_TOGGLE=n - 16:9 every other n seconds, to compare the same camera)
  static const int toggle = [] {
    const char* v = std::getenv("GBMP_ASPECT_TOGGLE");
    return v ? std::atoi(v) : 0;
  }();
  if (toggle > 0 && (GetTickCount64() / (1000ull * toggle)) % 2) return kNative;
  static const std::string mode = gbmp::Settings().aspect.Get();
  if (mode == "21:9") return 64.0f / 27.0f;
  if (mode == "32:9") return kMax;
  if (mode == "window") {
    const uint32_t w = g_windowWidth.load(std::memory_order_relaxed);
    const uint32_t h = g_windowHeight.load(std::memory_order_relaxed);
    if (w && h) return std::clamp(float(w) / float(h), kNative, kMax);
  }
  return kNative;
}

void SetWindowShape(uint32_t width, uint32_t height) {
  g_windowWidth.store(width, std::memory_order_relaxed);
  g_windowHeight.store(height, std::memory_order_relaxed);
}

}  // namespace gbmp::aspect

// The pixel aspect correction (1 at the console's 1280x720): the projection setup sub_826102E8 and the view
// aspect query sub_8260AB20 multiply the viewport's aspect (its pixel rect, 1280x720) by it; scaled by
// chosen / 16:9. The projection's field of view mode 0 (the game's) writes zoom scales: x = fov * min(1,
// (4/3) / aspect), y = fov * min(aspect, 4/3) - past 4:3 the vertical stays and the horizontal widens, so a
// wider aspect is Hor+ by the game's own rule.
REX_HOOK_RAW(sub_8260AA88) {
  __imp__sub_8260AA88(ctx, base);
  const float aspect = gbmp::aspect::Current();
  if (aspect == 16.0f / 9.0f) return;
  ctx.f1.f64 = double(float(ctx.f1.f64) * (aspect * (9.0f / 16.0f)));
  static float logged = 0.0f;
  if (aspect != logged) {
    logged = aspect;
    REXLOG_INFO("gbmp-aspect: projection aspect {:.4f}", aspect);
  }
}
