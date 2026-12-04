// gbmp_launcher - DLC packages in <exe dir>\dlc (the game registers them at launch, gbmp_dlc.cpp).
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace launcher {

/** Ghostbusters MP, the only title whose packages are accepted. */
constexpr unsigned kDlcTitleId = 0x494707F4;

/** The Ghostbusters DLC the MP xex knows (keys ghoul_mayor_heads, goldpack, gb2jumpsuit). */
enum class DlcKind { kOther, kGhoulMayor, kGoldPack, kJumpsuit };

struct DlcPackage {
  std::filesystem::path file;
  std::string name;  // English display name from the package header
  DlcKind kind = DlcKind::kOther;
};

/** Reads the header of an Xbox 360 package (LIVE/PIRS/CON) of title 494707F4, content type 2. */
std::optional<DlcPackage> ReadDlcPackage(const std::filesystem::path& file);

/** The supported packages (Ghoul/Mayor Heads, Gold Pack, Jumpsuit) in dir, sorted by name. */
std::vector<DlcPackage> ListDlc(const std::filesystem::path& dir);

/**
 * Copies the supported packages among sources into dir; other packages are left out.
 * A source may be a package file, a folder (searched with its subfolders) or a .zip (unpacked with the
 * system's tar.exe to a temporary folder first).
 * Returns one line per package added and per source that held none.
 */
std::vector<std::string> AddDlc(const std::vector<std::filesystem::path>& sources, const std::filesystem::path& dir);

}  // namespace launcher
