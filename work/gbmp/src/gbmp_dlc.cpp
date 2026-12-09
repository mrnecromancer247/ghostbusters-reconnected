// gbmp - DLC packages from <exe dir>\dlc.
//
// Players bring their own DLC, like the game files: the STFS ("LIVE") packages of title 494707F4 go
// in a dlc folder next to the exe. At launch each one is registered with the SDK's content manager in
// place (InstallContent, extract = false): the file stays where it is, the content tree under
// app.user_root gets its header and manifest, and XamContentCreateEnumerator then lists it to the
// title, which mounts it when it opens the package. An in place package whose file left the folder is
// removed again, so the title never lists a package it cannot open.
//
// The MP xex knows four keys (goldpack, gb2jumpsuit, zombie_peck_heads, ghoul_mayor_heads); each
// package holds only a small .dat key file, the art is on the disc. sub_823A4778 sets the owned bit
// (1, 2, 4, 8) in byte +28780 of the game object [0x82ABB77C] for each key it finds.
//
// Ghoul/Mayor Heads is used when owned. The Gold Pack and the Jumpsuit also need their bit in the dword
// +28784, a saved option the single player menu toggles and the MP menus never show (or byte +28788,
// never set): owned && (enabled || +28788), sub_823B7750 / sub_823C1408 (the player's spawn data, so
// the others see it). ApplyOptions puts gbmp.gold_pack / gbmp.jumpsuit into that dword.
//
// Owned bits (ApplyOptions, every flip): 4 Peck/Zombie follows gbmp.peck_zombie alone (no package of it is
// known; its art is on the disc), 8 Ghoul/Mayor is cleared when gbmp.ghoul_mayor is off. The extra characters'
// skeletons lack the 20 end-of-match gestures of the Ghostbusters' (air guitar, fist pump, ...); left as is.

#include "gbmp_dlc.h"

#include "gbmp_settings.h"

#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/string/text.h>
#include <rex/xam/content_manager.h>

#include <windows.h>

#include <cstring>
#include <filesystem>
#include <set>
#include <string>

namespace gbmp::dlc {

void Register(rex::kernel::TitleRuntime& title) {
  wchar_t exe[MAX_PATH] = {};
  if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
  const std::filesystem::path dir = std::filesystem::path(exe).parent_path() / "dlc";

  rex::xam::IContentManager& content = title.GetContentManager();
  std::set<std::string> present;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
    std::error_code fec;
    if (!entry.is_regular_file(fec)) continue;
    const std::string name = rex::string::PathToUTF8(entry.path().filename());
    auto info = content.InspectPackage(entry.path());
    if (!info) {
      REXLOG_WARN("gbmp-dlc: '{}' not used: {}", name, info.error().message);
      continue;
    }
    if (info->title_id != 0x494707F4) {
      REXLOG_INFO("gbmp-dlc: '{}' not used, not a Ghostbusters package", name);
      continue;
    }
    rex::xam::InstallOptions options;
    options.require_running_title = true;
    options.extract = false;
    auto installed = content.InstallContent(entry.path(), options);
    if (!installed) {
      REXLOG_WARN("gbmp-dlc: '{}' not used: {}", name, installed.error().message);
      continue;
    }
    present.insert(installed->GetFileName());
    REXLOG_INFO("gbmp-dlc: '{}' ({}) type {:08X}", name, rex::string::ToUTF8(installed->GetDisplayName()),
                static_cast<uint32_t>(static_cast<rex::kernel::XContentType>(installed->content_type)));
  }

  for (const auto& package : content.ListInstalledPackages()) {
    if (!package.in_place || present.contains(package.data.GetFileName())) continue;
    if (auto removed = content.DeleteContent(0, package.data); !removed) {
      REXLOG_WARN("gbmp-dlc: '{}' left the dlc folder, not removed: {}", package.data.GetFileName(),
                  removed.error().message);
    } else {
      REXLOG_INFO("gbmp-dlc: '{}' left the dlc folder, removed", package.data.GetFileName());
    }
  }
}

namespace {

constexpr uint32_t kGamePtr = 0x82ABB77C;
constexpr uint32_t kDlcOwned = 28780;    // u8: owned keys
constexpr uint32_t kDlcEnabled = 28784;  // u32: saved option, bit 0 Gold Pack, bit 1 Jumpsuit
constexpr uint32_t kGoldPack = 1, kJumpsuit = 2;
constexpr uint32_t kPeckZombie = 4, kGhoulMayor = 8;  // owned bits only

}  // namespace

void ApplyOptions(uint8_t* base) {
  static const uint32_t want =
      (Settings().gold_pack.Get() ? kGoldPack : 0) | (Settings().jumpsuit.Get() ? kJumpsuit : 0);
  uint32_t game;
  std::memcpy(&game, base + kGamePtr, 4);
  game = _byteswap_ulong(game);
  if (!game) return;  // not created yet
  // The extra characters (owned bits; the game sets 8 when the Ghoul/Mayor package is found): Peck and the
  // Zombie (4) by gbmp.peck_zombie alone - their art is on the disc and no package exists; the Mayor and the
  // Ghoul taken away when gbmp.ghoul_mayor is off.
  static const bool peckZombie = Settings().peck_zombie.Get(), ghoulMayor = Settings().ghoul_mayor.Get();
  uint8_t& ownedByte = base[game + kDlcOwned];
  ownedByte = uint8_t((ownedByte & ~(kPeckZombie | (ghoulMayor ? 0u : kGhoulMayor))) | (peckZombie ? kPeckZombie : 0u));
  static uint8_t last_owned = 0;
  if (const uint8_t owned = ownedByte; owned != last_owned) {
    last_owned = owned;
    REXLOG_INFO("gbmp-dlc: owned {:X} (1 Gold Pack, 2 Jumpsuit, 4 Peck/Zombie, 8 Ghoul/Mayor)", owned);
  }
  uint32_t v;
  std::memcpy(&v, base + game + kDlcEnabled, 4);
  v = _byteswap_ulong(v);
  const uint32_t next = (v & ~(kGoldPack | kJumpsuit)) | want;
  if (next == v) return;
  const uint32_t be = _byteswap_ulong(next);
  std::memcpy(base + game + kDlcEnabled, &be, 4);
  REXLOG_INFO("gbmp-dlc: options {:X} -> {:X}", v, next);
}

}  // namespace gbmp::dlc
