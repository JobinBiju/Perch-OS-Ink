#pragma once
// The frame every screen draws into: 800 x 480, 2 bits per pixel (4 greys), kept in the panel's own orientation.
// Rotation is done here, so a panel driver always receives the frame as the glass is wired.
// In mono mode (the default, used by screens that want fast partial refresh) only black and white are stored and grey
// inks are drawn as dither patterns. In grey mode the two greys are real levels. Text and icons are 1-bit, except the
// edge pixels of a face that has them (Font::grey; see glyph()).
#include <math.h>
#include <string.h>
#include "font.h"

enum Ink : uint8_t { BLACK = 0, DARK = 1, LIGHT = 2, WHITE = 3 };
enum Align : uint8_t { LEFT, CENTER, RIGHT };
struct Rect { int x, y, w, h; };

class Canvas {
public:
  static constexpr int PW = 800, PH = 480;   // panel-native size
  static constexpr int FB = PW * PH / 4;     // bytes in a frame
  uint8_t *fb = nullptr;                     // packed, row-major, leftmost pixel in the top two bits
  int W = PW, H = PH, rot = 0;               // logical size; rot 0..3 = quarter turns clockwise
  bool mono = true;
  // Text weight, for a book's text (book::drawPage sets it while it draws the lines): 0 as drawn; 1 a face's grey edges
  // inked, or for a face without them each stroke a pixel wider; 2 both, or a pixel wider and a pixel taller.
  uint8_t weight = 0;

  // A frame is 96 KB, more than a microcontroller keeps in its internal RAM: a board built with PERCH_ATTACH_FRAMES
  // hands each canvas its memory (attach) once its PSRAM is up; elsewhere a canvas makes its own.
  Canvas() {
#ifndef PERCH_ATTACH_FRAMES
    attach(new uint8_t[FB]); own = true;
#endif
  }
  ~Canvas() { if (own) delete[] fb; }
  Canvas(const Canvas &) = delete; Canvas &operator=(const Canvas &) = delete;
  void attach(uint8_t *mem) { fb = mem; memset(fb, 0xFF, FB); }
  bool own = false;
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
    // Four pixels to a byte: the whole bytes of a row are one memset (the byte a row repeats: in mono, the dither of a grey
    // depends only on the row and the column's parity), and only the ragged ends are set a pixel at a time. A clear of
    // the whole frame was 384,000 calls of rawSet.
    for (int j = py; j < py + ph; j++) {
      int i = px, e = px + pw;
      while (i < e && (i & 3)) rawSet(i++, j, c);
      int full = (e - i) >> 2;
      if (full > 0) {
        uint8_t b = 0; for (int k = 0; k < 4; k++) { Ink v = c; if (mono && (c == DARK || c == LIGHT)) v = c == DARK ? (((i + k) ^ j) & 1 ? WHITE : BLACK) : (!((i + k) & 1) && !(j & 1) ? BLACK : WHITE); b = (uint8_t)(b << 2 | v); }
        memset(fb + ((j * PW + i) >> 2), b, full); i += full * 4;
      }
      while (i < e) rawSet(i++, j, c);
    }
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
  // `track` is extra space after every glyph (letter-spacing), in px; it may be negative
  int textWidth(const Font &f, const char *s, int track = 0) const {
    if (const Font *m = alt(f, s)) return runWidth(*m, s, s + strlen(s));
    int w = 0, n = 0; uint32_t prev = 0;
    while (*s) { uint32_t cp = utf8Next(s); const Glyph *g = f.find(cp); if (g) { w += g->adv + (prev ? f.kern(prev, cp) : 0); n++; prev = cp; } }
    return n ? w + track * (n - 1) : 0;
  }
  // x is the left, centre or right of the string by `a`; y is the baseline. Returns the width drawn.
  int text(const Font &f, int x, int y, const char *s, Ink c = BLACK, Align a = LEFT, int track = 0) {
    int w = textWidth(f, s, track); if (a == CENTER) x -= w / 2; else if (a == RIGHT) x -= w;
    if (const Font *m = alt(f, s)) { run(*m, s, s + strlen(s), x, y, c); return w; }
    uint32_t prev = 0;
    while (*s) { uint32_t cp = utf8Next(s); const Glyph *g = f.find(cp); if (!g) continue; if (prev) x += f.kern(prev, cp); glyph(f, *g, x + g->dx, y - g->dy, c); x += g->adv + track; prev = cp; }
    return w;
  }
  // text centred vertically on cy the way a CSS line box centres it: by the font's ascent and descent
  int textMid(const Font &f, int x, int cy, const char *s, Ink c = BLACK, Align a = LEFT, int track = 0) { return text(f, x, cy + (f.ascent - f.descent + 1) / 2, s, c, a, track); }
  // [s, e) in a font with a shaper (gfx/fontpack.h): its advance, and drawn with the pen at x on baseline y
  int runWidth(const Font &f, const char *s, const char *e) const { return shapeRun && f.shaper ? shapeRun(f, s, e, nullptr, nullptr) : 0; }
  int run(const Font &f, const char *s, const char *e, int x, int y, Ink c = BLACK) {
    if (!shapeRun || !f.shaper) return 0;
    struct Ctx { Canvas *cv; const Font *f; int x, y; Ink c; } k{this, &f, x, y, c};
    return shapeRun(f, s, e, [](void *p, uint16_t id, int gx, int gy) {
      Ctx &k = *(Ctx *)p; if (const Glyph *g = k.f->find(id)) k.cv->glyph(*k.f, *g, k.x + gx + g->dx, k.y - gy - g->dy, k.c);
    }, &k);
  }
  // one codepoint with its pen at x on baseline y; returns the advance. For text laid out glyph by glyph.
  int put(const Font &f, uint32_t code, int x, int y, Ink c = BLACK) {
    const Glyph *g = f.find(code); if (!g) return 0; glyph(f, *g, x + g->dx, y - g->dy, c); return g->adv;
  }
  // one glyph (an icon) centred on a point by its box
  void icon(const Font &f, int cx, int cy, const char *s, Ink c = BLACK) {
    const Glyph *g = f.find(utf8Next(s)); if (g) glyph(f, *g, cx - g->w / 2, cy - g->h / 2, c);
  }

private:
  int cx0 = 0, cy0 = 0, cx1 = PW, cy1 = PH;
  // the font that draws s in place of f: f itself when it is shaped, a pack's when s has Malayalam f cannot draw
  static const Font *alt(const Font &f, const char *s) { return f.shaper ? &f : altFont ? altFont(f, s) : nullptr; }

  Ink rawGet(int px, int py) const { return (Ink)((fb[(py * PW + px) >> 2] >> ((3 - (px & 3)) * 2)) & 3); }
  void rawSet(int px, int py, Ink c) {
    if (mono && (c == DARK || c == LIGHT)) c = c == DARK ? (((px ^ py) & 1) ? WHITE : BLACK) : (!(px & 1) && !(py & 1) ? BLACK : WHITE);   // 50% and 25% black
    uint8_t &b = fb[(py * PW + px) >> 2]; int sh = (3 - (px & 3)) * 2;
    b = (b & ~(3 << sh)) | (c << sh);
  }
  static int clampR(int r, int w, int h) { int m = (w < h ? w : h) / 2; return r > m ? m : r < 0 ? 0 : r; }
  // how far row j (0 = outermost) of a corner of radius r is cut in from the side
  static int inset(int r, int j) { if (j >= r) return 0; float d = r - j - 0.5f; return r - (int)(sqrtf(r * (float)r - d * d) + 0.5f); }

  // A face with edges (Font::grey) puts its edge pixels in as the grey next to the paper, never dithered, even in mono:
  // LIGHT keeps the top bit of white, so a mono refresh shows them as paper and only a panel that reads both bits
  // (the Sticky's text waveform) draws them grey. On a dark background they are DARK, which inverts to the same.
  void glyph(const Font &f, const Glyph &g, int x, int y, Ink c) {
    int stride = (g.w + 7) / 8; const uint8_t *p = f.bits + g.off, *q = f.grey ? f.grey + g.off : nullptr;
    Ink e = c == BLACK ? LIGHT : c == WHITE ? DARK : c;
    bool inkEdges = weight && q, wide = weight == 2 || (weight == 1 && !q), tall = weight == 2 && !q;
    if (inkEdges) e = c;
    for (int j = 0; j < g.h; j++, p += stride) for (int i = 0; i < g.w; i++) {
      uint8_t m = 0x80 >> (i & 7);
      if (p[i >> 3] & m) { set(x + i, y + j, c); if (wide) set(x + i + 1, y + j, c); if (tall) set(x + i, y + j + 1, c); }
      else if (q && (q[j * stride + (i >> 3)] & m)) { if (inkEdges) set(x + i, y + j, c); else edge(x + i, y + j, e, c); }
    }
  }
  // an edge pixel, unless the stroke (ink c) is already there: a wider stroke drawn first is not undone
  void edge(int x, int y, Ink e, Ink c) {
    if (x < cx0 || y < cy0 || x >= cx1 || y >= cy1) return;
    int px, py; toPanel(x, y, px, py); if (rawGet(px, py) == c) return;
    uint8_t &b = fb[(py * PW + px) >> 2]; int sh = (3 - (px & 3)) * 2;
    b = (b & ~(3 << sh)) | (e << sh);
  }
};
