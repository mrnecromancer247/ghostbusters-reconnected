// gbmp - a name badge for Walter Peck's multiplayer jumpsuit (see peck_badge.h).

#include "peck_badge.h"

#ifndef NOMINMAX
#define NOMINMAX  // pod.h includes windows.h
#endif
#include "../../launcher/src/pod.h"  // the .PODLZX reader the launcher uses (lzx_mem, libmspack)

#include <rex/logging/log_category.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace gbmp::peck_badge {
namespace {

// The badge area of the multiplayer head layout (level 0 texels): the plate with its frame and the
// cloth around it. Written whole; outside it Peck's texture stays.
constexpr int kX0 = 0, kX1 = 408, kY0 = 816, kY1 = 1024;
constexpr int kBx = (kX1 - kX0) / 4, kBy = (kY1 - kY0) / 4;
// What is read of the two sources (the strokes and the cloth lie in it).
constexpr int kSrcW = 412, kSrcY0 = 816, kSrcH = kSize - kSrcY0;

using Rgb = std::array<int, 3>;

struct Image {  // kSrcW x kSrcH texels from (0, kSrcY0), indexed by texture coordinates
  std::vector<Rgb> px = std::vector<Rgb>(size_t(kSrcW) * kSrcH);
  Rgb& at(int x, int y) { return px[size_t(y - kSrcY0) * kSrcW + x]; }
  const Rgb& at(int x, int y) const { return px[size_t(y - kSrcY0) * kSrcW + x]; }
};

// --- Xenos textures --------------------------------------------------------------------------------

// Block index of a tiled Xenos 2D texture (XGAddress2DTiledOffset), x / y / width in blocks.
uint32_t TiledBlock(uint32_t x, uint32_t y, uint32_t width, uint32_t log_bpp) {
  const uint32_t aligned = (width + 31) & ~31u;
  const uint32_t macro = ((x >> 5) + (y >> 5) * (aligned >> 5)) << (log_bpp + 7);
  const uint32_t micro = ((x & 7) + ((y & 6) << 2)) << log_bpp;
  const uint32_t offset = macro + ((micro & ~15u) << 1) + (micro & 15) + ((y & 8) << (3 + log_bpp)) + ((y & 1) << 4);
  return (((offset & ~511u) << 3) + ((offset & 448) << 2) + (offset & 63) + ((y & 16) << 7) +
          (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)) >>
         log_bpp;
}

uint16_t Le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

Rgb Expand(uint16_t c) { return {(c >> 11) * 255 / 31, ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31}; }

uint16_t To565(const Rgb& c) {
  return uint16_t((std::clamp(c[0], 0, 255) * 31 + 127) / 255 << 11 | (std::clamp(c[1], 0, 255) * 63 + 127) / 255 << 5 |
                  (std::clamp(c[2], 0, 255) * 31 + 127) / 255);
}

// The 4 colours of a colour block; BC3's colour half is always the 4 colour mode.
std::array<Rgb, 4> Palette(uint16_t c0, uint16_t c1, bool four) {
  const Rgb e0 = Expand(c0), e1 = Expand(c1);
  std::array<Rgb, 4> p{e0, e1};
  for (int k = 0; k < 3; k++) {
    if (four) {
      p[2][k] = (2 * e0[k] + e1[k]) / 3;
      p[3][k] = (e0[k] + 2 * e1[k]) / 3;
    } else {
      p[2][k] = (e0[k] + e1[k]) / 2;
      p[3][k] = 0;
    }
  }
  return p;
}

// A colour block (8 bytes, little endian) into 16 texels.
void DecodeColor(const uint8_t* b, bool bc3, Rgb* out) {
  const uint16_t c0 = Le16(b), c1 = Le16(b + 2);
  const auto pal = Palette(c0, c1, bc3 || c0 > c1);
  const uint32_t bits = uint32_t(b[4]) | uint32_t(b[5]) << 8 | uint32_t(b[6]) << 16 | uint32_t(b[7]) << 24;
  for (int i = 0; i < 16; i++) out[i] = pal[(bits >> (2 * i)) & 3];
}

// A .tex file (0x34 byte header, tiled big-endian blocks, level 0 first): level 0's colour blocks of
// the source area (8 bytes each, little endian) and its texels.
struct Source {
  bool bc3 = false;
  std::vector<std::array<uint8_t, 8>> blocks;  // (kSrcW / 4) x (kSrcH / 4)
  Image image;
};

bool ReadTex(const std::vector<uint8_t>& file, Source& out) {
  if (file.size() < 0x34) return false;
  const uint32_t format = launcher::Le32(file.data() + 0x18), w = launcher::Le32(file.data() + 0x1C),
                 h = launcher::Le32(file.data() + 0x20);
  if (w != kSize || h != kSize || (format != 0x28 && format != 0x33)) return false;
  out.bc3 = format == 0x33;
  const uint32_t bpb = out.bc3 ? 16 : 8, log_bpp = out.bc3 ? 4 : 3, bw = w / 4;
  out.blocks.assign(size_t(kSrcW / 4) * (kSrcH / 4), {});
  for (int by = 0; by < kSrcH / 4; by++) {
    for (int bx = 0; bx < kSrcW / 4; bx++) {
      const size_t at = 0x34 + size_t(TiledBlock(uint32_t(bx), uint32_t(kSrcY0 / 4 + by), bw, log_bpp)) * bpb;
      if (at + bpb > file.size()) return false;
      auto& block = out.blocks[size_t(by) * (kSrcW / 4) + bx];
      const size_t color = at + bpb - 8;
      for (size_t i = 0; i < 8; i++) block[i] = file[color + (i ^ 1)];  // 16-bit big-endian words
      Rgb texels[16];
      DecodeColor(block.data(), out.bc3, texels);
      for (int i = 0; i < 16; i++) out.image.at(bx * 4 + i % 4, kSrcY0 + by * 4 + i / 4) = texels[i];
    }
  }
  return true;
}

// --- BC encoding -----------------------------------------------------------------------------------

int Error(const std::array<Rgb, 16>& p, const std::array<Rgb, 4>& pal, uint32_t& bits) {
  int total = 0;
  bits = 0;
  for (int i = 0; i < 16; i++) {
    int best = 0, bestD = INT32_MAX;
    for (int n = 0; n < 4; n++) {
      int d = 0;
      for (int k = 0; k < 3; k++) d += (p[i][k] - pal[n][k]) * (p[i][k] - pal[n][k]);
      if (d < bestD) bestD = d, best = n;
    }
    total += bestD;
    bits |= uint32_t(best) << (2 * i);
  }
  return total;
}

// A 4 colour block: endpoints at the ends of the principal axis, then refitted by least squares.
std::array<uint8_t, 8> Encode(const std::array<Rgb, 16>& p) {
  double mean[3] = {};
  for (const auto& c : p)
    for (int k = 0; k < 3; k++) mean[k] += c[k] / 16.0;
  double cov[3][3] = {};
  for (const auto& c : p)
    for (int a = 0; a < 3; a++)
      for (int b = 0; b < 3; b++) cov[a][b] += (c[a] - mean[a]) * (c[b] - mean[b]);
  double v[3] = {1, 1, 1};
  for (int it = 0; it < 8; it++) {
    double n[3];
    for (int a = 0; a < 3; a++) n[a] = cov[a][0] * v[0] + cov[a][1] * v[1] + cov[a][2] * v[2];
    const double m = std::max({std::abs(n[0]), std::abs(n[1]), std::abs(n[2]), 1e-9});
    for (int a = 0; a < 3; a++) v[a] = n[a] / m;
  }
  int lo = 0, hi = 0;
  double plo = 1e30, phi = -1e30;
  for (int i = 0; i < 16; i++) {
    const double t = (p[i][0] - mean[0]) * v[0] + (p[i][1] - mean[1]) * v[1] + (p[i][2] - mean[2]) * v[2];
    if (t < plo) plo = t, lo = i;
    if (t > phi) phi = t, hi = i;
  }
  uint16_t c0 = To565(p[hi]), c1 = To565(p[lo]);
  int bestE = INT32_MAX;
  uint16_t b0 = 0, b1 = 0;
  uint32_t bestBits = 0;
  for (int it = 0; it < 3; it++) {
    if (c0 < c1) std::swap(c0, c1);
    if (c0 == c1) {
      if (c0 < 0xFFFF) c0++;
      c1 = uint16_t(c0 - 1);
    }
    uint32_t bits;
    const int e = Error(p, Palette(c0, c1, true), bits);
    if (e < bestE) bestE = e, b0 = c0, b1 = c1, bestBits = bits;
    // least squares refit of both endpoints for these indices
    static constexpr double w[4][2] = {{1, 0}, {0, 1}, {2 / 3.0, 1 / 3.0}, {1 / 3.0, 2 / 3.0}};
    double A[2][2] = {}, B[2][3] = {};
    for (int i = 0; i < 16; i++) {
      const auto& s = w[(bits >> (2 * i)) & 3];
      for (int r = 0; r < 2; r++) {
        for (int q = 0; q < 2; q++) A[r][q] += s[r] * s[q];
        for (int k = 0; k < 3; k++) B[r][k] += s[r] * p[i][k];
      }
    }
    const double det = A[0][0] * A[1][1] - A[0][1] * A[1][0];
    if (std::abs(det) < 1e-6) break;
    Rgb e0, e1;
    for (int k = 0; k < 3; k++) {
      e0[k] = int(std::lround((A[1][1] * B[0][k] - A[0][1] * B[1][k]) / det));
      e1[k] = int(std::lround((A[0][0] * B[1][k] - A[1][0] * B[0][k]) / det));
    }
    c0 = To565(e0), c1 = To565(e1);
  }
  return {uint8_t(b0), uint8_t(b0 >> 8), uint8_t(b1), uint8_t(b1 >> 8), uint8_t(bestBits), uint8_t(bestBits >> 8),
          uint8_t(bestBits >> 16), uint8_t(bestBits >> 24)};
}

// --- the badge --------------------------------------------------------------------------------------

// How much of a texel is red stitching (the letters), 0..1; the cloth is grey.
double Ink(const Rgb& c) { return std::clamp((c[0] - std::max(c[1], c[2]) - 8) / 50.0, 0.0, 1.0); }

using Keep = std::function<bool(int, int)>;

// The stroke texels connected to the seeds inside [x0, x1) x [y0, y1) where keep() holds.
std::vector<std::pair<int, int>> Strokes(const Image& src, int x0, int y0, int x1, int y1,
                                         std::vector<std::pair<int, int>> seeds, const Keep& keep) {
  std::vector<uint8_t> seen(size_t(x1 - x0) * (y1 - y0), 0);
  std::vector<std::pair<int, int>> out;
  while (!seeds.empty()) {
    auto [x, y] = seeds.back();
    seeds.pop_back();
    if (x < x0 || x >= x1 || y < y0 || y >= y1) continue;
    uint8_t& s = seen[size_t(y - y0) * (x1 - x0) + (x - x0)];
    if (s || !keep(x, y) || Ink(src.at(x, y)) < 0.05) continue;
    s = 1;
    out.push_back({x, y});
    seeds.insert(seeds.end(), {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}});
  }
  return out;
}

// The badge's colour blocks (kBx x kBy): the Mayor's (BC3) head around the plate, the Zombie's (BC1)
// plate, the Rookie's (BC3) letters.
std::vector<std::array<uint8_t, 8>> MakeBadge(const Source& mayor, const Source& zombie, const Source& rookie) {
  const Image& m = mayor.image;
  const Image& z = zombie.image;
  Image canvas = m;
  // The Zombie's plate (frame and cloth) over the Mayor's, then its "ED" covered with cloth from the
  // same rows of the plate's empty ends.
  for (int y = 818; y < 1020; y++)
    for (int x = 4; x < 404; x++) canvas.at(x, y) = z.at(x, y);
  for (int y = 836; y < 1004; y++) {
    for (int x = 128; x < 206; x++) canvas.at(x, y) = z.at(x - 100, y);
    for (int x = 206; x < 284; x++) canvas.at(x, y) = z.at(x + 100, y);
  }
  // The letters, from the Rookie's "ROOKIE" (same font), at their own height: P is the R without its
  // leg, C the O opened on the right, E and K as they are. Widened 1.25x (linear across the stitches)
  // and 18 texels apart, centred on the plate.
  const Image& r = rookie.image;
  const std::vector<std::pair<int, int>> letters[] = {
      Strokes(r, 36, 840, 95, 1000, {{48, 900}}, [](int x, int y) { return !(x >= 56 && y >= 911); }),
      Strokes(r, 326, 840, 375, 1000, {{337, 920}}, [](int, int) { return true; }),
      Strokes(r, 148, 840, 203, 1000, {{158, 920}}, [](int x, int y) { return !(x >= 181 && y >= 888 && y <= 952); }),
      Strokes(r, 206, 840, 265, 1000, {{218, 920}}, [](int, int) { return true; })};
  constexpr double kWiden = 1.25;
  constexpr int kGap = 18, kCentre = 205;
  int first[4], width[4], total = 3 * kGap;
  for (int i = 0; i < 4; i++) {
    int lo = INT32_MAX, hi = INT32_MIN;
    for (auto [x, y] : letters[i]) lo = std::min(lo, x), hi = std::max(hi, x + 1);
    first[i] = lo;
    width[i] = int(std::lround((hi - lo) * kWiden));
    total += width[i];
  }
  int at = kCentre - total / 2;
  for (int i = 0; i < 4; i++) {
    std::vector<uint8_t> in(size_t(kSrcW) * kSrcH, 0);
    int y0 = INT32_MAX, y1 = INT32_MIN;
    for (auto [x, y] : letters[i]) {
      in[size_t(y - kSrcY0) * kSrcW + x] = 1;
      y0 = std::min(y0, y), y1 = std::max(y1, y + 1);
    }
    for (int y = y0; y < y1; y++) {
      for (int x = at; x < at + width[i]; x++) {
        const double sx = first[i] + (x - at + 0.5) / kWiden - 0.5;
        const int x0 = int(std::floor(sx));
        const double f = sx - x0;
        double a = 0, c[3] = {};
        for (const auto [xx, w] : {std::pair{x0, 1 - f}, std::pair{x0 + 1, f}}) {
          if (xx < 0 || xx >= kSrcW || !in[size_t(y - kSrcY0) * kSrcW + xx]) continue;
          const Rgb& t = r.at(xx, y);
          const double ta = Ink(t) * w;
          a += ta;
          for (int k = 0; k < 3; k++) c[k] += t[k] * ta;
        }
        if (a <= 0) continue;
        Rgb& d = canvas.at(x, y);
        for (int k = 0; k < 3; k++) d[k] = int(c[k] + (1 - a) * d[k] + 0.5);
      }
    }
    at += width[i] + kGap;
  }

  // Blocks: a source's own where the texels are its own (the Zombie's only in 4 colour mode),
  // otherwise encoded.
  std::vector<std::array<uint8_t, 8>> out(size_t(kBx) * kBy);
  for (int by = 0; by < kBy; by++) {
    for (int bx = 0; bx < kBx; bx++) {
      std::array<Rgb, 16> p;
      bool same_m = true, same_z = true;
      for (int i = 0; i < 16; i++) {
        const int x = kX0 + bx * 4 + i % 4, y = kY0 + by * 4 + i / 4;
        p[i] = canvas.at(x, y);
        same_m = same_m && p[i] == m.at(x, y);
        same_z = same_z && p[i] == z.at(x, y);
      }
      const size_t src = size_t((kY0 - kSrcY0) / 4 + by) * (kSrcW / 4) + (kX0 / 4 + bx);
      const auto& zb = zombie.blocks[src];
      auto& o = out[size_t(by) * kBx + bx];
      if (same_m) {
        o = mayor.blocks[src];
      } else if (same_z && Le16(zb.data()) > Le16(zb.data() + 2)) {
        o = zb;
      } else {
        o = Encode(p);
      }
    }
  }
  return out;
}

std::once_flag g_once;
std::vector<std::array<uint8_t, 8>> g_badge;  // empty: could not be made

void Build() {
  const auto start = std::chrono::steady_clock::now();
  std::string root = ".";
  if (auto found = REX_SETTINGS().Find("title.game_root"); found && *found) root = (*found)->GetText();
  const std::filesystem::path path =
      std::filesystem::path(std::u8string(root.begin(), root.end())) / "MP_XB2PKGART.PODLZX";
  launcher::Pod pod;
  std::string error;
  if (!pod.Open(path, error)) {
    REXLOG_WARN("peck badge: {}", error);
    return;
  }
  auto lower = [](std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
  };
  Source mayor, zombie, rookie;
  bool haveM = false, haveZ = false, haveR = false;
  launcher::Pod::Cache cache;
  std::vector<uint8_t> file;
  for (const auto& e : pod.Entries()) {
    const std::string name = lower(e.name);
    Source* target = name == "art\\char\\mp\\mayor\\doyle_diff.tex"   ? &mayor
                     : name == "art\\char\\mp\\zombie\\zombie_diff.tex" ? &zombie
                     : name == "art\\char\\gb\\french\\ryan_diff.tex"     ? &rookie
                                                                          : nullptr;
    if (!target || !pod.Read(e.offset, e.size, file, cache)) continue;
    if (!ReadTex(file, *target)) {
      REXLOG_WARN("peck badge: {} is not the expected texture", e.name);
      return;
    }
    (target == &mayor ? haveM : target == &zombie ? haveZ : haveR) = true;
  }
  if (!haveM || !haveZ || !haveR || !mayor.bc3 || zombie.bc3) {
    REXLOG_WARN("peck badge: the Mayor's, the Zombie's or the Rookie's head texture is missing in {}",
                path.filename().string());
    return;
  }
  g_badge = MakeBadge(mayor, zombie, rookie);
  REXLOG_INFO("peck badge: made from the Rookie's letters on the Zombie's plate ({} ms)",
              std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
}

}  // namespace

bool Apply(std::vector<uint8_t*>& levels, const std::vector<std::pair<uint32_t, uint32_t>>& sizes) {
  std::call_once(g_once, Build);
  if (g_badge.empty() || levels.empty() || sizes[0].first != kSize || sizes[0].second != kSize) return false;
  // Level 0: the badge's colour halves (the alpha halves are the same 240 in both textures).
  uint8_t* level0 = levels[0];
  const uint32_t row = kSize / 4;
  for (int by = 0; by < kBy; by++)
    for (int bx = 0; bx < kBx; bx++)
      std::memcpy(level0 + (size_t(kY0 / 4 + by) * row + (kX0 / 4 + bx)) * 16 + 8, g_badge[size_t(by) * kBx + bx].data(), 8);
  // The mips over the area down to 32 x 32 (below, the badge is a texel or two): averages of level 0,
  // encoded again.
  auto texel0 = [&](int x, int y) {
    Rgb t[16];
    DecodeColor(level0 + (size_t(y / 4) * row + x / 4) * 16 + 8, true, t);
    return t[(y & 3) * 4 + (x & 3)];
  };
  for (size_t i = 1; i < levels.size() && i < sizes.size() && i <= 5; i++) {
    const auto [width, height] = sizes[i];
    const int step = 1 << i;
    if (width < 4 || height < 4 || (kSize >> i) != width || (kSize >> i) != height) break;
    const int bx1 = std::min<int>((kX1 / step + 3) / 4, int(width / 4));
    const int by0 = kY0 / step / 4, by1 = std::min<int>((kY1 / step + 3) / 4, int(height / 4));
    for (int by = by0; by < by1; by++) {
      for (int bx = kX0 / step / 4; bx < bx1; bx++) {
        std::array<Rgb, 16> p;
        for (int n = 0; n < 16; n++) {
          const int x = (bx * 4 + n % 4) * step, y = (by * 4 + n / 4) * step;
          Rgb sum = {0, 0, 0};
          for (int dy = 0; dy < step; dy++)
            for (int dx = 0; dx < step; dx++) {
              const Rgb c = texel0(x + dx, y + dy);
              for (int k = 0; k < 3; k++) sum[k] += c[k];
            }
          for (int k = 0; k < 3; k++) p[n][k] = (sum[k] + step * step / 2) / (step * step);
        }
        const auto block = Encode(p);
        std::memcpy(levels[i] + (size_t(by) * (width / 4) + bx) * 16 + 8, block.data(), 8);
      }
    }
  }
  return true;
}

}  // namespace gbmp::peck_badge
