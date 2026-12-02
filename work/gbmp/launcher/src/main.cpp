// gbmp_launcher - settings and profile launcher for GBReconnected.exe.
//
// A separate exe next to GBReconnected.exe: it keeps its settings in user_data\settings.toml and starts the
// game with them as --setting=value arguments, so GBReconnected.exe and its .bat files keep working without
// it (GBReconnected.toml, the command line). Window and input: SDL3 (the SDK's build); drawing: Dear ImGui
// with Direct3D 11 (the SDK builds SDL3 without its 2D renderer).
//
// The same file builds GBReconnected_Setup.exe (GBMP_SETUP): the installer of the game files (setup.h).
//   GBReconnected_Setup.exe [--source <iso or folder>] [--update <TU package or .xexp>] [--install]
//
// usage: GBReconnected_Launcher.exe [--data <folder>] [--tab <graphics|network|profile|game|input|theme>] [--play]
//                          [--build-shaders]
//   --data: another user_data folder (e.g. a second test profile); --tab: tab shown first;
//   --play: start the game with the saved settings at once (shortcuts; builds the shader cache first when
//   the native renderer needs it); --build-shaders: (re)build the native renderer's shader cache at once

#include "gfx.h"
#include "../../src/gbmp_names.h"
#include "i18n.h"
#include "settings.h"
#ifdef GBMP_SETUP
#include "setup.h"
#else
#include "ui.h"
#endif

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <d3d11.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_sdl3.h>

#include <cstdint>
#include <filesystem>
#include <string>

namespace {

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swapchain = nullptr;
ID3D11RenderTargetView* g_rtv = nullptr;

void CreateTarget() {
  ID3D11Texture2D* back = nullptr;
  if (SUCCEEDED(g_swapchain->GetBuffer(0, IID_PPV_ARGS(&back)))) {
    g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
    back->Release();
  }
}

void ReleaseTarget() {
  if (g_rtv) g_rtv->Release();
  g_rtv = nullptr;
}

bool CreateDevice(HWND hwnd) {
  DXGI_SWAP_CHAIN_DESC sd{};
  sd.BufferCount = 2;
  sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.OutputWindow = hwnd;
  sd.SampleDesc.Count = 1;
  sd.Windowed = TRUE;
  sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
  D3D_FEATURE_LEVEL got{};
  HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION,
                                             &sd, &g_swapchain, &g_device, &got, &g_context);
  if (FAILED(hr))  // no usable GPU driver: software rasterizer
    hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd,
                                       &g_swapchain, &g_device, &got, &g_context);
  if (FAILED(hr)) return false;
  CreateTarget();
  return true;
}

void DestroyDevice() {
  ReleaseTarget();
  if (g_swapchain) g_swapchain->Release();
  if (g_context) g_context->Release();
  if (g_device) g_device->Release();
}

float g_clear[4] = {0.09f, 0.10f, 0.11f, 1};
ImVec4 g_accent, g_title;
ImFont* g_header = nullptr;
ImFont* g_header_bold = nullptr;

void Style(float scale) {
  ImGui::StyleColorsDark();
  ImGuiStyle& st = ImGui::GetStyle();
  st.WindowRounding = 0;
  st.FrameRounding = 4;
  st.GrabRounding = 4;
  st.TabRounding = 4;
  st.PopupRounding = 4;
  st.FramePadding = ImVec2(8, 5);
  st.ItemSpacing = ImVec2(9, 7);
  launcher::ApplyColorScheme("ps3");
  st.ScaleAllSizes(scale);
}

}  // namespace

// fonts/*.ttf, embedded by CMakeLists.txt (cmake/embed_file.cmake): the text font, and the launcher's header.
extern const uint8_t g_font_plex[];
extern const size_t g_font_plex_size;
#ifndef GBMP_SETUP
extern const uint8_t g_font_oswald_medium[];
extern const size_t g_font_oswald_medium_size;
extern const uint8_t g_font_oswald_bold[];
extern const size_t g_font_oswald_bold_size;
#endif

namespace launcher {

void ApplyColorScheme(const std::string& scheme) {
  // PS3: dark blue with a light-blue accent and gold; Xbox 360: dark grey-green with the console's green.
  const bool xbox = scheme == "xbox";
  auto rgb = [](int r, int g, int b, float a = 1.0f) { return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a); };
  const ImVec4 bg = xbox ? rgb(20, 23, 20) : rgb(9, 12, 17);
  const ImVec4 panel = xbox ? rgb(30, 35, 30) : rgb(15, 21, 29);
  const int ar = xbox ? 92 : 72, ag = xbox ? 194 : 184, ab = xbox ? 30 : 255;  // #5CC21E / #48B8FF
  auto accent = [&](float a) { return rgb(ar, ag, ab, a); };
  ImVec4* c = ImGui::GetStyle().Colors;
  c[ImGuiCol_Text] = rgb(230, 237, 240);
  c[ImGuiCol_TextDisabled] = rgb(128, 138, 145);
  c[ImGuiCol_WindowBg] = bg;
  c[ImGuiCol_ChildBg] = bg;
  c[ImGuiCol_PopupBg] = ImVec4(panel.x, panel.y, panel.z, 0.98f);
  c[ImGuiCol_Border] = accent(0.25f);
  c[ImGuiCol_FrameBg] = xbox ? rgb(40, 46, 40) : rgb(24, 32, 44);
  c[ImGuiCol_FrameBgHovered] = accent(0.22f);
  c[ImGuiCol_FrameBgActive] = accent(0.32f);
  c[ImGuiCol_TitleBg] = panel;
  c[ImGuiCol_TitleBgActive] = panel;
  c[ImGuiCol_Button] = xbox ? rgb(42, 50, 42) : rgb(26, 38, 54);
  c[ImGuiCol_ButtonHovered] = accent(0.35f);
  c[ImGuiCol_ButtonActive] = accent(0.50f);
  c[ImGuiCol_Header] = accent(0.20f);
  c[ImGuiCol_HeaderHovered] = accent(0.32f);
  c[ImGuiCol_HeaderActive] = accent(0.45f);
  c[ImGuiCol_CheckMark] = accent(1.0f);
  c[ImGuiCol_SliderGrab] = accent(0.85f);
  c[ImGuiCol_SliderGrabActive] = accent(1.0f);
  c[ImGuiCol_Separator] = accent(0.25f);
  c[ImGuiCol_Tab] = xbox ? rgb(36, 44, 36) : rgb(22, 32, 46);
  c[ImGuiCol_TabHovered] = accent(0.45f);
  c[ImGuiCol_TabSelected] = xbox ? rgb(48, 110, 34) : rgb(30, 86, 128);
  c[ImGuiCol_TabSelectedOverline] = xbox ? accent(1.0f) : rgb(232, 179, 58);
  c[ImGuiCol_TableHeaderBg] = accent(0.12f);
  c[ImGuiCol_TableRowBgAlt] = rgb(255, 255, 255, 0.03f);
  c[ImGuiCol_PlotHistogram] = accent(0.60f);
  c[ImGuiCol_NavCursor] = accent(1.0f);
  g_accent = xbox ? rgb(46, 140, 30) : rgb(196, 143, 30);  // Play: Xbox green / PS3 gold
  g_title = xbox ? rgb(140, 220, 90) : rgb(232, 179, 58);
  g_clear[0] = bg.x;
  g_clear[1] = bg.y;
  g_clear[2] = bg.z;
}

ImVec4 AccentColor() { return g_accent; }
ImVec4 TitleColor() { return g_title; }
ImFont* HeaderFont() { return g_header; }
ImFont* HeaderBoldFont() { return g_header_bold; }

ImTextureID CreateTextureRGBA(const unsigned char* pixels, int width, int height) {
  D3D11_TEXTURE2D_DESC d{};
  d.Width = static_cast<UINT>(width);
  d.Height = static_cast<UINT>(height);
  d.MipLevels = 1;
  d.ArraySize = 1;
  d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  d.SampleDesc.Count = 1;
  d.Usage = D3D11_USAGE_IMMUTABLE;
  d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  D3D11_SUBRESOURCE_DATA init{pixels, static_cast<UINT>(width * 4), 0};
  ID3D11Texture2D* tex = nullptr;
  if (FAILED(g_device->CreateTexture2D(&d, &init, &tex))) return 0;
  ID3D11ShaderResourceView* srv = nullptr;
  g_device->CreateShaderResourceView(tex, nullptr, &srv);
  tex->Release();
  return reinterpret_cast<ImTextureID>(srv);
}

void DestroyTexture(ImTextureID texture) {
  if (texture) reinterpret_cast<ID3D11ShaderResourceView*>(texture)->Release();
}

}  // namespace launcher

int main(int argc, char** argv) {
  std::filesystem::path data;
  std::string tab;
  bool play = false, build_shaders = false, first_run = false, install = false;
  std::filesystem::path source, update;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--play") play = true;
    if (std::string(argv[i]) == "--build-shaders") build_shaders = true;
    if (std::string(argv[i]) == "--first-run") first_run = true;
    if (std::string(argv[i]) == "--install") install = true;
  }
  auto u8path = [](const char* a) { return std::filesystem::path(reinterpret_cast<const char8_t*>(a)); };
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--data") data = u8path(argv[i + 1]);
    if (std::string(argv[i]) == "--tab") tab = argv[i + 1];
    if (std::string(argv[i]) == "--source") source = u8path(argv[i + 1]);
    if (std::string(argv[i]) == "--update") update = u8path(argv[i + 1]);
  }
  launcher::Paths paths = launcher::MakePaths(data);

#ifdef GBMP_SETUP
  const char* title = "Ghostbusters Reconnected " GBR_VERSION_STRING " - setup";
  const int width = 820, height = 600;
#else
  const char* title = gbmp::names::kTitle;
  const int width = 980, height = 760;
#endif
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, SDL_GetError(), nullptr);
    return 1;
  }
  float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
  if (scale <= 0) scale = 1.0f;
  SDL_Window* window = SDL_CreateWindow(title, static_cast<int>(width * scale), static_cast<int>(height * scale),
                                        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
  HWND hwnd = window ? static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                                                SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr))
                     : nullptr;
  if (!hwnd || !CreateDevice(hwnd)) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, "Cannot create the Direct3D 11 device.", window);
    return 1;
  }
  SDL_SetWindowMinimumSize(window, static_cast<int>(720 * scale), static_cast<int>(520 * scale));
  SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  SDL_ShowWindow(window);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  Style(scale);
  // IBM Plex Sans (embedded; Latin and Cyrillic, for a Russian translation); Segoe UI merged in for the
  // characters it lacks.
  {
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    ImFont* text = io.Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(g_font_plex), static_cast<int>(g_font_plex_size),
                                                  17.0f * scale, &cfg);
    const char* fallback = "C:\\Windows\\Fonts\\segoeui.ttf";
    if (text && std::filesystem::exists(fallback)) {
      ImFontConfig merge;
      merge.MergeMode = true;
      io.Fonts->AddFontFromFileTTF(fallback, 17.0f * scale, &merge);
    }
    if (!text) io.Fonts->AddFontDefault();
  }
#ifndef GBMP_SETUP
  {
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    g_header = io.Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(g_font_oswald_medium),
                                              static_cast<int>(g_font_oswald_medium_size), 16.0f * scale, &cfg);
    g_header_bold = io.Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(g_font_oswald_bold),
                                                   static_cast<int>(g_font_oswald_bold_size), 32.0f * scale, &cfg);
  }
#endif
  ImGui_ImplSDL3_InitForD3D(window);
  ImGui_ImplDX11_Init(g_device, g_context);

  {
#ifdef GBMP_SETUP
    launcher::SetupApp app(paths.exe_dir, window, source, update, install);
    (void)play, (void)build_shaders, (void)first_run;
#else
    launcher::App app(paths, window, tab, play, build_shaders, first_run);
#endif
    bool running = true;
    while (running) {
      SDL_Event e;
      // Idle while minimized (the game is running).
      if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) SDL_WaitEventTimeout(nullptr, 500);
      while (SDL_PollEvent(&e)) {
        ImGui_ImplSDL3_ProcessEvent(&e);
        if (e.type == SDL_EVENT_QUIT) running = false;
        if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(window)) running = false;
        if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED && e.window.windowID == SDL_GetWindowID(window)) {
          ReleaseTarget();
          g_swapchain->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0);
          CreateTarget();
        }
      }
      if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
        ImGui_ImplDX11_NewFrame();  // keep the game watch running while minimized
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        if (!app.Frame()) running = false;
        ImGui::EndFrame();
        continue;
      }
      ImGui_ImplDX11_NewFrame();
      ImGui_ImplSDL3_NewFrame();
      ImGui::NewFrame();
      if (!app.Frame()) running = false;
      ImGui::Render();
      const float* clear = g_clear;
      g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
      g_context->ClearRenderTargetView(g_rtv, clear);
      ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
      g_swapchain->Present(1, 0);
    }
#ifndef GBMP_SETUP
    app.SaveIfChanged();
#endif
  }

  ImGui_ImplDX11_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  DestroyDevice();
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
