#pragma once
// A sheet that rises over a list to choose one of a few things (the library's order, the publications' order): a
// title and a cross, then a row each, the one in use inked with a tick. Any touch outside it, the cross, or a swipe
// puts it away with nothing changed. Buttons: Up and Down move an outline over the rows and then the cross, OK takes.
#include <functional>
#include <string>
#include <vector>
#include "ui.h"

namespace ui {

struct Chooser : Screen {
  static constexpr int ROW = 72, HEAD = 84;
  std::string title; std::vector<std::string> names; int current = 0, focus = -1;
  std::function<void(int)> chosen;
  void open(const std::string &t, const std::vector<std::string> &n, int cur, std::function<void(int)> f, bool keys = false) {
    title = t; names = n; current = cur; chosen = std::move(f); focus = keys ? cur : -1; overlay = this; invalidate();
  }
  void close() { overlay = nullptr; invalidate(); }
  int n() const { return (int)names.size(); }
  int x0() const { return (W() - 480) / 2; }
  int top() const { return H() - HEAD - ROW * n(); }
  Rect row(int i) const { return {x0(), top() + HEAD + i * ROW, 480, ROW}; }
  Rect closeBtn() const { return {x0() + 408, top() + 8, 64, 64}; }
  void draw() override {
    int x = x0(), y = top();
    fillRound(x, y, 480, H() - y + 24, 20, WHITE); outline(x, y, 480, H() - y + 24, 20);
    text(F28S, x + 24, y + 40, title); icon(IC28, x + 442, y + 40, IC_X);
    for (int i = 0; i < n(); i++) {
      Rect r = row(i); int cy = r.y + ROW / 2; bool cur = i == current;
      if (cur) { fill(r.x + 1, r.y, r.w - 2, r.h); icon(IC28, r.x + 442, cy, IC_CHECK, WHITE); }
      text(cur ? F28B : F28, r.x + 24, cy, names[i], LEFT, cur ? WHITE : BLACK);
      if (!cur && i < n() - 1 && i + 1 != current) rule(r.x + 24, r.y + ROW - 1, r.w - 48);
    }
    if (focus >= n()) { Rect c = closeBtn(); outline(c.x + 8, c.y + 8, 48, 48, 16, 4); }
    else if (focus >= 0) { Rect r = row(focus); outline(r.x + 8, r.y + 4, 464, 64, 16, 4, focus == current ? WHITE : BLACK); }
  }
  void choose(int i) { auto f = chosen; close(); if (f) f(i); }
  bool onEvent(const Event &e) override {   // every event comes here while the sheet is up
    if (e.type == Ev::Tap) {
      if (inside(closeBtn(), e.x, e.y) || e.y < top() || e.x < x0() || e.x >= x0() + 480) { close(); return true; }
      for (int i = 0; i < n(); i++) if (inside(row(i), e.x, e.y)) { choose(i); return true; }
      return true;
    }
    if (e.type == Ev::Swipe) { close(); return true; }
    if (e.type == Ev::Key && e.arg == hal::ACT_SELECT) { if (focus >= 0 && focus < n()) choose(focus); else close(); return true; }
    if (e.type == Ev::Key || e.type == Ev::KeyLong) {   // Up and Down: the rows, then the cross
      if (e.arg == hal::ACT_NEXT) focus = focus < n() ? focus + 1 : n(); else if (e.arg == hal::ACT_PREV) focus = focus > 0 ? focus - 1 : 0;
      invalidate();
    }
    return true;
  }
} chooser;

// the pill that opens one: the up-and-down arrows and the name of the choice in use. `right` is its right edge
inline Rect choicePill(int right, const std::string &name) { int w = 44 + width(F20S, name) + 20; return {right - w, SB_H + 12, w, 40}; }
inline void drawChoicePill(const Rect &o, const std::string &name, bool focused = false) {
  int cy = o.y + o.h / 2; outline(o.x, o.y, o.w, o.h, o.h / 2, focused ? 4 : 2); icon(IC24, o.x + 14 + 12, cy, IC_ARROW_UP_DOWN); text(F20S, o.x + 44, cy, name);
}

}  // namespace ui
