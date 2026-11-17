#pragma once
// The reader's screens: Library, the reading page, its menu, and the chapter list.
// Reading page: tap the right third, swipe left or press Next for the next page; the left third, swipe right or
// Prev for the previous one; tap the middle for the menu; Select goes back to the Library.
#include "../ui/ui.h"
#include "book.h"

namespace reader {
using namespace ui;
using book::bk;

inline std::string chapterTitle(int i) { std::string t; int n = book::chapterNum(bk.chapters[i], t); return n ? std::to_string(n) + "  " + t : t; }
inline bool nextKey(const Event &e) { return (e.type == Ev::Key && e.arg == hal::ACT_NEXT) || (e.type == Ev::Swipe && e.arg == DIR_UP); }
inline bool prevKey(const Event &e) { return (e.type == Ev::Key && e.arg == hal::ACT_PREV) || (e.type == Ev::Swipe && e.arg == DIR_DOWN); }

// ---- chapter list ----
struct Chapters : Screen {
  int page = 0; bool fresh = true;
  int perPage() const { return (H() - CONTENT_Y - 28) / ROW_H; }
  int pages() const { return ((int)bk.chapters.size() + perPage() - 1) / perPage(); }
  void enter() override { fresh = true; }
  void draw() override {
    int per = perPage(), m = margin(); if (fresh) { page = bk.ch / per; fresh = false; } if (page >= pages()) page = pages() - 1;
    cv.clear(); statusBar(); navHeader("Chapters");
    for (int i = 0; i < per && page * per + i < (int)bk.chapters.size(); i++) {
      int c = page * per + i, y = CONTENT_Y + i * ROW_H, cy = y + ROW_H / 2;
      if (c == bk.ch) fillRound(m + 4, cy - 4, 8, 8, 4);
      text(c == bk.ch ? F16B : F16, m + 28, cy, fit(c == bk.ch ? F16B : F16, chapterTitle(c), W() - 2 * m - 28).c_str());
      if (i < per - 1 && c < (int)bk.chapters.size() - 1) rule(m + 28, y + ROW_H - 1, W() - 2 * m - 28);
    }
    pageFooter(page, pages());
  }
  void turnTo(int p) { if (p >= 0 && p < pages()) { page = p; invalidate(); } }
  bool onEvent(const Event &e) override {
    if (nextKey(e)) { turnTo(page + 1); return true; }
    if (prevKey(e)) { turnTo(page - 1); return true; }
    if (e.type == Ev::Tap && e.y >= CONTENT_Y) {
      int c = page * perPage() + (e.y - CONTENT_Y) / ROW_H;
      if ((e.y - CONTENT_Y) / ROW_H < perPage() && c < (int)bk.chapters.size()) { book::openChapter(cv, c); book::savePlace(); pop(); pop(); }   // back to the page
      return true;
    }
    return false;
  }
} chaptersScreen;

// ---- reading menu: text size, line spacing, chapters, orientation lock ----
struct Menu : Screen {
  struct Geo { Rect size, spacing; int capY1, capY2, rowY, noteY; };
  Geo geo() const {
    int m = margin(), w = W() - 2 * m;
    if (portrait()) return {{m, 72, w, 32}, {m, 132, w, 32}, 62, 122, 176, 276};
    int half = (w - 16) / 2; return {{m, 72, half, 32}, {m + half + 16, 72, half, 32}, 62, 62, 112, 216};
  }
  void draw() override {
    static const char *const SIZES[] = {"Small", "Medium", "Large"}, *const SPACE[] = {"Tight", "Normal", "Loose"};
    Geo g = geo(); char b[64];
    cv.clear(); statusBar(); navHeader(fit(F16B, bk.title, W() - 2 * margin() - 20).c_str());
    text(F12B, g.size.x, g.capY1, "TEXT SIZE"); segmented(g.size.x, g.size.y, g.size.w, g.size.h, SIZES, 3, cfg.bookFont);
    text(F12B, g.spacing.x, g.capY2, "LINE SPACING"); segmented(g.spacing.x, g.spacing.y, g.spacing.w, g.spacing.h, SPACE, 3, cfg.bookSpacing);
    rowValue(g.rowY, IC_LIBRARY, "Chapters", fit(F12, chapterTitle(bk.ch), W() - 2 * margin() - 136).c_str());
    rowSwitch(g.rowY + ROW_H, IC_LOCK, "Lock rotation", cfg.readLock, true);
    snprintf(b, sizeof b, "%d%% read  \xC2\xB7  chapter %d of %d", bk.percent(), bk.ch + 1, (int)bk.chapters.size());
    text(F12, W() / 2, g.noteY, b, CENTER);
  }
  bool onEvent(const Event &e) override {
    if (e.type != Ev::Tap || e.y < CONTENT_Y) return false;
    Geo g = geo(); int s;
    if ((s = segmentAt(g.size.x, g.size.y, g.size.w, g.size.h, 3, e.x, e.y)) >= 0) cfg.bookFont = s;
    else if ((s = segmentAt(g.spacing.x, g.spacing.y, g.spacing.w, g.spacing.h, 3, e.x, e.y)) >= 0) cfg.bookSpacing = s;
    else if (e.y >= g.rowY && e.y < g.rowY + ROW_H) { push(&chaptersScreen); return true; }
    else if (e.y >= g.rowY + ROW_H && e.y < g.rowY + 2 * ROW_H) cfg.readLock = !cfg.readLock;
    else return true;
    store::saveSettings(); invalidate(); return true;
  }
} menuScreen;

// ---- the page ----
struct Page : Screen {
  bool holdsRotation() const override { return cfg.readLock; }
  void draw() override {
    if (bk.laidW != cv.W || bk.laidH != cv.H || bk.size != cfg.bookFont || bk.spacing != cfg.bookSpacing)   // turned, or restyled from the menu
      book::paginate(cv, cfg.bookFont, cfg.bookSpacing, bk.pageStart(bk.page));
    cv.clear(); book::drawPage(cv);
    char b[32]; snprintf(b, sizeof b, "%d / %d", bk.page + 1, bk.npages());
    int x = bk.textX / S, cy = H() - 12, pw = text(F12, W() - x, cy, b, RIGHT);
    text(F12, x, cy, fit(F12, chapterTitle(bk.ch), W() - 2 * x - pw - 16).c_str());
  }
  void turn(int d) { int ch = bk.ch; if (!book::turn(cv, d)) return; if (bk.ch != ch || ++turns % 10 == 0) book::savePlace(); invalidate(); }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Key && e.arg == hal::ACT_NEXT) { turn(1); return true; }
    if (e.type == Ev::Key && e.arg == hal::ACT_PREV) { turn(-1); return true; }
    if (e.type == Ev::Swipe && (e.arg == DIR_LEFT || e.arg == DIR_RIGHT)) { turn(e.arg == DIR_LEFT ? 1 : -1); return true; }
    if (e.type == Ev::Tap) {
      if (e.x < W() / 3) turn(-1); else if (e.x >= W() - W() / 3) turn(1); else { book::savePlace(); push(&menuScreen); }
      return true;
    }
    if (e.type == Ev::Key && e.arg == hal::ACT_SELECT) book::savePlace();   // leaving: the system's "back" follows
    return false;
  }
private:
  int turns = 0;
} pageScreen;

// ---- library ----
struct Library : Screen {
  static constexpr int LROW = 48;
  int page = 0;
  int perPage() const { return (H() - CONTENT_Y - 24) / LROW; }
  int pages() const { int n = (int)book::lib.size(); return n ? (n + perPage() - 1) / perPage() : 1; }
  void enter() override { book::scan(); page = 0; }
  void draw() override {
    int per = perPage(), m = margin(), n = (int)book::lib.size(); if (page >= pages()) page = pages() - 1;
    cv.clear(); statusBar(); navHeader("Books");
    if (!n) { text(F16B, W() / 2, H() / 2 - 4, "No books yet", CENTER); text(F12, W() / 2, H() / 2 + 20, "Copy books into the books folder", CENTER); return; }
    for (int i = 0; i < per && page * per + i < n; i++) {
      const book::Entry &b = book::lib[page * per + i]; int y = CONTENT_Y + i * LROW; char pc[8];
      if (b.stamp) snprintf(pc, sizeof pc, "%d%%", b.pct); else snprintf(pc, sizeof pc, "New");
      icon(IC16, m + 8, y + 16, IC_BOOK_OPEN);
      text(F16, m + 28, y + 16, fit(F16, b.title, W() - 2 * m - 28).c_str());
      int pw = text(F12, W() - m, y + 34, pc, RIGHT);
      text(F12, m + 28, y + 34, fit(F12, b.author, W() - 2 * m - 28 - pw - 12).c_str());
      if (i < per - 1 && page * per + i < n - 1) rule(m + 28, y + LROW - 1, W() - 2 * m - 28);
    }
    pageFooter(page, pages());
  }
  void turnTo(int p) { if (p >= 0 && p < pages()) { page = p; invalidate(); } }
  bool onEvent(const Event &e) override {
    if (nextKey(e)) { turnTo(page + 1); return true; }
    if (prevKey(e)) { turnTo(page - 1); return true; }
    if (e.type == Ev::Tap && e.y >= CONTENT_Y) {
      int row = (e.y - CONTENT_Y) / LROW, i = page * perPage() + row;
      if (row < perPage() && i < (int)book::lib.size() && book::open(cv, book::lib[i].path)) push(&pageScreen);
      return true;
    }
    return false;
  }
} libraryScreen;

}  // namespace reader
