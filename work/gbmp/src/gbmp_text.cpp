// gbmp - "Xbox" out of the title's texts (gbmp.xbox_text=false): "Xbox LIVE", "Xbox 360", "Xbox".
//
// The UI texts are CSV files (world\<lang>\ui*.txt, msglist_360.txt, ..., in LANGUAGE.PODLZX, plus
// the loading texts registered as memory files) read by the text table loader sub_82779A20: each
// line goes into a 2056-byte stack buffer, the text after the comma (or a continuation line) gets
// sub_82653A28 and is then stored. The hook rewrites the text in that buffer after sub_82653A28 when
// called from the loader (return address), so every language file and every reload goes through it.
// A few texts are in the executable's .rdata: rewritten in place at startup (only when not longer).

#include "generated/default/gbmp_funcs.h"
#include "gbmp_settings.h"

#include <atomic>
#include <cstring>
#include <string>
#include <string_view>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

namespace gbmp::text {
namespace {

using rex::u32;
using rex::u8;

struct Rule {
  std::string_view from, to;
};

// Longest / most specific first; applied in order, each to every occurrence.
constexpr Rule kRules[] = {
    {"Continue to Xbox LIVE", "Continue Online"},
    {"Loading Xbox LIVE", "Loading Multiplayer"},
    {"Select Xbox LIVE Profile", "Select Profile"},
    {"Signed Out of Xbox LIVE", "Signed Out"},
    {"an Xbox LIVE enabled account", "a profile"},
    {"must signin to Xbox LIVE", "must sign in"},
    {"must sign in to Xbox LIVE", "must sign in"},
    {"must be signed in to Xbox LIVE", "must be signed in"},
    {"Failed to Connect to Xbox LIVE", "Failed to Connect"},
    {"The connection with Xbox LIVE has", "The network connection has"},
    {"check your connection to Xbox LIVE", "check your network connection"},
    {"in Xbox LIVE Game Sessions", "in Online Game Sessions"},
    {"Xbox LIVE Statistics", "Online Statistics"},
    {" on Xbox LIVE", " online"},
    {" in Xbox LIVE", " online"},
    {"Xbox LIVE-", "Online-"},
    {"Xbox LIVE", "online"},
    {"the Xbox 360 Controller", "the controller"},
    {"Xbox 360 Controller", "Controller"},
    {"the Xbox Dashboard", "the system menu"},
    {"Xbox Dashboard", "system menu"},
    {"Xbox 360 ", ""},
    {"Xbox 360", "console"},
    {"Xbox ", ""},
};

// Always (not only with gbmp.xbox_text=false): the MP front end's B button leaves the game here
// (gbmp_menu_exit.cpp), there is no single player to go back to.
constexpr Rule kAlwaysRules[] = {
    {"Back to Single Player", "Exit to Desktop"},
};

bool RewriteAlways(std::string& s) {
  bool changed = false;
  for (const Rule& r : kAlwaysRules) {
    for (size_t at = s.find(r.from); at != std::string::npos; at = s.find(r.from, at + r.to.size())) {
      s.replace(at, r.from.size(), r.to);
      changed = true;
    }
  }
  return changed;
}

// Returns true when anything changed.
bool Rewrite(std::string& s) {
  if (s.find("Xbox") == std::string::npos) return false;
  for (const Rule& r : kRules) {
    for (size_t at = s.find(r.from); at != std::string::npos; at = s.find(r.from, at + r.to.size()))
      s.replace(at, r.from.size(), r.to);
  }
  // A sentence that now starts with "online" (the generic rule) starts with a capital.
  for (size_t at = s.find("online"); at != std::string::npos; at = s.find("online", at + 6)) {
    size_t k = at;
    while (k > 0 && s[k - 1] == ' ') --k;
    if (k == 0 || s[k - 1] == '.' || s[k - 1] == '-' || s[k - 1] == '\n') s[at] = 'O';
  }
  return true;
}

bool g_enabled = false;
std::atomic<bool> g_init{false};

void Init(u8* base);

// The C string at addr, rewritten when it fits in cap bytes (with the terminator): the Xbox names
// (xbox) and the texts always replaced (always).
bool RewriteGuest(u8* base, u32 addr, u32 cap, bool protect, bool xbox = true, bool always = false) {
  const char* p = reinterpret_cast<const char*>(base + addr);
  const size_t len = strnlen(p, cap);
  if (len == cap) return false;
  std::string s(p, len);
  bool changed = always && RewriteAlways(s);
  if (xbox && Rewrite(s)) changed = true;
  if (!changed || s.size() + 1 > cap) return false;
  DWORD old = 0;
  if (protect && !VirtualProtect(base + addr, s.size() + 1, PAGE_READWRITE, &old)) return false;
  std::memcpy(base + addr, s.c_str(), s.size() + 1);
  if (protect) VirtualProtect(base + addr, s.size() + 1, old, &old);
  return true;
}

// Texts in the executable (.rdata, read-only on the host): only shortened in place.
void Init(u8* base) {
  if (g_init.exchange(true)) return;
  g_enabled = !Settings().xbox_text.Get();
  if (!g_enabled) return;
  static constexpr u32 kRdata[] = {
      0x820986C4,  // You must be signed in to Xbox LIVE to access this feature.
      0x82098700,  // Select Xbox LIVE Profile
      0x82105708,  // Not enough free blocks on memory unit. ... use the Xbox Dashboard ...
      0x821057B4,  // The Xbox memory unit was removed or changed during use.
  };
  u32 done = 0;
  for (u32 a : kRdata) {
    const char* p = reinterpret_cast<const char*>(base + a);
    const u32 cap = static_cast<u32>(std::strlen(p)) + 1;
    if (RewriteGuest(base, a, cap, true)) ++done;
  }
  REXLOG_INFO("gbmp: text: Xbox names replaced ({} executable texts)", done);
}

std::atomic<u32> g_lines{0};

}  // namespace

void OnLoaderText(u8* base, u32 text, u32 loader_sp, u32 lr) {
  Init(base);
  // The loader's line buffer: sp + 912, 2056 bytes; the text is the value after the comma or a
  // continuation line at the buffer's start.
  const u32 line = loader_sp + 912, end = line + 2056;
  if (text < line || text >= end) return;
  if (RewriteGuest(base, text, end - text, false, g_enabled, true)) {
    const u32 n = ++g_lines;
    if (n <= 3 || (n % 50) == 0) REXLOG_DEBUG("gbmp: text: {} lines rewritten (lr {:08X})", n, lr);
  }
}

void OnStartup(u8* base) {
  Init(base);
}

}  // namespace gbmp::text

// Text post-processing of the text table loader (sub_82779A20): called there for the value of a
// line (return 0x82779C5C) and for a continuation line (0x82779D40).
REX_HOOK_RAW(sub_82653A28) {
  const rex::u32 text = ctx.r3.u32, sp = ctx.r1.u32, lr = static_cast<rex::u32>(ctx.lr);
  __imp__sub_82653A28(ctx, base);
  if (lr == 0x82779C5C || lr == 0x82779D40) gbmp::text::OnLoaderText(base, text, sp, lr);
}
