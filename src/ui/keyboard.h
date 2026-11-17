#pragma once
// Text entry: a field over an on-screen keyboard. Letter keys are 1 px outlines, modifier keys are filled ink.
// Nothing animates on a key press: the field itself is the feedback, by a small partial refresh.
#include <functional>
#include "ui.h"

namespace ui {

struct TextEntry : Screen {
  std::string title, hint, value; const char *glyph = IC_PENCIL; bool secret = false;
  std::function<void(const std::string &)> done;
  bool shift = false, symbols = false;

  void open(const char *t, const char *h, const char *ic, const std::string &initial, std::function<void(const std::string &)> cb) {
    title = t; hint = h; glyph = ic; value = initial; done = cb; shift = initial.empty(); symbols = false; push(this);
  }
  // ---- geometry: four rows; key codes below 32 are the modifiers ----
  enum { K_SHIFT = 1, K_BACK, K_MODE, K_DONE, K_SPACE };
  struct Key { Rect r; int code; };
  int layout(Key *k) {
    bool p = portrait(); int kw = p ? 44 : 72, kh = p ? 60 : 50, g = p ? 4 : 6, n = 0;
    static const int TOP_P[4] = {522, 588, 654, 720}, TOP_L[4] = {248, 304, 360, 416};
    const int *top = p ? TOP_P : TOP_L; int wide = p ? 66 : 108;
    const char *r0 = symbols ? "1234567890" : "qwertyuiop", *r1 = symbols ? "-/:;()&@\"" : "asdfghjkl", *r2 = symbols ? "?!'#%+=" : "zxcvbnm";
    int x = p ? 2 : 13; for (const char *c = r0; *c; c++, x += kw + g) k[n++] = {{x, top[0], kw, kh}, *c};
    x = p ? 26 : 52; for (const char *c = r1; *c; c++, x += kw + g) k[n++] = {{x, top[1], kw, kh}, *c};
    x = p ? 4 : 16; k[n++] = {{x, top[2], wide, kh}, K_SHIFT}; x += wide + g;
    for (const char *c = r2; *c; c++, x += kw + g) k[n++] = {{x, top[2], kw, kh}, *c};
    k[n++] = {{x, top[2], wide, kh}, K_BACK};
    x = p ? 2 : 13; int sp = p ? 214 : 348, dn = p ? 92 : 150;
    k[n++] = {{x, top[3], wide, kh}, K_MODE}; x += wide + g; k[n++] = {{x, top[3], kw, kh}, ','}; x += kw + g;
    k[n++] = {{x, top[3], sp, kh}, K_SPACE}; x += sp + g; k[n++] = {{x, top[3], kw, kh}, '.'}; x += kw + g; k[n++] = {{x, top[3], dn, kh}, K_DONE};
    return n;
  }
  Rect field() const { return portrait() ? Rect{24, 136, 432, 72} : Rect{24, 128, 752, 64}; }
  void draw() override {
    cv.clear(); statusBar(); navHeader(title);
    Rect f = field(); int cy = f.y + f.h / 2; outline(f.x, f.y, f.w, f.h, 16); icon(IC28, f.x + 22 + 14, cy, glyph);
    std::string shown = secret ? std::string(value.size(), '*') : value; int maxw = f.w - 64 - 24;
    while (width(F28, shown) > maxw && !shown.empty()) shown.erase(0, 1);   // a long value shows its end
    int tw = text(F28, f.x + 64, cy, shown); fill(f.x + 64 + tw + 3, cy - 17, 3, 34);
    std::string lines[2]; int n = wrap(F22, hint, f.w, 2, lines); for (int i = 0; i < n; i++) text(F22, f.x, f.y + f.h + 20 + 15 + i * 30, lines[i]);
    Key k[40]; int nk = layout(k);
    for (int i = 0; i < nk; i++) {
      const Rect &r = k[i].r; int c = k[i].code, cx = r.x + r.w / 2, ky = r.y + r.h / 2; bool mod = c < 32 && c != K_SPACE;
      if (mod) fillRound(r.x, r.y, r.w, r.h, 10); else outline(r.x, r.y, r.w, r.h, 10, 1);
      if (c == K_SHIFT) { icon(IC28, cx, ky, IC_ARROW_BIG_UP, WHITE); if (shift) fill(cx - 10, r.y + r.h - 9, 20, 3, WHITE); }
      else if (c == K_BACK) icon(IC28, cx, ky, IC_DELETE, WHITE);
      else if (c == K_MODE) text(F22S, cx, ky, symbols ? "abc" : "123", CENTER, WHITE);
      else if (c == K_DONE) text(F24S, cx, ky, "Done", CENTER, WHITE);
      else if (c == K_SPACE) text(F22, cx, ky, "space", CENTER);
      else { char s[2] = {(char)(shift && !symbols && c >= 'a' && c <= 'z' ? c - 32 : c), 0}; text(F28, cx, ky, s, CENTER); }
    }
  }
  bool onEvent(const Event &e) override {
    if (e.type != Ev::Tap) return e.type == Ev::Swipe;   // a swipe across the keys is not "back"
    Key k[40]; int nk = layout(k);
    for (int i = 0; i < nk; i++) if (inside(k[i].r, e.x, e.y)) {
      int c = k[i].code;
      if (c == K_SHIFT) shift = !shift;
      else if (c == K_MODE) symbols = !symbols;
      else if (c == K_BACK) { while (!value.empty() && ((uint8_t)value.back() & 0xC0) == 0x80) value.pop_back(); if (!value.empty()) value.pop_back(); }
      else if (c == K_DONE) { std::string v = value; while (!v.empty() && v.back() == ' ') v.pop_back(); pop(); if (done) done(v); return true; }
      else if (value.size() < 63) { value += c == K_SPACE ? ' ' : (char)(shift && !symbols && c >= 'a' && c <= 'z' ? c - 32 : c); shift = false; }
      invalidate(); return true;
    }
    return false;
  }
} textEntry;

}  // namespace ui
