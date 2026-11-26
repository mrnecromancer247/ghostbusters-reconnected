// gbmp - native renderer: what ng2recomp's renderer (gpu/video.cpp, gpu/interp.cpp; GPL-3.0-or-later,
// (c) gamboozino and contributors) took from its ReXGlue SDK fork, mapped onto our SDK (v0.11.0):
//
// - rex::graphics::xenos / reg  ->  rex::xenos / rex::xenos::reg (same Xenia names; xe_gpu_*_fetch_t are
//   TextureFetch / VertexFetch);
// - REXCVAR_* (the fork's cvars)  ->  plain variables with ng2recomp's defaults, set from code (the
//   renderer's options are not exposed as settings yet);
// - the fork's kernel wait/lock observers, guest heap allocation (only for the draw worker, off) and
//   windowed app context (display mode queries) -> stand-ins that report "not available".
#pragma once

#include <rex/logging/log_category.h>
#include <rex/platform/file.h>
#include <rex/types.h>
#include <rex/xenos/fetch.h>
#include <rex/xenos/format.h>
#include <rex/xenos/register.h>
#include <rex/xenos/state.h>
#include <rex/xenos/texture.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <functional>
#include <string>

namespace rex::graphics {
namespace xenos {
using namespace ::rex::xenos;
using xe_gpu_texture_fetch_t = ::rex::xenos::TextureFetch;
using xe_gpu_vertex_fetch_t = ::rex::xenos::VertexFetch;
}  // namespace xenos
namespace reg = ::rex::xenos::reg;
}  // namespace rex::graphics

// fmt (the fork's logging library) -> std::format (ours).
namespace fmt {
using std::format;
using std::format_string;
template <typename... Args>
inline void print(FILE* file, std::format_string<Args...> f, Args&&... args) {
  const std::string s = std::format(f, std::forward<Args>(args)...);
  std::fwrite(s.data(), 1, s.size(), file);
}
}  // namespace fmt

namespace rex {

inline std::string path_to_utf8(const std::filesystem::path& path) {
  auto s = path.u8string();
  return std::string(s.begin(), s.end());
}

namespace filesystem {
inline std::filesystem::path GetExecutableFolder() { return ::rex::platform::GetExecutableFolder(); }
}  // namespace filesystem

// The fork's kernel observers (NG2_PROFILE's "where threads block"): not in our SDK.
template <typename F>
inline void SetWaitObserver(F) {}
template <typename F>
inline void SetLockObserver(F) {}

namespace cvar {
enum class Source { kDefault, kConfig, kCommandLine };
// Only "fullscreen" / "exclusive_fullscreen" (exclusive full screen with interpolation) and
// "present_mode" are asked: the comparison window is never full screen, and present_mode keeps its default.
template <typename T>
inline T Query(const char*) { return T{}; }
inline Source GetFlagSource(const char*) { return Source::kDefault; }
}  // namespace cvar

namespace ui {
// The SDK fork's UI-thread runner, for display mode queries: none here (the display mode comes from
// the comparison window's own monitor through DXGI instead).
class WindowedAppContext {
 public:
  void CallInUIThreadDeferred(std::function<void()>) {}
};
}  // namespace ui

}  // namespace rex

// ---- cvars as variables --------------------------------------------------------------------------------
namespace ng2_compat {
struct CvarRange {
  template <typename A, typename B>
  CvarRange range(A, B) const { return *this; }
};
}  // namespace ng2_compat

#define REXCVAR_DEFINE_BOOL(name, value, category, description) \
  bool cvar_##name = value;                                      \
  [[maybe_unused]] static auto cvar_range_##name = ::ng2_compat::CvarRange()
#define REXCVAR_DEFINE_INT32(name, value, category, description) \
  int32_t cvar_##name = value;                                    \
  [[maybe_unused]] static auto cvar_range_##name = ::ng2_compat::CvarRange()
#define REXCVAR_DEFINE_DOUBLE(name, value, category, description) \
  double cvar_##name = value;                                      \
  [[maybe_unused]] static auto cvar_range_##name = ::ng2_compat::CvarRange()
#define REXCVAR_DEFINE_STRING(name, value, category, description) \
  std::string cvar_##name = value;                                 \
  [[maybe_unused]] static auto cvar_range_##name = ::ng2_compat::CvarRange()
#define REXCVAR_DECLARE(type, name) extern type cvar_##name
#define REXCVAR_GET(name) (cvar_##name)
#define REXCVAR_SET(name, value) (cvar_##name = (value))
