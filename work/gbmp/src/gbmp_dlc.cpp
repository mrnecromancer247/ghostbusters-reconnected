// gbmp - DLC packages from <exe dir>\dlc.
//
// Players bring their own DLC, like the game files: the STFS ("LIVE") packages of title 494707F4 go
// in a dlc folder next to the exe. At launch each one is registered with the SDK's content manager in
// place (InstallContent, extract = false): the file stays where it is, the content tree under
// app.user_root gets its header and manifest, and XamContentCreateEnumerator then lists it to the
// title, which mounts it when it opens the package. An in place package whose file left the folder is
// removed again, so the title never lists a package it cannot open. Only Ghoul/Mayor Heads is used.
//
// The MP xex knows four keys (goldpack, gb2jumpsuit, zombie_peck_heads, ghoul_mayor_heads); each
// package holds only a small .dat key file, the art is on the disc.

#include "gbmp_dlc.h"

#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>
#include <rex/string/text.h>
#include <rex/xam/content_manager.h>

#include <windows.h>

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
    // Only the Ghoul/Mayor Heads package (two extra MP characters) is supported: the Gold Pack and the
    // GB2 Jumpsuit show nothing in multiplayer (checked in game, 2026-12-04).
    auto info = content.InspectPackage(entry.path());
    if (!info) {
      REXLOG_WARN("gbmp-dlc: '{}' not used: {}", name, info.error().message);
      continue;
    }
    const auto english = info->display_names.find(rex::kernel::XLanguage::kEnglish);
    const bool ghoul_mayor =
        english != info->display_names.end() && english->second.find(u"Ghoul") != std::u16string::npos;
    if (info->title_id != 0x494707F4 || !ghoul_mayor) {
      REXLOG_INFO("gbmp-dlc: '{}' not used, only Ghoul/Mayor Heads is supported", name);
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

}  // namespace gbmp::dlc
