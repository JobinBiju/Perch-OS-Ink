#pragma once
// Manga: the series followed in the portal, a series' chapters, and the page viewer. Pages are prepared ahead of
// time (sys/manga.h), so the viewer reads one packed file and shows it in four greys. Manga reads right to left: a tap
// on the left of the page, a swipe to the right or Next goes on; the right of the page, a swipe left or Prev goes
// back. Upright, the whole page; turned sideways, the page at the full width, a screen at a time (three for a usual
// page), each overlapping the last a little.
#include "../ui/ui.h"
#include "../sys/manga.h"
#include "../sys/photos.h"

namespace mangaui {
using namespace ui;

// a packed page (sys/manga.h), its top left at (x, y), as stored; false when it cannot be read
inline bool packedSize(const std::string &path, int &w, int &h) {
  FILE *f = fopen(path.c_str(), "rb"); if (!f) return false; uint8_t hd[6]; bool ok = fread(hd, 1, 6, f) == 6 && hd[0] == 'M' && hd[1] == 'P'; fclose(f);
  if (ok) { w = hd[2] | hd[3] << 8; h = hd[4] | hd[5] << 8; } return ok && w > 0 && h > 0;
}
inline bool drawPacked(const std::string &path, int x, int y, int from = 0, int rows = 1 << 20) {   // rows [from, from + rows) of it, at y
  FILE *f = fopen(path.c_str(), "rb"); if (!f) return false;
  static char buf[16384]; setvbuf(f, buf, _IOFBF, sizeof buf);
  uint8_t hd[6]; if (fread(hd, 1, 6, f) != 6 || hd[0] != 'M' || hd[1] != 'P') { fclose(f); return false; }
  int w = hd[2] | hd[3] << 8, h = hd[4] | hd[5] << 8, stride = (w + 3) / 4, flip = cfg.dark ? 3 : 0; std::vector<uint8_t> row(stride); bool ok = true;
  for (int r = 0; r < h && ok; r++) {
    int n = 0;
    while (n < stride) {
      int c = fgetc(f); if (c < 0) { ok = false; break; }
      if (c < 128) { int k = c + 1; if (n + k > stride || fread(row.data() + n, 1, k, f) != (size_t)k) { ok = false; break; } n += k; }
      else if (c > 128) { int k = 257 - c, v = fgetc(f); if (v < 0 || n + k > stride) { ok = false; break; } memset(row.data() + n, v, k); n += k; }
    }
    if (ok && r >= from) for (int i = 0; i < w; i++) cv.set(x + i, y + r - from, (Ink)(((row[i >> 2] >> ((3 - (i & 3)) * 2)) & 3) ^ flip));
    if (r + 1 >= from + rows) break;
  }
  fclose(f); return ok;
}
// a series' cover filling r, or its title's letters
inline void seriesCover(const Rect &r, const manga::Series &s, const Font &f) {
  std::vector<uint8_t> px; int w = 0, h = 0;
  if (s.hasCover && photos::load(manga::seriesDir(s) + "/cover.pl", px, w, h) == 1) { greyImage(r, px, w, h, 2, 6, true); return; }
  cover(r, s.title, f);
}
inline std::string chapterName(const manga::Chapter &c) { return c.num.empty() ? std::string("Oneshot") : "Chapter " + c.num; }
inline void message(const char *icn, const char *head, const std::string &sub) {
  int cy = H() / 2 + 18; icon(IC56, W() / 2, cy - 62, icn); text(F28S, W() / 2, cy, head, CENTER);
  std::string l[2]; int n = wrap(F22, sub, W() - 64, 2, l); for (int i = 0; i < n; i++) text(F22, W() / 2, cy + 40 + i * 30, l[i], CENTER);
}
// "what Home's card says": the series, the chapter and the page, kept with the settings
inline void remember(const manga::Series &s, const manga::Chapter &c, int page) {
  char d[48]; snprintf(d, sizeof d, "Ch %s \xC2\xB7 p %d/%d", c.num.empty() ? "1" : c.num.c_str(), page + 1, c.pages);
  int pct = c.pages ? (page + 1) * 100 / c.pages : 0;
  store::set("lastbook", "manga:" + s.id + "/" + c.id); store::set("lasttitle", s.title); store::set("lastdetail", d); store::setInt("lastpct", pct); store::save();
  last = LastBook(); last.valid = true; last.kind = 1; last.title = s.title; last.path = "manga:" + s.id + "/" + c.id; last.detail = d; last.pct = pct;
}

// ---- the page viewer ----
struct Viewer : Screen {
  std::string sid, cid; int page = 0, stop = 0, turns = 0; bool end = false, info = false;
  manga::Series *series() { return manga::find(sid); }
  manga::Chapter *chapter() { manga::Series *s = series(); if (!s) return nullptr; for (auto &c : s->chapters) if (c.id == cid) return &c; return nullptr; }
  manga::Chapter *following() {   // the chapter after this one: the next one out, which is listed above it
    manga::Series *s = series(); if (!s) return nullptr;
    for (size_t i = 1; i < s->chapters.size(); i++) if (s->chapters[i].id == cid) return &s->chapters[i - 1];
    return nullptr;
  }
  void open(manga::Series &s, manga::Chapter &c, bool fromStart = false) {
    sid = s.id; cid = c.id; manga::Place p = manga::place(c.id); page = fromStart || p.done ? 0 : std::min(std::max(p.page, 0), std::max(c.pages - 1, 0));
    stop = 0; end = info = false; turns = 0; if (ui::top() != this) push(this); else invalidate();
    remember(s, c, page);
  }
  std::string file(const char *ext) { manga::Series *s = series(); manga::Chapter *c = chapter(); return s && c ? manga::pagePath(*s, *c, page + 1, ext) : ""; }
  int tall() { int w = 0, h = 0; return !portrait() && packedSize(file("pl"), w, h) ? h : 0; }   // the page sideways, or 0
  int nstops() { int t = tall(); return t ? manga::stops(t) : 1; }
  bool ready() { manga::Series *s = series(); return s && chapter() && manga::sizeOf(file("pp")) > 0; }
  bool grey() const override { return !end && const_cast<Viewer *>(this)->ready(); }
  void save() {
    manga::Chapter *c = chapter(); manga::Series *s = series(); if (!c || !s) return;
    manga::Place p = manga::place(cid); p.page = page; p.t = manga::epoch(); manga::setPlace(cid, p); remember(*s, *c, page);
  }
  void onBack() override { save(); }
  void go(int d) {
    manga::Chapter *c = chapter(); if (!c) return;
    if (end) { if (d < 0) { end = false; invalidate(); } return; }
    if (d > 0 && stop + 1 < nstops()) { stop++; invalidate(); return; }
    if (d < 0 && stop > 0) { stop--; invalidate(); return; }
    int p = page + d;
    if (p >= c->pages) { end = true; manga::Series *s = series(); if (s) manga::finished(*s, *c); save(); invalidate(); return; }
    if (p < 0) return;
    page = p; info = false;
    stop = d < 0 ? nstops() - 1 : 0;   // going back sideways lands on the foot of the page before
    if (++turns % 5 == 0) save(); else { manga::Series *s = series(); if (s) remember(*s, *c, page); }
    invalidate();
  }
  // the end of the chapter: on to the next one, or ask for it
  Rect nextRect() { return {W() / 2 - 160, H() / 2 + 40, 320, 64}; }
  Rect backRect() { return {W() / 2 - 160, H() / 2 + 120, 320, 64}; }
  void drawEnd(manga::Chapter &c) {
    manga::Chapter *n = following(); int cy = H() / 2 - 80;
    icon(IC48, W() / 2, cy - 64, IC_CHECK); text(F28B, W() / 2, cy, "End of " + chapterName(c), CENTER);
    std::string line = !n ? "You're up to date" : n->ready == n->pages && n->pages ? "Next: " + chapterName(*n) : (n->flags & manga::WANT) && !(n->flags & manga::FAILED) ? chapterName(*n) + " is on its way" : "Next: " + chapterName(*n);
    text(F22, W() / 2, cy + 40, fit(F22, line, W() - 48), CENTER);
    Rect a = nextRect(), b = backRect();
    if (n && n->pages && n->ready == n->pages) { fillRound(a.x, a.y, a.w, a.h, 32); text(F24S, a.x + a.w / 2, a.y + a.h / 2, "Read next", CENTER, WHITE); }
    else if (n && (!(n->flags & manga::WANT) || (n->flags & manga::FAILED))) { fillRound(a.x, a.y, a.w, a.h, 32); text(F24S, a.x + a.w / 2, a.y + a.h / 2, "Get " + chapterName(*n), CENTER, WHITE); }
    outline(b.x, b.y, b.w, b.h, 32); text(F24S, b.x + b.w / 2, b.y + b.h / 2, "Back to series", CENTER);
  }
  void draw() override {
    cv.clear(); manga::Chapter *c = chapter();
    if (!c) { message(IC_IMAGE, "This chapter is gone", "It was removed from the card."); return; }
    if (end) { statusBar(); drawEnd(*c); return; }
    char b[32]; snprintf(b, sizeof b, "Page %d of %d", page + 1, c->pages);
    if (!ready()) { statusBar(); message(IC_IMAGE, (c->flags & manga::FAILED) ? "This page couldn't be fetched" : "This page is on its way", b); return; }
    int w = 0, h = 0, t = tall(); std::string f = t ? file("pl") : file("pp");
    if (!t && !portrait()) f = file("pp");   // turned sideways before the wide page was made: the page as it is, smaller
    if (stop >= nstops()) stop = nstops() - 1;
    int from = t ? manga::stopAt(t, stop) : 0;
    if (!packedSize(f, w, h) || w > W() || (!t && h > H()) || !drawPacked(f, (W() - w) / 2, t ? 0 : (H() - h) / 2, from, t ? H() : h)) { cv.clear(); statusBar(); message(IC_IMAGE, "This page can't be shown", b); return; }
    // how far through the chapter: a hairline along the foot of the page, filled up to here
    int bw = W() - 48, done = bw * (page + 1) / c->pages; fill(24, H() - 6, bw, 1); fill(24, H() - 8, done, 4);
    if (nstops() > 1) { char sb[8]; snprintf(sb, sizeof sb, "%d/%d", stop + 1, nstops()); int sw = width(F14M, sb) + 12; fillRound(W() - 16 - sw, H() - 34, sw, 20, 10, WHITE); text(F14M, W() - 16 - sw / 2, H() - 24, sb, CENTER); }
    if (info) {   // the chapter and the page, over the top of the page
      fill(0, 0, W(), SB_H + 56, WHITE); statusBar(); rule(0, SB_H + 56, W());
      manga::Series *s = series(); std::string t = (s ? s->title + " \xC2\xB7 " : "") + chapterName(*c);
      text(F22S, 24, SB_H + 28, fit(F22S, t, W() - 48 - 120)); text(F22, W() - 24, SB_H + 28, b + 5, RIGHT);
    }
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick && manga::changed) { manga::changed = false; invalidate(); return false; }
    if (end && e.type == Ev::Tap) {
      manga::Series *s = series(); manga::Chapter *n = following();
      if (inside(backRect(), e.x, e.y)) { pop(); return true; }
      if (inside(nextRect(), e.x, e.y) && s && n) {
        if (n->pages && n->ready == n->pages) open(*s, *n, true);
        else { manga::ask(*s, *n); invalidate(); }
      }
      return true;
    }
    if (e.type == Ev::Swipe && (e.arg == DIR_LEFT || e.arg == DIR_RIGHT)) { go(e.arg == DIR_RIGHT ? 1 : -1); return true; }   // right to left: the page is pulled to the right
    if (e.type == Ev::Swipe) return true;
    if (e.type == Ev::Key && e.arg != hal::ACT_SELECT) { go(e.arg == hal::ACT_NEXT ? 1 : -1); return true; }
    if (e.type == Ev::Tap) {
      if (e.x < W() / 3) go(1); else if (e.x >= W() * 2 / 3) go(-1); else { info = !info; invalidate(); }
      return true;
    }
    if (e.type == Ev::Rotate) { stop = 0; return false; }
    return false;   // Select: back to the series
  }
} viewer;

// ---- a series: its chapters, newest first ----
struct SeriesScreen : Paged {
  std::string sid; static constexpr int CROW = 96;
  manga::Series *series() { return manga::find(sid); }
  int count() override { manga::Series *s = series(); return s ? (int)s->chapters.size() : 0; }
  int perPage() override { return (H() - CONTENT_Y - 56) / CROW; }
  Rect slot(int k) override { return {0, CONTENT_Y + k * CROW, W(), CROW}; }
  void enter() override { page = 0; focus = -1; }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick && manga::changed) { manga::changed = false; invalidate(); }
    return Paged::onEvent(e);
  }
  // what a chapter's row says at its end, and whether it is inked as new
  std::string state(const manga::Chapter &c, bool &isNew) {
    manga::Place p = manga::place(c.id); isNew = false; char b[24];
    if (c.pages && c.ready == c.pages) {
      if (p.done) return "Read";
      if (p.page > 0) { snprintf(b, sizeof b, "p %d/%d", p.page + 1, c.pages); return b; }
      isNew = true; return "New";
    }
    if (c.flags & manga::FAILED) return "Retry";
    if (c.flags & manga::WANT) { snprintf(b, sizeof b, "%d/%d", c.ready, c.pages); return b; }
    return "Get";
  }
  void draw() override {
    int n = count(); clamp(); cv.clear(); statusBar(); manga::Series *s = series();
    navHeader(s ? s->title : "Manga");
    if (!s || !n) { message(IC_LIST, "No chapters yet", "English chapters appear here once the service has them."); return; }
    int per = perPage();
    for (int k = 0; k < per && page * per + k < n; k++) {
      const manga::Chapter &c = s->chapters[page * per + k]; Rect r = slot(k); int cy = r.y + r.h / 2; bool isNew;
      std::string st = state(c, isNew); int sw = width(F22S, st) + 24, right = W() - M;
      if (isNew) { fillRound(right - sw, cy - 16, sw, 32, 16); text(F22S, right - sw / 2, cy, st, CENTER, WHITE); }
      else if (st == "Read") { icon(IC24, right - 12, cy, IC_CHECK); sw = 24; }
      else if (st == "Get" || st == "Retry") { outline(right - sw, cy - 18, sw, 36, 18); text(F22S, right - sw / 2, cy, st, CENTER); }
      else text(F22, right, cy, st, RIGHT);
      int tw = right - sw - 16 - M;
      text(F24S, M, cy - (c.title.empty() ? 0 : 15), fit(F24S, chapterName(c), tw));
      if (!c.title.empty()) text(F20, M, cy + 17, fit(F20, c.title, tw));
      if (k < per - 1 && page * per + k < n - 1) rule(M, r.y + r.h - 1, W() - 2 * M);
    }
    drawPaging();
  }
  void activate(int i) override {
    manga::Series *s = series(); if (!s || i < 0 || i >= (int)s->chapters.size()) return;
    manga::Chapter &c = s->chapters[i];
    if (c.pages && c.ready == c.pages) viewer.open(*s, c);
    else if (c.ready > 0 && !(c.flags & manga::FAILED)) viewer.open(*s, c);   // the pages here so far
    else { manga::ask(*s, c); invalidate(); }
  }
} seriesScreen;

// ---- the series followed: covers, two across upright, four across sideways ----
struct Library : Paged {
  int count() override { return (int)manga::all.size(); }
  int perPage() override { return portrait() ? 6 : 4; }
  int dotsY() override { return portrait() ? H() - 45 : H() - 17; }
  Rect slot(int k) override {   // covers in the shape of a book's, the title under each
    if (portrait()) return {M + (k % 3) * 152, CONTENT_Y + 8 + (k / 3) * 296, 136, 280};
    return {M + k * 188, CONTENT_Y + 8, 176, 328};
  }
  void enter() override {
    page = 0; focus = -1; if (!manga::loaded) manga::load(); manga::check(true);
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick && manga::changed) { manga::changed = false; invalidate(); }
    return Paged::onEvent(e);
  }
  void draw() override {
    int n = count(); clamp(); bool p = portrait(); cv.clear(); statusBar(); navHeader("Manga");
    if (!hal::board().card) { message(IC_HARD_DRIVE, "Insert a microSD card", "Manga is kept on the card."); return; }
    if (!cloud::on()) { message(IC_GLOBE, "Connect to the Portal", "Series you follow in the Portal come here. Settings > Portal."); return; }
    if (!n) { message(IC_BOOK_OPEN, "No series yet", "Follow series in the Portal, under Manga."); return; }
    int per = perPage();
    for (int k = 0; k < per && page * per + k < n; k++) {
      const manga::Series &s = manga::all[page * per + k]; Rect r = slot(k);
      int cw = r.w, ch = p ? 196 : 248; Rect c = {r.x, r.y, cw, ch};
      seriesCover(c, s, F32B);
      int u = manga::unread(s);
      if (u) { char b[16]; snprintf(b, sizeof b, "%d new", u); int bw = width(F20S, b) + 20; fillRound(c.x + c.w - bw - 8, c.y + 8, bw, 32, 16); text(F20S, c.x + c.w - 8 - bw / 2, c.y + 24, b, CENTER, WHITE); }
      std::string l[2]; int nl = wrap(F22S, s.title, r.w, 2, l), y = c.y + c.h + 10;
      for (int i = 0; i < nl; i++, y += 28) text(F22S, r.x, y + 14, l[i]);
      if (manga::downloading(s)) { icon(IC22, r.x + 11, y + 14, IC_REFRESH_CW); text(F20, r.x + 28, y + 14, fit(F20, "Getting", r.w - 28)); }
    }
    drawPaging();
  }
  void activate(int i) override { if (i < 0 || i >= count()) return; seriesScreen.sid = manga::all[i].id; push(&seriesScreen); }
} libraryScreen;

// Home's card: back to the page last read
inline void openLast() {
  if (!manga::loaded) manga::load();
  std::string p = last.path.substr(6); size_t sl = p.find('/'); if (sl == std::string::npos) return;
  manga::Series *s = manga::find(p.substr(0, sl)); if (!s) { push(&libraryScreen); return; }
  for (auto &c : s->chapters) if (c.id == p.substr(sl + 1)) { viewer.open(*s, c); return; }
  seriesScreen.sid = s->id; push(&seriesScreen);
}

}  // namespace mangaui
