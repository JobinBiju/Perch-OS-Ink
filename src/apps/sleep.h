#pragma once
// The sleep screen: what the glass keeps showing while the device sleeps, since e-paper holds an image without power.
// The cover of the book being read fills it edge to edge, in the panel's four greys from the large sidecar (name.cvl),
// scaled to cover the glass and cropped evenly, as CSS object-fit: cover does. A book without a cover shows its
// initials, title and how far in; without a book, the time and date. The power code pushes it and refreshes in full just before deep
// sleep; on waking, any touch or button takes it away (the simulator's "sleep" command does the same).
#include "../ui/ui.h"
#include "book.h"

namespace asleep {
using namespace ui;

struct Sleep : Screen {
  bool grey() const override { return true; }   // the cover's greys; this frame is refreshed in full anyway
  void draw() override {
    cv.clear(); bool p = portrait();
    const LastBook &b = last;
    const char *wake = cfg.touchWake ? "Tap or press a button to wake" : "Press a button to wake";
    if (!b.valid) {   // no book yet: a clock face
      static const char *const DAY[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
      static const char *const MON[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
      char d[40]; snprintf(d, sizeof d, "%s, %d %s", DAY[st.wday % 7], st.day, MON[(st.month + 11) % 12]);
      text(F84X, W() / 2, H() / 2 - 40, timeText(), CENTER); text(F28, W() / 2, H() / 2 + 40, d, CENTER);
      text(F22, W() / 2, H() - 40, wake, CENTER); return;
    }
    if (coverImage({0, 0, W(), H()}, b.path, 4, 0, false)) return;   // the cover alone, edge to edge
    char pc[24]; snprintf(pc, sizeof pc, "Chapter %d \xc2\xb7 %d%%", b.chapter, b.pct);
    if (p) {   // no cover: the stand-in across the width, the title and progress under it
      Rect c{24, 24, 432, 648};
      cover(c, b.title, F84X, "");
      text(F28B, 24, 704, fit(F28B, b.title, 432));
      text(F22, 24, 744, pc); text(F22, 456, 744, "Asleep", RIGHT);
    } else {   // the cover full height on the left, the book beside it
      Rect c{24, 24, 288, 432};
      cover(c, b.title, F84X, "");
      int x = 344, w = W() - x - 24, y = 72; std::string lines[3]; int n = wrap(F28B, b.title, w, 3, lines);
      for (int i = 0; i < n; i++, y += 36) text(F28B, x, y, lines[i]);
      y += 16; bar(x, y, w, b.pct); y += 40; text(F24, x, y, pc);
      caption(x, H() - 88, "ASLEEP"); text(F22, x, H() - 48, fit(F22, wake, w));
    }
  }
  bool onEvent(const Event &e) override {   // waking: anything but a tick or a turn
    if (e.type == Ev::Tick || e.type == Ev::Rotate) return true;
    refresher.forceFull = true; pop(); return true;
  }
} sleepScreen;

inline void show() { if (top() != &sleepScreen) { push(&sleepScreen); refresher.forceFull = true; } }

}  // namespace asleep
