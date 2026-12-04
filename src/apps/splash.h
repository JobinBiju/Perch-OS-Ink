#pragma once
// The startup screen: Perch's mark, the bird alone in ink, over the name. A board shows it
// when it is switched on or restarted, not when it wakes from sleep, where the page that was open comes straight back.
#include "../ui/ui.h"

namespace splash {
using namespace ui;
inline void draw() {
  cv.clear(); int cx = W() / 2, cy = H() / 2 - 40;
  icon(IC160, cx, cy, IC_BIRD);
  text(F44B, cx, cy + 80 + 32, "Perch", CENTER);
}
inline void show() { cv.mono = true; cv.noClip(); draw(); refresher.forceFull = true; refresher.flush(cv, false); }
}  // namespace splash
