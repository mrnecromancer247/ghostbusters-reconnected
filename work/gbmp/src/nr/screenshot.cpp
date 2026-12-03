// gbmp - F12 screenshots: written by Windows Imaging Component (PNG, JPEG, BMP) on a thread of their own,
// so the game does not wait for the encoding.
#include "screenshot.h"

#include <rex/logging/log_category.h>
#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace gbmp::nr {
namespace {

std::filesystem::path g_dir;
std::mutex g_mutex;  // one screenshot written at a time

constexpr const char* kFormatFile = "screenshot_format.txt";
constexpr const char* kFormatText =
    "# Ghostbusters Reconnected: screenshots of the game window, taken with F12 into this folder.\n"
    "# The game's picture at the window's size (up to the F8 menu's Resolution), without the\n"
    "# overlays (FPS counter, F8 menu, notices).\n"
    "#\n"
    "# format: png, jpeg or bmp\n"
    "#   png  - lossless, about 1-2 MB at 720p, 4-6 MB at 1440p\n"
    "#   jpeg - small, a few hundred KB (jpeg_quality below)\n"
    "#   bmp  - uncompressed, 2.7 MB at 720p, 11 MB at 1440p\n"
    "format = jpeg\n"
    "\n"
    "# jpeg_quality: 1..100 (jpeg only)\n"
    "jpeg_quality = 95\n";

struct Choice {
  std::string format = "jpeg";
  int quality = 95;
};

std::string Trim(std::string s) {
  const auto notSpace = [](unsigned char c) { return !std::isspace(c) && c != '"' && c != '\''; };
  s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
  s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
  return s;
}

// Read at every screenshot: a change applies to the next one.
Choice ReadChoice() {
  Choice c;
  std::ifstream in(g_dir / kFormatFile);
  std::string line;
  while (std::getline(in, line)) {
    if (const auto hash = line.find('#'); hash != std::string::npos) line.resize(hash);
    const auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string key = Trim(line.substr(0, eq)), value = Trim(line.substr(eq + 1));
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
    if (key == "format") {
      if (value == "jpg") value = "jpeg";
      if (value == "png" || value == "jpeg" || value == "bmp") c.format = value;
    } else if (key == "jpeg_quality") {
      c.quality = std::clamp(std::atoi(value.c_str()), 1, 100);
    }
  }
  return c;
}

std::filesystem::path NewPath(const std::string& extension) {
  const std::time_t now = std::time(nullptr);
  std::tm local = {};
  localtime_s(&local, &now);
  char stamp[64];
  std::strftime(stamp, sizeof(stamp), "GBReconnected_%Y-%m-%d_%H-%M-%S", &local);
  std::filesystem::path path = g_dir / (std::string(stamp) + "." + extension);
  for (int n = 2; std::filesystem::exists(path) && n < 100; n++)
    path = g_dir / (std::string(stamp) + "_" + std::to_string(n) + "." + extension);
  return path;
}

bool Encode(const std::filesystem::path& path, const Choice& choice, const std::vector<uint8_t>& bgr, uint32_t width,
            uint32_t height) {
  IWICImagingFactory* factory = nullptr;
  IWICStream* stream = nullptr;
  IWICBitmapEncoder* encoder = nullptr;
  IWICBitmapFrameEncode* frame = nullptr;
  IPropertyBag2* options = nullptr;
  const GUID container = choice.format == "jpeg" ? GUID_ContainerFormatJpeg
                         : choice.format == "bmp" ? GUID_ContainerFormatBmp
                                                  : GUID_ContainerFormatPng;
  WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat24bppBGR;
  HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
  if (SUCCEEDED(hr)) hr = factory->CreateStream(&stream);
  if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path.wstring().c_str(), GENERIC_WRITE);
  if (SUCCEEDED(hr)) hr = factory->CreateEncoder(container, nullptr, &encoder);
  if (SUCCEEDED(hr)) hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
  if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, &options);
  if (SUCCEEDED(hr) && options && choice.format == "jpeg") {
    PROPBAG2 name = {};
    name.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
    VARIANT value;
    VariantInit(&value);
    value.vt = VT_R4;
    value.fltVal = float(choice.quality) / 100.0f;
    options->Write(1, &name, &value);
  }
  if (SUCCEEDED(hr)) hr = frame->Initialize(options);
  if (SUCCEEDED(hr)) hr = frame->SetSize(width, height);
  if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&pixelFormat);
  if (SUCCEEDED(hr) && pixelFormat != GUID_WICPixelFormat24bppBGR) hr = E_FAIL;
  if (SUCCEEDED(hr))
    hr = frame->WritePixels(height, width * 3, UINT(bgr.size()), const_cast<BYTE*>(bgr.data()));
  if (SUCCEEDED(hr)) hr = frame->Commit();
  if (SUCCEEDED(hr)) hr = encoder->Commit();
  for (IUnknown* object : {static_cast<IUnknown*>(options), static_cast<IUnknown*>(frame),
                           static_cast<IUnknown*>(encoder), static_cast<IUnknown*>(stream),
                           static_cast<IUnknown*>(factory)})
    if (object) object->Release();
  if (FAILED(hr)) {
    std::error_code ec;
    std::filesystem::remove(path, ec);
    REXLOG_WARN("gbmp-nr: screenshot {} not written (0x{:08X})", path.string(), uint32_t(hr));
  }
  return SUCCEEDED(hr);
}

}  // namespace

void SetScreenshotDir(const std::filesystem::path& dir) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    REXLOG_WARN("gbmp-nr: no screenshot folder {}: {}", dir.string(), ec.message());
    return;
  }
  if (!std::filesystem::exists(dir / kFormatFile)) {
    std::ofstream out(dir / kFormatFile, std::ios::binary);
    out << kFormatText;
  }
  g_dir = dir;
}

bool ScreenshotsEnabled() { return !g_dir.empty(); }

void SaveScreenshot(std::vector<uint8_t> pixels, uint32_t width, uint32_t height, uint32_t rowPitch, bool wide,
                    std::vector<uint16_t> gamma) {
  if (g_dir.empty() || !width || !height) return;
  std::thread([pixels = std::move(pixels), width, height, rowPitch, wide, gamma = std::move(gamma)] {
    std::lock_guard lock(g_mutex);
    const auto start = std::chrono::steady_clock::now();
    // The display gamma as the present shader applies it (8-bit index; the table's top 8 bits out).
    uint8_t lut[3][256];
    for (int c = 0; c < 3; c++)
      for (int i = 0; i < 256; i++)
        lut[c][i] = gamma.size() == 768 ? uint8_t(gamma[size_t(c) * 256 + i] >> 8) : uint8_t(i);
    const uint32_t texel = wide ? 8 : 4;
    std::vector<uint8_t> bgr(size_t(width) * height * 3);
    for (uint32_t y = 0; y < height; y++) {
      const uint8_t* row = pixels.data() + size_t(y) * rowPitch * texel;
      uint8_t* out = bgr.data() + size_t(y) * width * 3;
      for (uint32_t x = 0; x < width; x++) {
        const uint8_t* at = row + size_t(x) * texel;
        for (int c = 0; c < 3; c++) {
          const uint8_t v = wide ? at[c * 2 + 1] : at[c];
          out[x * 3 + (2 - c)] = lut[c][v];  // RGB in, BGR out
        }
      }
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const Choice choice = ReadChoice();
    const std::filesystem::path path = NewPath(choice.format == "jpeg" ? "jpg" : choice.format);
    if (Encode(path, choice, bgr, width, height)) {
      std::error_code ec;
      const auto bytes = std::filesystem::file_size(path, ec);
      REXLOG_INFO("gbmp-nr: screenshot {} ({}x{}, {:.1f} MB, {:.0f} ms)", path.filename().string(), width, height,
                  bytes / 1048576.0,
                  std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    if (SUCCEEDED(com)) CoUninitialize();
  }).detach();
}

}  // namespace gbmp::nr
