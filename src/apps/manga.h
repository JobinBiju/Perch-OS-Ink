#pragma once
// Manga: the series followed in the portal, a series' chapters, and the page viewer. Pages are prepared ahead of
// time (sys/manga.h), so the viewer reads one packed file and shows it in four greys. Manga reads right to left: a tap
// on the left of the page, a swipe to the right or Next goes on; the right of the page, a swipe left or Prev goes
// back. Upright, the whole page; turned sideways, the page at the full width, a screen at a time (three for a usual
// page), each overlapping the last a little.
#include "../ui/ui.h"
#include "../ui/checknow.h"
#include <set>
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
  std::string sid, cid; int page = 0, stop = 0, turns = 0, fromPage = 0; uint32_t since = 0; bool end = false, info = false;   // since, fromPage: this stretch of reading
  manga::Series *series() { return manga::find(sid); }
  manga::Chapter *chapter() { manga::Series *s = series(); if (!s) return nullptr; for (auto &c : s->chapters) if (c.id == cid) return &c; return nullptr; }
  manga::Chapter *following() {   // the chapter after this one: the next one out, which is listed above it
    manga::Series *s = series(); if (!s) return nullptr;
    for (size_t i = 1; i < s->chapters.size(); i++) if (s->chapters[i].id == cid) return &s->chapters[i - 1];
    return nullptr;
  }
  // the stretch of reading ends (the chapter is left, finished, or the device sleeps): sent as a session
  void endSession() {
    manga::Series *s = series(); manga::Chapter *c = chapter(); uint32_t now = manga::epoch();
    if (s && c && since && now && (page != fromPage || end || now - since >= 30)) manga::addSession(*s, *c, fromPage + 1, end ? c->pages : page + 1, end, since, now);
    since = 0;
  }
  void open(manga::Series &s, manga::Chapter &c, bool fromStart = false) {
    if (since) endSession();
    sid = s.id; cid = c.id; manga::Place p = manga::place(c.id);
    if (p.done) { p.done = false; p.page = 0; manga::setPlace(c.id, p); }   // read again: from the start, and finished again at its end
    page = fromStart ? 0 : std::min(std::max(p.page, 0), std::max(c.pages - 1, 0));
    stop = 0; end = info = false; turns = 0; since = manga::epoch(); fromPage = page; if (ui::top() != this) push(this); else invalidate();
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
  void onBack() override { save(); endSession(); }
  void go(int d) {
    manga::Chapter *c = chapter(); if (!c) return;
    if (end) { if (d < 0) { end = false; invalidate(); } return; }
    if (d > 0 && stop + 1 < nstops()) { stop++; invalidate(); return; }
    if (d < 0 && stop > 0) { stop--; invalidate(); return; }
    int p = page + d;
    if (p >= c->pages) { end = true; manga::Series *s = series(); if (s) manga::finished(*s, *c); save(); endSession(); invalidate(); return; }
    if (p < 0) return;
    page = p; info = false;
    stop = d < 0 ? nstops() - 1 : 0;   // going back sideways lands on the foot of the page before
    if (++turns % 5 == 0) save(); else { manga::Series *s = series(); if (s) remember(*s, *c, page); }
    invalidate();
  }
  // the end of the chapter: the next one in a card, Read next (or Get it), Back to series
  Rect nextRect() { return {M, H() / 2 + 116, W() - 2 * M, 64}; }
  Rect backRect() { return {M, H() / 2 + 196, W() - 2 * M, 64}; }
  void drawEnd(manga::Chapter &c) {
    manga::Series *s = series(); manga::Chapter *n = following(); bool p = portrait();
    int top = p ? 150 : 72; std::string cap = s ? s->title : ""; for (auto &ch : cap) if (ch >= 'a' && ch <= 'z') ch -= 32;
    text(F20S, W() / 2, top, fit(F20S, cap, W() - 48), CENTER, BLACK, 1); text(F32B, W() / 2, top + 44, "End of " + chapterName(c), CENTER);
    Rect a = nextRect(), b = backRect();
    if (!p) { a = {M, H() - 88, (W() - 3 * M) / 2, 64}; b = {a.x + a.w + M, a.y, a.w, 64}; }
    if (n) {   // the next chapter, in a card
      Rect k = {M, p ? H() / 2 - 120 : top + 84, W() - 2 * M, p ? 192 : 120}; card(k);
      int cw = p ? 72 : 56, chh = p ? 108 : 84, x = k.x + 20, tx = x + cw + 20, tw = k.x + k.w - 20 - tx, cy = k.y + k.h / 2;
      if (s) seriesCover({x, cy - chh / 2, cw, chh}, *s, F20B);
      char d[40]; bool here = n->pages && n->ready == n->pages;
      if (here) snprintf(d, sizeof d, "%d pages Â· on the card", n->pages);
      else if ((n->flags & manga::WANT) && !(n->flags & manga::FAILED)) snprintf(d, sizeof d, "On its way Â· %d/%d", n->ready, n->pages);
      else snprintf(d, sizeof d, "%d pages Â· not on the card", n->pages);
      int y = cy - (n->title.empty() ? 46 : 62);
      text(F16S, tx, y, "NEXT", LEFT, BLACK, 1); y += 34; text(F28S, tx, y, fit(F28S, chapterName(*n), tw)); y += 34;
      if (!n->title.empty()) { text(F22, tx, y, fit(F22, n->title, tw)); y += 32; }
      text(F20, tx, y, d);
      if (here) { fillRound(a.x, a.y, a.w, a.h, 8); text(F24S, a.x + a.w / 2, a.y + a.h / 2, "Read next", CENTER, WHITE); }
      else if (!(n->flags & manga::WANT) || (n->flags & manga::FAILED)) { fillRound(a.x, a.y, a.w, a.h, 8); text(F24S, a.x + a.w / 2, a.y + a.h / 2, "Get " + chapterName(*n), CENTER, WHITE); }
    } else text(F24, W() / 2, top + 110, "You're up to date", CENTER);
    outline(b.x, b.y, b.w, b.h, 8); text(F24S, b.x + b.w / 2, b.y + b.h / 2, "Back to series", CENTER);
  }
  // the menu: the series over the top, and at the foot the chapter, the page and a slider that runs right to left
  Rect slider() { return {M, H() - 128, W() - 2 * M, 40}; }
  void drawMenu(const manga::Chapter &c) {
    manga::Series *s = series(); fill(0, 0, W(), SB_H + 64, WHITE); statusBar(); rule(0, SB_H + 64, W());
    text(F28S, M, SB_H + 32, fit(F28S, s ? s->title : "", W() - 2 * M));
    int y = H() - 228; fill(0, y, W(), H() - y, WHITE); rule(0, y, W());
    char b[32]; snprintf(b, sizeof b, "Page %d of %d", page + 1, c.pages);
    std::string a = chapterName(c); if (s && !s->chapters.empty() && !c.num.empty() && !s->chapters[0].num.empty()) a += " of " + s->chapters[0].num;   // of the newest out
    text(F24S, M, y + 32, fit(F24S, a, W() - 2 * M - width(F22, b) - 16)); text(F22, W() - M, y + 32, b, RIGHT);
    Rect r = slider(); int cy = r.y + r.h / 2, x = r.x + r.w - (r.w * page) / std::max(1, c.pages - 1);   // page 1 at the right
    fill(r.x, cy - 2, r.w, 4, LIGHT); fill(x, cy - 2, r.x + r.w - x, 4); cv.fillCircle(x, cy, 12, BLACK);
    char n1[8]; snprintf(n1, sizeof n1, "%d", c.pages); text(F20, r.x, cy + 32, n1); text(F20, r.x + r.w, cy + 32, "1", RIGHT);
    rule(M, H() - 60, W() - 2 * M);
    icon(IC28, M + 14, H() - 30, IC_ROTATE_CW); text(F22, M + 40, H() - 30, portrait() ? "Turn sideways to zoom" : "Turn upright for the whole page");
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
    // how far through the chapter: a hairline along the foot, filled from the right, the way the pages go
    int bw = W() - 48, done = bw * (page + 1) / c->pages; fill(24, H() - 6, bw, 1); fill(24 + bw - done, H() - 8, done, 4);
    if (nstops() > 1) { char sb[8]; snprintf(sb, sizeof sb, "%d/%d", stop + 1, nstops()); int sw = 52; fillRound(W() - M - sw, H() - 56, sw, 36, 18, WHITE); outline(W() - M - sw, H() - 56, sw, 36, 18); text(F20S, W() - M - sw / 2, H() - 38, sb, CENTER); }
    if (info) drawMenu(*c);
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
    if (e.type == Ev::Tap && info) {
      Rect r = slider(); manga::Chapter *c = chapter();
      if (c && e.y >= r.y - 16 && e.y < r.y + r.h + 16) {   // right to left: the right end is page 1
        int p = (r.x + r.w - e.x) * (c->pages - 1) * 2 / std::max(1, r.w); p = (p + 1) / 2;
        page = std::min(std::max(p, 0), c->pages - 1); stop = 0; save(); invalidate(); return true;
      }
      info = false; invalidate(); return true;
    }
    if (e.type == Ev::Tap) {
      if (e.x < W() / 3) go(1); else if (e.x >= W() * 2 / 3) go(-1); else { info = !info; invalidate(); }
      return true;
    }
    if (e.type == Ev::Rotate) { stop = 0; return false; }
    return false;   // Select: back to the series
  }
} viewer;

// ---- a series: its cover and how far it is read, then its chapters, newest first ----
struct SeriesScreen : Paged {
  std::string sid; static constexpr int CROW = 64;
  manga::Series *series() { return manga::find(sid); }
  int top() { return portrait() ? CONTENT_Y + 168 : CONTENT_Y; }   // upright, the cover and the details above the list
  int count() override { manga::Series *s = series(); return s ? (int)s->chapters.size() : 0; }
  int perPage() override { return (H() - top() - 56) / CROW; }
  Rect slot(int k) override { return {0, top() + k * CROW, W(), CROW}; }
  // "check now": this series' chapters alone
  CheckNow chk; CheckStop stop;
  bool canCheck() { return cloud::on() && hal::board().card && series(); }
  void checkNow() {
    auto before = std::make_shared<std::set<std::string>>(); if (manga::Series *s = series()) for (auto &c : s->chapters) before->insert(c.id);
    std::string id = sid;
    chk.start([id] { manga::refresh(manga::find(id)); }, [] { return manga::listsDone(); }, [before, id](CheckNow &c) {
      int n = 0; if (manga::Series *s = manga::find(id)) for (auto &ch : s->chapters) n += !before->count(ch.id);
      if (manga::listsFailed()) c.result("Couldn't check"); else c.result(foundWords(n, "chapter", "chapters"), n > 0);
    });
  }
  bool busy() override { return chk.busy(); }
  void work() override { chk.work(); }
  void enter() override { page = 0; focus = -1; chk.reset(); stop.on = false; }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick && manga::changed) { manga::changed = false; invalidate(); }
    if (stop.keys(*this, e, canCheck(), [this] { checkNow(); })) return true;
    if (canCheck() && chk.hit(e)) { checkNow(); return true; }
    return Paged::onEvent(e);
  }
  // the chapter being read: opened and not finished, the most recent
  const manga::Chapter *reading(const manga::Series &s) {
    const manga::Chapter *best = nullptr; uint32_t bt = 0;
    for (auto &c : s.chapters) { manga::Place p = manga::place(c.id); if (!p.done && p.t && p.t >= bt && c.ready) { best = &c; bt = p.t; } }
    return best;
  }
  void details(const manga::Series &s) {
    int x = M, y = CONTENT_Y + 4, cw = 96, ch = 144; seriesCover({x, y, cw, ch}, s, F28B);
    int tx = x + cw + 20, tw = W() - M - tx; char b[48];
    snprintf(b, sizeof b, "%d chapter%s here", (int)s.chapters.size(), s.chapters.size() == 1 ? "" : "s");
    if (chk.showing()) chk.drawWords(tx, y + 18, LEFT); else text(F24, tx, y + 18, b);   // how a check went, for a moment, where the count is
    text(F24, tx, y + 52, "English \xC2\xB7 reads right to left");
    const manga::Chapter *r = reading(s);
    if (r && !s.chapters.empty()) {
      snprintf(b, sizeof b, "Ch %s of %s", r->num.c_str(), s.chapters[0].num.c_str()); int bw = width(F22, b);
      int at = 0; for (size_t i = 0; i < s.chapters.size(); i++) if (&s.chapters[i] == r) at = (int)(s.chapters.size() - i);
      bar(tx, y + 120, tw - bw - 16, at * 100 / (int)s.chapters.size()); text(F22, W() - M, y + 120, b, RIGHT);
    }
    rule(0, top() - 4, W());
  }
  void draw() override {
    int n = count(); clamp(); cv.clear(); statusBar(); manga::Series *s = series();
    bool can = canCheck(), beside = can && chk.showing() && (!portrait() || !n);   // sideways there is no line of details: the words go beside the button
    if (can) chk.drawButton(stop.on);
    if (beside) chk.drawWords(W() - M - CheckNow::ROOM, SB_H + NAV_H / 2);
    navHeader(s ? s->title : "Manga", can ? CheckNow::ROOM + (beside ? chk.wordsWidth() + 16 : 0) : 0);
    if (!s || !n) { message(IC_LIST, "No chapters yet", "English chapters appear here once the service has them."); return; }
    if (portrait()) details(*s);
    int per = perPage(); const manga::Chapter *cur = reading(*s);
    for (int k = 0; k < per && page * per + k < n; k++) {
      const manga::Chapter &c = s->chapters[page * per + k]; Rect r = slot(k); int cy = r.y + r.h / 2, right = W() - M;
      manga::Place pl = manga::place(c.id); bool here = c.pages && c.ready == c.pages, on = &c == cur; Ink ink = on ? WHITE : BLACK; char b[24];
      if (on) fill(0, r.y, W(), r.h);
      text(F24S, M, cy, c.num.empty() ? "1" : c.num, LEFT, ink);
      int w = 0;   // the state, at the end of the row
      if (on) { snprintf(b, sizeof b, "p %d/%d", pl.page + 1, c.pages); w = text(F22S, right, cy, b, RIGHT, WHITE); }
      else if (pl.done) { icon(IC24, right - 12, cy, IC_CHECK); w = 24; }
      else if (here) { w = width(F20S, "New") + 20; outline(right - w, cy - 15, w, 30, 15); text(F20S, right - w / 2, cy, "New", CENTER); }
      else if (c.flags & manga::FAILED) { icon(IC24, right - 12, cy, IC_REFRESH_CW); w = 24 + 10 + text(F22, right - 34, cy, "Failed", RIGHT); }
      else if (c.flags & manga::WANT) { snprintf(b, sizeof b, "%d/%d", c.ready, c.pages); int tw = text(F22, right, cy, b, RIGHT); icon(IC24, right - tw - 22, cy, IC_ARROW_DOWN_TO_LINE); w = tw + 34; }
      else { icon(IC24, right - 12, cy, IC_ARROW_DOWN_TO_LINE); w = 24; }
      std::string t = c.title.empty() ? chapterName(c) : c.title;
      text(on ? F24S : F24, 88, cy, fit(on ? F24S : F24, t, right - w - 16 - 88), LEFT, ink);
      if (!on && k < per - 1 && page * per + k < n - 1 && &s->chapters[page * per + k + 1] != cur) rule(M, r.y + r.h - 1, W() - 2 * M);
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

// ---- the series followed: a card each, cover and title, two across upright, four across sideways ----
struct Library : Paged {
  int count() override { return (int)manga::all.size(); }
  int perPage() override { return 4; }
  int dotsY() override { return portrait() ? H() - 38 : H() - 17; }
  Rect slot(int k) override {
    if (portrait()) return {M + (k % 2) * 224, CONTENT_Y + 4 + (k / 2) * 300, 208, 284};
    return {M + k * 188, CONTENT_Y + 4, 176, 324};
  }
  // "check now": the list of series and every chapter list
  CheckNow chk; CheckStop stop;
  bool canCheck() { return cloud::on() && hal::board().card; }
  void checkNow() {
    auto before = std::make_shared<std::set<std::string>>(); for (auto &s : manga::all) for (auto &c : s.chapters) before->insert(c.id);
    chk.start([] { manga::refresh(); }, [] { return manga::listsDone(); }, [before](CheckNow &c) {
      int n = 0; for (auto &s : manga::all) for (auto &ch : s.chapters) n += !before->count(ch.id);
      if (manga::listsFailed()) c.result("Couldn't check"); else c.result(foundWords(n, "chapter", "chapters"), n > 0);
    });
  }
  bool busy() override { return chk.busy(); }
  void work() override { chk.work(); }
  void enter() override {
    page = 0; focus = -1; chk.reset(); stop.on = false; if (!manga::loaded) manga::load(); manga::check(true);
    if (store::getInt("manganew", 0)) { store::setInt("manganew", 0); store::save(); }   // seen: the sleep screen no longer says so
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick && manga::changed) { manga::changed = false; invalidate(); }
    if (stop.keys(*this, e, canCheck(), [this] { checkNow(); })) return true;
    if (canCheck() && chk.hit(e)) { checkNow(); return true; }
    return Paged::onEvent(e);
  }
  void draw() override {
    int n = count(); clamp(); cv.clear(); statusBar();
    char hb[24]; snprintf(hb, sizeof hb, n == 1 ? "1 series" : "%d series", n);
    bool can = canCheck(); int right = W() - M - (can ? CheckNow::ROOM : 0), cy = SB_H + NAV_H / 2, w = 0;   // the count, or for a moment how a check went, before the button
    if (can) chk.drawButton(stop.on);
    if (can && chk.showing()) { chk.drawWords(right, cy); w = chk.wordsWidth(); } else if (n) w = text(F22, right, cy, hb, RIGHT);
    navHeader("Manga", (can ? CheckNow::ROOM : 0) + (w ? w + 16 : 0));
    if (!hal::board().card) { message(IC_HARD_DRIVE, "Insert a microSD card", "Manga is kept on the card."); return; }
    if (!cloud::on()) { message(IC_GLOBE, "Connect to the Portal", "Series you follow in the Portal come here. Settings > Portal."); return; }
    if (!n) { message(IC_MANGA_PANELS, "No series yet", "Follow series in the Portal, under Manga."); return; }
    int per = perPage();
    for (int k = 0; k < per && page * per + k < n; k++) {
      const manga::Series &s = manga::all[page * per + k]; Rect r = slot(k); card(r);
      int cw = 144, ch = 216; Rect c = {r.x + (r.w - cw) / 2, r.y + 16, cw, ch};
      seriesCover(c, s, F32B);
      if (manga::downloading(s)) {   // the chapter on its way, in a strip across the foot of the cover
        const manga::Chapter *g = nullptr; for (auto &x : s.chapters) if ((x.flags & manga::WANT) && !(x.flags & manga::FAILED) && x.ready < x.pages) g = &x;
        char b[16]; snprintf(b, sizeof b, "%d/%d", g ? g->ready : 0, g ? g->pages : 0); int bw = width(F20, b);
        fill(c.x + 1, c.y + c.h - 33, c.w - 2, 32, WHITE); rule(c.x, c.y + c.h - 33, c.w);
        icon(IC22, c.x + c.w / 2 - (bw + 30) / 2 + 11, c.y + c.h - 17, IC_ARROW_DOWN_TO_LINE); text(F20, c.x + c.w / 2 - (bw + 30) / 2 + 30, c.y + c.h - 17, b);
      }
      int u = manga::unread(s);
      if (u) { char b[16]; snprintf(b, sizeof b, "%d new", u); int bw = width(F20S, b) + 20; fillRound(r.x + r.w - 12 - bw, r.y + 10, bw, 30, 15, WHITE); outline(r.x + r.w - 12 - bw, r.y + 10, bw, 30, 15); text(F20S, r.x + r.w - 12 - bw / 2, r.y + 25, b, CENTER); }
      text(F24S, r.x + r.w / 2, r.y + r.h - 26, fit(F24S, s.title, r.w - 24), CENTER);
    }
    drawPaging();
  }
  void activate(int i) override { if (i < 0 || i >= count()) return; seriesScreen.sid = manga::all[i].id; push(&seriesScreen); }
} libraryScreen;

// ---- Settings > Manga: how often new chapters are looked for while asleep, and what manga takes on the card ----
struct SettingsScreen : Screen {
  static constexpr int SROW = 80; uint64_t bytes = 0; bool counted = false;
  int top() { return CONTENT_Y + 40; }
  Rect row(int i) { return {0, top() + i * SROW, W(), SROW}; }
  void enter() override { counted = false; }
  void draw() override {
    cv.clear(); statusBar(); navHeader("Manga");
    text(F20S, M, CONTENT_Y + 12, "CHECK FOR NEW CHAPTERS", LEFT, BLACK, 1);
    for (int i = 0; i < 3; i++) {
      Rect r = row(i); int cy = r.y + SROW / 2; bool cur = i == cfg.mangaCheck;
      if (cur) { fill(r.x, r.y, r.w, r.h); icon(IC28, r.x + r.w - M - 14, cy, IC_CHECK, WHITE); }
      text(cur ? F28S : F28, M, cy, manga::CHECK_NAMES[i], LEFT, cur ? WHITE : BLACK);
      if (!cur && i < 2 && i + 1 != cfg.mangaCheck) rule(M, r.y + SROW - 1, W() - 2 * M);
    }
    int y = top() + 3 * SROW + 16; std::string l[2];
    int n = wrap(F22, "Needs Wi-Fi. New English chapters are saved to the microSD card.", W() - 2 * M, 2, l);
    for (int i = 0; i < n; i++) text(F22, M, y + 14 + i * 30, l[i]);
    y += n * 30 + 20;
    if (!portrait()) return;
    if (!counted && hal::board().card && hal::board().card->mount()) { bytes = manga::used(); counted = true; }   // a walk over the card, once each time the screen opens
    Rect b = {M, y, W() - 2 * M, 160}; card(b); char t[48], u[48];
    snprintf(t, sizeof t, bytes >= 1 << 30 ? "%.1f GB" : "%.0f MB", bytes >= 1 << 30 ? bytes / 1073741824.0 : bytes / 1048576.0);
    icon(IC28, b.x + 20 + 14, b.y + 40, IC_HARD_DRIVE); text(F24S, b.x + 20 + 28 + 12, b.y + 40, "Manga on card"); text(F22S, b.x + b.w - 20, b.y + 40, t, RIGHT);
    uint64_t used = 0, total = 0; hal::Storage *c = hal::board().card; int pct = c && c->usage(used, total) && total ? (int)(bytes * 100 / total) : 0;
    bar(b.x + 20, b.y + 84, b.w - 40, std::max(pct, bytes ? 1 : 0));
    if (total) snprintf(u, sizeof u, "%d series \xC2\xB7 %.1f GB card", (int)manga::all.size(), total / 1073741824.0); else snprintf(u, sizeof u, "%d series", (int)manga::all.size());
    text(F22, b.x + 20, b.y + 128, u);
    text(F28, M, b.y + b.h + 56, "Keep read chapters"); text(F22, W() - M, b.y + b.h + 56, "Last 3", RIGHT);
  }
  bool onEvent(const Event &e) override {
    if (e.type != Ev::Tap) return false;
    for (int i = 0; i < 3; i++) if (inside(row(i), e.x, e.y)) { cfg.mangaCheck = i; store::saveSettings(); invalidate(); return true; }
    return true;
  }
} settingsScreen;

// Home's card: back to the page last read
inline void openLast() {
  if (!manga::loaded) manga::load();
  std::string p = last.path.substr(6); size_t sl = p.find('/'); if (sl == std::string::npos) return;
  manga::Series *s = manga::find(p.substr(0, sl)); if (!s) { push(&libraryScreen); return; }
  for (auto &c : s->chapters) if (c.id == p.substr(sl + 1)) { viewer.open(*s, c); return; }
  seriesScreen.sid = s->id; push(&seriesScreen);
}

// the device is going to sleep: what was being read is a session too
inline void sleeping() { if (viewer.since) { viewer.save(); viewer.endSession(); } }

}  // namespace mangaui
