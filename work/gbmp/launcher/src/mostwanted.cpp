// gbmp_launcher - Most Wanted ghosts (see mostwanted.h).

#include "mostwanted.h"

#include "pod.h"

#include <array>
#include <cctype>

namespace launcher {

const char* const kJobTypes[6] = {"Containment", "Survival", "Destruction", "Slime Dunk", "Protection", "Thief"};
const char* const kLocations[4] = {"Library", "Times Square", "Museum", "Cemetery"};

// data\mostwantedlist.txt. The kill counters count the classTypeEntry characters of the same
// statIndex. Glutton Slimer has no location: the title's job counter clamped location -1 to Library;
// gbmp runs the intended branch (job_*_completed, every location; gbmp_stats.cpp hook of
// sub_82451038). Polar Slimer's "dunks = 20" is never checked: sub_82401D08 skips the dunks test for
// the name "PolarSlimer" (ghosts_dunks is not a saved statistic), so dunks stays 0 here.
const MostWantedRule kMostWantedRules[20] = {
    // file             prev loc job jobs kill kills what                                  pw    money  dw  dunks
    {"MW_A1_book",       -1, 0, -1,  1, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_A2_captain",     0, 0, -1,  0,  1, 20, "Centurion or Paper Construct ghosts",      0,     0,  0,  0},
    {"MW_A3_olga",        1, 0, -1,  5, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_A4_dredge",      2, 0,  5, 10, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_B1_ned",        -1, 1,  0,  5, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_B2_dolansky",    4, 1, -1,  0, -1,  0, nullptr,                                  50,     0,  0,  0},
    {"MW_B3_grimgreave",  5, 1, -1,  0,  6, 20, "Stone Gargoyles",                          0,     0,  0,  0},
    {"MW_B4_binky",       6, 1,  1, 10, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_C1_grundel",    -1, 2,  4,  5, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_C2_bailey",      8, 2, -1,  0,  9, 15, "Union soldier ghosts",                     0,     0,  0,  0},
    {"MW_C3_maestro",     9, 2,  1, 10, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_C4_grand",      10, 2, -1, 15, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_D1_minimo",     -1, 3, -1,  0, -1,  0, nullptr,                                   0, 50000,  0,  0},
    {"MW_D2_darkest",    12, 3, -1,  0, 13, 15, "Black Slime floaters",                     0,     0,  0,  0},
    {"MW_D3_clawed",     13, 3, -1,  0, 14, 50, "Gravestone Crawlers",                      0,     0,  0,  0},
    {"MW_D4_uprising",   14, 3,  1, 10, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_E1_rotten",     -1, -1, -1, 0, 16, 10, "green Slimers",                            0,     0,  0,  0},
    {"MW_E2_wee",        16, -1, -1, 0, -1,  0, nullptr,                                   0,     0,  5,  0},
    {"MW_E3_polar",      17, -1, -1, 0, -1,  0, nullptr,                                   0,     0,  0,  0},
    {"MW_E4_glutton",    18, -1, -1, 60, -1, 0, nullptr,                                   0,     0,  0,  0},
};

namespace {

// Block index of a tiled Xenos 2D texture (XGAddress2DTiledOffset), x / y / width in blocks.
uint32_t TiledBlock(uint32_t x, uint32_t y, uint32_t width, uint32_t log_bpp) {
  const uint32_t aligned = (width + 31) & ~31u;
  const uint32_t macro = ((x >> 5) + (y >> 5) * (aligned >> 5)) << (log_bpp + 7);
  const uint32_t micro = ((x & 7) + ((y & 6) << 2)) << log_bpp;
  const uint32_t offset = macro + ((micro & ~15u) << 1) + (micro & 15) + ((y & 8) << (3 + log_bpp)) + ((y & 1) << 4);
  return (((offset & ~511u) << 3) + ((offset & 448) << 2) + (offset & 63) + ((y & 16) << 7) +
          (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)) >> log_bpp;
}

std::array<uint8_t, 3> Rgb565(uint16_t c) {
  return {uint8_t((c >> 11 & 31) * 255 / 31), uint8_t((c >> 5 & 63) * 255 / 63), uint8_t((c & 31) * 255 / 31)};
}

// One DXT colour block (already in little-endian order) into 4x4 RGBA pixels; alpha = nullptr: DXT1.
void ColorBlock(const uint8_t* b, const uint8_t* alpha, uint8_t* out, int stride) {
  const uint16_t c0 = uint16_t(b[0] | b[1] << 8), c1 = uint16_t(b[2] | b[3] << 8);
  const uint32_t bits = uint32_t(b[4]) | uint32_t(b[5]) << 8 | uint32_t(b[6]) << 16 | uint32_t(b[7]) << 24;
  const auto p0 = Rgb565(c0), p1 = Rgb565(c1);
  uint8_t pal[4][4];
  for (int k = 0; k < 3; ++k) {
    pal[0][k] = p0[k];
    pal[1][k] = p1[k];
    if (c0 > c1 || alpha) {
      pal[2][k] = uint8_t((2 * p0[k] + p1[k]) / 3);
      pal[3][k] = uint8_t((p0[k] + 2 * p1[k]) / 3);
    } else {
      pal[2][k] = uint8_t((p0[k] + p1[k]) / 2);
      pal[3][k] = 0;
    }
  }
  pal[0][3] = pal[1][3] = pal[2][3] = 255;
  pal[3][3] = (c0 > c1 || alpha) ? 255 : 0;
  for (int i = 0; i < 16; ++i) {
    uint8_t* px = out + (i / 4) * stride + (i % 4) * 4;
    std::memcpy(px, pal[bits >> (2 * i) & 3], 4);
    if (alpha) px[3] = alpha[i];
  }
}

void AlphaBlock(const uint8_t* b, uint8_t* alpha) {
  const int a0 = b[0], a1 = b[1];
  uint64_t bits = 0;
  for (int i = 0; i < 6; ++i) bits |= uint64_t(b[2 + i]) << (8 * i);
  int pal[8] = {a0, a1};
  if (a0 > a1) {
    for (int i = 0; i < 6; ++i) pal[2 + i] = ((6 - i) * a0 + (i + 1) * a1) / 7;
  } else {
    for (int i = 0; i < 4; ++i) pal[2 + i] = ((4 - i) * a0 + (i + 1) * a1) / 5;
    pal[6] = 0;
    pal[7] = 255;
  }
  for (int i = 0; i < 16; ++i) alpha[i] = uint8_t(pal[bits >> (3 * i) & 7]);
}

}  // namespace

bool DecodeTex(const std::vector<uint8_t>& file, Picture& out) {
  if (file.size() < 0x34) return false;
  const uint32_t w = Le32(file.data() + 0x1C), h = Le32(file.data() + 0x20);
  if (!w || !h || w > 4096 || h > 4096 || w % 4 || h % 4) return false;
  const uint32_t bw = w / 4, bh = h / 4;
  const size_t data = file.size() - 0x34;
  const size_t bpb = data / (size_t(bw) * bh);
  if (bpb != 8 && bpb != 16) return false;
  const uint32_t log_bpp = bpb == 8 ? 3 : 4;
  out.width = int(w);
  out.height = int(h);
  out.rgba.assign(size_t(w) * h * 4, 0);
  for (uint32_t by = 0; by < bh; ++by) {
    for (uint32_t bx = 0; bx < bw; ++bx) {
      const size_t at = 0x34 + size_t(TiledBlock(bx, by, bw, log_bpp)) * bpb;
      if (at + bpb > file.size()) return false;
      uint8_t blk[16];
      for (size_t i = 0; i < bpb; ++i) blk[i] = file[at + (i ^ 1)];  // 16-bit big-endian words
      uint8_t* px = out.rgba.data() + (size_t(by) * 4 * w + bx * 4) * 4;
      if (bpb == 8) {
        ColorBlock(blk, nullptr, px, int(w) * 4);
      } else {
        uint8_t alpha[16];
        AlphaBlock(blk, alpha);
        ColorBlock(blk + 8, alpha, px, int(w) * 4);
      }
    }
  }
  return true;
}

bool LoadMostWantedPictures(const std::filesystem::path& game_root, std::vector<Picture>& ghosts, Picture& busted,
                            std::string& error) {
  ghosts.assign(20, {});
  busted = {};
  Pod pod;
  if (!pod.Open(game_root / "MP_XB2PKGART.PODLZX", error)) return false;
  auto lower = [](std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
  };
  Pod::Cache cache;
  std::vector<uint8_t> file;
  int found = 0;
  for (const auto& e : pod.Entries()) {
    const std::string name = lower(e.name);
    if (name.rfind("art\\ui_tw\\mw_", 0) != 0) continue;
    Picture* target = nullptr;
    if (name == "art\\ui_tw\\mw_busted.tex") target = &busted;
    for (int i = 0; i < 20 && !target; ++i)
      if (name == "art\\ui_tw\\" + lower(kMostWantedRules[i].file) + ".tex") target = &ghosts[size_t(i)];
    if (!target || !pod.Read(e.offset, e.size, file, cache) || !DecodeTex(file, *target)) continue;
    ++found;
  }
  if (found < 21) {
    error = "MP_XB2PKGART.PODLZX: " + std::to_string(found) + " of 21 Most Wanted pictures found";
    return false;
  }
  return true;
}

}  // namespace launcher
