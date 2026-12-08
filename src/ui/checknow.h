#pragma once
// "Check now": the round button at the end of a title row that asks the service for what is new (books, chapters,
// posts), and the few words that say how it went. The same button as Wi-Fi's "rescan", in the same place.
//   at rest    an outlined circle
//   checking   the circle filled, and "Checking…"       (this glass cannot spin anything)
//   result     "Up to date", "2 new chapters", "No Wi-Fi", "Couldn't check": for four seconds, then at rest again
// A screen owns one, starts it from a tap with what to ask and how to tell that the answer is in, draws the button
// and the words where its header has room, and passes busy() and work() on: the board calls work() between touches
// while there is something to wait for, which is the only clock a screen has that is finer than the minute.
#include <functional>
#include <memory>
#include <string>
#include "ui.h"

namespace ui {

struct CheckNow;
CheckNow *checkSaid = nullptr;   // the button last pressed, for the simulator's "said"

struct CheckNow {
  enum State : uint8_t { REST, CHECKING, RESULT } state = REST;
  static constexpr uint32_t DWELL_MS = 4000, GIVE_UP_MS = 45000;
  std::string msg; bool strong = false; uint32_t at = 0;
  std::function<bool()> done;                 // the answer is in (or will not come)
  std::function<void(CheckNow &)> finish;     // reads it and calls result()
  std::function<uint32_t()> moving;           // optional: a count that rises while the answer is coming, so a long
  uint32_t seen = 0;                          // check gives up only after GIVE_UP_MS with no step taken

  int drop = 0;   // set lower by this much on a screen whose title row is
  Rect button() const { return {W() - M - 56, SB_H + 4 + drop, 56, 56}; }
  static constexpr int ROOM = 56 + 16;   // what a title row gives up to it
  static bool radiosOff() { return !cfg.wifiOn || cfg.airplane; }

  void reset() { state = REST; done = nullptr; finish = nullptr; moving = nullptr; }
  void result(const std::string &m, bool bold = false) { checkSaid = this; state = RESULT; msg = m; strong = bold; at = hal::ms(); invalidate(); }
  // a tap on the button. Twice does nothing more; with the radio switched off there is nothing to wait for
  void start(const std::function<void()> &ask, std::function<bool()> isDone, std::function<void(CheckNow &)> onDone, std::function<uint32_t()> steps = nullptr) {
    if (state == CHECKING) return;
    if (radiosOff()) { result("No Wi-Fi"); return; }
    checkSaid = this; done = std::move(isDone); finish = std::move(onDone); moving = std::move(steps); seen = moving ? moving() : 0;
    state = CHECKING; at = hal::ms(); ask(); invalidate();
  }
  bool busy() const { return state != REST; }
  void work() {
    if (state == CHECKING) {
      if (moving) { uint32_t n = moving(); if (n != seen) { seen = n; at = hal::ms(); } }
      if (done && done()) { if (finish) finish(*this); if (state == CHECKING) result("Couldn't check"); }
      else if (hal::ms() - at >= GIVE_UP_MS) result(st.wifi ? "Couldn't check" : "No Wi-Fi");
    } else if (state == RESULT && hal::ms() - at >= DWELL_MS) { state = REST; invalidate(); }
  }
  bool showing() const { return state != REST; }
  std::string words() const { return state == CHECKING ? "Checking\xE2\x80\xA6" : state == RESULT ? msg : std::string(); }
  const Font &font() const { return state == RESULT && strong ? F22S : F22; }
  int wordsWidth() const { return showing() ? width(font(), words()) : 0; }
  void drawWords(int x, int cy, Align a = RIGHT) const { if (showing()) text(font(), x, cy, words(), a); }
  void drawButton(bool focused = false) const {
    Rect b = button(); int cx = b.x + 28, cy = b.y + 28;
    if (state == CHECKING && focused) { outline(b.x, b.y, 56, 56, 28, 4); cv.fillCircle(cx, cy, 20, BLACK); icon(IC26, cx, cy, IC_REFRESH_CW, WHITE); }
    else if (state == CHECKING) { fillRound(b.x, b.y, 56, 56, 28); icon(IC26, cx, cy, IC_REFRESH_CW, WHITE); }
    else { outline(b.x, b.y, 56, 56, 28, focused ? 4 : 2); icon(IC26, cx, cy, IC_REFRESH_CW); }
  }
  bool hit(const Event &e) const { return e.type == Ev::Tap && inside(button(), e.x, e.y); }
};

// The button as one more place for the outline of a ui::Paged list: after the last item, as a sheet's close button
// is. keys() is given each event before the list has it and says whether it took it.
struct CheckStop {
  bool on = false;
  bool keys(Paged &p, const Event &e, bool available, const std::function<void()> &go) {
    bool key = e.type == Ev::Key || e.type == Ev::KeyLong;
    if (!key) { if (on && e.type != Ev::Tick && e.type != Ev::Tilt) { on = false; invalidate(); } return false; }   // touch puts the outline away
    if (!available) { on = false; return false; }
    if (e.arg == hal::ACT_SELECT) { if (on && e.type == Ev::Key) go(); return on; }
    int d = e.arg == hal::ACT_NEXT ? 1 : -1, n = p.count();
    if (on) { if (d < 0) { on = false; p.focus = n ? n - 1 : -1; if (n) p.page = p.pageOf(p.focus); } invalidate(); return true; }
    if (d > 0 && ((p.focus >= 0 && p.focus == n - 1) || (!n && e.type == Ev::KeyLong))) { on = true; p.focus = -1; invalidate(); return true; }
    return false;
  }
};

// "1 new book", "3 new posts": what a check found, or that it found nothing
inline std::string foundWords(int n, const char *one, const char *many) {
  if (n <= 0) return "Up to date";
  char b[40]; snprintf(b, sizeof b, "%d new %s", n, n == 1 ? one : many); return b;
}

}  // namespace ui
