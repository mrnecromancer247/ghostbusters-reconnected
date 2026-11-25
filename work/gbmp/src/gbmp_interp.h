// gbmp - FPS stage 4: object / bone matrix interpolation (gbmp_objects.cpp).
#pragma once

#include <rex/types.h>

namespace gbmp::interp {

/** Start of a drawn frame (create display list): matrices made ready from here on are interpolated. */
void BeginDraw(rex::u8* base, rex::u32 game);

/** The frame is rendered: the tick's matrices go back where the drawn ones still are. */
void EndDraw(rex::u8* base);

}  // namespace gbmp::interp

namespace gbmp::effects {

/** Start / end of a drawn frame for effect interpolation (gbmp_effects.cpp). */
void BeginDraw(rex::u8* base);
void EndDraw(rex::u8* base);

}  // namespace gbmp::effects
