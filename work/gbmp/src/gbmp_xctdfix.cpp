// gbmp_xctdfix.cpp - Protection host migration: clients could not reload the map (2026-12-14).
//
// After the host leaves a Protection match the clients reload the map they are on. The reload failed
// ("Line too long" in world\mp_b1_streets_protection.lvl -> "Disconnected / Unable to load map"), and the
// UI then drew a texture that was already freed: fatal assert -> XamShowDirtyDiscErrorUI -> black screen.
//
// Cause: the .PODLZX archives are XCTD files that the title decompresses in its own code. That code keeps
// one record per opened archive (id, u16 size in words, block table) in a shared table of 0x40000 bytes
// (table: +4 start, +8 end, +12 capacity, +16 lock, +44 "no readers" event). A closed file's record only
// gets id 0 (sub_829B1228). When the table is full, sub_829B1500 drops the OLDEST records, live or dead.
// During the migration the title opens MP_XB2PKGART ~96 times (0x1234 bytes each), the table fills with
// dead records, the live MP_COMMON record goes, and the read that rebuilds it returns text from another
// place of the archive. Fix: before each add, drop the dead records under the table's writer lock.
//
// Second part: on the reload of the same map sub_823B5ED0 sees the same name in the loader ([loader+4]),
// skips the unload and keeps the old level's state. If that load fails anyway, the freed texture assert
// follows. The name is cleared, so the reload is a full unload + load (the path of any other map); a
// failed load then ends in the menu instead of a black screen.
#include "generated/default/gbmp_funcs.h"

#include <cstring>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

namespace {

using rex::u32;
using rex::u8;

u32 Be32(u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}

void SetBe32(u8* base, u32 a, u32 v) {
  v = _byteswap_ulong(v);
  std::memcpy(base + a, &v, 4);
}

bool Ptr(u32 a) { return a >= 0x10000 && a < 0xFFFF0000u; }

// Removes the records with id 0 from the table at t; returns the bytes freed.
u32 DropDeadRecords(PPCContext& ctx, u8* base, u32 t) {
  const u32 start = Be32(base, t + 4);
  const u32 end = Be32(base, t + 8);
  if (!Ptr(start) || end < start || end - start > Be32(base, t + 12)) return 0;
  ctx.r3.u32 = t;
  sub_829B11D8(ctx, base);  // writer lock: enter +16, wait until no reader holds a record
  const u32 now_end = Be32(base, t + 8);
  u32 out = start, in = start;
  while (in < now_end) {
    const u32 size = static_cast<u32>((base[in + 4] << 8) | base[in + 5]) * 4;
    if (size < 8 || in + size > now_end) {  // not the layout we know: leave the table as it is
      out = now_end;
      break;
    }
    if (Be32(base, in) != 0) {
      if (out != in) std::memmove(base + out, base + in, size);
      out += size;
    }
    in += size;
  }
  if (out != now_end) SetBe32(base, t + 8, out);
  ctx.r3.u32 = t + 16;
  __imp__RtlLeaveCriticalSection(ctx, base);
  return now_end - out;
}

}  // namespace

// Add a record: sub_829B1500(table r3, id r4, header r5).
REX_HOOK_RAW(sub_829B1500) {
  const u32 t = ctx.r3.u32, id = ctx.r4.u32, header = ctx.r5.u32;
  if (Ptr(t) && Be32(base, t + 12) != 0) {
    const u32 freed = DropDeadRecords(ctx, base, t);
    if (freed) REXLOG_DEBUG("gbmp-xctd: {:X} bytes of closed archives' records dropped", freed);
  }
  ctx.r3.u32 = t;
  ctx.r4.u32 = id;
  ctx.r5.u32 = header;
  __imp__sub_829B1500(ctx, base);
}

// Level load sub_823B5ED0(loader r3, ...).
REX_HOOK_RAW(sub_823B5ED0) {
  const u32 loader = ctx.r3.u32;
  if (Ptr(loader) && base[loader + 4] != 0) {
    REXLOG_INFO("gbmp-load: reload of the loaded level: full unload first");
    base[loader + 4] = 0;
  }
  __imp__sub_823B5ED0(ctx, base);
}
