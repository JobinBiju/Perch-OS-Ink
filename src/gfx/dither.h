#pragma once
// Grey pixels resampled to an exact size and dithered to a few levels, for anything that draws a picture: the screen
// (ui::greyImage) and the manga pages prepared ahead of time (sys/manga.h), so both look the same.
// The source rectangle (sw x sh, row stride st) is scaled to ow x oh: averaged when shrinking, bilinear (in 1/256ths)
// when enlarging. Then Atkinson dithering: each pixel's error goes, an eighth at a time, to six neighbours ahead of
// it. It passes on only three quarters of the error, which keeps thin lines and type crisp and flat areas clean.
// put(x, y, k) receives every pixel's level, 0 (ink) to levels - 1 (paper), in rows from the top.
#include <stdint.h>
#include <vector>
#include <algorithm>

// The same, a row at a time, so long work can be spread over many short turns: three rows of the scaled picture are
// kept (the row being dithered and the two its error reaches), and the next is scaled in as each row is finished.
// Rows come out exactly as fitDither gives them.
struct FitDitherer {
  const uint8_t *src = nullptr, *lut = nullptr; int st = 0, sw = 0, sh = 0, ow = 0, oh = 0, levels = 4, y = 0;
  std::vector<int16_t> ring;   // 3 rows of ow
  void begin(const uint8_t *s, int stride, int w, int h, int outW, int outH, int lv, const uint8_t *l = nullptr) {
    src = s; st = stride; sw = w; sh = h; ow = outW; oh = outH; levels = lv; lut = l; y = 0;
    ring.assign((size_t)ow * 3, 0); for (int r = 0; r < 3 && r < oh; r++) scale(r);
  }
  bool done() const { return y >= oh; }
  void scale(int yy) {   // output row yy, resampled, into its ring slot
    int16_t *o = ring.data() + (size_t)(yy % 3) * ow;
    for (int x = 0; x < ow; x++) {
      int v;
      if (sw >= ow && sh >= oh) {
        int x0 = x * sw / ow, x1 = std::max(x0 + 1, (x + 1) * sw / ow), y0 = yy * sh / oh, y1 = std::max(y0 + 1, (yy + 1) * sh / oh), sum = 0;
        for (int q = y0; q < y1; q++) for (int u = x0; u < x1; u++) sum += src[q * st + u];
        v = sum / ((x1 - x0) * (y1 - y0));
      } else {
        int fx = std::max(0, (2 * x + 1) * sw * 128 / ow - 128), fy = std::max(0, (2 * yy + 1) * sh * 128 / oh - 128);
        int u = std::min(fx >> 8, sw - 1), q = std::min(fy >> 8, sh - 1), u1 = std::min(u + 1, sw - 1), q1 = std::min(q + 1, sh - 1), ax = fx & 255, ay = fy & 255;
        int top = src[q * st + u] * (256 - ax) + src[q * st + u1] * ax, bot = src[q1 * st + u] * (256 - ax) + src[q1 * st + u1] * ax;
        v = (top * (256 - ay) + bot * ay) >> 16;
      }
      o[x] = lut ? lut[v] : v;
    }
  }
  // the next row: put(x, y, k) for each pixel, left to right
  template <class Put> void next(Put put) {
    if (done()) return;
    int16_t *r0 = ring.data() + (size_t)(y % 3) * ow, *r1 = ring.data() + (size_t)((y + 1) % 3) * ow, *r2 = ring.data() + (size_t)((y + 2) % 3) * ow;
    bool h1 = y + 1 < oh, h2 = y + 2 < oh; int step = 255 / (levels - 1);
    for (int x = 0; x < ow; x++) {
      int old = r0[x], k = std::max(0, std::min(levels - 1, (old + step / 2) / step)), e = (old - k * step) / 8;
      if (x + 1 < ow) r0[x + 1] += e;
      if (x + 2 < ow) r0[x + 2] += e;
      if (h1) { if (x >= 1) r1[x - 1] += e; r1[x] += e; if (x + 1 < ow) r1[x + 1] += e; }
      if (h2) r2[x] += e;
      put(x, y, k);
    }
    if (y + 3 < oh) scale(y + 3);
    y++;
  }
};

template <class Put>
inline void fitDither(const uint8_t *src, int st, int sw, int sh, int ow, int oh, int levels, Put put, const uint8_t *lut = nullptr) {
  FitDitherer d; d.begin(src, st, sw, sh, ow, oh, levels, lut);
  while (!d.done()) d.next(put);
}
