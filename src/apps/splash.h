#pragma once
// The startup screen: Perch's mark, the bird on an ink tile as the Portal draws it, over the name. A board shows it
// when it is switched on or restarted, not when it wakes from sleep, where the page that was open comes straight back.
#include "../ui/ui.h"

namespace splash {
using namespace ui;
inline void draw() {
  cv.clear(); int cx = W() / 2, cy = H() / 2 - 40;
  fillRound(cx - 80, cy - 80, 160, 160, 44, BLACK); icon(IC96, cx, cy, IC_BIRD, WHITE);
  text(F44B, cx, cy + 80 + 48, "Perch", CENTER);
}
inline void show() { cv.mono = true; cv.noClip(); draw(); refresher.forceFull = true; refresher.flush(cv, false); }
}  // namespace splash
