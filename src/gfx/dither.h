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

template <class Put>
inline void fitDither(const uint8_t *src, int st, int sw, int sh, int ow, int oh, int levels, Put put, const uint8_t *lut = nullptr) {
  std::vector<int16_t> lum((size_t)ow * oh);
  for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
    int v;
    if (sw >= ow && sh >= oh) {
      int x0 = x * sw / ow, x1 = std::max(x0 + 1, (x + 1) * sw / ow), y0 = y * sh / oh, y1 = std::max(y0 + 1, (y + 1) * sh / oh), sum = 0;
      for (int q = y0; q < y1; q++) for (int u = x0; u < x1; u++) sum += src[q * st + u];
      v = sum / ((x1 - x0) * (y1 - y0));
    } else {
      int fx = std::max(0, (2 * x + 1) * sw * 128 / ow - 128), fy = std::max(0, (2 * y + 1) * sh * 128 / oh - 128);
      int u = std::min(fx >> 8, sw - 1), q = std::min(fy >> 8, sh - 1), u1 = std::min(u + 1, sw - 1), q1 = std::min(q + 1, sh - 1), ax = fx & 255, ay = fy & 255;
      int top = src[q * st + u] * (256 - ax) + src[q * st + u1] * ax, bot = src[q1 * st + u] * (256 - ax) + src[q1 * st + u1] * ax;
      v = (top * (256 - ay) + bot * ay) >> 16;
    }
    lum[(size_t)y * ow + x] = lut ? lut[v] : v;
  }
  auto add = [&](int x, int y, int e) { if (x >= 0 && x < ow && y < oh) lum[(size_t)y * ow + x] += e; };
  int step = 255 / (levels - 1);
  for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) {
    int old = lum[(size_t)y * ow + x], k = std::max(0, std::min(levels - 1, (old + step / 2) / step)), e = (old - k * step) / 8;
    add(x + 1, y, e); add(x + 2, y, e); add(x - 1, y + 1, e); add(x, y + 1, e); add(x + 1, y + 1, e); add(x, y + 2, e);
    put(x, y, k);
  }
}
