// gbmp - native renderer: stand-ins for ng2recomp's game-specific modules that its renderer
// (gpu/video.cpp, gpu/interp.cpp, ported from ng2recomp, GPL-3.0-or-later) calls. Ninja Gaiden II's
// aspect ratio, button prompts, menu labels, movies and cutscene state have no equivalent here yet;
// each stand-in answers "nothing to do", which is what those modules answer when their option is off.

#include "aspect.h"
#include "gameplay.h"
#include "gpu/menu_label.h"
#include "gpu/prompts.h"
#include "movie/movie.h"
#include "gpu/video.h"

#include <algorithm>

namespace gbmp::aspect {
float Current();  // gbmp_aspect.cpp
void SetWindowShape(uint32_t width, uint32_t height);
}  // namespace gbmp::aspect

namespace ng2 {

bool Base720p() { return false; }

namespace aspect {
uint32_t AspectIndex() { return 0; }
float Aspect() { return gbmp::aspect::Current(); }
bool HudShown() { return false; }
bool MenuShown() { return false; }
bool ManualShown() { return false; }
bool In2DPass() { return false; }
float SqueezeX() { return std::min(1.0f, (16.0f / 9.0f) / Aspect()); }
float SqueezeY() { return 1.0f; }
void SetConstantWritable(bool) {}
void SetWindowShape(uint32_t width, uint32_t height) { gbmp::aspect::SetWindowShape(width, height); }
}  // namespace aspect

namespace gameplay {
bool SkipIntro() { return false; }
bool InCutscene() { return false; }
}  // namespace gameplay

namespace movie {
void SetGameDataRoot(const std::filesystem::path&) {}
bool AnyPlaying() { return false; }
bool IsFrameTexture(uint32_t) { return false; }
}  // namespace movie

namespace prompts {
Set CurrentSet() { return Set::kXbox; }
uint32_t Generation() { return 0; }
bool Apply(uint32_t, uint32_t, Kind, uint8_t*, uint64_t) { return false; }
}  // namespace prompts

namespace video {
// (frame_wait.cpp: the game's busy-waits timed for NG2_PROFILE; ours are not hooked)
void TakeWaitTimes(int64_t* ns) { std::fill(ns, ns + int(WaitKind::kCount), int64_t(0)); }
LabelResult RewriteMenuLabel(uint32_t, uint32_t, uint8_t*, uint32_t*) { return LabelResult::kUnchanged; }
bool NeedsEnglishAtlas(uint32_t, uint32_t, const uint8_t*) { return false; }
bool SetEnglishAtlas(const uint8_t*) { return false; }
void EnglishAtlasMissing() {}
void SetRecompHeader(bool) {}
void SetInGameRecompHeader(bool) {}
uint32_t MenuHeaderGeneration() { return 0; }
bool IsMenuHeaderSize(uint32_t, uint32_t) { return false; }
bool ReplaceMenuHeader(uint32_t, uint32_t, const uint8_t*, std::vector<uint8_t>&, uint32_t&, MenuHeaderKind& kind) {
  kind = MenuHeaderKind::kNone;
  return false;
}
}  // namespace video

}  // namespace ng2
