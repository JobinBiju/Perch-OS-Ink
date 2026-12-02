#pragma once
// The refresh manager: the only code that talks to the panel. It compares each new frame with what the glass shows,
// sends nothing when nothing changed, and picks the gentlest refresh that will do:
//   Fast  a small change (a switch, the clock)            partial, counts against the ghosting budget
//   Text  a large change (a new page, another screen)     partial, counts against the ghosting budget
//   Full  the budget is spent, the device was turned, or the last frame was grey
//   Grey  the screen asked for four grey levels
// Dark mode is applied here, by inverting the frame on its way out.
#include <string.h>
#include "../gfx/canvas.h"
#include "../hal/hal.h"
#include "../sys/state.h"

namespace ui {

struct Refresher {
  static constexpr int N = Canvas::FB, STRIDE = Canvas::PW / 4;
  uint8_t *shown = nullptr, *out = nullptr;   // what the glass shows; the frame being sent (attached by the board, as a canvas's frame is)
  Refresher() {
#ifndef PERCH_ATTACH_FRAMES
    attach(new uint8_t[N], new uint8_t[N]);
#endif
  }
  void attach(uint8_t *a, uint8_t *b) { shown = a; out = b; }
  bool have = false, lastGrey = false, forceFull = false;
  bool clearFirst = false;   // set by a screen for its next grey frame: the glass is cleared in full before it, so nothing of the last picture shows through
  int partials = 0;

  int budget() const { int b = hal::board().partialBudget; return cfg.fullEvery < b ? cfg.fullEvery : b; }

  void flush(const Canvas &cv, bool grey) {
    uint8_t inv = cfg.dark ? 0xFF : 0;
    for (int i = 0; i < N; i++) out[i] = cv.fb[i] ^ inv;
    Rect all = {0, 0, Canvas::PW, Canvas::PH}, area = all;
    if (have && !changed(area) && !forceFull && grey == lastGrey) return;   // the glass already shows this
    hal::Refresh mode;
    if (grey) mode = hal::Refresh::Grey;
    else if (!have || forceFull || lastGrey || partials >= budget()) mode = hal::Refresh::Full;
    else mode = area.w * area.h * 4 <= Canvas::PW * Canvas::PH ? hal::Refresh::Fast : hal::Refresh::Text;
    if (mode == hal::Refresh::Fast || mode == hal::Refresh::Text) partials++; else { partials = 0; area = all; }
    if (grey && clearFirst) { memset(shown, 0xFF ^ inv, N); hal::board().panel->refresh(shown, all, hal::Refresh::Full); }   // paper, in full, then the picture
    clearFirst = false;
    hal::board().panel->refresh(out, area, mode);
    memcpy(shown, out, N); have = true; lastGrey = grey; forceFull = false;
  }

private:
  // bounding box of the bytes that differ from the glass, in panel pixels (4 px granularity across)
  bool changed(Rect &r) const {
    int x0 = STRIDE, x1 = -1, y0 = Canvas::PH, y1 = -1;
    for (int y = 0; y < Canvas::PH; y++) {
      const uint8_t *a = out + y * STRIDE, *b = shown + y * STRIDE;
      if (!memcmp(a, b, STRIDE)) continue;
      int l = 0, h = STRIDE - 1; while (a[l] == b[l]) l++; while (a[h] == b[h]) h--;
      if (l < x0) x0 = l; if (h > x1) x1 = h; if (y < y0) y0 = y; y1 = y;
    }
    if (y1 < 0) return false;
    r = {x0 * 4, y0, (x1 - x0 + 1) * 4, y1 - y0 + 1}; return true;
  }
};

}  // namespace ui
