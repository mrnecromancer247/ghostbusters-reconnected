// gbmp - native renderer: the picture of an achievement toast (video.cpp shows it at the top centre).
// GDI for the text (as the FPS counter), GDI+ for the icon PNG (metadata\icons\<id>.png).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "nr.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

#include <windows.h>
#include <objidl.h>  // IStream, PROPID (windows.h is lean here)
namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>

#pragma comment(lib, "gdiplus.lib")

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

}  // namespace

bool RenderToastBitmap(const ToastText& toast, uint32_t scale, std::vector<uint8_t>& rgba, uint32_t& width,
                       uint32_t& height) {
  const int32_t s = int32_t((std::max)(1u, scale));
  const int32_t w = kToastWidth * s, h = kToastHeight * s;
  BITMAPINFO info = {};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = w;
  info.bmiHeader.biHeight = -h;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bitmap = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
  if (!bitmap || !bits) {
    if (dc) DeleteDC(dc);
    return false;
  }
  HGDIOBJ old_bitmap = SelectObject(dc, bitmap);
  RECT all = {0, 0, w, h};
  HBRUSH background = CreateSolidBrush(RGB(22, 22, 28));
  FillRect(dc, &all, background);
  DeleteObject(background);
  RECT bar = {0, 0, 4 * s, h};  // accent on the left, the F8 menu's green
  HBRUSH accent = CreateSolidBrush(RGB(120, 230, 130));
  FillRect(dc, &bar, accent);
  DeleteObject(accent);

  // Icon, 64 x 64 at 1x.
  const int32_t pad = 10 * s, icon = 64 * s;
  int32_t text_x = pad + 4 * s;
  if (!toast.icon_path.empty() && StartGdiplus()) {
    Gdiplus::Bitmap png(Wide(toast.icon_path).c_str());
    if (png.GetLastStatus() == Gdiplus::Ok && png.GetWidth() > 0) {
      Gdiplus::Graphics g(dc);
      g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
      g.DrawImage(&png, pad + 4 * s, (h - icon) / 2, icon, icon);
      text_x = pad + 4 * s + icon + pad;
    }
  }

  auto font = [&](int32_t size, int weight) {
    return CreateFontW(-size * s, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
  };
  HFONT small_font = font(13, FW_NORMAL), title_font = font(18, FW_SEMIBOLD);
  SetBkMode(dc, TRANSPARENT);
  HGDIOBJ old_font = SelectObject(dc, small_font);
  const int32_t right = w - pad;
  std::wstring head = L"Achievement unlocked";
  if (toast.gamerscore) head += L"  ·  " + std::to_wstring(toast.gamerscore) + L"G";
  SetTextColor(dc, RGB(120, 230, 130));
  RECT r1 = {text_x, 9 * s, right, 27 * s};
  DrawTextW(dc, head.c_str(), int(head.size()), &r1, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
  SelectObject(dc, title_font);
  SetTextColor(dc, RGB(240, 240, 245));
  const std::wstring label = Wide(toast.label);
  RECT r2 = {text_x, 27 * s, right, 51 * s};
  DrawTextW(dc, label.c_str(), int(label.size()), &r2, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
  SelectObject(dc, small_font);
  SetTextColor(dc, RGB(190, 190, 200));
  const std::wstring desc = Wide(toast.description);
  RECT r3 = {text_x, 53 * s, right, h - 4 * s};
  DrawTextW(dc, desc.c_str(), int(desc.size()), &r3, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
  GdiFlush();

  width = uint32_t(w);
  height = uint32_t(h);
  rgba.resize(size_t(w) * h * 4);
  const uint8_t* src = static_cast<const uint8_t*>(bits);
  for (size_t i = 0; i < size_t(w) * h; i++) {
    rgba[i * 4 + 0] = src[i * 4 + 2];
    rgba[i * 4 + 1] = src[i * 4 + 1];
    rgba[i * 4 + 2] = src[i * 4 + 0];
    rgba[i * 4 + 3] = 235;
  }
  SelectObject(dc, old_font);
  SelectObject(dc, old_bitmap);
  DeleteObject(small_font);
  DeleteObject(title_font);
  DeleteObject(bitmap);
  DeleteDC(dc);
  return true;
}

}  // namespace gbmp::nr
