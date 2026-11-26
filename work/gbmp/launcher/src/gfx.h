// gbmp_launcher - textures for the UI renderer (Direct3D 11, main.cpp). The SDK builds SDL3 without
// its 2D renderer (SDL_RENDER OFF), so the launcher draws Dear ImGui with Direct3D 11 into the SDL
// window.
#pragma once

#include <imgui.h>

namespace launcher {

/** Creates a texture from 8-bit RGBA pixels; 0 on failure. */
ImTextureID CreateTextureRGBA(const unsigned char* pixels, int width, int height);
void DestroyTexture(ImTextureID texture);

}  // namespace launcher
