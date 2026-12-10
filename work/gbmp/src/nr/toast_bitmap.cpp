// gbmp - native renderer: the picture and the sound of an achievement toast. video.cpp queues the
// toasts and shows them one after another; this file draws one frame of a toast and says where it is.
// Two looks, after gbmp.buttons:
// - Xbox 360: the SDK's "slide" toast (sdk_changes/0009-achievement-sound, drawn there with ImGui by the
//   presenter the null driver does not run): a rounded bar rising from the bottom edge at the bottom
//   centre, the round icon on the left popping once, "Achievement Unlocked" and the name with its
//   gamerscore centred, a light band sweeping across once it has arrived; the SDK's chime.
// - PlayStation: a PS3 trophy notification: a dark rounded box at the top right fading in and out, the
//   square icon, a bronze trophy and "You have earned a trophy.", the name below; a trophy sound (all the
//   multiplayer trophies of the PS3 build, NPWR00345 041..050, are bronze; the icons are the same art).
// GDI+ for everything (anti-aliased shapes, the icon PNG from metadata\icons, text); straight alpha (the
// overlay pipeline blends). Both sounds are synthesized (tools/achievement_sounds.py, tools/trophy_sound.py).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "nr.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>
#include <objidl.h>  // IStream, PROPID (windows.h is lean here)
#include <mmsystem.h>
namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>

#include <rex/settings_registry.h>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "winmm.lib")

namespace gbmp::nr {

namespace {

std::wstring Wide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n > 0 ? n : 0), L'\0');
  if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}

bool StartGdiplus() {
  static std::once_flag once;
  static bool ok = false;
  std::call_once(once, [] {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    ok = Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok;  // kept for the process
  });
  return ok;
}

// Icons decoded once (a toast is drawn every frame while it animates). Render thread only.
Gdiplus::Bitmap* Icon(const std::string& path) {
  static std::map<std::string, std::unique_ptr<Gdiplus::Bitmap>> cache;
  auto it = cache.find(path);
  if (it == cache.end()) {
    auto png = std::make_unique<Gdiplus::Bitmap>(Wide(path).c_str());
    if (png->GetLastStatus() != Gdiplus::Ok || png->GetWidth() == 0) png.reset();
    it = cache.emplace(path, std::move(png)).first;
  }
  return it->second.get();
}

void AddPill(Gdiplus::GraphicsPath& path, float x, float y, float w, float h) {
  const float d = h;  // fully rounded ends
  path.AddArc(x, y, d, d, 90.0f, 180.0f);
  path.AddArc(x + w - d, y, d, d, 270.0f, 180.0f);
  path.CloseFigure();
}

std::string SettingText(std::string_view name) {
  auto setting = REX_SETTINGS().Find(name);
  return setting ? (*setting)->GetText() : std::string();
}

// A 16-bit mono 44.1 kHz WAV image of a mix, its peak at 0.8 x volume.
std::vector<uint8_t> Wav(const std::vector<double>& mix, double volume) {
  constexpr uint32_t kRate = 44100;
  const uint32_t frames = uint32_t(mix.size());
  double peak = 1e-9;
  for (double v : mix) peak = std::max(peak, std::abs(v));
  const double gain = 0.8 * std::clamp(volume, 0.0, 1.0) / peak;
  std::vector<uint8_t> wav(44 + frames * 2);
  auto put32 = [&](size_t at, uint32_t v) { std::memcpy(&wav[at], &v, 4); };
  auto put16 = [&](size_t at, uint16_t v) { std::memcpy(&wav[at], &v, 2); };
  std::memcpy(&wav[0], "RIFF", 4);
  put32(4, uint32_t(wav.size() - 8));
  std::memcpy(&wav[8], "WAVEfmt ", 8);
  put32(16, 16);
  put16(20, 1);
  put16(22, 1);
  put32(24, kRate);
  put32(28, kRate * 2);
  put16(32, 2);
  put16(34, 16);
  std::memcpy(&wav[36], "data", 4);
  put32(40, frames * 2);
  for (uint32_t i = 0; i < frames; ++i) {
    const auto sample = int16_t(std::lround(mix[i] * gain * 32767.0));
    std::memcpy(&wav[44 + i * 2], &sample, 2);
  }
  return wav;
}

// The SDK's built-in chime (src/ui/overlay/achievement_sound.h, tools/achievement_sounds.py variant
// 20_octave_plastic_soft): a quiet short note, 75 ms later a louder one an octave up with a fast decay
// and a soft tail. 16-bit mono WAV image.
std::vector<uint8_t> SynthesizeChime(double volume) {
  constexpr uint32_t kRate = 44100;
  constexpr double kSeconds = 0.45;
  const uint32_t frames = uint32_t(kRate * kSeconds);
  struct Partial {
    double ratio, gain;
  };
  struct Note {
    double start, freq, amp, attack, decay, tail_level, tail_decay, length, cut;
    const Partial* partials;
    int partial_count;
  };
  static constexpr Partial kFirst[] = {{1.0, 1.0}, {2.0, 0.06}, {3.0, 0.12}, {5.0, 0.04}};
  static constexpr Partial kSecond[] = {{1.0, 1.0}, {2.0, 0.05}, {3.0, 0.05}};
  const Note notes[] = {
      {0.000, 562.0, 0.35, 0.004, 0.035, 0.00, 1.00, 0.075, 0.075, kFirst, 4},
      {0.075, 1148.0, 1.00, 0.005, 0.028, 0.08, 0.07, 0.370, -1.0, kSecond, 3},
  };
  constexpr double kPi = 3.14159265358979323846;
  std::vector<double> mix(frames, 0.0);
  for (const Note& note : notes) {
    const uint32_t s0 = uint32_t(note.start * kRate);
    const uint32_t n = uint32_t(note.length * kRate);
    for (uint32_t i = 0; i < n && s0 + i < frames; ++i) {
      const double t = double(i) / kRate;
      double env = std::min(1.0, t / note.attack) *
                   ((1.0 - note.tail_level) * std::exp(-t / note.decay) +
                    note.tail_level * std::exp(-t / note.tail_decay));
      if (note.cut > 0.0) env *= std::clamp((note.cut - t) / 0.01, 0.0, 1.0);
      double v = 0.0;
      for (int p = 0; p < note.partial_count; ++p) {
        v += note.partials[p].gain * std::sin(2 * kPi * note.freq * note.partials[p].ratio * t);
      }
      mix[s0 + i] += note.amp * env * v;
    }
  }
  return Wav(mix, volume);
}

float EaseOutCubic(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  const float u = 1.0f - t;
  return 1.0f - u * u * u;
}

float EaseInCubic(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * t;
}

// A PS3-style trophy sound (tools/trophy_sound.py, same numbers): a bell-like arpeggio C5 (with its
// octave and a low F4) -> C7 (with F6) 50 ms later -> G5 (with a strong octave) 90 ms after the start,
// each partial a pair of sines 3 Hz apart (a slow beating), decaying over ~0.7 s, damped at 0.74 s.
std::vector<uint8_t> SynthesizeTrophy(double volume) {
  constexpr uint32_t kRate = 44100;
  constexpr double kSeconds = 0.76, kBeat = 3.0, kCut = 0.74, kPi = 3.14159265358979323846;
  struct Partial {
    double ratio, gain;
  };
  struct Note {
    double start, freq, amp, decay;
    std::vector<Partial> partials;
  };
  const Note notes[] = {
      {0.000, 523.0, 0.045, 0.30, {{1.0, 1.0}, {2.0, 0.55}, {0.667, 0.38}, {4.0, 0.22}}},
      {0.000, 4186.0, 0.009, 0.03, {{1.0, 1.0}}},
      {0.050, 2093.0, 0.045, 0.16, {{1.0, 1.0}, {0.667, 0.33}}},
      {0.090, 785.0, 0.060, 0.28, {{1.0, 1.0}, {2.0, 0.92}}},
  };
  const uint32_t frames = uint32_t(kRate * kSeconds);
  std::vector<double> mix(frames, 0.0);
  for (const Note& note : notes) {
    const uint32_t s0 = uint32_t(note.start * kRate);
    for (uint32_t i = 0; s0 + i < frames; ++i) {
      const double t = double(i) / kRate;
      const double env = std::min(1.0, t / 0.003) * std::exp(-t / note.decay) *
                         std::clamp((kCut - note.start - t) / 0.02, 0.0, 1.0);
      double v = 0.0;
      for (const Partial& p : note.partials) {
        const double f = note.freq * p.ratio;
        v += p.gain * 0.5 * (std::sin(2 * kPi * f * t) + std::sin(2 * kPi * (f + kBeat) * t));
      }
      mix[s0 + i] += note.amp * env * v;
    }
  }
  return Wav(mix, volume);
}

// The platinum trophy (achievement 141): the trophy sound's bell partials on a rising C major arpeggio
// C5 E5 G5 C6 (70 ms apart) and a high C7 / G6 sparkle on top, ringing longer (~1.4 s).
std::vector<uint8_t> SynthesizePlatinum(double volume) {
  constexpr uint32_t kRate = 44100;
  constexpr double kSeconds = 1.5, kBeat = 3.0, kCut = 1.46, kPi = 3.14159265358979323846;
  struct Partial {
    double ratio, gain;
  };
  struct Note {
    double start, freq, amp, decay;
    std::vector<Partial> partials;
  };
  const std::vector<Partial> bell = {{1.0, 1.0}, {2.0, 0.6}, {3.0, 0.18}, {4.0, 0.2}};
  const Note notes[] = {
      {0.000, 523.25, 0.040, 0.45, bell},
      {0.070, 659.25, 0.040, 0.45, bell},
      {0.140, 783.99, 0.042, 0.50, bell},
      {0.210, 1046.50, 0.050, 0.60, bell},
      {0.210, 261.63, 0.030, 0.70, {{1.0, 1.0}, {2.0, 0.4}}},
      {0.300, 2093.00, 0.016, 0.25, {{1.0, 1.0}}},
      {0.360, 1567.98, 0.014, 0.25, {{1.0, 1.0}}},
  };
  const uint32_t frames = uint32_t(kRate * kSeconds);
  std::vector<double> mix(frames, 0.0);
  for (const Note& note : notes) {
    const uint32_t s0 = uint32_t(note.start * kRate);
    for (uint32_t i = 0; s0 + i < frames; ++i) {
      const double t = double(i) / kRate;
      const double env = std::min(1.0, t / 0.003) * std::exp(-t / note.decay) *
                         std::clamp((kCut - note.start - t) / 0.04, 0.0, 1.0);
      double v = 0.0;
      for (const Partial& p : note.partials) {
        const double f = note.freq * p.ratio;
        v += p.gain * 0.5 * (std::sin(2 * kPi * f * t) + std::sin(2 * kPi * (f + kBeat) * t));
      }
      mix[s0 + i] += note.amp * env * v;
    }
  }
  return Wav(mix, volume);
}

// The slide toast's timing (s), as the SDK's: rises in kSlideIn, sinks in kSlideOut; the icon's pop and
// the light band are over by kSlideAnimated.
constexpr float kSlideIn = 0.45f, kSlideOut = 0.4f, kSlideAnimated = 1.3f;
// The trophy notification fades in and out.
constexpr float kTrophyFadeIn = 0.25f, kTrophyFadeOut = 0.4f;

// How far the slide toast has risen: 0 below the bottom edge .. 1 in place.
float SlideShown(float age) {
  if (age < kSlideIn) return EaseOutCubic(age / kSlideIn);
  if (age > kToastSeconds - kSlideOut) return 1.0f - EaseInCubic((age - (kToastSeconds - kSlideOut)) / kSlideOut);
  return 1.0f;
}

float TrophyAlpha(float age) {
  if (age < kTrophyFadeIn) return std::clamp(age / kTrophyFadeIn, 0.0f, 1.0f);
  if (age > kToastSeconds - kTrophyFadeOut) return std::clamp((kToastSeconds - age) / kTrophyFadeOut, 0.0f, 1.0f);
  return 1.0f;
}

// The bitmap (32bppARGB) as straight-alpha RGBA, every alpha times `alpha`.
bool ToRgba(Gdiplus::Bitmap& bitmap, float alpha, std::vector<uint8_t>& rgba, uint32_t& width, uint32_t& height) {
  const int32_t bw = int32_t(bitmap.GetWidth()), bh = int32_t(bitmap.GetHeight());
  Gdiplus::Rect all(0, 0, bw, bh);
  Gdiplus::BitmapData data;
  if (bitmap.LockBits(&all, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) != Gdiplus::Ok) return false;
  width = uint32_t(bw);
  height = uint32_t(bh);
  rgba.resize(size_t(bw) * bh * 4);
  const uint32_t a = uint32_t(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 256.0f));
  for (int32_t y = 0; y < bh; y++) {
    const uint8_t* src = static_cast<const uint8_t*>(data.Scan0) + ptrdiff_t(y) * data.Stride;
    uint8_t* dst = rgba.data() + size_t(y) * bw * 4;
    for (int32_t x = 0; x < bw; x++) {  // BGRA -> RGBA
      dst[x * 4 + 0] = src[x * 4 + 2];
      dst[x * 4 + 1] = src[x * 4 + 1];
      dst[x * 4 + 2] = src[x * 4 + 0];
      dst[x * 4 + 3] = uint8_t((src[x * 4 + 3] * a) >> 8);
    }
  }
  bitmap.UnlockBits(&data);
  return true;
}

bool RenderSlide(const ToastText& toast, float scale, float age, std::vector<uint8_t>& rgba, uint32_t& width,
                 uint32_t& height) {
  constexpr float kPi = 3.14159265f;
  const float s = std::max(0.5f, scale);
  // The SDK's slide layout (toast_height 70 + 30), at 720p.
  const float h = std::round(100.0f * s);
  const float inset = h * 0.125f;
  const float icon = h - 2.0f * inset;
  const float text_px = 20.0f * s, gap = 6.0f * s;

  Gdiplus::FontFamily family(L"Segoe UI");
  // ImGui's size is the line height; GDI+'s is the em (Segoe UI's line is ~1.33 em).
  Gdiplus::Font title_font(&family, text_px / 1.33f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
  Gdiplus::Font text_font(&family, text_px / 1.33f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
  // Achievement 141 (all the others): a "mythic" one, violet title and border, a brighter sweep.
  const bool mythic = toast.platinum;
  const std::wstring title = mythic ? L"Mythic Achievement Unlocked" : L"Achievement Unlocked";
  const std::wstring label = Wide(toast.label);
  const std::wstring score = L"  " + std::to_wstring(toast.gamerscore) + L"G";

  // Text widths (a 1 x 1 bitmap to measure with).
  Gdiplus::Bitmap probe(1, 1, PixelFormat32bppARGB);
  Gdiplus::Graphics measure(&probe);
  measure.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
  Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
  format.SetFormatFlags(format.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
  auto text_width = [&](const std::wstring& text, const Gdiplus::Font& font) {
    Gdiplus::RectF box;
    measure.MeasureString(text.c_str(), int(text.size()), &font, Gdiplus::PointF(0, 0), &format, &box);
    return box.Width;
  };
  const float title_w = text_width(title, title_font);
  const float label_w = text_width(label, text_font);
  const float score_w = toast.gamerscore ? text_width(score, text_font) : 0.0f;
  const float text_w = std::max(title_w, label_w + score_w);
  // Room for the icon on both sides keeps the centred text clear of it.
  const float w = std::round(std::max(460.0f * s, text_w + 2.0f * (inset + icon + h * 0.2f)));

  // A margin around the bar for the icon's pop (it grows 12 %, still inside the bar's height).
  const int32_t bw = int32_t(w) + 2, bh = int32_t(h) + 2;
  Gdiplus::Bitmap bitmap(bw, bh, PixelFormat32bppARGB);
  Gdiplus::Graphics g(&bitmap);
  g.Clear(Gdiplus::Color(0, 0, 0, 0));
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
  g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
  g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

  // The bar: the SDK's panel colour (0, 0.06, 0) at 0.88, a 1 px dark green border.
  const float x0 = 1.0f, y0 = 1.0f;
  Gdiplus::GraphicsPath pill;
  AddPill(pill, x0, y0, w, h);
  Gdiplus::SolidBrush panel(mythic ? Gdiplus::Color(230, 14, 6, 28) : Gdiplus::Color(224, 0, 15, 0));
  g.FillPath(&panel, &pill);
  Gdiplus::Pen border(mythic ? Gdiplus::Color(255, 168, 112, 255) : Gdiplus::Color(255, 0, 89, 0),
                      std::max(1.0f, s) * (mythic ? 2.0f : 1.0f));
  g.DrawPath(&border, &pill);

  // Icon: a short pop (grows and settles) right after the slide-in.
  const float pop_t = std::clamp((age - 0.3f) / 0.35f, 0.0f, 1.0f);
  const float pop = 1.0f + 0.12f * std::sin(kPi * pop_t);
  const float cx = x0 + inset + icon * 0.5f, cy = y0 + h * 0.5f;
  const float half = icon * 0.5f * pop;
  Gdiplus::Bitmap* png = toast.icon_path.empty() ? nullptr : Icon(toast.icon_path);
  if (png) {
    Gdiplus::TextureBrush brush(png, Gdiplus::WrapModeClamp);
    brush.TranslateTransform(cx - half, cy - half);
    brush.ScaleTransform(2.0f * half / float(png->GetWidth()), 2.0f * half / float(png->GetHeight()));
    g.FillEllipse(&brush, cx - half, cy - half, 2.0f * half, 2.0f * half);
  } else {
    Gdiplus::SolidBrush gold(Gdiplus::Color(255, 205, 160, 60));
    g.FillEllipse(&gold, cx - half, cy - half, 2.0f * half, 2.0f * half);
  }

  // Two lines centred in the bar, horizontally and vertically.
  const float mid_x = x0 + w * 0.5f;
  const float top = y0 + (h - (2.0f * text_px + gap)) * 0.5f;
  // GDI+ puts the em box's top at y; centre the em in the ImGui-sized line.
  const float shift = (text_px - title_font.GetHeight(&g)) * 0.5f;
  Gdiplus::SolidBrush title_brush(mythic ? Gdiplus::Color(255, 196, 160, 255) : Gdiplus::Color(255, 255, 217, 51));
  Gdiplus::SolidBrush text_brush(Gdiplus::Color(255, 255, 255, 255));
  Gdiplus::SolidBrush score_brush(Gdiplus::Color(255, 153, 153, 153));
  g.DrawString(title.c_str(), int(title.size()), &title_font,
               Gdiplus::PointF(std::floor(mid_x - title_w * 0.5f), std::floor(top + shift)), &format, &title_brush);
  const float line2_x = std::floor(mid_x - (label_w + score_w) * 0.5f);
  const float line2_y = std::floor(top + text_px + gap + shift);
  g.DrawString(label.c_str(), int(label.size()), &text_font, Gdiplus::PointF(line2_x, line2_y), &format,
               &text_brush);
  if (toast.gamerscore) {
    g.DrawString(score.c_str(), int(score.size()), &text_font, Gdiplus::PointF(line2_x + label_w, line2_y), &format,
                 &score_brush);
  }

  // A light band sweeping across once the toast has arrived.
  const float shine_t = (age - kSlideIn) / 0.8f;
  if (shine_t > 0.0f && shine_t < 1.0f) {
    const float band = w * 0.25f;
    const float bx = x0 - band + (w + band) * shine_t;
    g.SetClip(&pill);
    const Gdiplus::Color clear(0, 255, 255, 255), light(mythic ? 120 : 70, 255, 255, 255);
    Gdiplus::LinearGradientBrush left(Gdiplus::PointF(bx - 0.5f, 0), Gdiplus::PointF(bx + band * 0.5f + 0.5f, 0),
                                      clear, light);
    g.FillRectangle(&left, bx, y0, band * 0.5f, h);
    Gdiplus::LinearGradientBrush right(Gdiplus::PointF(bx + band * 0.5f - 0.5f, 0), Gdiplus::PointF(bx + band + 0.5f, 0),
                                       light, clear);
    g.FillRectangle(&right, bx + band * 0.5f, y0, band * 0.5f, h);
    g.ResetClip();
  }
  g.Flush(Gdiplus::FlushIntentionSync);
  return ToRgba(bitmap, 1.0f, rgba, width, height);
}

// A trophy cup (bowl, handles, stem, base) in a square of `size` at (x, y), bronze (or platinum).
void DrawCup(Gdiplus::Graphics& g, float x, float y, float size, bool platinum) {
  const float u = size / 16.0f;
  Gdiplus::GraphicsPath cup;
  // Bowl: flat rim, round bottom.
  cup.AddLine(x + 3 * u, y + 1 * u, x + 13 * u, y + 1 * u);
  cup.AddBezier(x + 13 * u, y + 1 * u, x + 13 * u, y + 7 * u, x + 11 * u, y + 9.5f * u, x + 8 * u, y + 9.5f * u);
  cup.AddBezier(x + 8 * u, y + 9.5f * u, x + 5 * u, y + 9.5f * u, x + 3 * u, y + 7 * u, x + 3 * u, y + 1 * u);
  cup.CloseFigure();
  cup.AddRectangle(Gdiplus::RectF(x + 7 * u, y + 9 * u, 2 * u, 3 * u));         // stem
  cup.AddRectangle(Gdiplus::RectF(x + 4.5f * u, y + 12 * u, 7 * u, 1.6f * u));  // foot
  cup.AddRectangle(Gdiplus::RectF(x + 3.5f * u, y + 13.6f * u, 9 * u, 1.4f * u));
  Gdiplus::LinearGradientBrush metal(Gdiplus::PointF(x, y), Gdiplus::PointF(x + size, y + size),
                                     platinum ? Gdiplus::Color(255, 200, 206, 218) : Gdiplus::Color(255, 236, 170, 110),
                                     platinum ? Gdiplus::Color(255, 72, 78, 94) : Gdiplus::Color(255, 140, 78, 36));
  g.FillPath(&metal, &cup);
  // Handles.
  Gdiplus::Pen handle(platinum ? Gdiplus::Color(255, 96, 102, 118) : Gdiplus::Color(255, 196, 120, 64), 1.3f * u);
  g.DrawArc(&handle, x + 0.6f * u, y + 2 * u, 4.4f * u, 4.6f * u, 90.0f, 180.0f);
  g.DrawArc(&handle, x + 11 * u, y + 2 * u, 4.4f * u, 4.6f * u, 270.0f, 180.0f);
}

// The PS3 trophy notification: a dark rounded box, the square icon on the left, a bronze trophy and
// "You have earned a trophy." on the first line, the name below. Fades in and out. The platinum one
// (achievement 141): a light silver box, dark text, "You have earned a Platinum Trophy.", its own sound.
bool RenderTrophy(const ToastText& toast, float scale, float age, std::vector<uint8_t>& rgba, uint32_t& width,
                  uint32_t& height) {
  const float s = std::max(0.5f, scale);
  const float h = std::round(64.0f * s), pad = 8.0f * s, icon = h - 2.0f * pad;
  const float cup = 15.0f * s;

  Gdiplus::FontFamily family(L"Segoe UI");
  Gdiplus::Font small_font(&family, 12.5f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
  Gdiplus::Font name_font(&family, 15.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
  const std::wstring line1 = toast.platinum ? L"You have earned a Platinum Trophy." : L"You have earned a trophy.";
  const std::wstring name = Wide(toast.label);

  Gdiplus::Bitmap probe(1, 1, PixelFormat32bppARGB);
  Gdiplus::Graphics measure(&probe);
  measure.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
  Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
  auto text_width = [&](const std::wstring& text, const Gdiplus::Font& font) {
    Gdiplus::RectF box;
    measure.MeasureString(text.c_str(), int(text.size()), &font, Gdiplus::PointF(0, 0), &format, &box);
    return box.Width;
  };
  const float text_x = pad + icon + 10.0f * s;
  const float text_w = std::max(cup + 5.0f * s + text_width(line1, small_font), text_width(name, name_font));
  const float w = std::round(std::max(290.0f * s, text_x + text_w + 14.0f * s));

  const int32_t bw = int32_t(w) + 2, bh = int32_t(h) + 2;
  Gdiplus::Bitmap bitmap(bw, bh, PixelFormat32bppARGB);
  Gdiplus::Graphics g(&bitmap);
  g.Clear(Gdiplus::Color(0, 0, 0, 0));
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
  g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
  g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

  // Box: dark grey, a little lighter at the top, a thin light edge, rounded corners.
  const float x0 = 1.0f, y0 = 1.0f, r = 7.0f * s;
  Gdiplus::GraphicsPath box;
  box.AddArc(x0, y0, 2 * r, 2 * r, 180.0f, 90.0f);
  box.AddArc(x0 + w - 2 * r, y0, 2 * r, 2 * r, 270.0f, 90.0f);
  box.AddArc(x0 + w - 2 * r, y0 + h - 2 * r, 2 * r, 2 * r, 0.0f, 90.0f);
  box.AddArc(x0, y0 + h - 2 * r, 2 * r, 2 * r, 90.0f, 90.0f);
  box.CloseFigure();
  // Platinum: a light silver box with dark text.
  const bool platinum = toast.platinum;
  Gdiplus::LinearGradientBrush fill(Gdiplus::PointF(0, y0), Gdiplus::PointF(0, y0 + h),
                                    platinum ? Gdiplus::Color(245, 236, 238, 243) : Gdiplus::Color(235, 58, 58, 62),
                                    platinum ? Gdiplus::Color(245, 168, 173, 184) : Gdiplus::Color(235, 18, 18, 20));
  g.FillPath(&fill, &box);
  Gdiplus::Pen edge(platinum ? Gdiplus::Color(255, 255, 255, 255) : Gdiplus::Color(170, 150, 150, 155),
                    std::max(1.0f, s) * (platinum ? 1.5f : 1.0f));
  g.DrawPath(&edge, &box);

  // Icon: square, a thin dark frame.
  const float ix = x0 + pad, iy = y0 + pad;
  Gdiplus::Bitmap* png = toast.icon_path.empty() ? nullptr : Icon(toast.icon_path);
  if (png) {
    g.DrawImage(png, Gdiplus::RectF(ix, iy, icon, icon));
  } else {
    Gdiplus::SolidBrush grey(Gdiplus::Color(255, 90, 90, 90));
    g.FillRectangle(&grey, ix, iy, icon, icon);
  }
  Gdiplus::Pen frame(Gdiplus::Color(200, 0, 0, 0), std::max(1.0f, s));
  g.DrawRectangle(&frame, ix, iy, icon, icon);

  // Text: two lines centred in the box's height.
  const float line1_h = small_font.GetHeight(&g), name_h = name_font.GetHeight(&g);
  const float top = y0 + (h - (line1_h + 2.0f * s + name_h)) * 0.5f;
  DrawCup(g, x0 + text_x, top + (line1_h - cup) * 0.5f, cup, toast.platinum);
  Gdiplus::SolidBrush light(platinum ? Gdiplus::Color(255, 52, 56, 66) : Gdiplus::Color(255, 225, 225, 228));
  Gdiplus::SolidBrush white(platinum ? Gdiplus::Color(255, 18, 20, 26) : Gdiplus::Color(255, 255, 255, 255));
  g.DrawString(line1.c_str(), int(line1.size()), &small_font,
               Gdiplus::PointF(std::floor(x0 + text_x + cup + 5.0f * s), std::floor(top)), &format, &light);
  g.DrawString(name.c_str(), int(name.size()), &name_font,
               Gdiplus::PointF(std::floor(x0 + text_x), std::floor(top + line1_h + 2.0f * s)), &format, &white);
  g.Flush(Gdiplus::FlushIntentionSync);
  return ToRgba(bitmap, TrophyAlpha(age), rgba, width, height);
}

// ui.achievement_sound, ui.achievement_sound_file (a WAV of the player's choice, for both looks) or the
// look's own sound at ui.achievement_sound_volume. PlaySound reads the image while it plays: kept here.
void PlayWav(std::vector<uint8_t> (*synthesize)(double), std::vector<uint8_t>& wav, double& wav_volume) {
  if (SettingText("ui.achievement_sound") == "false") return;
  const std::string file = SettingText("ui.achievement_sound_file");
  if (!file.empty()) {
    PlaySoundW(Wide(file).c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
    return;
  }
  double volume = 0.6;
  try {
    const std::string text = SettingText("ui.achievement_sound_volume");
    if (!text.empty()) volume = std::stod(text);
  } catch (...) {
  }
  if (volume != wav_volume) {
    PlaySoundW(nullptr, nullptr, 0);
    wav = synthesize(volume);
    wav_volume = volume;
  }
  PlaySoundW(reinterpret_cast<LPCWSTR>(wav.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

}  // namespace

bool RenderToastBitmap(const ToastText& toast, float scale, float age, std::vector<uint8_t>& rgba, uint32_t& width,
                       uint32_t& height) {
  if (!StartGdiplus()) return false;
  return toast.playstation ? RenderTrophy(toast, scale, age, rgba, width, height)
                           : RenderSlide(toast, scale, age, rgba, width, height);
}

bool ToastAnimating(const ToastText& toast, float age) {
  if (toast.playstation) return age < kTrophyFadeIn || age > kToastSeconds - kTrophyFadeOut;
  return age < kSlideAnimated;
}

bool PlaceToast(const ToastText& toast, float age, uint32_t swapWidth, uint32_t swapHeight, uint32_t width,
                uint32_t height, int32_t& x, int32_t& y) {
  const float scale = float(swapHeight) / 720.0f;
  if (toast.playstation) {  // top right, inside the title-safe area
    x = std::max(0, int32_t(swapWidth) - int32_t(width) - int32_t(std::lround(56.0f * scale)));
    y = int32_t(std::lround(36.0f * scale));
    return TrophyAlpha(age) > 0.0f;
  }
  // At rest the bar's bottom is 40 px (720p) above the window's bottom edge; hidden it is just below it.
  const float rest = float(swapHeight) - float(height) - 40.0f * scale;
  x = std::max(0, (int32_t(swapWidth) - int32_t(width)) / 2);
  y = int32_t(std::lround(rest + (float(swapHeight) - rest) * (1.0f - SlideShown(age))));
  return y < int32_t(swapHeight);
}

namespace {

// The sounds play on a thread of their own: the first PlaySound of a process loads the audio stack and
// opens the output device, which took up to ~2 s on some laptops (a sleeping device, Bluetooth). Called
// from the presenting thread, that stalled the game (its thread waits for the presenter each frame).
enum class SoundJob { kChime, kTrophy, kPlatinum, kWarm };
struct SoundThread {
  std::mutex mutex;
  std::condition_variable wake;
  std::deque<SoundJob> jobs;
};

void RunSoundJob(SoundJob job) {
  static std::vector<uint8_t> chime, trophy, platinum;
  static double chime_volume = -1.0, trophy_volume = -1.0, platinum_volume = -1.0;
  switch (job) {
    case SoundJob::kPlatinum: PlayWav(SynthesizePlatinum, platinum, platinum_volume); break;
    case SoundJob::kTrophy: PlayWav(SynthesizeTrophy, trophy, trophy_volume); break;
    case SoundJob::kChime: PlayWav(SynthesizeChime, chime, chime_volume); break;
    case SoundJob::kWarm: {
      // 50 ms of silence, played to the end: the audio stack and the device are open afterwards.
      if (SettingText("ui.achievement_sound") == "false") break;
      std::vector<uint8_t> silence = Wav(std::vector<double>(2205, 0.0), 0.0);
      PlaySoundW(reinterpret_cast<LPCWSTR>(silence.data()), nullptr, SND_MEMORY | SND_SYNC | SND_NODEFAULT);
      break;
    }
  }
}

// Never destroyed (the thread runs until the process ends, like the renderer's other workers).
SoundThread& Sounds() {
  static SoundThread* sounds = [] {
    auto* t = new SoundThread;
    std::thread([t] {
      for (;;) {
        SoundJob job;
        {
          std::unique_lock lock(t->mutex);
          t->wake.wait(lock, [t] { return !t->jobs.empty(); });
          job = t->jobs.front();
          t->jobs.pop_front();
        }
        RunSoundJob(job);
      }
    }).detach();
    return t;
  }();
  return *sounds;
}

void QueueSound(SoundJob job) {
  SoundThread& t = Sounds();
  {
    std::lock_guard lock(t.mutex);
    if (t.jobs.size() >= 8) return;
    t.jobs.push_back(job);
  }
  t.wake.notify_one();
}

}  // namespace

void PlayToastSound(const ToastText& toast) {
  QueueSound(toast.playstation && toast.platinum ? SoundJob::kPlatinum
             : toast.playstation                ? SoundJob::kTrophy
                                                : SoundJob::kChime);
}

void PrewarmToasts() {
  QueueSound(SoundJob::kWarm);
  // GDI+ and its fonts set up once off the presenting thread: one picture of each look at rest (no icon,
  // so the presenter's icon cache is not touched from here).
  std::thread([] {
    if (!StartGdiplus()) return;
    for (const bool playstation : {false, true}) {
      ToastText toast;
      toast.label = "Achievement";
      toast.description = "Achievement";
      toast.gamerscore = 10;
      toast.playstation = playstation;
      std::vector<uint8_t> rgba;
      uint32_t width = 0, height = 0;
      RenderToastBitmap(toast, 1.5f, kToastRestAge, rgba, width, height);
    }
  }).detach();
}

}  // namespace gbmp::nr
