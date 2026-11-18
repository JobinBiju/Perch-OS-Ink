#pragma once
// The reader's screens: Library, the Reading menu for a book, the page, and the chapter list.
// As on the LCD Perch, a book opens straight on its page. On the page: tap the right third, swipe left or press Next
// for the next page; the left third, swipe right or Prev for the previous one. Tapping the middle opens the Reading
// menu over the page, and "Continue reading" closes it; the chapter name at the top or Select go back to the Library.
#include "../ui/ui.h"
#include "book.h"
#include "dict.h"

namespace reader {
using namespace ui;
using book::bk;

inline std::string chapterLabel(int i) { std::string t; int n = book::chapterNum(bk.chapters[i], t); return n ? "Chapter " + std::to_string(n) : t; }

// ---- a definition: the headword, then the dictionary's text wrapped into pages (swipe up or Next for more) ----
struct Define : Screen {
  struct Ln { std::string t; char kind; };   // 'p' part of speech, 'a' examples or synonyms (set in), 'n' the rest
  std::string word; dict::Result res; std::vector<Ln> lines; int page = 0, laidW = 0;
  void look(const std::string &w) { word = w; res = dict::lookup(w); laidW = 0; page = 0; }
  int top() { return CONTENT_Y + (res.found ? 16 : 0); }
  int perPage() { return (H() - top() - 64) / 36; }
  void layout() {
    lines.clear(); laidW = W();
    std::string t = res.text; size_t i = 0;
    while (i <= t.size()) {   // each line of the text, greedily wrapped at spaces
      size_t nl = t.find('\n', i); std::string para = t.substr(i, nl == std::string::npos ? std::string::npos : nl - i);
      char kind = para == "noun" || para == "verb" || para == "adjective" || para == "adverb" ? 'p' : !para.compare(0, 5, "e.g. ") || !para.compare(0, 6, "also: ") ? 'a' : 'n';
      if (kind == 'p') for (auto &c : para) c = toupper(c);
      const Font &f = kind == 'a' ? F22 : F24; int w = W() - 48 - (kind == 'a' ? 24 : 0);
      std::string line; size_t k = 0;
      while (k < para.size()) {
        size_t sp = para.find(' ', k); std::string wd = para.substr(k, sp == std::string::npos ? std::string::npos : sp - k);
        std::string trial = line.empty() ? wd : line + " " + wd;
        if (!line.empty() && width(f, trial) > w) { lines.push_back({line, kind}); line = wd; } else line = trial;
        if (sp == std::string::npos) break; k = sp + 1;
      }
      lines.push_back({fit(f, line, w), kind});
      if (nl == std::string::npos) break; i = nl + 1;
    }
  }
  int pages() { int n = (int)lines.size(), per = perPage(); return n ? (n + per - 1) / per : 1; }
  void draw() override {
    if (laidW != W()) layout();
    cv.clear(); statusBar(); navHeader(res.found ? res.head : word);
    if (!res.haveDict || !res.found) {
      text(F28B, W() / 2, H() / 2 - 24, res.haveDict ? "Not in the dictionary" : "No dictionary", CENTER);
      text(F22, W() / 2, H() / 2 + 20, res.haveDict ? fit(F22, "\xe2\x80\x9c" + word + "\xe2\x80\x9d", W() - 48) : "Put a StarDict dictionary in the dict folder", CENTER);
      return;
    }
    int per = perPage(), y = top();
    if (page >= pages()) page = pages() - 1;
    for (int i = page * per; i < (int)lines.size() && i < (page + 1) * per; i++, y += 36) {
      const Ln &l = lines[i];
      if (l.kind == 'p') caption(24, y + 18, l.t.c_str()); else if (l.kind == 'a') text(F22, 48, y + 18, l.t); else text(F24, 24, y + 18, l.t);
    }
    caption(24, H() - 28, fit(F20S, dict::d.name, W() / 2).c_str());
    if (pages() > 1) { char b[16]; snprintf(b, sizeof b, "%d / %d", page + 1, pages()); text(F20M, W() - 24, H() - 28, b, RIGHT); }
  }
  bool onEvent(const Event &e) override {
    int d = (e.type == Ev::Key && e.arg == hal::ACT_NEXT) || (e.type == Ev::Swipe && e.arg == DIR_UP) ? 1 : (e.type == Ev::Key && e.arg == hal::ACT_PREV) || (e.type == Ev::Swipe && e.arg == DIR_DOWN) ? -1 : 0;
    if (d && page + d >= 0 && page + d < pages()) { page += d; invalidate(); }
    return d != 0;
  }
} defineScreen;

// ---- the page ----
Screen *menu();   // the Reading menu, defined below
struct Page : Screen {
  void draw() override {
    if (bk.laidW != cv.W || bk.laidH != cv.H || bk.size != cfg.bookFont || bk.spacing != cfg.bookSpacing)   // turned, or restyled from the menu
      book::paginate(cv, cfg.bookFont, cfg.bookSpacing, bk.pageStart(bk.page));
    cv.clear();
    // one quiet line of chrome: back and chapter on the left, clock and battery on the right
    icon(IC24, 28, 28, IC_CHEVRON_LEFT); icon(IC26, W() - 24 - 13, 28, batteryIcon());
    int tw = text(F20M, W() - 24 - 26 - 10, 28, timeText(), RIGHT);
    int rx = W() - 24 - 26 - 10 - tw - 24 - 20;   // a bookmarked page shows a ribbon left of the clock
    if (book::markHere() >= 0) { fill(rx, 0, 20, 48); for (int i = 0; i < 8; i++) fill(rx + 9 - i, 40 + i, 2 + 2 * i, 1, WHITE); }   // hangs from the top edge, notched
    text(F20M, 46, 28, fit(F20M, chapterLabel(bk.ch), rx - 24 - 46));
    book::showNotes(); book::drawPage(cv, sel);
    if (selecting()) { drawBar(); return; }
    // footer: progress through the book as a hairline, page in chapter on the left, book percent on the right
    int y = H() - 52, w = W() - 64, pct = bk.percent(); char b[24];
    fill(32, y, w, 2, LIGHT); fill(32, y, w * pct / 100 < 2 ? 2 : w * pct / 100, 2, BLACK);
    if (!note.empty()) text(F20M, 32, y + 24, fit(F20M, note, w - 96));   // "Synced from ...", until the next page turn
    else { snprintf(b, sizeof b, "%d / %d", bk.page + 1, bk.npages()); text(F20M, 32, y + 24, b); }
    snprintf(b, sizeof b, "%d%%", pct); text(F20M, W() - 32, y + 24, b, RIGHT);
  }
  void enter() override { note.clear(); sel = book::Range(); book::syncPull(); }   // has another device read further?
  void leave() { book::savePlace(); book::syncPush(); }
  void turn(int d) { int ch = bk.ch; if (!book::turn(cv, d)) return; note.clear(); book::touched(); if (bk.ch != ch || ++turns % 10 == 0) book::savePlace(); invalidate(); }
  // ---- highlighting: hold a word to select it, tap another word to stretch the selection to it, then Highlight.
  // Holding a highlighted word selects the whole highlight, with Remove instead. The buttons sit at the bottom, or at
  // the top when the selection starts in the lower half of the page.
  book::Range sel, anchor; int existing = -1;
  bool selecting() const { return !sel.empty(); }
  bool barTop() { return book::rangeY(sel) > H() / 2; }
  Rect barRect() { return barTop() ? Rect{0, 0, W(), 96} : Rect{0, H() - 96, W(), 96}; }
  // three buttons for a single word (Cancel, Define, Highlight), two otherwise
  bool oneWord() const { return existing < 0 && sel.a == anchor.a && sel.b == anchor.b; }
  Rect btn(int i) { Rect b = barRect(); int n = oneWord() ? 3 : 2, w = (W() - 48 - 16 * (n - 1)) / n; return {24 + i * (w + 16), b.y + 16, w, 64}; }
  Rect cancelBtn() { return btn(0); }
  Rect defineBtn() { return oneWord() ? btn(1) : Rect{0, 0, 0, 0}; }
  Rect actBtn() { return btn(oneWord() ? 2 : 1); }
  void drawBar() {
    Rect b = barRect(); fill(b.x, b.y, b.w, b.h, WHITE); fill(0, barTop() ? b.y + b.h - 1 : b.y, W(), 1);
    button(cancelBtn(), "Cancel", false, F24B); if (oneWord()) button(defineBtn(), "Define", false, F24B);
    button(actBtn(), existing >= 0 ? "Remove" : "Highlight", true, F24B);
  }
  void clearSel() { sel = anchor = book::Range(); existing = -1; invalidate(); }
  bool selectEvent(const Event &e) {
    if (e.type == Ev::Key && e.arg == hal::ACT_SELECT) { clearSel(); return true; }
    if (e.type == Ev::LongPress) { clearSel(); }   // a fresh hold starts over, below
    else if (e.type == Ev::Tap) {
      if (inside(cancelBtn(), e.x, e.y)) { clearSel(); return true; }
      if (oneWord() && inside(defineBtn(), e.x, e.y)) { defineScreen.look(book::plain(sel.a, sel.b)); clearSel(); push(&defineScreen); return true; }
      if (inside(actBtn(), e.x, e.y)) { if (existing >= 0) book::removeNote(existing); else book::addNote(sel); clearSel(); return true; }
      if (inside(barRect(), e.x, e.y)) return true;
      book::Range w = book::wordAt(e.x, e.y);
      if (!w.empty() && existing < 0) { sel = w.a < anchor.a ? book::Range{w.a, anchor.b} : book::Range{anchor.a, w.b}; invalidate(); }
      return true;
    }
    else return true;   // no turning, swiping or tilting while a selection is up
    return false;
  }
  bool onEvent(const Event &e) override {
    if (selecting() && selectEvent(e)) return true;
    if (e.type == Ev::LongPress) {   // hold a word: select it, or the highlight it is part of
      book::Range w = book::wordAt(e.x, e.y); if (w.empty()) return true;
      existing = book::noteAt(w); sel = anchor = existing >= 0 ? book::rangeOf(book::notes[existing]) : w; invalidate(); return true;
    }
    if (e.type == Ev::Key && e.arg == hal::ACT_NEXT) { turn(1); return true; }
    if (e.type == Ev::Key && e.arg == hal::ACT_PREV) { turn(-1); return true; }
    if (e.type == Ev::Swipe && (e.arg == DIR_LEFT || e.arg == DIR_RIGHT)) { turn(e.arg == DIR_LEFT ? 1 : -1); return true; }
    if (e.type == Ev::Tilt) { if (cfg.tiltTurn) turn(e.arg ? 1 : -1); return true; }
    if (e.type == Ev::Tap) {
      if (e.y < 56 && e.x < W() / 2) { leave(); pop(); }
      else if (e.y < 56) { book::toggleMark(); invalidate(); }   // the top right corner: bookmark this page, or take the mark away
      else if (e.x < W() / 3) turn(-1); else if (e.x >= W() - W() / 3) turn(1); else { book::savePlace(); push(menu()); }   // the middle: the Reading menu, over the page
      return true;
    }
    if (e.type == Ev::Key && e.arg == hal::ACT_SELECT) leave();   // leaving: the system's "back" follows
    if (e.type == Ev::Tick && book::notesSynced()) invalidate();   // bookmarks and highlights from another device
    if (e.type == Ev::Tick) { std::string from = book::syncApply(cv); if (!from.empty()) { note = "Synced from " + from; invalidate(); } }
    return false;
  }
private:
  int turns = 0; std::string note;
} pageScreen;

// ---- chapter list: 64 px rows, ten to a portrait page, two columns of five in landscape ----
struct Chapters : Paged {
  static constexpr int CROW = 64;
  bool fresh = true;
  int count() override { return (int)bk.chapters.size(); }
  int perCol() { return (H() - CONTENT_Y - 48) / CROW; }
  int cols() { return portrait() ? 1 : 2; }
  int perPage() override { return perCol() * cols(); }
  int dotsY() override { return H() - 17; }
  Rect slot(int k) override { int cw = W() / cols(); return {(k / perCol()) * cw, CONTENT_Y + (k % perCol()) * CROW, cw, CROW}; }
  void enter() override { fresh = true; focus = -1; }
  void draw() override {
    if (fresh) { page = bk.ch / perPage(); fresh = false; } clamp();
    cv.clear(); statusBar(); navHeader("Chapters");
    int per = perPage(), n = count();
    for (int k = 0; k < per && page * per + k < n; k++) {
      int c = page * per + k; Rect r = slot(k); int cy = r.y + CROW / 2; bool cur = c == bk.ch;
      std::string title; int num = book::chapterNum(bk.chapters[c], title); char nb[8]; snprintf(nb, sizeof nb, "%d", num);
      if (cur) { fill(r.x, r.y, r.w, r.h); icon(IC24, r.x + r.w - 24 - 12, cy, IC_BOOKMARK, WHITE); }
      if (num) text(cur ? F26B : F26S, r.x + 24, cy, nb, LEFT, cur ? WHITE : BLACK);
      text(cur ? F26B : F26, r.x + 72, cy, fit(cur ? F26B : F26, title, r.w - 72 - 24 - (cur ? 36 : 0)), LEFT, cur ? WHITE : BLACK);
      bool lastInCol = k % perCol() == perCol() - 1 || c == n - 1, nextCur = c + 1 == bk.ch && !lastInCol;
      if (!cur && !lastInCol && !nextCur) rule(r.x + 24, r.y + CROW - 1, r.w - 48);
    }
    if (cols() == 2) fill(W() / 2, CONTENT_Y + 16, 1, perCol() * CROW - 32);
    drawPaging();
  }
  void activate(int i) override { book::openChapter(cv, i); book::touched(); book::savePlace(); pop(); pop(); }   // chapters and the menu close onto the page
} chaptersScreen;

// ---- notes: bookmarks and highlights in reading order, 96 px rows (what and where, then the words), a bin on each ----
struct Notes : Paged {
  static constexpr int ROW = 96;
  struct Item { bool hl; int i; };   // a highlight (book::notes[i]) or a bookmark (book::marks[i])
  std::vector<Item> items;
  void collect() {
    items.clear(); size_t m = 0, n = 0;
    auto markPos = [](int i) { return std::make_pair(book::marks[i].ch, book::markAt(book::marks[i])); };
    auto notePos = [](int i) { return std::make_pair(book::notes[i].ch, book::rangeOf(book::notes[i]).a); };
    while (m < book::marks.size() || n < book::notes.size()) {
      bool takeNote = m == book::marks.size() || (n < book::notes.size() && notePos(n) < markPos(m));
      items.push_back(takeNote ? Item{true, (int)n++} : Item{false, (int)m++});
    }
  }
  int count() override { return (int)items.size(); }
  int perPage() override { return (H() - CONTENT_Y - 48) / ROW; }
  int dotsY() override { return H() - 21; }
  Rect slot(int k) override { return {0, CONTENT_Y + k * ROW, W() - 88, ROW}; }
  Rect del(int k) { return {W() - 88, CONTENT_Y + k * ROW, 88, ROW}; }
  Rect focusRect(int k) override { Rect r = slot(k); return {8, r.y + 4, W() - 16, r.h - 8}; }
  void enter() override { collect(); page = 0; focus = -1; }
  void draw() override {
    clamp(); cv.clear(); statusBar(); navHeader("Notes");
    int per = perPage(), n = count();
    if (!n) {
      text(F28B, W() / 2, H() / 2 - 40, "No notes yet", CENTER);
      text(F22, W() / 2, H() / 2 + 4, "Tap a page's top right corner to bookmark it", CENTER);
      text(F22, W() / 2, H() / 2 + 36, "Hold a word to highlight", CENTER);
      return;
    }
    for (int k = 0; k < per && page * per + k < n; k++) {
      const Item &it = items[page * per + k]; Rect r = slot(k); int ch, pct; std::string words;
      if (it.hl) { const book::Note &h = book::notes[it.i]; book::Range g = book::rangeOf(h); ch = h.ch; pct = h.pct; words = "\xe2\x80\x9c" + book::plain(g.a, g.b, 120) + "\xe2\x80\x9d"; }
      else { const book::Mark &m = book::marks[it.i]; ch = m.ch; pct = m.pct; words = book::markText(m); }
      char pc[8]; snprintf(pc, sizeof pc, "%d%%", pct);
      int pw = text(F22S, r.x + r.w - 8, r.y + 30, pc, RIGHT);
      icon(IC24, 36, r.y + 30, it.hl ? IC_HIGHLIGHTER : IC_BOOKMARK);
      text(F24S, 60, r.y + 30, fit(F24S, chapterLabel(ch), r.w - 60 - 8 - pw - 16));
      text(it.hl ? RD22I : F22, 24, r.y + 64, fit(it.hl ? RD22I : F22, words, r.w - 24 - 8));
      icon(IC28, W() - 44, r.y + ROW / 2, IC_TRASH_2);
      if (k + 1 < per && page * per + k + 1 < n) rule(24, r.y + ROW - 1, W() - 48);
    }
    drawPaging();
  }
  void activate(int i) override { const Item &it = items[i]; if (it.hl) book::goNote(cv, it.i); else book::goMark(cv, it.i); pop(); pop(); }   // closes onto the page
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tap) for (int k = 0; k < perPage() && page * perPage() + k < count(); k++)
      if (inside(del(k), e.x, e.y)) {
        const Item &it = items[page * perPage() + k];
        if (it.hl) book::removeNote(it.i); else book::removeMark(it.i);
        collect(); invalidate(); return true;
      }
    return Paged::onEvent(e);
  }
} notesScreen;

// ---- go to a percentage: the number, the chapter it falls in, steppers of 1 and 10, Go ----
struct GoTo : Screen {
  int pct = 0;
  struct Geo { int numY, chY; Rect step[4], go; };
  Geo geo() const {
    int w = 96, gap = 16, x = (W() - 4 * w - 3 * gap) / 2; bool p = portrait(); int sy = p ? 520 : 296;
    Geo g{p ? 300 : 176, p ? 392 : 236, {}, p ? Rect{24, 696, 432, 80} : Rect{x, 384, 4 * w + 3 * gap, 64}};
    for (int i = 0; i < 4; i++) g.step[i] = {x + i * (w + gap), sy, w, 64};
    return g;
  }
  void enter() override { pct = bk.percent(); }
  void draw() override {
    static const char *const L[] = {"-10", "-1", "+1", "+10"};
    Geo g = geo(); char b[8]; snprintf(b, sizeof b, "%d%%", pct);
    cv.clear(); statusBar(); navHeader("Go to");
    text(portrait() ? F84X : F72X, W() / 2, g.numY, b, CENTER);
    text(F24, W() / 2, g.chY, fit(F24, chapterLabel(book::chapterAtPercent(pct)), W() - 48), CENTER);
    for (int i = 0; i < 4; i++) button(g.step[i], L[i], false, F24S);
    button(g.go, "Go", true, F28B);
  }
  bool onEvent(const Event &e) override {
    static const int D[] = {-10, -1, 1, 10};
    if (e.type == Ev::Key && (e.arg == hal::ACT_NEXT || e.arg == hal::ACT_PREV)) { step(e.arg == hal::ACT_NEXT ? 1 : -1); return true; }
    if (e.type != Ev::Tap) return false;
    Geo g = geo();
    for (int i = 0; i < 4; i++) if (inside(g.step[i], e.x, e.y)) { step(D[i]); return true; }
    if (inside(g.go, e.x, e.y)) { book::goPercent(cv, pct); pop(); pop(); return true; }
    return false;
  }
  void step(int d) { pct = std::max(0, std::min(100, pct + d)); invalidate(); }
} goToScreen;

// ---- Reading menu: the book, text size, line spacing, chapters, continue ----
struct Menu : Screen {
  struct Geo { Rect cover, size, spacing, chapters, marks, go, progress; int cap1, cap2; };
  Geo geo() const {
    if (portrait()) return {{24, 140, 112, 168}, {24, 376, 432, 64}, {24, 492, 432, 64}, {24, 584, 208, 80}, {248, 584, 208, 80}, {24, 696, 432, 80}, {152, 224, 312, 96}, 356, 472};
    return {{24, 136, 104, 156}, {392, 160, 384, 56}, {392, 260, 384, 56}, {392, 332, 184, 60}, {592, 332, 184, 60}, {392, 404, 384, 60}, {16, 392, 352, 72}, 140, 240};
  }
  void draw() override {
    static const char *const SIZES[] = {"Small", "Medium", "Large"}, *const SPACE[] = {"Tight", "Normal", "Loose"};
    Geo g = geo(); bool p = portrait(); char b[16]; std::string lines[3];
    cv.clear(); statusBar(); navHeader("Reading");
    cover(g.cover, bk.title, F28B, bk.path); snprintf(b, sizeof b, "%d%%", bk.percent());
    if (p) {   // title, author and progress beside the cover, centred on it
      int x = 160, w = W() - x - 24, n = wrap(F30B, bk.title, w, 3, lines), h = n * 38 + 6 + 30 + 12 + 28, y = g.cover.y + g.cover.h / 2 - h / 2;
      for (int i = 0; i < n; i++, y += 38) text(F30B, x, y + 19, lines[i]);
      y += 6; text(F24, x, y + 15, fit(F24, bk.author, w)); y += 30 + 12;
      int pw = text(F22S, x + w - 22, y + 14, b, RIGHT); icon(IC24, x + w - 8, y + 14, IC_CHEVRON_RIGHT); bar(x, y + 14, w - pw - 12 - 22, bk.percent());   // tap: Go to
    } else {   // under the cover, in the left column
      int x = 24, w = 336, y = g.cover.y + g.cover.h + 16, n = wrap(F28B, bk.title, w, 2, lines);
      for (int i = 0; i < n; i++, y += 36) text(F28B, x, y + 18, lines[i]);
      y += 6; text(F22, x, y + 14, fit(F22, bk.author, w)); y += 28 + 16;
      if (y + 28 <= H() - 8) { int pw = text(F22S, x + w - 22, y + 14, b, RIGHT); icon(IC24, x + w - 8, y + 14, IC_CHEVRON_RIGHT); bar(x, y + 14, w - pw - 12 - 22, bk.percent()); }
    }
    caption(g.size.x, g.cap1, "TEXT SIZE"); segmented(g.size, SIZES, 3, cfg.bookFont, p ? F24 : F22, p ? F24S : F22S);
    caption(g.spacing.x, g.cap2, "LINE SPACING"); segmented(g.spacing, SPACE, 3, cfg.bookSpacing, p ? F24 : F22, p ? F24S : F22S);
    card(g.chapters); int cy = g.chapters.y + g.chapters.h / 2;   // two cards, icon and label centred together
    auto half = [&](const Rect &r, const char *ic, const char *label) { int tw = width(F24, label), x = r.x + (r.w - 28 - 12 - tw) / 2; icon(IC28, x + 14, cy, ic); text(F24, x + 40, cy, label); };
    half(g.chapters, IC_LIST, "Chapters"); card(g.marks); half(g.marks, IC_BOOKMARK, "Notes");
    button(g.go, "Continue reading", true, F28B);
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Key && e.arg == hal::ACT_NEXT) { pop(); return true; }   // Next from the menu goes back to reading
    if (e.type != Ev::Tap || e.y < CONTENT_Y) return false;
    Geo g = geo(); int s;
    if ((s = segmentAt(g.size, 3, e.x, e.y)) >= 0) cfg.bookFont = s;
    else if ((s = segmentAt(g.spacing, 3, e.x, e.y)) >= 0) cfg.bookSpacing = s;
    else if (inside(g.chapters, e.x, e.y)) { push(&chaptersScreen); return true; }
    else if (inside(g.marks, e.x, e.y)) { push(&notesScreen); return true; }
    else if (inside(g.progress, e.x, e.y)) { push(&goToScreen); return true; }
    else if (inside(g.go, e.x, e.y) || inside(g.cover, e.x, e.y)) { pop(); return true; }
    else return true;
    book::paginate(cv, cfg.bookFont, cfg.bookSpacing, bk.pageStart(bk.page));   // the place and percent stay true to the new layout
    store::saveSettings(); invalidate(); return true;
  }
} menuScreen;
Screen *menu() { return &menuScreen; }

// ---- library: 148 px rows in portrait, a 2 x 2 shelf of cards in landscape ----
struct Library : Paged {
  int count() override { return (int)book::lib.size(); }
  int perPage() override { return 4; }
  int dotsY() override { return portrait() ? H() - 45 : H() - 17; }
  Rect slot(int k) override { return portrait() ? Rect{0, CONTENT_Y + k * 148, W(), 148} : Rect{24 + (k % 2) * 384, 128 + (k / 2) * 156, 368, 140}; }
  Rect focusRect(int k) override { Rect r = slot(k); return portrait() ? Rect{8, r.y + 4, r.w - 16, r.h - 8} : r; }
  void enter() override { book::scan(); page = 0; focus = -1; }
  void draw() override {
    clamp(); bool p = portrait(); int n = count(), per = perPage();
    cv.clear(); statusBar(); navHeader("Library");
    if (!n) { text(F28S, W() / 2, H() / 2 - 8, "No books yet", CENTER); text(F22, W() / 2, H() / 2 + 32, "Add books from a browser at perch.local", CENTER); return; }
    for (int k = 0; k < per && page * per + k < n; k++) {
      const book::Entry &b = book::lib[page * per + k]; Rect r = slot(k); int cy = r.y + r.h / 2;
      int cw = p ? 80 : 72, ch = p ? 120 : 108, x = r.x + (p ? 24 : 18), tx = x + cw + 20, tw = r.x + r.w - (p ? 24 : 18) - tx;
      if (!p) card(r); else if (k < per - 1 && page * per + k < n - 1) rule(0, r.y + r.h - 1, W());
      cover({x, cy - ch / 2, cw, ch}, b.title, F24B, b.path);
      std::string lines[2]; int nl = wrap(F26S, b.title, tw, 2, lines), h = nl * 32 + 4 + 28 + 4 + 28, y = cy - h / 2;
      for (int i = 0; i < nl; i++, y += 32) text(F26S, tx, y + 16, lines[i]);
      y += 4; text(F22, tx, y + 14, fit(F22, b.author, tw)); y += 28 + 4;
      if (b.stamp) { char pc[8]; snprintf(pc, sizeof pc, "%d%%", b.pct); bar(tx, y + 14, 120, b.pct, 6); text(F20M, tx + 132, y + 14, pc); }
      else { int pw = width(F20S, "New") + 20; outline(tx, y, pw, 28, 14); text(F20S, tx + pw / 2, y + 14, "New", CENTER); }
    }
    if (p) { rule(0, 712, W()); text(F20M, W() / 2, 776, "Add books from a browser at perch.local", CENTER); }
    drawPaging();
  }
  void activate(int i) override { if (book::open(cv, book::lib[i].path)) push(&pageScreen); }   // straight to the page, as on the LCD Perch
} libraryScreen;

// the Home card: straight to the page, with the menu behind it
inline void openLast() { if (book::open(cv, last.path)) push(&pageScreen); }

}  // namespace reader
