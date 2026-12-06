// gbmp - aspect ratio of the native renderer's picture (gbmp.aspect).
//
// The game draws for 16:9: the projection (sub_826102E8) takes its aspect from the viewport's pixel rect
// times a pixel aspect correction (sub_8260AA88); its horizontal extent is widened to the chosen aspect. (The 16:9 float 0x820FC8D4 read by the CBaseView virtual sub_82749058 is not used.)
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
#include <bit>
#include <atomic>
#include <cstdint>

namespace gbmp::aspect {
namespace {

constexpr float kNative = 16.0f / 9.0f;
constexpr float kMax = 32.0f / 9.0f;

std::atomic<uint32_t> g_windowWidth{0}, g_windowHeight{0};

}  // namespace

float Current() {
  if (!gbmp::nr::Enabled()) return kNative;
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

namespace {

// The projection's extents, written by sub_826102E8 (tangents of the half angles; 1 / each beside).
constexpr uint32_t kVertical = 0x8396FB58, kHorizontal = 0x83970DD0;
constexpr uint32_t kInvHorizontal = 0x8396F32C;  // (1 / vertical: 0x83973318)

thread_local bool g_inProjection = false;

float Widen() { return gbmp::aspect::Current() * (9.0f / 16.0f); }

float LoadF(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(std::byteswap(*reinterpret_cast<uint32_t*>(base + address)));
}
void StoreF(uint8_t* base, uint32_t address, float value) {
  *reinterpret_cast<uint32_t*>(base + address) = std::byteswap(std::bit_cast<uint32_t>(value));
}

}  // namespace

// The pixel aspect correction (1 at the console's 1280x720): the projection setup sub_826102E8 and the view
// aspect query sub_8260AB20 multiply the viewport's aspect (its pixel rect, 1280x720) by it. Scaled by
// chosen / 16:9 for the query; the projection widens its own result (below).
REX_HOOK_RAW(sub_8260AA88) {
  __imp__sub_8260AA88(ctx, base);
  if (!g_inProjection) ctx.f1.f64 = double(float(ctx.f1.f64) * Widen());
}

// The projection from a field of view: mode r4 0 (the game's) keeps the horizontal angle at most 4:3's,
// which at a wider aspect would cut the top and bottom (Vert-). Built at 16:9 as the original, then only
// the horizontal extent is widened: the same vertical view, more at the sides (Hor+).
REX_HOOK_RAW(sub_826102E8) {
  g_inProjection = true;
  __imp__sub_826102E8(ctx, base);
  g_inProjection = false;
  const float widen = Widen();
  if (widen == 1.0f) return;
  const float horizontal = LoadF(base, kHorizontal) * widen;
  StoreF(base, kHorizontal, horizontal);
  StoreF(base, kInvHorizontal, 1.0f / horizontal);
  static float logged = 1.0f;
  if (widen != logged) {
    logged = widen;
    REXLOG_INFO("gbmp-aspect: projection widened x{:.4f} (aspect {:.4f}, vertical {:.4f})", widen,
                gbmp::aspect::Current(), LoadF(base, kVertical));
  }
}
