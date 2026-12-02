// gbmp - diagnostic tracing of XAM/kernel calls (profile settings, saves, dialogs, files).
//
// Each traced export is overridden here (a strong `__imp__` symbol replaces the SDK forward),
// logs its arguments, calls the SDK body exported by rexkernel.dll (GetProcAddress), then logs
// what the title gets back. Asynchronous results (XOVERLAPPED, message box button, selected device)
// are logged when they change, checked on every traced call.
// Enabled by default; set env GBMP_TRACE=0 to keep the wrappers silent.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_keyboard.h"
#include "gbmp_settings.h"
#include "gbmp_transport.h"
#include "gbmp_stats.h"

#include <rex/frame_pacing.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

#include <cstdlib>
#include <cstring>
#include <format>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace gbmp::trace {

using rex::u32;
using rex::u64;
using rex::u8;

constexpr u32 kIoPending = 0x3E5;

bool Enabled() {
  static const bool enabled = [] {
    const char* v = std::getenv("GBMP_TRACE");
    return !(v && v[0] == '0');
  }();
  return enabled;
}

u32 Rd32(u8* base, u32 a) {
  u32 v;
  std::memcpy(&v, base + a, 4);
  return _byteswap_ulong(v);
}
u64 Rd64(u8* base, u32 a) {
  u64 v;
  std::memcpy(&v, base + a, 8);
  return _byteswap_uint64(v);
}
void Wr64(u8* base, u32 a, u64 v) {
  v = _byteswap_uint64(v);
  std::memcpy(base + a, &v, 8);
}
u32 Rd16(u8* base, u32 a) {
  return (u32(base[a]) << 8) | base[a + 1];
}
u32 Arg(PPCContext& ctx, u8* base, int n) {  // n = 0-based argument index (9th+ on the stack)
  switch (n) {
    case 0: return ctx.r3.u32;
    case 1: return ctx.r4.u32;
    case 2: return ctx.r5.u32;
    case 3: return ctx.r6.u32;
    case 4: return ctx.r7.u32;
    case 5: return ctx.r8.u32;
    case 6: return ctx.r9.u32;
    case 7: return ctx.r10.u32;
    default: return Rd32(base, ctx.r1.u32 + 0x50 + 8 * (n - 8) + 4);
  }
}

// Big endian UTF-16 guest string -> UTF-8 (ASCII subset is enough for logging).
std::string WStr(u8* base, u32 a, u32 max_chars = 256) {
  std::string s;
  if (!a) return "<null>";
  for (u32 i = 0; i < max_chars; ++i) {
    const u32 c = Rd16(base, a + 2 * i);
    if (!c) break;
    s += c < 0x80 ? static_cast<char>(c) : '?';
  }
  return s;
}
std::string AStr(u8* base, u32 a, u32 len) {
  std::string s;
  for (u32 i = 0; i < len && base[a + i]; ++i) s += static_cast<char>(base[a + i]);
  return s;
}
std::string Hex(u8* base, u32 a, u32 n) {
  static const char* d = "0123456789ABCDEF";
  std::string s;
  for (u32 i = 0; i < n; ++i) {
    s += d[base[a + i] >> 4];
    s += d[base[a + i] & 15];
  }
  return s;
}
// OBJECT_ATTRIBUTES { root_directory; name_ptr -> ANSI_STRING{u16 len; u16 max; u32 buf}; attrs }
std::string ObjPath(u8* base, u32 obj_attr) {
  if (!obj_attr) return "<null>";
  const u32 name = Rd32(base, obj_attr + 4);
  if (!name) return "<noname>";
  return AStr(base, Rd32(base, name + 4), Rd16(base, name));
}
// XCONTENT_DATA: device_id, content_type, display_name[128] (BE UTF-16), file_name[42]
std::string ContentData(u8* base, u32 a) {
  if (!a) return "<null>";
  return std::format("dev={:08X} type={:08X} name='{}' file='{}'", Rd32(base, a), Rd32(base, a + 4),
                     WStr(base, a + 8, 128), AStr(base, a + 8 + 256, 42));
}

// ---- pending asynchronous results ----
struct Pending {
  std::string what;
  u32 overlapped;  // XOVERLAPPED guest address (0 = none)
  u32 out_ptr;     // extra output (u32) to print on completion, 0 = none
  u32 last_result;
};
std::mutex g_mutex;
std::vector<Pending> g_pending;
std::vector<u32> g_content_handles;  // handles from XamContentCreateEnumerator (XCONTENT_DATA items)

void AddContentHandle(u32 h) {
  std::lock_guard lock(g_mutex);
  g_content_handles.push_back(h);
}
bool IsContentHandle(u32 h) {
  std::lock_guard lock(g_mutex);
  for (u32 x : g_content_handles)
    if (x == h) return true;
  return false;
}

void AddPending(u8* base, std::string what, u32 overlapped, u32 out_ptr) {
  if (!overlapped) return;
  std::lock_guard lock(g_mutex);
  g_pending.push_back({std::move(what), overlapped, out_ptr, Rd32(base, overlapped)});
}
void PollPending(u8* base) {
  std::lock_guard lock(g_mutex);
  for (auto it = g_pending.begin(); it != g_pending.end();) {
    const u32 r = Rd32(base, it->overlapped);
    if (r != kIoPending) {
      std::string extra = it->out_ptr ? std::format(" out[{:08X}]={:08X}", it->out_ptr,
                                                     Rd32(base, it->out_ptr))
                                      : "";
      REXLOG_INFO("gbmp-trace: DONE {} overlapped={:08X} result={:08X} length={:08X} ext={:08X}{}",
                  it->what, it->overlapped, r, Rd32(base, it->overlapped + 4),
                  Rd32(base, it->overlapped + 0x18), extra);
      it = g_pending.erase(it);
    } else {
      ++it;
    }
  }
}

// ---- call the SDK body exported by rexkernel.dll ----
PPCFunc* Original(const char* symbol) {
  HMODULE m = GetModuleHandleW(L"rexkernel.dll");
  auto f = m ? reinterpret_cast<PPCFunc*>(GetProcAddress(m, symbol)) : nullptr;
  if (!f) REXLOG_ERROR("gbmp-trace: {} not found in rexkernel.dll", symbol);
  return f;
}
#define GBMP_ORIGINAL(sym)                                   \
  static PPCFunc* const original_fn = Original(#sym);        \
  auto call_original = [&] {                                 \
    if (original_fn) original_fn(ctx, base);                 \
  }

// Profile setting value as text (XUSER_DATA layout, see X_USER_PROFILE_SETTING_DATA).
// The XUSER_DATA type byte can be 0 in title writes; fall back to the type in the setting ID
// (bits 28-31: 1 i32, 2 i64, 3 f64, 4 unicode, 5 f32, 6 binary, 7 datetime; bits 16-27: max size).
std::string SettingValue(u8* base, u32 data, u32 setting_id) {
  u32 type = base[data];
  std::string note;
  if (type == 0 && (setting_id >> 28) != 0) {
    type = setting_id >> 28;
    note = "(type byte 0, by id) ";
  }
  const u32 v = data + 8;
  return note + [&]() -> std::string {
  switch (type) {
    case 0: return "type0(context/unset)";
    case 1: return std::format("i32 {}", static_cast<int32_t>(Rd32(base, v)));
    case 2: return std::format("i64 {}", static_cast<int64_t>(Rd64(base, v)));
    case 3: { u64 b = Rd64(base, v); double d; std::memcpy(&d, &b, 8); return std::format("f64 {}", d); }
    case 4: { u32 sz = Rd32(base, v), p = Rd32(base, v + 4);
              return std::format("unicode size={} '{}'", sz, p ? WStr(base, p, sz / 2) : ""); }
    case 5: { u32 b = Rd32(base, v); float f; std::memcpy(&f, &b, 4); return std::format("f32 {}", f); }
    case 6: { u32 sz = Rd32(base, v), p = Rd32(base, v + 4);
              return std::format("binary size={} data={}{}", sz, p ? Hex(base, p, sz < 64 ? sz : 64) : "",
                                 sz > 64 ? "..." : ""); }
    case 7: return std::format("datetime {:016X}", Rd64(base, v));
    default: return std::format("type{} raw={}", type, Hex(base, data, 16));
  }
  }();
}

}  // namespace gbmp::trace

using namespace gbmp::trace;

// XamUserReadProfileSettings(title_id, user_index, xuid_count, xuids, setting_count, setting_ids,
//                            buffer_size_ptr, buffer, overlapped)
REX_HOOK_RAW(__imp__XamUserReadProfileSettings) {
  GBMP_ORIGINAL(__imp__XamUserReadProfileSettings);
  const u32 title = Arg(ctx, base, 0), user = Arg(ctx, base, 1), xuid_count = Arg(ctx, base, 2);
  const u32 xuids = Arg(ctx, base, 3);
  const u32 count = Arg(ctx, base, 4), ids = Arg(ctx, base, 5), size_ptr = Arg(ctx, base, 6);
  const u32 buffer = Arg(ctx, base, 7), overlapped = Arg(ctx, base, 8);
  // 5.0: the title knows user 0 by gbmp.xuid, the SDK profile by its fixed XUID. Map ours to the
  // SDK one for the call (else SDK treats the read as another player's profile), then map back.
  std::vector<u32> swapped;
  for (u32 i = 0; xuids && i < xuid_count && i < 64; ++i) {
    if (Rd64(base, xuids + 8 * i) == gbmp::UserXuid()) {
      Wr64(base, xuids + 8 * i, gbmp::kSdkProfileXuid);
      swapped.push_back(i);
    }
  }
  const bool trace = Enabled();
  if (trace) PollPending(base);
  std::string idl;
  for (u32 i = 0; trace && i < count && i < 64; ++i) idl += std::format("{:08X} ", Rd32(base, ids + 4 * i));
  const u32 size_in = size_ptr ? Rd32(base, size_ptr) : 0;
  call_original();
  const u32 ret = ctx.r3.u32;
  for (u32 i : swapped) Wr64(base, xuids + 8 * i, gbmp::UserXuid());
  if (!swapped.empty() && buffer && (ret == 0 || ret == kIoPending)) {
    const u32 n = Rd32(base, buffer), p = Rd32(base, buffer + 4);
    for (u32 i = 0; i < n && i < 1024; ++i)
      if (Rd64(base, p + 40 * i + 8) == gbmp::kSdkProfileXuid) Wr64(base, p + 40 * i + 8, gbmp::UserXuid());
  }
  if (!trace) return;
  if (xuid_count) {
    std::string xl;
    for (u32 i = 0; xuids && i < xuid_count && i < 8; ++i) xl += std::format("{:016X} ", Rd64(base, xuids + 8 * i));
    REXLOG_INFO("gbmp-trace:   by xuid [{}] mapped {} to SDK profile", xl, swapped.size());
  }
  REXLOG_INFO("gbmp-trace: XamUserReadProfileSettings(title={:08X}, user={}, xuids={}, n={}, ids=[{}], "
              "size_in={}, buf={:08X}, ovl={:08X}) -> {:08X}, size_out={}",
              title, user, xuid_count, count, idl, size_in, buffer, overlapped, ret,
              size_ptr ? Rd32(base, size_ptr) : 0);
  if (buffer && (ret == 0 || ret == kIoPending)) {
    const u32 n = Rd32(base, buffer), p = Rd32(base, buffer + 4);
    for (u32 i = 0; i < n && i < 64; ++i) {
      const u32 s = p + 40 * i;
      REXLOG_INFO("gbmp-trace:   setting {:08X} from={} -> {}", Rd32(base, s + 0x10),
                  Rd32(base, s), SettingValue(base, s + 0x18, Rd32(base, s + 0x10)));
    }
  }
  AddPending(base, "XamUserReadProfileSettings", overlapped, 0);
}

// XamUserWriteProfileSettings(title_id, user_index, count, settings, overlapped)
REX_HOOK_RAW(__imp__XamUserWriteProfileSettings) {
  GBMP_ORIGINAL(__imp__XamUserWriteProfileSettings);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 title = Arg(ctx, base, 0), user = Arg(ctx, base, 1), count = Arg(ctx, base, 2);
  const u32 settings = Arg(ctx, base, 3), overlapped = Arg(ctx, base, 4);
  for (u32 i = 0; i < count && i < 64; ++i) {
    const u32 s = settings + 40 * i;
    REXLOG_INFO("gbmp-trace:   write setting {:08X} from={} <- {}", Rd32(base, s + 0x10),
                Rd32(base, s), SettingValue(base, s + 0x18, Rd32(base, s + 0x10)));
  }
  call_original();
  REXLOG_INFO("gbmp-trace: XamUserWriteProfileSettings(title={:08X}, user={}, n={}, ovl={:08X}) -> {:08X}",
              title, user, count, overlapped, ctx.r3.u32);
  AddPending(base, "XamUserWriteProfileSettings", overlapped, 0);
}

// XamContentCreateEnumerator(user, device_id, content_type, flags, items, buffer_size_ptr, handle_out)
REX_HOOK_RAW(__imp__XamContentCreateEnumerator) {
  GBMP_ORIGINAL(__imp__XamContentCreateEnumerator);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 user = Arg(ctx, base, 0), dev = Arg(ctx, base, 1), type = Arg(ctx, base, 2);
  const u32 flags = Arg(ctx, base, 3), items = Arg(ctx, base, 4);
  const u32 size_ptr = Arg(ctx, base, 5), handle_ptr = Arg(ctx, base, 6);
  call_original();
  REXLOG_INFO("gbmp-trace: XamContentCreateEnumerator(user={}, dev={:08X}, type={:08X}, flags={:08X}, "
              "items={}) -> {:08X}, size={}, handle={:08X}",
              user, dev, type, flags, items, ctx.r3.u32, size_ptr ? Rd32(base, size_ptr) : 0,
              handle_ptr ? Rd32(base, handle_ptr) : 0);
  if (ctx.r3.u32 == 0 && handle_ptr) AddContentHandle(Rd32(base, handle_ptr));
}

// XamContentCreateDeviceEnumerator(content_type, flags, items, buffer_size_ptr, handle_out)
REX_HOOK_RAW(__imp__XamContentCreateDeviceEnumerator) {
  GBMP_ORIGINAL(__imp__XamContentCreateDeviceEnumerator);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 type = Arg(ctx, base, 0), flags = Arg(ctx, base, 1), items = Arg(ctx, base, 2);
  const u32 size_ptr = Arg(ctx, base, 3), handle_ptr = Arg(ctx, base, 4);
  call_original();
  REXLOG_INFO("gbmp-trace: XamContentCreateDeviceEnumerator(type={:08X}, flags={:08X}, items={}) -> {:08X}, "
              "size={}, handle={:08X}",
              type, flags, items, ctx.r3.u32, size_ptr ? Rd32(base, size_ptr) : 0,
              handle_ptr ? Rd32(base, handle_ptr) : 0);
}

// XamEnumerate(handle, flags, buffer, buffer_length, items_returned, overlapped)
REX_HOOK_RAW(__imp__XamEnumerate) {
  GBMP_ORIGINAL(__imp__XamEnumerate);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 handle = Arg(ctx, base, 0), buffer = Arg(ctx, base, 2), len = Arg(ctx, base, 3);
  const u32 items_ptr = Arg(ctx, base, 4), overlapped = Arg(ctx, base, 5);
  call_original();
  const u32 ret = ctx.r3.u32;
  u32 items = items_ptr ? Rd32(base, items_ptr) : 0;
  if (overlapped && Rd32(base, overlapped) != kIoPending) items = Rd32(base, overlapped + 4);
  REXLOG_INFO("gbmp-trace: XamEnumerate(handle={:08X}, buf={:08X}, len={}, ovl={:08X}) -> {:08X}, "
              "ovl.result={:08X}, items={}",
              handle, buffer, len, overlapped, ret, overlapped ? Rd32(base, overlapped) : 0, items);
  // XCONTENT_DATA is 0x134 bytes; decode only buffers of content enumerators.
  for (u32 i = 0; IsContentHandle(handle) && i < items && i < 16 && len >= 0x134 * (i + 1); ++i) {
    REXLOG_INFO("gbmp-trace:   item[{}] {}", i, ContentData(base, buffer + 0x134 * i));
  }
  AddPending(base, std::format("XamEnumerate(handle={:08X})", handle), overlapped, 0);
}

// XamContentCreateEx(user, root_name, content_data, flags, disposition_ptr, license_ptr,
//                    cache_size, content_size, overlapped)
REX_HOOK_RAW(__imp__XamContentCreateEx) {
  GBMP_ORIGINAL(__imp__XamContentCreateEx);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 user = Arg(ctx, base, 0), root = Arg(ctx, base, 1), data = Arg(ctx, base, 2);
  const u32 flags = Arg(ctx, base, 3), disp_ptr = Arg(ctx, base, 4), overlapped = Arg(ctx, base, 8);
  const std::string root_s = AStr(base, root, 64), data_s = ContentData(base, data);
  call_original();
  REXLOG_INFO("gbmp-trace: XamContentCreateEx(user={}, root='{}', {}, flags={:08X}, ovl={:08X}) -> {:08X}, "
              "disposition={:08X}",
              user, root_s, data_s, flags, overlapped, ctx.r3.u32, disp_ptr ? Rd32(base, disp_ptr) : 0);
  AddPending(base, std::format("XamContentCreateEx(root='{}')", root_s), overlapped, disp_ptr);
}

// XamContentClose(root_name, overlapped)
REX_HOOK_RAW(__imp__XamContentClose) {
  GBMP_ORIGINAL(__imp__XamContentClose);
  if (!Enabled()) return call_original();
  PollPending(base);
  const std::string root_s = AStr(base, Arg(ctx, base, 0), 64);
  const u32 overlapped = Arg(ctx, base, 1);
  call_original();
  REXLOG_INFO("gbmp-trace: XamContentClose(root='{}', ovl={:08X}) -> {:08X}", root_s, overlapped, ctx.r3.u32);
  AddPending(base, std::format("XamContentClose(root='{}')", root_s), overlapped, 0);
}

// XamContentGetDeviceState(device_id, overlapped)
REX_HOOK_RAW(__imp__XamContentGetDeviceState) {
  GBMP_ORIGINAL(__imp__XamContentGetDeviceState);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 dev = Arg(ctx, base, 0), overlapped = Arg(ctx, base, 1);
  call_original();
  REXLOG_INFO("gbmp-trace: XamContentGetDeviceState(dev={:08X}, ovl={:08X}) -> {:08X}", dev, overlapped,
              ctx.r3.u32);
  AddPending(base, std::format("XamContentGetDeviceState(dev={:08X})", dev), overlapped, 0);
}

// XamContentGetDeviceData(device_id, X_CONTENT_DEVICE_DATA*)
REX_HOOK_RAW(__imp__XamContentGetDeviceData) {
  GBMP_ORIGINAL(__imp__XamContentGetDeviceData);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 dev = Arg(ctx, base, 0), data = Arg(ctx, base, 1);
  call_original();
  REXLOG_INFO("gbmp-trace: XamContentGetDeviceData(dev={:08X}) -> {:08X}, data={}", dev, ctx.r3.u32,
              data && ctx.r3.u32 == 0 ? Hex(base, data, 0x50) : "");
}

// XamShowMessageBoxUI(user, title, text, button_count, buttons, active, flags, result_ptr, overlapped)
REX_HOOK_RAW(__imp__XamShowMessageBoxUI) {
  GBMP_ORIGINAL(__imp__XamShowMessageBoxUI);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 user = Arg(ctx, base, 0), count = Arg(ctx, base, 3), buttons = Arg(ctx, base, 4);
  std::string bl;
  for (u32 i = 0; i < count && i < 8; ++i) bl += std::format("[{}]'{}' ", i, WStr(base, Rd32(base, buttons + 4 * i)));
  const std::string title = WStr(base, Arg(ctx, base, 1)), text = WStr(base, Arg(ctx, base, 2), 512);
  const u32 active = Arg(ctx, base, 5), flags = Arg(ctx, base, 6);
  const u32 result_ptr = Arg(ctx, base, 7), overlapped = Arg(ctx, base, 8);
  call_original();
  REXLOG_INFO("gbmp-trace: XamShowMessageBoxUI(user={}, title='{}', text='{}', buttons={}active={}, "
              "flags={:08X}, result_ptr={:08X}, ovl={:08X}) -> {:08X}",
              user, title, text, bl, active, flags, result_ptr, overlapped, ctx.r3.u32);
  AddPending(base, std::format("XamShowMessageBoxUI('{}') button", title), overlapped, result_ptr);
}

// XamShowDeviceSelectorUI(user, content_type, flags, total_requested(u64), device_id_ptr, overlapped)
REX_HOOK_RAW(__imp__XamShowDeviceSelectorUI) {
  GBMP_ORIGINAL(__imp__XamShowDeviceSelectorUI);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 type = Arg(ctx, base, 1), flags = Arg(ctx, base, 2);
  const u32 dev_ptr = Arg(ctx, base, 4), overlapped = Arg(ctx, base, 5);
  call_original();
  REXLOG_INFO("gbmp-trace: XamShowDeviceSelectorUI(type={:08X}, flags={:08X}, dev_ptr={:08X}, ovl={:08X}) "
              "-> {:08X}",
              type, flags, dev_ptr, overlapped, ctx.r3.u32);
  AddPending(base, "XamShowDeviceSelectorUI device_id", overlapped, dev_ptr);
}

// NtCreateFile(handle_out, access, obj_attr, io_status, alloc_size, attributes, share, disposition, options)
REX_HOOK_RAW(__imp__NtCreateFile) {
  GBMP_ORIGINAL(__imp__NtCreateFile);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 handle_ptr = Arg(ctx, base, 0), access = Arg(ctx, base, 1);
  const std::string path = ObjPath(base, Arg(ctx, base, 2));
  const u32 disp = Arg(ctx, base, 7), options = Arg(ctx, base, 8);
  call_original();
  REXLOG_INFO("gbmp-trace: NtCreateFile('{}', access={:08X}, disp={}, opts={:08X}) -> {:08X} handle={:08X}",
              path, access, disp, options, ctx.r3.u32, handle_ptr ? Rd32(base, handle_ptr) : 0);
}

// NtOpenFile(handle_out, access, obj_attr, io_status, share, options)
REX_HOOK_RAW(__imp__NtOpenFile) {
  GBMP_ORIGINAL(__imp__NtOpenFile);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 handle_ptr = Arg(ctx, base, 0), access = Arg(ctx, base, 1);
  const std::string path = ObjPath(base, Arg(ctx, base, 2));
  call_original();
  REXLOG_INFO("gbmp-trace: NtOpenFile('{}', access={:08X}) -> {:08X} handle={:08X}", path, access,
              ctx.r3.u32, handle_ptr ? Rd32(base, handle_ptr) : 0);
}

// NtQueryFullAttributesFile(obj_attr, info)
REX_HOOK_RAW(__imp__NtQueryFullAttributesFile) {
  GBMP_ORIGINAL(__imp__NtQueryFullAttributesFile);
  if (!Enabled()) return call_original();
  PollPending(base);
  const std::string path = ObjPath(base, Arg(ctx, base, 0));
  call_original();
  REXLOG_INFO("gbmp-trace: NtQueryFullAttributesFile('{}') -> {:08X}", path, ctx.r3.u32);
}

// ---- XMsg (XAM app messages: XGI 0x000Bxxxx = XSession/XUser stats, XLIVEBASE 0x0005xxxx) ----

namespace gbmp::trace {

std::string MsgName(u32 msg) {
  switch (msg) {
    case 0x00058009: return "XContentGetMarketplaceCounts";  // per xenia-netplay xlivebase_app.cc
    default: return "";
  }
}

// Buffer dump capped at 128 bytes; only for buffers the caller declares with a length.
std::string Dump(u8* base, u32 buffer, u32 length) {
  if (!buffer || !length) return "";
  const u32 n = length < 128 ? length : 128;
  return Hex(base, buffer, n) + (length > n ? "..." : "");
}

void LogMarketplaceCounts(u8* base, u32 buffer, u32 length, const char* when) {
  // X_CONTENT_GET_MARKETPLACE_COUNTS { user_index; title_id; content_categories; results_ptr }
  if (!buffer || length < 0x10) return;
  const u32 results = Rd32(base, buffer + 12);
  REXLOG_INFO("gbmp-trace:   {} XContentGetMarketplaceCounts: user_index={} title_id={:08X} "
              "categories={:08X} results_ptr={:08X} results[0..16]={}",
              when, Rd32(base, buffer), Rd32(base, buffer + 4), Rd32(base, buffer + 8), results,
              results ? Hex(base, results, 16) : "");
}

}  // namespace gbmp::trace

// XMsgStartIORequest / XMsgStartIORequestEx: see TraceXMsg in the network section below.

// XMsgInProcessCall(app, message, arg1, arg2): args are opaque, logged as values only.
REX_HOOK_RAW(__imp__XMsgInProcessCall) {
  GBMP_ORIGINAL(__imp__XMsgInProcessCall);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 app = Arg(ctx, base, 0), msg = Arg(ctx, base, 1), a1 = Arg(ctx, base, 2), a2 = Arg(ctx, base, 3);
  call_original();
  REXLOG_INFO("gbmp-trace: XMsgInProcessCall(app={:08X}, msg={:08X} {}, arg1={:08X}, arg2={:08X}) -> {:08X}",
              app, msg, MsgName(msg), a1, a2, ctx.r3.u32);
}

// XMsgSystemProcessCall(app, message, buffer, buffer_length)
REX_HOOK_RAW(__imp__XMsgSystemProcessCall) {
  GBMP_ORIGINAL(__imp__XMsgSystemProcessCall);
  if (!Enabled()) return call_original();
  PollPending(base);
  const u32 app = Arg(ctx, base, 0), msg = Arg(ctx, base, 1), buf = Arg(ctx, base, 2), len = Arg(ctx, base, 3);
  const std::string before = Dump(base, buf, len);
  call_original();
  REXLOG_INFO("gbmp-trace: XMsgSystemProcessCall(app={:08X}, msg={:08X} {}, buf={:08X}, len={}) -> {:08X} "
              "in=[{}] out=[{}]",
              app, msg, MsgName(msg), buf, len, ctx.r3.u32, before, Dump(base, buf, len));
}

// 5.1 network reconnaissance (XMsg, XNet*, sockets).
#include "gbmp_nettrace.inc"

// Gamepad input only for the focused window (two instances on one PC).
#include "gbmp_focus_input.inc"

// Title memory trace (GBMP_MEMTRACE=1): who commits memory, per guest call chain.
#include "gbmp_memtrace.inc"

// Achievement diagnostics: the title's end-of-job / end-of-campaign check (sub_823C0A30, awards
// 131 / 132 / 134 / 137 / 139 / 140; reports/achievements_test.md). 132 needs mode 2 (campaign end)
// and the fail flag at +316 still 0; the flag is set unless the campaign result (+28508) is 1, or 2
// with setting (+28492) 4, or setting 1.
// Flags the checks read (which match types can award what):
//  stats(0x8398D6CC): 0 -> the player's statistics are not looked up (every check but 131 sees 0);
//  money([*0x82AC13EC]+59): 0 -> the 131 money check is skipped;
//  kill([*0x82AC5FF0]+200): non-zero -> the ghost defeated / trapped handler (135, Most Wanted) skips.
REX_HOOK_RAW(sub_823C0A30) {
  const u32 game = ctx.r3.u32;
  const u32 money_obj = Rd32(base, 0x82AC13EC), kill_obj = Rd32(base, 0x82AC5FF0);
  REXLOG_INFO("gbmp-ach: end check r4={:08X} mode(+28504)={} result(+28508)={} setting(+28492)={} "
              "fail(+316)={} flags: stats={} money={} kill={}",
              ctx.r4.u32, Rd32(base, game + 28504), Rd32(base, game + 28508),
              Rd32(base, game + 28492), base[game + 316], base[0x8398D6CC],
              money_obj ? int(base[money_obj + 59]) : -1, kill_obj ? int(base[kill_obj + 200]) : -1);
  __imp__sub_823C0A30(ctx, base);
}
