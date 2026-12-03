// gbmp - F12 screenshots of the native renderer's picture into <exe dir>\ScreenShots.
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace gbmp::nr {

// The folder (made with its screenshot_format.txt when missing).
void SetScreenshotDir(const std::filesystem::path& dir);
bool ScreenshotsEnabled();

// A picture read back from the GPU: rows of 8-bit RGBA (or 16-bit, high byte kept), rowPitch texels apart,
// with the display's gamma table (3 x 256 16-bit entries, 10 bits in the high bits) when gamma is set.
// Written on its own thread in the format screenshot_format.txt names.
void SaveScreenshot(std::vector<uint8_t> pixels, uint32_t width, uint32_t height, uint32_t rowPitch, bool wide,
                    std::vector<uint16_t> gamma);

}  // namespace gbmp::nr
