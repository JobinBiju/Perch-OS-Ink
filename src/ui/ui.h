#pragma once
// Shared UI, measured in pixels as the design boards are: 8 px grid, 24 px margins, 2 px card outlines at r20,
// 1 px hairlines, targets at least 64 px. Everything is ink or paper. Screens draw a whole frame; nothing animates.
#include <vector>
#include <algorithm>
#include <stdio.h>
#include <string>
#include "../gfx/canvas.h"
#include "../gfx/dither.h"
#include "../gfx/fonts_data.h"
#include "../hal/hal.h"
#include "../sys/state.h"
#include "input.h"
#include "refresh.h"

Canvas cv;
namespace ui {

static constexpr int SB_H = 48, NAV_H = 64, CONTENT_Y = 112;   // status bar, navigation header, first content line
static constexpr int ROW_H = 80, M = 24;                       // list row height, page margin
inline int W() { return cv.W; }
inline int H() { return cv.H; }
inline bool portrait() { return cv.H > cv.W; }
inline bool inside(const Rect &r, int x, int y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

// ---- drawing ----
inline void fill(int x, int y, int w, int h, Ink c = BLACK) { cv.fillRect(x, y, w, h, c); }
inline void fillRound(int x, int y, int w, int h, int r, Ink c = BLACK) { cv.fillRoundRect(x, y, w, h, r, c); }
inline void outline(int x, int y, int w, int h, int r, int t = 2, Ink c = BLACK) { cv.strokeRoundRect(x, y, w, h, r, t, c); }
inline void card(const Rect &r) { outline(r.x, r.y, r.w, r.h, 20); }
inline void rule(int x, int y, int w) { cv.fillRect(x, y, w, 1, BLACK); }
// text centred on the line whose middle is cy; returns its width
inline int text(const Font &f, int x, int cy, const char *s, Align a = LEFT, Ink c = BLACK, int track = 0) { return cv.textMid(f, x, cy, s, c, a, track); }
inline int text(const Font &f, int x, int cy, const std::string &s, Align a = LEFT, Ink c = BLACK, int track = 0) { return cv.textMid(f, x, cy, s.c_str(), c, a, track); }
inline int width(const Font &f, const std::string &s, int track = 0) { return cv.textWidth(f, s.c_str(), track); }
inline void icon(const Font &f, int cx, int cy, const char *s, Ink c = BLACK) { cv.icon(f, cx, cy, s, c); }
// small capitals label, 20/600 with wide tracking: the smallest text in the system
inline int caption(int x, int cy, const char *s, Align a = LEFT, Ink c = BLACK) { return text(F20S, x, cy, s, a, c, 1); }

// a string cut to fit `maxw`, ending in an ellipsis when cut
inline std::string fit(const Font &f, const std::string &s, int maxw) {
  if (width(f, s) <= maxw) return s;
  std::string out; const char *p = s.c_str(), *e = p + s.size();
  while (p < e) { const char *q = p; utf8Next(q, e); if (width(f, out + std::string(p, q) + "\xE2\x80\xA6") > maxw) break; out.append(p, q); p = q; }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out + "\xE2\x80\xA6";
}
// a string wrapped by words into at most `maxLines` lines of `maxw`; the last line is cut with an ellipsis
inline int wrap(const Font &f, const std::string &s, int maxw, int maxLines, std::string *lines) {
  int n = 0; std::string line; size_t i = 0;
  while (i < s.size() && n < maxLines) {
    size_t sp = s.find(' ', i); std::string word = s.substr(i, sp == std::string::npos ? std::string::npos : sp - i);
    std::string trial = line.empty() ? word : line + " " + word;
    if (!line.empty() && width(f, trial) > maxw) {
      if (n == maxLines - 1) { lines[n++] = fit(f, line + " " + s.substr(i), maxw); return n; }
      lines[n++] = line; line = word;
    } else line = trial;
    if (sp == std::string::npos) break; i = sp + 1;
  }
  if (!line.empty() && n < maxLines) lines[n++] = fit(f, line, maxw);
  return n;
}

// ---- status bar: time on the left (not on Home, which has its own clock), Wi-Fi, percent and battery on the right ----
inline const char *batteryIcon() { return st.charging ? IC_BATTERY_CHARGING : st.batPct > 60 ? IC_BATTERY_FULL : st.batPct > 25 ? IC_BATTERY_MEDIUM : IC_BATTERY_LOW; }
inline std::string timeText() {
  char b[16]; snprintf(b, sizeof b, "%d:%02d", cfg.h24 ? st.hour : (st.hour % 12 ? st.hour % 12 : 12), st.min); return b;
}
inline void statusBar(bool showTime = true) {
  int cy = SB_H / 2, x = W() - M; char b[8];
  if (showTime) text(F22S, M, cy, timeText());
  icon(IC28, x - 14, cy, batteryIcon()); x -= 28 + 10;
  snprintf(b, sizeof b, "%d%%", st.batPct); x -= text(F22M, x, cy, b, RIGHT) + 10;
  icon(IC24, x - 12, cy, cfg.airplane ? IC_PLANE : st.wifi && cfg.wifiOn ? IC_WIFI : IC_WIFI_OFF); x -= 24 + 10;
}
// ---- navigation header: the title alone, bold. There is no back button: a swipe to the right goes back, from the
// left edge on any screen (even one that uses swipes itself, like the page), or from anywhere on a screen that
// does not use them; so does Select ----
inline void navHeader(const std::string &title, int right = 0) {   // right: room kept for a button at the end
  text(F32B, M, SB_H + NAV_H / 2, fit(F32B, title, W() - 2 * M - right));
}
static constexpr int EDGE_PX = 40;   // a swipe starting this close to the left edge is "back"
inline bool edgeSwipe(const Event &e) { return e.type == Ev::Swipe && e.arg == DIR_RIGHT && e.x < EDGE_PX; }
// a swipe up that starts in the bottom strip of the glass is "home", from anywhere; lists turn their pages with swipes that start higher
inline bool homeSwipe(const Event &e) { return e.type == Ev::Swipe && e.arg == DIR_UP && e.y >= cv.H - EDGE_PX; }

// ---- controls ----
inline void toggle(int x, int cy, bool on) {   // 72 x 40
  if (on) { fillRound(x, cy - 20, 72, 40, 20); cv.fillCircle(x + 72 - 6 - 14, cy, 14, WHITE); }
  else { outline(x, cy - 20, 72, 40, 20); cv.fillCircle(x + 6 + 12, cy, 12, BLACK); }
}
// a pill of equal segments with one selected
inline void segmented(const Rect &r, const char *const *labels, int n, int sel, const Font &plain = F24, const Font &bold = F24S) {
  outline(r.x, r.y, r.w, r.h, r.h / 2);
  for (int i = 0; i < n; i++) {
    int x0 = r.x + 4 + (r.w - 8) * i / n, x1 = r.x + 4 + (r.w - 8) * (i + 1) / n;
    if (i == sel) fillRound(x0, r.y + 4, x1 - x0, r.h - 8, (r.h - 8) / 2);
    text(i == sel ? bold : plain, (x0 + x1) / 2, r.y + r.h / 2, labels[i], CENTER, i == sel ? WHITE : BLACK);
  }
}
inline int segmentAt(const Rect &r, int n, int x, int y) { return inside(r, x, y) ? (x - r.x) * n / r.w : -1; }
// progress: a light track with an ink span
inline void bar(int x, int cy, int w, int pct, int h = 8) {
  fillRound(x, cy - h / 2, w, h, h / 2, LIGHT);
  int f = w * (pct < 0 ? 0 : pct > 100 ? 100 : pct) / 100; fillRound(x, cy - h / 2, f < h ? h : f, h, h / 2, BLACK);
}
inline void button(const Rect &r, const char *label, bool primary, const Font &f = F24B) {
  if (primary) fillRound(r.x, r.y, r.w, r.h, r.h > 64 ? 20 : 16); else outline(r.x, r.y, r.w, r.h, r.h > 64 ? 20 : 16);
  text(f, r.x + r.w / 2, r.y + r.h / 2, label, CENTER, primary ? WHITE : BLACK);
}
// A book's cover, as luminance 0..255. Two sidecars beside "name.txt", as the portal and tools/book_convert.py make them:
//   name.cov  "PC", width, height (one byte each), RGB565 little-endian: 160x240, for the list and menu tiles
//   name.cvl  "PL", width, height (two bytes each, little-endian), 8-bit grey: up to 480x720, for the sleep screen
// The larger one is used only when the target is bigger than the small one. False when the book has neither.
inline bool coverPixels(const std::string &book, int wantW, int wantH, std::vector<uint8_t> &lum, int &sw, int &sh) {
  if (book.size() < 5) return false;
  std::string base = book.substr(0, book.size() - 4);
  if (wantW > 160 || wantH > 240) if (FILE *f = fopen((base + ".cvl").c_str(), "rb")) {
    uint8_t h[6]; bool ok = fread(h, 1, 6, f) == 6 && h[0] == 'P' && h[1] == 'L';
    if (ok) { sw = h[2] | h[3] << 8; sh = h[4] | h[5] << 8; ok = sw >= 16 && sh >= 16 && sw <= 2048 && sh <= 2048; }
    if (ok) { lum.resize(sw * sh); ok = fread(lum.data(), 1, lum.size(), f) == lum.size(); }
    fclose(f); if (ok) return true;
  }
  FILE *f = fopen((base + ".cov").c_str(), "rb"); if (!f) return false;
  uint8_t h[4]; std::vector<uint16_t> px; bool ok = fread(h, 1, 4, f) == 4 && h[0] == 'P' && h[1] == 'C' && h[2] >= 16 && h[3] >= 16;
  sw = h[2]; sh = h[3]; if (ok) { px.resize(sw * sh); ok = fread(px.data(), 2, px.size(), f) == px.size(); }
  fclose(f); if (!ok) return false;
  lum.resize(px.size());
  for (size_t i = 0; i < px.size(); i++) { uint16_t c = px[i]; lum[i] = c == 0xF81F ? 255 : ((c >> 11) * 527 * 77 + ((c >> 5) & 63) * 259 * 150 + (c & 31) * 527 * 29) >> 14; }   // 0xF81F: the old keyed corners
  return true;
}
// Grey pixels (sw x sh, luminance 0..255) drawn to fill r the way CSS object-fit: cover does: scaled by one factor so
// both sides are covered, the overflow cropped evenly, then dithered (gfx/dither.h). levels 2 dithers to ink and
// paper; 4 to the panel's four greys, for screens that are grey() and refresh in full. Corners outside the radius stay
// paper; `edge` draws the outline.
inline void greyImage(const Rect &r, const std::vector<uint8_t> &full, int fw, int fh, int levels = 2, int rad = 6, bool edge = true) {
  int sw = fw, sh = fh, ox = 0, oy = 0;   // the part of the source that is shown
  if ((long long)fw * r.h > (long long)fh * r.w) { sw = std::max(1, fh * r.w / r.h); ox = (fw - sw) / 2; } else { sh = std::max(1, fw * r.h / r.w); oy = (fh - sh) / 2; }
  fitDither(full.data() + oy * fw + ox, fw, sw, sh, r.w, r.h, levels, [&](int x, int y, int k) {
    float ex = x < rad ? rad - 0.5f - x : x >= r.w - rad ? x - (r.w - rad - 0.5f) : 0, ey = y < rad ? rad - 0.5f - y : y >= r.h - rad ? y - (r.h - rad - 0.5f) : 0;
    if (ex * ex + ey * ey <= rad * rad) cv.set(r.x + x, r.y + y, (Ink)((levels == 2 ? (k ? WHITE : BLACK) : k) ^ (cfg.dark ? 3 : 0)));   // dark mode turns the whole frame over on its way out: a picture is turned first, so it comes out as itself
  });
  if (edge) outline(r.x, r.y, r.w, r.h, rad);
}
// a book's cover filling r
inline bool coverImage(const Rect &r, const std::string &book, int levels = 2, int rad = 6, bool edge = true) {
  std::vector<uint8_t> src; int sw, sh; if (!coverPixels(book, r.w, r.h, src, sw, sh)) return false;
  greyImage(r, src, sw, sh, levels, rad, edge); return true;
}
// a manga chapter being read: its series' cover on the card, the shelf's size or (big) the screen's; "" when it is a
// book, or there is no card
inline std::string lastMangaCover(bool big = false) {
  size_t sl = last.path.find('/'); if (last.kind != 1 || !hal::board().card || sl == std::string::npos || sl < 6) return "";
  return std::string(hal::board().card->root()) + "/manga/" + last.path.substr(6, sl - 6) + (big ? "/cover.pv" : "/cover.pl");
}
// the cover, or a stand-in: the title's initials on light grey
inline std::string initials(const std::string &title) {   // the first letters of the first two words, in capitals
  std::string in; bool start = true;
  for (char c : title) { if (c == ' ') start = true; else if (start) { if (c >= 'a' && c <= 'z') c -= 32; if (c >= 'A' && c <= 'Z' && in.size() < 2) in += c; start = false; } }
  return in;
}
inline void cover(const Rect &r, const std::string &title, const Font &f, const std::string &book = "") {
  if (!book.empty() && coverImage(r, book)) return;
  std::string in = initials(title);
  fillRound(r.x, r.y, r.w, r.h, 6, LIGHT); outline(r.x, r.y, r.w, r.h, 6);
  // the letters straight on the grey, as designed, with a rim of paper one pixel wide (see tile(), below)
  int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
  for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) if (dx || dy) text(f, cx + dx, cy + dy, in, CENTER, WHITE);
  text(f, cx, cy, in, CENTER);
}
// a publication's tile: the first letter of its name on light grey, where a book has its cover; paper under the
// letter, as under a cover's initials
inline void tile(const Rect &r, const std::string &name, const Font &f) {
  const char *p = name.c_str(), *q = p; if (*p) utf8Next(q, p + name.size());
  std::string in(p, q); if (in.size() == 1 && in[0] >= 'a' && in[0] <= 'z') in[0] -= 32;
  fillRound(r.x, r.y, r.w, r.h, 6, LIGHT); outline(r.x, r.y, r.w, r.h, 6);
  // the letter straight on the grey, as designed: grey is a pattern of dots here, so the letter gets a rim of paper one
  // pixel wide to keep its edge clean, in place of a box of paper under it
  int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
  for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) if (dx || dy) text(f, cx + dx, cy + dy, in, CENTER, WHITE);
  text(f, cx, cy, in, CENTER);
}

// ---- list rows, 80 px: glyph 32 at x24, label 28 at x80, then a value with a chevron or a toggle; hairlines from x80 ----
inline void rowBase(int y, const char *ic, const std::string &label, bool last, int reserve) {
  int cy = y + ROW_H / 2;
  icon(IC32, M + 16, cy, ic); text(F28, 80, cy, fit(F28, label, W() - 80 - M - reserve));
  if (!last) rule(80, y + ROW_H - 1, W() - 80 - M);
}
inline void rowValue(int y, const char *ic, const std::string &label, const std::string &value, bool last = false) {
  int cy = y + ROW_H / 2, vw = width(F22, value);
  rowBase(y, ic, label, last, 28 + 12 + vw + 12);
  icon(IC28, W() - M - 14, cy, IC_CHEVRON_RIGHT); text(F22, W() - M - 28 - 12, cy, value, RIGHT);
}
inline void rowSwitch(int y, const char *ic, const std::string &label, bool on, bool last = false) {
  rowBase(y, ic, label, last, 72 + 12); toggle(W() - M - 72, y + ROW_H / 2, on);
}

// A screen draws one whole frame into `cv` and reacts to events. It never touches the panel: it asks for a redraw
// with invalidate(), and the refresh manager decides what the glass does.
struct Screen {
  virtual void draw() = 0;
  virtual bool onEvent(const Event &) { return false; }   // true: handled
  virtual void enter() {}                                  // called each time the screen is opened
  virtual bool grey() const { return false; }              // true: needs the four grey levels, so it always full-refreshes
  virtual bool holdsRotation() const { return false; }     // true: the device turning does not turn this screen
  virtual void onBack() {}                                 // called just before the screen is closed by "back"
  virtual void toStart() {}                                // the swipe home: only Home is asked, to show its first screenful
  virtual bool busy() { return false; }                    // true: slow work is waiting; the board calls work() between events
  virtual void work() {}                                   // one piece of it, a few seconds at most
  virtual ~Screen() {}
};

// ---- navigation: a stack of screens, the bottom one is Home ----
Refresher refresher;
Screen *stack[8]; int depth = 0; bool invalid = false;
Screen *overlay = nullptr;       // drawn over the top screen and given every event while it is up
void (*powerKey)() = nullptr;   // set by a board: a short press of Select that no screen used (no outline to open, nothing to cancel) sleeps instead of going back
Screen *statusSheet = nullptr;   // the overlay a swipe down from the status bar, or holding Select, brings up
inline Screen *top() { return depth ? stack[depth - 1] : nullptr; }
inline void invalidate() { invalid = true; }
inline void push(Screen *s) { if (depth < 8) { stack[depth++] = s; s->enter(); invalid = true; } }
inline void pop() { if (depth > 1) { depth--; invalid = true; } }
inline void setRotation(int r) { cfg.rot = r & 3; cv.setRotation(cfg.rot); refresher.forceFull = true; invalid = true; }

// One event in. The top screen sees it first; what it leaves alone gets the system's meaning.
inline void dispatch(const Event &e) {
  if (e.type == Ev::Rotate) { if (cfg.autoRotate && e.arg != cfg.rot && !(top() && top()->holdsRotation())) setRotation(e.arg); return; }
  if (e.type == Ev::Tick) invalid = true;   // the minute changed; only the pixels that differ reach the panel
  if (overlay) { overlay->onEvent(e); return; }
  if (statusSheet && ((e.type == Ev::Swipe && e.arg == DIR_DOWN && e.y < SB_H) || (e.type == Ev::KeyLong && e.arg == hal::ACT_SELECT))) { overlay = statusSheet; overlay->enter(); invalid = true; return; }
  Screen *s = top(); if (!s) return;
  if (homeSwipe(e)) { while (depth >= 2) { top()->onBack(); pop(); } top()->toStart(); return; }   // from the bottom edge: every screen closes, as "back" would close each, down to Home, and Home shows its first screenful
  if (depth >= 2 && edgeSwipe(e)) { s->onBack(); pop(); return; }   // from the edge: back, whatever the screen does with swipes
  if (s->onEvent(e)) return;
  if (powerKey && e.type == Ev::Key && e.arg == hal::ACT_SELECT) { powerKey(); return; }   // on a board whose Select is also its power button, Home included
  if (depth < 2) return;
  bool back = (e.type == Ev::Swipe && e.arg == DIR_RIGHT) || (e.type == Ev::Key && e.arg == hal::ACT_SELECT);
  if (back) { s->onBack(); pop(); }
}
// Draw the top screen if anything asked for it and hand the frame to the refresh manager.
inline void flush() {
  Screen *s = top(); if (!s || !invalid) return;
  invalid = false; cv.mono = !s->grey(); s->draw(); if (overlay) { cv.noClip(); overlay->draw(); }
  refresher.flush(cv, s->grey());
}

// ---- a screen of selectable items, in pages ----
// Touch: tap an item; swipe up or down, or tap the dots, to turn the page.
// Buttons: Prev and Next turn the page. Holding one brings up a 4 px focus outline that the buttons then move item
// by item and Select activates; the outline goes away on any touch, or by moving it off the top.
struct Paged : Screen {
  int page = 0, focus = -1;
  virtual int count() = 0;
  virtual int perPage() = 0;
  virtual Rect slot(int k) = 0;          // where the k-th item of a page is
  virtual void activate(int i) = 0;
  virtual int dotsY() { return H() - 21; }
  virtual int dotsX() { return W() / 2; }
  virtual Rect focusRect(int k) { return slot(k); }

  // A page holds perPage() items unless a screen says otherwise (the library's folder rows are half a book's height):
  // then it gives the three below, and slot(k) is still the k-th item of the page shown.
  virtual int pages() { int n = count(), per = perPage(); return n ? (n + per - 1) / per : 1; }
  virtual int firstOn(int pg) { return pg * perPage(); }
  virtual int pageOf(int i) { return i / perPage(); }
  int shownOn(int pg) { int n = count() - firstOn(pg), next = pg + 1 < pages() ? firstOn(pg + 1) - firstOn(pg) : n; return n < 0 ? 0 : n < next ? n : next; }
  void clamp() { if (page >= pages()) page = pages() - 1; if (page < 0) page = 0; if (focus >= count()) focus = -1; }
  void turn(int d) { int p = page + d; if (p >= 0 && p < pages()) { page = p; invalidate(); } }
  // dots and the focus outline: call at the end of draw()
  void drawPaging() {
    int n = pages(), cy = dotsY(), x = dotsX() - (n * 14 + (n - 1) * 10) / 2;
    if (n > 1) for (int i = 0; i < n; i++, x += 24) { if (i == page) cv.fillCircle(x + 7, cy, 7, BLACK); else outline(x, cy - 7, 14, 14, 7); }
    if (focus >= 0 && pageOf(focus) == page) { Rect r = focusRect(focus - firstOn(page)); outline(r.x, r.y, r.w, r.h, 16, 4); }
  }
  void moveFocus(int d) {
    int n = count(); if (!n) return;
    if (focus < 0) focus = d > 0 ? firstOn(page) : firstOn(page) + shownOn(page) - 1;
    else { focus += d; if (focus >= n) focus = n - 1; }   // moving above the first item puts the outline away
    if (focus >= 0) page = pageOf(focus);
    invalidate();
  }
  bool onEvent(const Event &e) override {
    clamp();
    bool key = e.type == Ev::Key || e.type == Ev::KeyLong;
    if (!key && e.type != Ev::Tick && e.type != Ev::Tilt && focus >= 0) { focus = -1; invalidate(); }   // touch puts the outline away
    if (key && e.arg != hal::ACT_SELECT) {
      int d = e.arg == hal::ACT_NEXT ? 1 : -1;
      if (e.type == Ev::KeyLong || focus >= 0) moveFocus(d); else turn(d);
      return true;
    }
    if (e.type == Ev::Key && e.arg == hal::ACT_SELECT && focus >= 0) { activate(focus); return true; }
    if (e.type == Ev::Swipe && e.arg == DIR_UP) { turn(1); return true; }
    if (e.type == Ev::Swipe && e.arg == DIR_DOWN) { turn(-1); return true; }
    if (e.type == Ev::Tap) {
      if (pages() > 1 && e.y >= dotsY() - 24 && e.y < dotsY() + 24 && e.x >= dotsX() - 80 && e.x < dotsX() + 80) { page = (page + 1) % pages(); invalidate(); return true; }
      for (int k = 0, n = shownOn(page); k < n; k++) if (inside(slot(k), e.x, e.y)) { activate(firstOn(page) + k); return true; }
    }
    return false;
  }
};

}  // namespace ui
