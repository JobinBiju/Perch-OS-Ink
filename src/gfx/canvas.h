#pragma once
// The frame every screen draws into: 800 x 480, 2 bits per pixel (4 greys), kept in the panel's own orientation.
// Rotation is done here, so a panel driver always receives the frame as the glass is wired.
// In mono mode (the default, used by screens that want fast partial refresh) only black and white are stored: grey inks
// are drawn as dither patterns and text uses the 1-bit glyphs. In grey mode text is antialiased over the four levels.
#include <math.h>
#include <string.h>
#include "font.h"

enum Ink : uint8_t { BLACK = 0, DARK = 1, LIGHT = 2, WHITE = 3 };
enum Align : uint8_t { LEFT, CENTER, RIGHT };
struct Rect { int x, y, w, h; };

class Canvas {
public:
  static constexpr int PW = 800, PH = 480;   // panel-native size
  uint8_t fb[PW * PH / 4];                   // packed, row-major, leftmost pixel in the top two bits
  int W = PW, H = PH, rot = 0;               // logical size; rot 0..3 = quarter turns clockwise
  bool mono = true;

  Canvas() { memset(fb, 0xFF, sizeof fb); }
  void setRotation(int r) { rot = r & 3; W = rot & 1 ? PH : PW; H = rot & 1 ? PW : PH; noClip(); }
  void clip(int x, int y, int w, int h) { cx0 = x < 0 ? 0 : x; cy0 = y < 0 ? 0 : y; cx1 = x + w > W ? W : x + w; cy1 = y + h > H ? H : y + h; }
  void noClip() { cx0 = cy0 = 0; cx1 = W; cy1 = H; }
  void clear(Ink c = WHITE) { fillRect(0, 0, W, H, c); }

  // ---- logical <-> panel-native coordinates ----
  void toPanel(int x, int y, int &px, int &py) const {
    switch (rot) {
      case 0: px = x; py = y; break;
      case 1: px = y; py = PH - 1 - x; break;
      case 2: px = PW - 1 - x; py = PH - 1 - y; break;
      default: px = PW - 1 - y; py = x; break;
    }
  }
  void fromPanel(int px, int py, int &x, int &y) const {
    switch (rot) {
      case 0: x = px; y = py; break;
      case 1: x = PH - 1 - py; y = px; break;
      case 2: x = PW - 1 - px; y = PH - 1 - py; break;
      default: x = py; y = PW - 1 - px; break;
    }
  }

  // ---- pixels ----
  Ink get(int x, int y) const { int px, py; toPanel(x, y, px, py); return rawGet(px, py); }
  void set(int x, int y, Ink c) { if (x < cx0 || y < cy0 || x >= cx1 || y >= cy1) return; int px, py; toPanel(x, y, px, py); rawSet(px, py, c); }

  // ---- shapes ----
  void fillRect(int x, int y, int w, int h, Ink c) {
    if (x < cx0) { w -= cx0 - x; x = cx0; } if (y < cy0) { h -= cy0 - y; y = cy0; }
    if (x + w > cx1) w = cx1 - x; if (y + h > cy1) h = cy1 - y;
    if (w <= 0 || h <= 0) return;
    int px, py, pw = w, ph = h;
    switch (rot) {
      case 0: px = x; py = y; break;
      case 1: px = y; py = PH - x - w; pw = h; ph = w; break;
      case 2: px = PW - x - w; py = PH - y - h; break;
      default: px = PW - y - h; py = x; pw = h; ph = w; break;
    }
    for (int j = py; j < py + ph; j++) for (int i = px; i < px + pw; i++) rawSet(i, j, c);
  }
  void hline(int x, int y, int w, Ink c, int t = 1) { fillRect(x, y, w, t, c); }
  void vline(int x, int y, int h, Ink c, int t = 1) { fillRect(x, y, t, h, c); }
  void fillRoundRect(int x, int y, int w, int h, int r, Ink c) {
    r = clampR(r, w, h);
    for (int j = 0; j < h; j++) { int in = inset(r, j < r ? j : j >= h - r ? h - 1 - j : r); fillRect(x + in, y + j, w - 2 * in, 1, c); }
  }
  // outline of thickness t, drawn inside the box
  void strokeRoundRect(int x, int y, int w, int h, int r, int t, Ink c) {
    r = clampR(r, w, h); int ri = r - t < 0 ? 0 : r - t, wi = w - 2 * t, hi = h - 2 * t;
    for (int j = 0; j < h; j++) {
      int out = inset(r, j < r ? j : j >= h - r ? h - 1 - j : r), ji = j - t;
      if (ji < 0 || ji >= hi || wi <= 0) { fillRect(x + out, y + j, w - 2 * out, 1, c); continue; }
      int in = t + inset(ri, ji < ri ? ji : ji >= hi - ri ? hi - 1 - ji : ri);
      fillRect(x + out, y + j, in - out, 1, c); fillRect(x + w - in, y + j, in - out, 1, c);
    }
  }
  void fillCircle(int cx, int cy, int r, Ink c) { fillRoundRect(cx - r, cy - r, 2 * r, 2 * r, r, c); }

  // ---- text ----
  int textWidth(const Font &f, const char *s) const {
    int w = 0; while (*s) { const Glyph *g = f.find(utf8Next(s)); if (g) w += g->adv; } return w;
  }
  // x is the left, centre or right of the string by `a`; y is the baseline. Returns the width drawn.
  int text(const Font &f, int x, int y, const char *s, Ink c = BLACK, Align a = LEFT) {
    int w = textWidth(f, s); if (a == CENTER) x -= w / 2; else if (a == RIGHT) x -= w;
    while (*s) { const Glyph *g = f.find(utf8Next(s)); if (!g) continue; glyph(f, *g, x + g->dx, y - g->dy, c); x += g->adv; }
    return w;
  }
  // one codepoint with its pen at x on baseline y; returns the advance. For text laid out glyph by glyph.
  int put(const Font &f, uint32_t code, int x, int y, Ink c = BLACK) {
    const Glyph *g = f.find(code); if (!g) return 0; glyph(f, *g, x + g->dx, y - g->dy, c); return g->adv;
  }
  // text centred vertically on cy by the font's capital height
  int textMid(const Font &f, int x, int cy, const char *s, Ink c = BLACK, Align a = LEFT) { return text(f, x, cy + (f.cap + 1) / 2, s, c, a); }
  // one glyph (an icon) centred on a point by its ink box
  void icon(const Font &f, int cx, int cy, const char *s, Ink c = BLACK) {
    const Glyph *g = f.find(utf8Next(s)); if (g) glyph(f, *g, cx - g->w / 2, cy - g->h / 2, c);
  }

private:
  int cx0 = 0, cy0 = 0, cx1 = PW, cy1 = PH;

  Ink rawGet(int px, int py) const { return (Ink)((fb[(py * PW + px) >> 2] >> ((3 - (px & 3)) * 2)) & 3); }
  void rawSet(int px, int py, Ink c) {
    if (mono && (c == DARK || c == LIGHT)) c = c == DARK ? (((px ^ py) & 1) ? WHITE : BLACK) : (!(px & 1) && !(py & 1) ? BLACK : WHITE);   // 50% and 25% black
    uint8_t &b = fb[(py * PW + px) >> 2]; int sh = (3 - (px & 3)) * 2;
    b = (b & ~(3 << sh)) | (c << sh);
  }
  static int clampR(int r, int w, int h) { int m = (w < h ? w : h) / 2; return r > m ? m : r < 0 ? 0 : r; }
  // how far row j (0 = outermost) of a corner of radius r is cut in from the side
  static int inset(int r, int j) { if (j >= r) return 0; float d = r - j - 0.5f; return r - (int)(sqrtf(r * (float)r - d * d) + 0.5f); }

  void glyph(const Font &f, const Glyph &g, int x, int y, Ink c) {
    if (mono) {
      int stride = (g.w + 7) / 8; const uint8_t *p = f.b1 + g.o1;
      for (int j = 0; j < g.h; j++, p += stride) for (int i = 0; i < g.w; i++) if (p[i >> 3] & (0x80 >> (i & 7))) set(x + i, y + j, c);
    } else {
      int stride = (g.w + 3) / 4; const uint8_t *p = f.b2 + g.o2;
      for (int j = 0; j < g.h; j++, p += stride) for (int i = 0; i < g.w; i++) {
        int a = (p[i >> 2] >> ((3 - (i & 3)) * 2)) & 3; if (!a) continue;
        int xx = x + i, yy = y + j; if (xx < cx0 || yy < cy0 || xx >= cx1 || yy >= cy1) continue;
        int bg = get(xx, yy); set(xx, yy, (Ink)((bg * (3 - a) * 2 + c * a * 2 + 3) / 6));
      }
    }
  }
};
