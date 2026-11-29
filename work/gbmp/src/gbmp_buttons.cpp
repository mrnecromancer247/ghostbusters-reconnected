// gbmp - button prompt style (gbmp.buttons): Xbox 360 or PlayStation 3.
//
// The 360 disc's archives also carry the PS3 button art (MP_XB2PKGART: art\ui\playstation_buttons,
// art\ui\controller_layout_ps3, art\ui_tw\MP_PS3_button_set[_dark]); the 360 build only never names it.
// With gbmp.buttons=playstation the paths the title loads are pointed at the PS3 textures before the
// code that reads them runs:
//  - text/menu buttons: the platform path table at 0x82ACA350 (ps2_controller, xbox_controller,
//    xbox360_buttons, playstation_buttons); only the xbox360_buttons entry (0x82ACA358) is read
//    (sub_827659F8) -> it gets the playstation_buttons string;
//  - controller layout picture: 0x82ABBC0C (controller_layout_xb2) -> controller_layout_ps3 (0x82ABBC10);
//  - MP HUD button sets: the strings themselves (same length), loaded by immediate address in
//    sub_824900E8, plus the ui_tw\ copies in data.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <atomic>
#include <cstring>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

namespace gbmp::buttons {
namespace {

using rex::u32;
using rex::u8;

std::atomic<bool> g_applied{false};

// The title's .rdata is mapped read-only on the host: open the page for the write.
void Write(u8* base, u32 addr, const void* src, size_t n) {
  DWORD old = 0;
  if (!VirtualProtect(base + addr, n, PAGE_READWRITE, &old)) {
    REXLOG_WARN("gbmp: buttons: {:08X} not writable ({})", addr, GetLastError());
    return;
  }
  std::memcpy(base + addr, src, n);
  VirtualProtect(base + addr, n, old, &old);
}

bool PatchString(u8* base, u32 addr, const char* from, const char* to) {
  const size_t n = std::strlen(from);
  if (std::strlen(to) != n) return false;
  char* p = reinterpret_cast<char*>(base + addr);
  if (std::memcmp(p, to, n) == 0) return true;
  if (std::memcmp(p, from, n) != 0) {
    REXLOG_WARN("gbmp: buttons: unexpected string at {:08X}, not patched", addr);
    return false;
  }
  Write(base, addr, to, n);
  return true;
}

void CopyPointer(u8* base, u32 dst, u32 src) {
  u8 v[4];
  std::memcpy(v, base + src, 4);  // both big-endian guest words
  Write(base, dst, v, 4);
}

void Apply(u8* base) {
  if (g_applied.exchange(true)) return;
  const std::string style = Settings().buttons.Get();
  if (style != "playstation") return;
  CopyPointer(base, 0x82ACA358, 0x82ACA35C);  // xbox360_buttons -> playstation_buttons
  CopyPointer(base, 0x82ABBC0C, 0x82ABBC10);  // controller_layout_xb2 -> controller_layout_ps3
  PatchString(base, 0x820ACED8, "MP_360_button_set.tga", "MP_PS3_button_set.tga");
  PatchString(base, 0x820ACEB4, "MP_360_button_set_dark.tga", "MP_PS3_button_set_dark.tga");
  PatchString(base, 0x82ABFF00, "ui_tw\\MP_360_button_set.tga", "ui_tw\\MP_PS3_button_set.tga");
  PatchString(base, 0x82AC07C0, "ui_tw\\MP_360_button_set.tga", "ui_tw\\MP_PS3_button_set.tga");
  REXLOG_INFO("gbmp: buttons: PlayStation prompts");
}

}  // namespace
}  // namespace gbmp::buttons

// Copies the platform button texture path (static initialiser; runs at startup).
REX_HOOK_RAW(sub_827659F8) {
  gbmp::buttons::Apply(base);
  __imp__sub_827659F8(ctx, base);
}

// MP HUD: loads MP_360_button_set[_dark].tga.
REX_HOOK_RAW(sub_824900E8) {
  gbmp::buttons::Apply(base);
  __imp__sub_824900E8(ctx, base);
}

// Front end: controller layout picture.
REX_HOOK_RAW(sub_829E1600) {
  gbmp::buttons::Apply(base);
  __imp__sub_829E1600(ctx, base);
}
