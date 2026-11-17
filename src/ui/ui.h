#pragma once
// Shared UI: one canvas, layout in points (2 px each, so 400 x 240 landscape or 240 x 400 portrait, multiples of 4),
// a status bar, a navigation header and the list-row widgets. Screens draw a whole frame; nothing animates.
#include <stdio.h>
#include <string>
#include "../gfx/canvas.h"
#include "../gfx/fonts_data.h"
#include "../hal/hal.h"
#include "../sys/state.h"
#include "input.h"
#include "refresh.h"

Canvas cv;
namespace ui {

static constexpr int S = 2;                                  // px per point
static constexpr int SB_H = 20, NAV_H = 28, CONTENT_Y = 48;  // status bar, navigation header, first content line
static constexpr int ROW_H = 40;
inline int W() { return cv.W / S; }
inline int H() { return cv.H / S; }
inline bool portrait() { return cv.H > cv.W; }
inline int margin() { return portrait() ? 12 : 16; }

// ---- drawing in points ----
inline void fill(int x, int y, int w, int h, Ink c = BLACK) { cv.fillRect(x * S, y * S, w * S, h * S, c); }
inline void fillRound(int x, int y, int w, int h, int r, Ink c = BLACK) { cv.fillRoundRect(x * S, y * S, w * S, h * S, r * S, c); }
inline void card(int x, int y, int w, int h, int r = 8) { cv.strokeRoundRect(x * S, y * S, w * S, h * S, r * S, S, BLACK); }   // 1 pt outline
inline void rule(int x, int y, int w) { cv.fillRect(x * S, y * S, w * S, 1, BLACK); }                                          // hairline, 1 px
inline int text(const Font &f, int x, int cy, const char *s, Align a = LEFT, Ink c = BLACK) { return (cv.textMid(f, x * S, cy * S, s, c, a) + S - 1) / S; }
inline int width(const Font &f, const char *s) { return (cv.textWidth(f, s) + S - 1) / S; }
inline void icon(const Font &f, int cx, int cy, const char *s, Ink c = BLACK) { cv.icon(f, cx * S, cy * S, s, c); }

// ---- status bar: time (or nothing on Home, which has its own clock) on the left, WiFi and battery on the right ----
inline const char *batteryIcon() { return st.external ? IC_BATTERY_CHARGING : st.batPct > 60 ? IC_BATTERY_FULL : st.batPct > 25 ? IC_BATTERY_MEDIUM : IC_BATTERY_LOW; }
inline void fmtTime(char *b, size_t n) {
  if (cfg.h24) snprintf(b, n, "%d:%02d", st.hour, st.min);
  else snprintf(b, n, "%d:%02d", st.hour % 12 ? st.hour % 12 : 12, st.min);
}
inline void statusBar(bool showTime = true) {
  int m = margin(), cy = SB_H / 2 + 2; char b[16];
  if (showTime) { fmtTime(b, sizeof b); text(F12B, m, cy, b); }
  int x = W() - m;
  icon(IC16, x - 8, cy, batteryIcon()); x -= 20;
  snprintf(b, sizeof b, "%d%%", st.batPct); x -= text(F12, x, cy, b, RIGHT) + 8;
  icon(IC16, x - 8, cy, st.wifi ? IC_WIFI : IC_WIFI_OFF); x -= 20;
  if (cfg.rotLock) icon(IC16, x - 8, cy, IC_LOCK);
}

// ---- navigation header: back chevron and title, with a rule under it ----
inline void navHeader(const char *title) {
  int m = margin(), cy = SB_H + NAV_H / 2;
  icon(IC20, m + 4, cy, IC_CHEVRON_LEFT); text(F16B, m + 20, cy, title);
  rule(0, CONTENT_Y - 1, W());
}

// ---- list rows: icon, label, then a value with a chevron or a switch ----
inline void rowBase(int y, const char *ic, const char *label, bool last) {
  int m = margin(), cy = y + ROW_H / 2;
  icon(IC16, m + 8, cy, ic); text(F16, m + 28, cy, label);
  if (!last) rule(m + 28, y + ROW_H - 1, W() - 2 * m - 28);
}
inline void rowValue(int y, const char *ic, const char *label, const char *value, bool last = false) {
  int m = margin(), cy = y + ROW_H / 2; rowBase(y, ic, label, last);
  icon(IC16, W() - m - 8, cy, IC_CHEVRON_RIGHT);
  if (value && *value) text(F12, W() - m - 20, cy, value, RIGHT);
}
inline void rowSwitch(int y, const char *ic, const char *label, bool on, bool last = false) {
  int m = margin(), cy = y + ROW_H / 2, x = W() - m - 36; rowBase(y, ic, label, last);
  if (on) { fillRound(x, cy - 10, 36, 20, 10); cv.fillCircle((x + 26) * S, cy * S, 7 * S, WHITE); }
  else { cv.strokeRoundRect(x * S, (cy - 10) * S, 36 * S, 20 * S, 10 * S, S, BLACK); cv.fillCircle((x + 10) * S, cy * S, 6 * S, BLACK); }
}
// a row of equal segments with one selected; returns nothing, hit-test with segmentAt()
inline void segmented(int x, int y, int w, int h, const char *const *labels, int n, int sel) {
  card(x, y, w, h, 8);
  for (int i = 0; i < n; i++) {
    int x0 = x + w * i / n, x1 = x + w * (i + 1) / n;
    if (i == sel) fillRound(x0 + 3, y + 3, x1 - x0 - 6, h - 6, 5);
    text(F12B, (x0 + x1) / 2, y + h / 2, labels[i], CENTER, i == sel ? WHITE : BLACK);
  }
}
inline int segmentAt(int x, int y, int w, int h, int n, int ex, int ey) { return ex >= x && ex < x + w && ey >= y && ey < y + h ? (ex - x) * n / w : -1; }
// a string cut to fit `maxw` points, ending in an ellipsis when cut
inline std::string fit(const Font &f, const std::string &s, int maxw) {
  if (width(f, s.c_str()) <= maxw) return s;
  std::string out; const char *p = s.c_str(), *e = p + s.size();
  while (p < e) { const char *q = p; utf8Next(q, e); std::string t = out + std::string(p, q) + "\xE2\x80\xA6"; if (width(f, t.c_str()) > maxw) break; out.append(p, q); p = q; }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out + "\xE2\x80\xA6";
}
// page marker for paged lists: e-paper turns pages, it does not scroll
inline void pageFooter(int page, int pages) {
  if (pages < 2) return;
  int cy = H() - 14, x = W() / 2 - (pages * 12 - 4) / 2;
  for (int i = 0; i < pages; i++) { if (i == page) fillRound(x + i * 12, cy - 4, 8, 8, 4); else cv.strokeRoundRect((x + i * 12) * S, (cy - 4) * S, 8 * S, 8 * S, 4 * S, S, BLACK); }
}

// A screen draws one whole frame into `cv` and reacts to events. It never touches the panel: it asks for a redraw
// with invalidate(), and the refresh manager decides what the glass does.
struct Screen {
  virtual void draw() = 0;
  virtual bool onEvent(const Event &) { return false; }   // true: handled
  virtual void enter() {}                                  // called each time the screen is opened
  virtual bool grey() const { return false; }              // true: needs the four grey levels, so it always full-refreshes
  virtual bool holdsRotation() const { return false; }     // true: the device turning does not turn this screen
  virtual ~Screen() {}
};

// ---- navigation: a stack of screens, the bottom one is Home ----
Refresher refresher;
Screen *stack[8]; int depth = 0; bool invalid = false;
inline Screen *top() { return depth ? stack[depth - 1] : nullptr; }
inline void invalidate() { invalid = true; }
inline void push(Screen *s) { if (depth < 8) { stack[depth++] = s; s->enter(); invalid = true; } }
inline void pop() { if (depth > 1) { depth--; invalid = true; } }
inline void setRotation(int r) { cfg.rot = r & 3; cv.setRotation(cfg.rot); refresher.forceFull = true; invalid = true; }

// One event in. The top screen sees it first; what it leaves alone gets the system's meaning.
inline void dispatch(const Event &e) {
  if (e.type == Ev::Rotate) { if (cfg.autoRotate && !cfg.rotLock && e.arg != cfg.rot && !(top() && top()->holdsRotation())) setRotation(e.arg); return; }
  if (e.type == Ev::Tick) invalid = true;   // the minute changed; only the pixels that differ reach the panel
  Screen *s = top(); if (!s || s->onEvent(e) || depth < 2) return;
  bool back = (e.type == Ev::Tap && e.y >= SB_H && e.y < CONTENT_Y && e.x < 96) || (e.type == Ev::Swipe && e.arg == DIR_RIGHT) || (e.type == Ev::Key && e.arg == hal::ACT_SELECT);
  if (back) pop();
}
// Draw the top screen if anything asked for it and hand the frame to the refresh manager.
inline void flush() {
  Screen *s = top(); if (!s || !invalid) return;
  invalid = false; cv.mono = !s->grey(); s->draw(); refresher.flush(cv, s->grey());
}

}  // namespace ui
