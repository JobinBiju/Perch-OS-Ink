#pragma once
// The sleep screen: what the glass keeps showing while the device sleeps, since e-paper holds an image without power.
// The cover of the book being read fills it edge to edge, in the panel's four greys from the large sidecar (name.cvl),
// scaled to cover the glass and cropped evenly, as CSS object-fit: cover does. A book without a cover shows its
// initials, title and how far in; without a book, the time and date. The power code pushes it and refreshes in full just before deep
// sleep; on waking, any touch or button takes it away (the simulator's "sleep" command does the same).
#include "../ui/ui.h"
#include "../sys/photos.h"
#include "book.h"

namespace asleep {
using namespace ui;

struct Sleep : Screen {
  // a book without a cover: a grey board the size its cover would be, and its initials large on a rounded plate of paper
  static void standIn(const Rect &c, const std::string &name) {
    fillRound(c.x, c.y, c.w, c.h, 6, LIGHT); outline(c.x, c.y, c.w, c.h, 6);
    std::string in = initials(name); int cx = c.x + c.w / 2, cy = c.y + c.h / 2, tw = width(F84X, in, -3), pw = tw + 24 > 160 ? tw + 24 : 160;
    fillRound(cx - pw / 2, cy - 50, pw, 100, 16, WHITE); text(F84X, cx, cy, in, CENTER, BLACK, -3);
  }
  bool grey() const override { return true; }   // the cover's greys; this frame is refreshed in full anyway
  // new manga chapters that arrived while asleep, in a pill at the foot (none until the Manga app is next opened)
  void news() {
    int n = store::getInt("manganew", 0); if (n <= 0) return;
    char b[32]; snprintf(b, sizeof b, n == 1 ? "1 new chapter" : "%d new chapters", n);
    int w = 16 + 24 + 10 + width(F22S, b) + 20, x = 24, y = H() - 24 - 48;
    fillRound(x, y, w, 48, 24, WHITE); outline(x, y, w, 48, 24); icon(IC24, x + 16 + 12, y + 24, IC_MANGA_PANELS); text(F22S, x + 16 + 24 + 10, y + 24, b);
  }
  void draw() override { drawPage(); news(); }
  void drawPage() {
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
    if (b.kind == 1) {   // a manga chapter: its series' cover, the screen-sized one (the shelf's on a card from before it)
      std::vector<uint8_t> px; int w = 0, h = 0;
      if (photos::load(lastMangaCover(true), px, w, h) == 1 || photos::load(lastMangaCover(), px, w, h) == 1) { greyImage({0, 0, W(), H()}, px, w, h, 4, 0, false); return; }
    } else if (b.kind != 2 && coverImage({0, 0, W(), H()}, b.path, 4, 0, false)) return;   // the cover alone, edge to edge
    const std::string &name = b.kind == 2 && !b.detail.empty() ? b.detail : b.title;   // the stand-in's letters: a post's are its publication's
    char pc[64]; if (b.kind == 1) snprintf(pc, sizeof pc, "%s", b.detail.c_str()); else snprintf(pc, sizeof pc, "Chapter %d \xc2\xb7 %d%%", b.chapter, b.pct);   // "Ch 112 · p 5/19"
    if (b.kind == 2) snprintf(pc, sizeof pc, "%s \xc2\xb7 %d%%", fit(F22, b.detail, 280).c_str(), b.pct);   // a post has no cover: its title, and its publication where a book's chapter is
    if (p) {   // no cover: the stand-in across the width, the title and progress under it
      Rect c{24, 24, 432, 648};
      standIn(c, name);
      text(F28B, 24, 704, fit(F28B, b.title, 432));
      text(F22, 24, 744, pc); text(F22, 456, 744, "Asleep", RIGHT);
    } else {   // the cover full height on the left, the book beside it
      Rect c{24, 24, 288, 432};
      standIn(c, name);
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
