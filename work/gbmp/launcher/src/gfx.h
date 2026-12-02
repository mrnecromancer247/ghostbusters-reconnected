// gbmp_launcher - textures for the UI renderer (Direct3D 11, main.cpp). The SDK builds SDL3 without
// its 2D renderer (SDL_RENDER OFF), so the launcher draws Dear ImGui with Direct3D 11 into the SDL
// window.
#pragma once

#include <imgui.h>

#include <string>

namespace launcher {

/** Creates a texture from 8-bit RGBA pixels; 0 on failure. */
ImTextureID CreateTextureRGBA(const unsigned char* pixels, int width, int height);
void DestroyTexture(ImTextureID texture);

/** Colours of the window: "ps3" (dark blue, PS3 theme) or "xbox" (green, Xbox 360 theme). */
void ApplyColorScheme(const std::string& scheme);
/** Accent colours of the current scheme: the Play button and the header's "GHOSTBUSTERS". */
ImVec4 AccentColor();
ImVec4 TitleColor();

/** Fonts of the header (Oswald, embedded in the launcher; null in the setup, which has no header). */
ImFont* HeaderFont();
ImFont* HeaderBoldFont();

}  // namespace launcher
