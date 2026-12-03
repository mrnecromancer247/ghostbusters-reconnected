// gbmp - button prompt style (gbmp.buttons): Xbox 360 or PlayStation 3.
//
// The 360 disc's archives also carry the PS3 button art (MP_XB2PKGART: art\ui\playstation_buttons,
// art\ui\controller_layout_ps3, art\ui_tw\MP_PS3_button_set[_dark]); the 360 build only never names it.
// With gbmp.buttons=playstation, before the code that reads them runs:
//  - text/menu buttons: the platform path table at 0x82ACA350 (ps2_controller, xbox_controller,
//    xbox360_buttons, playstation_buttons); only the xbox360_buttons entry (0x82ACA358) is read
//    (sub_827659F8) -> it gets the playstation_buttons string; the button cell table after it
//    (0x82ACA360) gets the PS3 build's cells (the atlases have different layouts);
//  - controller layout picture: 0x82ABBC0C (controller_layout_xb2) -> controller_layout_ps3 (0x82ABBC10);
//  - MP HUD button sets: the strings themselves (same length), loaded by immediate address in
//    sub_824900E8, plus the ui_tw\ copies in data; the HUD sprite list that sub_824900E8 fills and
//    the HUD sprite records in data get the PS3 build's cells.
// The PS3 values come from the PS3 build (BLUS30307 disc ELF, reports/buttons.md).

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
bool g_ps3 = false;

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

void WriteF32(u8* base, u32 addr, float f) {
  u32 v;
  std::memcpy(&v, &f, 4);
  v = _byteswap_ulong(v);
  Write(base, addr, &v, 4);
}

u32 ReadU32(const u8* base, u32 addr) {
  u32 v;
  std::memcpy(&v, base + addr, 4);
  return _byteswap_ulong(v);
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

// Front-end button table (0x82ACA360, 40-byte entries {name, id, w, h, u0, u1, v0, v1, flags, ?}):
// the PS3 build's sizes and cells for playstation_buttons (the same table there, matched by name).
// The 360 draws the whole d-pad with an arrow over it (flags); the PS3 draws one d-pad piece, so the
// flags are cleared. ButtonBack takes the PS3's ButtonSelect.
struct MenuCell {
  const char* name;
  float w, h, u0, u1, v0, v1;
};
constexpr MenuCell kMenuPs3[] = {
    {"ButtonFaceLeft", 64.0f, 64.0f, 0.0f, 0.25f, 0.0f, 0.125f},
    {"ButtonFaceBottom", 64.0f, 64.0f, 0.25f, 0.5f, 0.0f, 0.125f},
    {"ButtonFaceRight", 64.0f, 64.0f, 0.5f, 0.75f, 0.0f, 0.125f},
    {"ButtonFaceTop", 64.0f, 64.0f, 0.75f, 1.0f, 0.0f, 0.125f},
    {"ButtonShoulderL", 128.0f, 64.0f, 0.0f, 0.5f, 0.125f, 0.25f},
    {"ButtonShoulderR", 128.0f, 64.0f, 0.5f, 1.0f, 0.125f, 0.25f},
    {"ButtonTriggerL", 128.0f, 64.0f, 0.0f, 0.5f, 0.25f, 0.375f},
    {"ButtonTriggerR", 128.0f, 64.0f, 0.5f, 1.0f, 0.25f, 0.375f},
    {"ButtonBack", 84.0f, 43.0f, 0.0f, 0.330000013f, 0.379999995f, 0.4648f},
    {"ButtonStart", 84.0f, 43.0f, 0.36500001f, 0.699999988f, 0.379999995f, 0.4648f},
    {"ButtonDPadUp", 64.0f, 64.0f, 0.75f, 1.0f, 0.379999995f, 0.504999995f},
    {"ButtonDPadDown", 64.0f, 64.0f, 0.75f, 1.0f, 0.504999995f, 0.379999995f},
    {"ButtonDPadLeft", 64.0f, 64.0f, 0.75f, 1.0f, 0.504999995f, 0.628000021f},
    {"ButtonDPadRight", 64.0f, 64.0f, 1.0f, 0.75f, 0.504999995f, 0.628000021f},
    {"ButtonThumbLeft", 70.0f, 70.0f, 0.0f, 0.275000006f, 0.628000021f, 0.763000011f},
    {"ButtonThumbRight", 70.0f, 70.0f, 0.305999994f, 0.579999983f, 0.628000021f, 0.763000011f},
    {"AxisXLeft", 70.0f, 70.0f, 0.0f, 0.275000006f, 0.628000021f, 0.763000011f},
    {"AxisYLeft", 70.0f, 70.0f, 0.0f, 0.275000006f, 0.628000021f, 0.763000011f},
    {"AxisXRight", 70.0f, 70.0f, 0.305999994f, 0.579999983f, 0.628000021f, 0.763000011f},
    {"AxisYRight", 70.0f, 70.0f, 0.305999994f, 0.579999983f, 0.628000021f, 0.763000011f},
    {"ArrowUp", 32.0f, 32.0f, 0.128999993f, 0.238999993f, 0.509000003f, 0.558000028f},
    {"ArrowDown", 32.0f, 32.0f, 0.128999993f, 0.238999993f, 0.558000028f, 0.509000003f},
    {"ArrowLeft", 32.0f, 32.0f, 0.105999999f, 0.0f, 0.509000003f, 0.56400001f},
    {"ArrowRight", 32.0f, 32.0f, 0.0f, 0.105999999f, 0.509000003f, 0.56400001f},
};
constexpr u32 kMenuTable = 0x82ACA360, kMenuEntry = 40, kMenuCount = 24;

void PatchMenuTable(u8* base) {
  u32 patched = 0;
  for (u32 i = 0; i < kMenuCount; ++i) {
    const u32 e = kMenuTable + kMenuEntry * i;
    const char* name = reinterpret_cast<const char*>(base + ReadU32(base, e));
    for (const MenuCell& c : kMenuPs3) {
      if (std::strcmp(name, c.name) != 0) continue;
      WriteF32(base, e + 8, c.w);
      WriteF32(base, e + 12, c.h);
      WriteF32(base, e + 16, c.u0);
      WriteF32(base, e + 20, c.u1);
      WriteF32(base, e + 24, c.v0);
      WriteF32(base, e + 28, c.v1);
      const u32 zero = 0;
      Write(base, e + 32, &zero, 4);
      ++patched;
      break;
    }
  }
  if (patched != kMenuCount)
    REXLOG_WARN("gbmp: buttons: front-end table: {}/{} entries patched", patched, kMenuCount);
}

// An empty cell of MP_PS3_button_set[_dark] (u0, u1, v0, v1): where the 360 draws a d-pad arrow over
// the whole d-pad, the PS3 build draws one d-pad piece, so one of the two draws nothing.
constexpr float kEmpty[4] = {0.05f, 0.1f, 0.9f, 0.95f};

// MP HUD sprites defined in data (32-byte records {texture, 0, u0, u1, v0, v1, w, h}) that use
// ui_tw\MP_360_button_set: the PS3 build's values where it has them (disc ELF 0xEBC224..).
struct Record {
  u32 addr;
  float u0, u1, v0, v1, w, h;
};
constexpr Record kRecords[] = {
    // Group by the subtitle bar: A (same cell), Back, up, down, d-pad.
    {0x82AC0268, 0.015625f, 0.32421875f, 0.537109375f, 0.607421875f, 44.0f, 21.0f},  // Back -> Select
    {0x82AC0288, 0.79296875f, 0.9609375f, 0.384765625f, 0.48828125f, 26.0f, 32.0f},  // up arrow -> piece
    {0x82AC02A8, 0.79296875f, 0.9609375f, 0.48828125f, 0.384765625f, 26.0f, 32.0f},  // down arrow -> piece
    {0x82AC02C8, kEmpty[0], kEmpty[1], kEmpty[2], kEmpty[3], 32.0f, 32.0f},          // whole d-pad
    // Second group: Y, left, right, d-pad (no PS3 record: the HUD list's pieces). The 360's Y cell is
    // inset (0.7578..0.9922, 0..0.1172) and cut the edges of the PS3 triangle: the whole cell.
    {0x82AC0BD0, 0.75f, 1.0f, 0.0f, 0.125f, 32.0f, 32.0f},                     // Y -> triangle
    // (the cell as drawn is the left piece, its point facing the d-pad's centre; the right one is it
    // mirrored. Were the other way round: Prev/Next Player on the scoreboard swapped, 2026-12-04)
    {0x82AC0BF0, 0.7734375f, 0.984375f, 0.5234375f, 0.609375f, 32.0f, 26.0f},  // left arrow -> piece
    {0x82AC0C10, 0.984375f, 0.7734375f, 0.5234375f, 0.609375f, 32.0f, 26.0f},  // right arrow -> piece
    {0x82AC0C30, kEmpty[0], kEmpty[1], kEmpty[2], kEmpty[3], 32.0f, 32.0f},    // whole d-pad
};

void PatchRecords(u8* base) {
  for (const Record& r : kRecords) {
    const u32 tex = ReadU32(base, r.addr);
    if (tex != 0x82ABFEF8 && tex != 0x82AC07B8) {
      REXLOG_WARN("gbmp: buttons: HUD record {:08X} has texture {:08X}, not patched", r.addr, tex);
      continue;
    }
    WriteF32(base, r.addr + 8, r.u0);
    WriteF32(base, r.addr + 12, r.u1);
    WriteF32(base, r.addr + 16, r.v0);
    WriteF32(base, r.addr + 20, r.v1);
    WriteF32(base, r.addr + 24, r.w);
    WriteF32(base, r.addr + 28, r.h);
  }
}

void Apply(u8* base) {
  if (g_applied.exchange(true)) return;
  g_ps3 = Settings().buttons.Get() == "playstation";
  if (!g_ps3) return;
  CopyPointer(base, 0x82ACA358, 0x82ACA35C);  // xbox360_buttons -> playstation_buttons
  CopyPointer(base, 0x82ABBC0C, 0x82ABBC10);  // controller_layout_xb2 -> controller_layout_ps3
  PatchString(base, 0x820ACED8, "MP_360_button_set.tga", "MP_PS3_button_set.tga");
  PatchString(base, 0x820ACEB4, "MP_360_button_set_dark.tga", "MP_PS3_button_set_dark.tga");
  PatchString(base, 0x82ABFF00, "ui_tw\\MP_360_button_set.tga", "ui_tw\\MP_PS3_button_set.tga");
  PatchString(base, 0x82AC07C0, "ui_tw\\MP_360_button_set.tga", "ui_tw\\MP_PS3_button_set.tga");
  PatchMenuTable(base);
  PatchRecords(base);
  REXLOG_INFO("gbmp: buttons: PlayStation prompts");
}

// The MP HUD sprite list (sub_824900E8 fills it: 20-byte entries {texture name, u0, v0, u1, v1}).
// 0..11 the light button set, 12..23 the dark one (8..11 / 20..23 the d-pad), 32..39 the arrows
// drawn over the d-pad. The PS3 build has the d-pad pieces at 8..11 and no arrows.
void PatchHudList(u8* base, u32 list) {
  if (!g_ps3) return;
  const u32 n = ReadU32(base, list + 12), arr = ReadU32(base, list + 16);
  if (n != 59) {
    REXLOG_WARN("gbmp: buttons: HUD sprite list has {} entries (expected 59), not patched", n);
    return;
  }
  // u0, v0, u1, v1: up, left, down, right (PS3 entries 8..11; its dark left piece points at the
  // wrong cell, the light one is used for both sets). Left is the cell as drawn, right mirrored (the
  // PS3 values had them the other way round, 2026-12-04).
  static constexpr float kPad[4][4] = {
      {0.79296875f, 0.384765625f, 0.96484375f, 0.490234375f},
      {0.7734375f, 0.5234375f, 0.984375f, 0.609375f},
      {0.79296875f, 0.490234375f, 0.96484375f, 0.384765625f},
      {0.984375f, 0.5234375f, 0.7734375f, 0.609375f},
  };
  auto set = [&](u32 i, float u0, float v0, float u1, float v1) {
    const u32 e = arr + 20 * i;
    WriteF32(base, e + 4, u0);
    WriteF32(base, e + 8, v0);
    WriteF32(base, e + 12, u1);
    WriteF32(base, e + 16, v1);
  };
  for (u32 k = 0; k < 4; ++k) {
    set(8 + k, kPad[k][0], kPad[k][1], kPad[k][2], kPad[k][3]);
    set(20 + k, kPad[k][0], kPad[k][1], kPad[k][2], kPad[k][3]);
  }
  for (u32 i = 32; i < 40; ++i) set(i, kEmpty[0], kEmpty[2], kEmpty[1], kEmpty[3]);
}

}  // namespace
}  // namespace gbmp::buttons

// Copies the platform button texture path (static initialiser; runs at startup).
REX_HOOK_RAW(sub_827659F8) {
  gbmp::buttons::Apply(base);
  __imp__sub_827659F8(ctx, base);
}

// MP HUD sprite list: loads MP_360_button_set[_dark].tga.
REX_HOOK_RAW(sub_824900E8) {
  gbmp::buttons::Apply(base);
  const rex::u32 list = ctx.r3.u32;
  __imp__sub_824900E8(ctx, base);
  gbmp::buttons::PatchHudList(base, list);
}

// Front end: controller layout picture.
REX_HOOK_RAW(sub_829E1600) {
  gbmp::buttons::Apply(base);
  __imp__sub_829E1600(ctx, base);
}
