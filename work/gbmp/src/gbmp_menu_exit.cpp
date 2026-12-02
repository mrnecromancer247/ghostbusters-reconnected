// gbmp - leaving the game from the multiplayer front end.
//
// The MP front end's B / circle is "Back to Single Player" on the 360 (gbmp_text.cpp names it "Exit to
// Desktop"); there is no single player in the MP image. Here it asks first, with the title's own
// disclaimer page (page 0x2328, the "Played the Single Player Game Yet?" question of a fresh profile:
// a header, a text and two buttons) given other texts:
//   Exit to Desktop / Are you sure want to quit? / [No] [Yes]
// - B on the MP page (its action handler sub_824AC058, action 1 = back, which returned 2 = leave the
//   page): the page is not left; the disclaimer is shown over it instead (sub_8249A9C8(owner, 0x2328,
//   0), as the front end flow sub_8249AB20 shows it; owner = the front end flow object 0x838DEE18).
// - Its texts come from the text lookup sub_82453748(key) when the page is made (UTF-8): its four keys
//   give the question's texts while it is the quit question.
// - Its first button ("Single Player" -> No) would go back along the front end flow (its handler
//   sub_824A36B8 returns 2) to CMainMenu: the second button's way is taken instead (back to the MP
//   page). Its second ("Continue Online" -> Yes) marks the disclaimer seen and saves the profile
//   (sub_8249A5C8): there, the game window is closed instead (the title's normal shutdown).
// The real disclaimer of a fresh profile at boot: its first button goes back to CMainMenu, the single
// player main menu left in the MP image (Multiplayer and Options only; passed through unseen at
// boot): when that menu is shown (its per-frame sub_823D8FF0), the game closes. That button is named
// "Exit to Desktop" too.

#include "generated/default/gbmp_funcs.h"
#include "gbmp_names.h"
#include "nr/nr.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <string_view>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include <windows.h>

namespace gbmp::menu_exit {
namespace {

using rex::u32;
using rex::u8;

constexpr u32 kFrontEndFlow = 0x838DEE18;  // the page owner the front end flow shows pages with
constexpr u32 kDisclaimerPage = 0x2328;
constexpr u32 kActionBack = 1;

std::atomic<bool> g_closing{false};
std::atomic<bool> g_asking{false};  // the disclaimer page is the quit question

struct Text {
  std::string_view key, text;
};
constexpr Text kTexts[] = {
    {"CDisclaimerPage_Header", "Exit to Desktop"},
    {"CDisclaimerPage_Text", "Are you sure want to quit?"},
    {"CDisclaimerPage_SinglePlayer", "No"},
    {"CDisclaimerPage_Continue", "Yes"},
};
constexpr Text kExitButton = {"CDisclaimerPage_SinglePlayer", "Exit to Desktop"};  // (the boot disclaimer)
u32 g_texts[std::size(kTexts)] = {};  // the texts in guest memory (UTF-8)
u32 g_exitText = 0;

u32 GuestText(u8* base, std::string_view t) {
  const u32 at = gbmp::nr::AllocGuestSystem(static_cast<u32>(t.size()) + 1);
  if (!at) return 0;
  std::memcpy(base + at, t.data(), t.size());
  base[at + t.size()] = 0;
  return at;
}

bool PrepareTexts(u8* base) {
  static std::mutex mutex;
  std::lock_guard lock(mutex);
  if (g_exitText) return true;
  for (size_t i = 0; i < std::size(kTexts); ++i) {
    g_texts[i] = GuestText(base, kTexts[i].text);
    if (!g_texts[i]) {
      REXLOG_WARN("gbmp-menu: no guest memory for the quit question's texts");
      return false;
    }
  }
  g_exitText = GuestText(base, kExitButton.text);
  return g_exitText != 0;
}

// The game's window: this process's visible top-level window titled "Ghostbusters Reconnected" (the SDK's
// window, ui.title set in main.cpp; the native renderer's comparison window has a class of its own).
BOOL CALLBACK CloseGameWindow(HWND hwnd, LPARAM) {
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
  wchar_t cls[32] = {};
  GetClassNameW(hwnd, cls, 32);
  if (wcscmp(cls, L"gbmp_native") == 0) return TRUE;
  wchar_t title[64] = {};
  GetWindowTextW(hwnd, title, 64);
  if (wcsncmp(title, gbmp::names::kProductW, wcslen(gbmp::names::kProductW)) != 0) return TRUE;
  PostMessageW(hwnd, WM_CLOSE, 0, 0);
  return FALSE;
}

}  // namespace

void CloseGame(const char* why) {
  if (g_closing.exchange(true)) return;
  REXLOG_INFO("gbmp-menu: {}: closing the game", why);
  EnumWindows(CloseGameWindow, 0);
}

// B on the MP page: the question shown over it. False: it could not be (the game's own back then).
bool Ask(PPCContext& ctx, u8* base) {
  if (!PrepareTexts(base)) return false;
  g_asking = true;
  REXLOG_INFO("gbmp-menu: B on the multiplayer menu: asking");
  ctx.r3.u64 = kFrontEndFlow;
  ctx.r4.u64 = kDisclaimerPage;
  ctx.r5.u64 = 0;
  sub_8249A9C8(ctx, base);
  return true;
}

// The text lookup's result for key (guest), when the question replaces it; 0: the game's own. The
// boot disclaimer's first button closes the game (CMainMenu below): "Exit to Desktop" there too.
u32 TextFor(u8* base, u32 key) {
  if (!key) return 0;
  const char* k = reinterpret_cast<const char*>(base + key);
  if (!g_asking.load()) {
    if (kExitButton.key != k || !PrepareTexts(base)) return 0;
    return g_exitText;
  }
  for (size_t i = 0; i < std::size(kTexts); ++i) {
    if (kTexts[i].key == k) return g_texts[i];
  }
  return 0;
}

bool Asking() {
  return g_asking.load();
}

void Answered() {
  g_asking = false;
}

}  // namespace gbmp::menu_exit

// The MP page's action handler (page, action): back (1) asks first.
REX_HOOK_RAW(sub_824AC058) {
  if (ctx.r4.u32 == gbmp::menu_exit::kActionBack && gbmp::menu_exit::Ask(ctx, base)) {
    ctx.r3.u64 = 0;  // (handled: the page stays)
    return;
  }
  __imp__sub_824AC058(ctx, base);
}

// Text lookup (key): the disclaimer's keys while it is the quit question.
REX_HOOK_RAW(sub_82453748) {
  const rex::u32 key = ctx.r3.u32;
  const rex::u32 text = gbmp::menu_exit::TextFor(base, key);
  if (text) {
    ctx.r3.u64 = text;
    return;
  }
  __imp__sub_82453748(ctx, base);
}

// The disclaimer's handler (page): 2 = its first button ("Single Player", No here): it would go back
// along the front end flow (to CMainMenu). For No, its second button's way is taken instead, as the
// handler does it (0x824A37BC): the page's +0x40 call (page - 8), then its +0x1C0 call with 2 (the
// flow goes on to the MP page), without the disclaimer's seen / save step.
REX_HOOK_RAW(sub_824A36B8) {
  const rex::u32 page = ctx.r3.u32;
  __imp__sub_824A36B8(ctx, base);
  if (ctx.r3.u32 != 2 || !gbmp::menu_exit::Asking()) return;
  REXLOG_INFO("gbmp-menu: quit question: No");
  gbmp::menu_exit::Answered();
  auto rd = [base](rex::u32 a) { return _byteswap_ulong(*reinterpret_cast<const rex::u32*>(base + a)); };
  ctx.r3.u64 = page - 8;
  rex::ppc::ResolveFunction(rd(rd(page - 8) + 0x40))(ctx, base);
  const rex::u32 object = rd(rd(page - 4) + 4) + page - 4;
  ctx.r3.u64 = object;
  ctx.r4.u64 = 2;
  rex::ppc::ResolveFunction(rd(rd(object) + 0x1C0))(ctx, base);
  ctx.r3.u64 = 0;
}

// The disclaimer's second button ("Continue Online"): seen, profile saved. Yes to the question.
REX_HOOK_RAW(sub_8249A5C8) {
  if (gbmp::menu_exit::Asking()) {
    gbmp::menu_exit::CloseGame("quit question: Yes");
    return;
  }
  __imp__sub_8249A5C8(ctx, base);
}

// CMainMenu, each frame while it is shown (only after the MP front end was left: "Single Player" on
// the boot disclaimer).
REX_HOOK_RAW(sub_823D8FF0) {
  gbmp::menu_exit::CloseGame("single player menu");
  __imp__sub_823D8FF0(ctx, base);
}
