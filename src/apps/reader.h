#pragma once
// The reader's screens: Library, the Reading menu for a book, the page, and the chapter list.
// As on the LCD Perch, a book opens straight on its page. On the page: tap the right third, swipe left or press Next
// for the next page; the left third, swipe right or Prev for the previous one. Tapping the middle opens the Reading
// menu over the page, and "Continue reading" closes it; the chapter name at the top or Select go back to the Library.
#include "../ui/ui.h"
#include "../ui/checknow.h"
#include "../ui/chooser.h"
#include <set>
#include "../ui/keyboard.h"
#include "book.h"
#include "dict.h"

namespace reader {
using namespace ui;
using book::bk;

inline std::string chapterLabel(int i) { std::string t; int n = book::chapterNum(bk.chapters[i], t); return n ? "Chapter " + std::to_string(n) : t; }

// ---- a definition: the headword, then its meanings. A dictionary laid out as tools/wordnet_dict.py writes it (part of
// speech, "1. meaning", "e.g. ...", "also: ...") is shown as numbered meanings, each with an example and synonyms as
// chips, one part of speech to a page (two columns in landscape); any other dictionary as wrapped text. The pages are
// turned with a swipe up or down, or Next and Prev, as dots at the bottom show. ----
struct Define : Screen {
  struct Ln { std::string t; char kind; };   // 'p' part of speech, 'a' examples or synonyms (set in), 'n' the rest
  struct Sense { int pos = 0, num = 0; std::string def, ex; std::vector<std::string> syn; };
  struct Pg { int pos, first, n[2]; };       // a page: its part of speech, first sense, how many in each column
  std::string word; dict::Result res; std::vector<Ln> lines; int page = 0, laidW = 0;
  std::vector<std::string> posNames; std::vector<int> posCount; std::vector<Sense> senses; std::vector<Pg> pgs;
  void look(const std::string &w) { word = w; res = dict::lookup(w); laidW = 0; page = 0; parse(); }
  void parse() {
    senses.clear(); posNames.clear(); posCount.clear(); size_t i = 0; const std::string &t = res.text;
    while (i < t.size()) {
      size_t nl = t.find('\n', i); std::string l = t.substr(i, nl == std::string::npos ? std::string::npos : nl - i); i = nl == std::string::npos ? t.size() : nl + 1;
      if (l == "noun" || l == "verb" || l == "adjective" || l == "adverb") { for (auto &c : l) c = toupper(c); posNames.push_back(l); posCount.push_back(0); continue; }
      if (posNames.empty()) continue;   // "see go" before an irregular form's senses
      size_t dot = l.find(". ");
      if (dot != std::string::npos && dot > 0 && dot < 4 && isdigit((unsigned char)l[0])) {
        Sense s; s.pos = (int)posNames.size() - 1; s.num = atoi(l.c_str()); s.def = l.substr(dot + 2);
        if (!s.def.empty()) s.def[0] = toupper((unsigned char)s.def[0]);
        senses.push_back(s); posCount.back()++;
      } else if (!senses.empty() && !l.compare(0, 5, "e.g. ")) {
        std::string e = l.substr(5); size_t q = e.find("\"", 1); if (e[0] == '"' && q != std::string::npos) e = e.substr(1, q - 1);
        senses.back().ex = "\xe2\x80\x9c" + e + "\xe2\x80\x9d";
      } else if (!senses.empty() && !l.compare(0, 6, "also: ")) {
        std::string s = l.substr(6); size_t k = 0;
        while (k < s.size()) { size_t c = s.find(", ", k); senses.back().syn.push_back(s.substr(k, c == std::string::npos ? std::string::npos : c - k)); if (c == std::string::npos) break; k = c + 2; }
      }
    }
  }
  bool structured() const { return !senses.empty(); }
  int cols() const { return portrait() ? 1 : 2; }
  int colW() const { return portrait() ? W() - 48 : 360; }
  int colX(int c) const { return c ? 416 : 24; }
  int senseTop() const { return portrait() ? 164 : 156; }
  int senseBottom() const { return H() - 56; }
  // one meaning's height at column width w, and drawing it: number in an ink circle, meaning, example, synonyms
  int chipsFit(const Sense &s, int w, int &n) const { int x = 0; n = 0; for (auto &c : s.syn) { int cw = width(F20S, c) + 32; if (n == 3 || x + cw > w) break; x += cw + 8; n++; } return n; }
  int senseH(const Sense &s, int w) const {
    std::string ls[3]; int tw = w - 52, h = 20 + 30 * wrap(F24S, s.def, tw, 3, ls);
    if (!s.ex.empty()) h += 10 + 30 * wrap(RD22I, s.ex, tw, 2, ls);
    int n; if (chipsFit(s, tw, n)) h += 10 + 36;
    return h + 20;
  }
  void drawSense(const Sense &s, int x, int y, int w) {
    char nb[8]; snprintf(nb, sizeof nb, "%d", s.num); cv.fillCircle(x + 18, y + 38, 18, BLACK); text(F20B, x + 18, y + 38, nb, CENTER, WHITE);
    int tx = x + 52, tw = w - 52; std::string ls[3]; y += 20;
    for (int i = 0, n = wrap(F24S, s.def, tw, 3, ls); i < n; i++, y += 30) text(F24S, tx, y + 15, ls[i]);
    if (!s.ex.empty()) { y += 10; for (int i = 0, n = wrap(RD22I, s.ex, tw, 2, ls); i < n; i++, y += 30) text(RD22I, tx, y + 15, ls[i]); }
    int n; if (chipsFit(s, tw, n)) { y += 10; int cx = tx; for (int i = 0; i < n; i++) { int cw = width(F20S, s.syn[i]) + 32; outline(cx, y, cw, 36, 18); text(F20S, cx + cw / 2, y + 18, s.syn[i], CENTER); cx += cw + 8; } }
  }
  // pages: meanings packed into the columns, a new page for each part of speech
  void paginate() {
    pgs.clear(); int avail = senseBottom() - senseTop(), w = colW();
    for (int i = 0; i < (int)senses.size();) {
      Pg p{senses[i].pos, i, {0, 0}};
      for (int c = 0; c < cols() && i < (int)senses.size() && senses[i].pos == p.pos; c++)
        for (int used = 0; i < (int)senses.size() && senses[i].pos == p.pos; ) { int h = senseH(senses[i], w); if (p.n[c] && used + h > avail) break; used += h; p.n[c]++; i++; }
      pgs.push_back(p);
    }
  }
  int top() { return CONTENT_Y + (res.found ? 16 : 0); }
  int perPage() { return (H() - top() - 64) / 36; }
  void layout() {
    lines.clear(); laidW = W(); if (structured()) { paginate(); return; }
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
  int pages() { if (structured()) return std::max(1, (int)pgs.size()); int n = (int)lines.size(), per = perPage(); return n ? (n + per - 1) / per : 1; }
  void dots(int n, int cur) {   // the page dots, or "3 / 14" when there are too many to count at a glance
    int cy = H() - 21;
    if (n > 8) { char b[16]; snprintf(b, sizeof b, "%d / %d", cur + 1, n); text(F20M, W() / 2, cy, b, CENTER); return; }
    int x = W() / 2 - (n * 14 + (n - 1) * 10) / 2;
    for (int i = 0; i < n; i++, x += 24) { if (i == cur) cv.fillCircle(x + 7, cy, 7, BLACK); else { cv.fillCircle(x + 7, cy, 7, BLACK); cv.fillCircle(x + 7, cy, 5, WHITE); } }
  }
  void draw() override {
    if (laidW != W()) layout();
    cv.clear(); statusBar(); navHeader(res.found ? res.head : word);
    if (!res.haveDict || !res.found) {
      text(F28B, W() / 2, H() / 2 - 24, res.haveDict ? "Not in the dictionary" : "No dictionary", CENTER);
      text(F22, W() / 2, H() / 2 + 20, res.haveDict ? fit(F22, "\xe2\x80\x9c" + word + "\xe2\x80\x9d", W() - 48) : "Put a StarDict dictionary in the dict folder", CENTER);
      return;
    }
    if (page >= pages()) page = pages() - 1;
    if (structured()) {
      const Pg &p = pgs[page]; char cnt[24]; snprintf(cnt, sizeof cnt, posCount[p.pos] == 1 ? "\xc2\xb7 1 meaning" : "\xc2\xb7 %d meanings", posCount[p.pos]);
      int cw = caption(24, 140, posNames[p.pos].c_str()); text(F20, 24 + cw + 12, 140, cnt);
      for (int c = 0, i = p.first; c < cols(); c++) {
        int y = senseTop();
        for (int k = 0; k < p.n[c]; k++, i++) {
          drawSense(senses[i], colX(c), y, colW()); y += senseH(senses[i], colW());
          if (k + 1 < p.n[c]) rule(colX(c), y - 1, colW());
        }
      }
      if (cols() == 2 && p.n[1]) fill(400, senseTop() + 16, 1, senseBottom() - senseTop() - 40);
      text(F20, 24, H() - 28, fit(F20, dict::d.name, W() / 2 - 24 - 70));
      if (pages() > 1) dots(pages(), page);
      return;
    }
    int per = perPage(), y = top();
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
  static void relay() {   // turned, or restyled from the menu: lay the chapter out again
    if (bk.isOpen() && bk.ml && !book::mlReady()) book::mlUse(false);   // its font may have arrived
    if (bk.isOpen() && (bk.laidW != cv.W || bk.laidH != cv.H || bk.size != cfg.bookFont || bk.spacing != cfg.bookSpacing || bk.gap != cfg.bookGap || bk.family != book::familyId())) book::paginate(cv, cfg.bookFont, cfg.bookSpacing, bk.pageStart(bk.page));
  }
  bool grey() const override { relay(); return bk.isOpen() && bk.pagePic(); }   // a page with a picture is drawn in the panel's four greys, so it refreshes in full
  void draw() override {
    relay();
    cv.clear();
    // one quiet line of chrome: the chapter on the left (tap: the Reading menu), clock and battery on the right
    icon(IC26, W() - 24 - 13, 28, batteryIcon());
    int tw = text(F20M, W() - 24 - 26 - 10, 28, timeText(), RIGHT);
    int rx = W() - 24 - 26 - 10 - tw - 24 - 20;   // a bookmarked page shows a ribbon left of the clock
    if (book::markHere() >= 0) { fill(rx, 0, 20, 36); for (int i = 0; i < 9; i++) fill(rx + 10 - i - 1, 27 + i, 2 + 2 * i, 1, WHITE); }   // 20 x 36, hangs from the top edge, notched 9 deep
    text(F20M, 24, 28, fit(F20M, book::art.on ? bk.title : chapterLabel(bk.ch), rx - 24 - 24));   // an article has no chapters to name: its title
    if (bk.ml && !book::mlReady()) { fontWait(); return; }
    book::showNotes(); book::drawPage(cv, sel);
    if (book::art.on) { if (bk.ch == 0 && bk.page == 0) drawHead(); drawEnd(); }
    if (selecting()) { drawBar(); return; }
    // footer: progress through the book as a hairline, page in chapter on the left, book percent on the right
    int y = H() - 52, w = W() - 64, pct = bk.percent(); char b[24];
    fill(32, y, w, 2, LIGHT); fill(32, y, w * pct / 100 < 2 ? 2 : w * pct / 100, 2, BLACK);
    if (!note.empty()) text(F20M, 32, y + 24, fit(F20M, note, w - 96));   // "Synced from ...", until the next page turn
    else { snprintf(b, sizeof b, "%d / %d", bk.page + 1, bk.npages()); text(F20M, 32, y + 24, b); }
    snprintf(b, sizeof b, "%d%%", pct); text(F20M, W() - 32, y + 24, b, RIGHT);
  }
  // A Malayalam book before its font is here: the page says the font is on its way, or why it is not, and a tap asks again
  void fontWait() {
    int cy = H() / 2; const char *id = fontpack::ML[book::mlId()].id; fontpack::State s = fontpack::state(id);
    if (s == fontpack::IDLE && cloud::on()) { fontpack::get(id); s = fontpack::state(id); }   // not asked for yet (or a broken pack was dropped): asked now
    if (!cloud::on()) { text(F24, W() / 2, cy, "The font comes from Perch Cloud", CENTER); return; }
    if (s == fontpack::NO_WIFI) { text(F24, W() / 2, cy, "No Wi-Fi", CENTER); return; }   // fetched as soon as it is back
    if (s == fontpack::FAILED) { text(F24, W() / 2, cy - 18, fontpack::failed == 1 ? "No Wi-Fi" : "Couldn't download the font", CENTER); text(F22, W() / 2, cy + 22, "Tap to try again", CENTER); return; }
    text(F24, W() / 2, cy - 18, "Downloading font\xE2\x80\xA6", CENTER);
    bar(W() / 2 - 80, cy + 22, 160, fontpack::busy && shelf::progress > 0 ? shelf::progress / 25 * 25 : 0);   // in quarters, so the page is drawn again only a few times
  }
  void enter() override { note.clear(); sel = book::Range(); endFocus = -1; book::syncPull(); }   // has another device read further?
  void leave() { book::savePlace(); book::syncPush(); }
  void onBack() override { leave(); }   // Select or a swipe from the left edge: back to the Library
  void turn(int d) { int ch = bk.ch; if (!book::turn(cv, d)) return; endFocus = -1; note.clear(); book::touched(); if (bk.ch != ch || ++turns % 10 == 0) book::savePlace(); invalidate(); }
  // ---- an article (book.h): the head on its first page, and the card that ends its last. The card's buttons take a
  // tap, or the outline: on the last page Next moves it down them, Prev back up and away, and Select presses ----
  int endFocus = -1;
  void drawHead() {
    book::ArticleHead a = book::articleHead(cv, bk.textW); int x = bk.textX, y = bk.textY, w = bk.textW; const book::Article &t = book::art;
    auto caps = [](std::string v) { for (auto &c : v) if (c >= 'a' && c <= 'z') c -= 32; return v; };
    text(F20M, x, y + 13, fit(F20M, caps(t.pub), w - (int)t.pub.size()), LEFT, BLACK, 1); y += 32;   // less the tracking, a pixel a letter
    for (auto &l : a.title) { text(F32B, x, y + 20, l); y += 40; }
    if (!a.sub.empty()) { y += 12; for (auto &l : a.sub) { text(F24, x, y + 15, l); y += 30; } }
    if (a.by) {   // the writer's initial in a circle, the name over the date and reading time
      y += 18; std::string in; if (!t.author.empty()) { const char *p = t.author.c_str(), *q = p; utf8Next(q, p + t.author.size()); in = caps(std::string(p, q)); }
      // the writer's picture when the service had one, in a ring; else the initial straight on grey, with a rim of paper a pixel wide
      cv.fillCircle(x + 24, y + 24, 24, BLACK); bool face = false;
      if (!t.face.empty()) if (FILE *f = fopen(t.face.c_str(), "rb")) {
        uint8_t h[8]; std::vector<uint8_t> px; int pw = 0, ph = 0;
        if (fread(h, 1, 8, f) == 8 && h[0] == 'P' && h[1] == 'G' && h[2] == 8 && h[3] == 0) { pw = h[4] | h[5] << 8; ph = h[6] | h[7] << 8; if (pw > 0 && ph > 0 && pw <= 256 && ph <= 256) { px.resize((size_t)pw * ph); face = fread(px.data(), 1, px.size(), f) == px.size(); } }
        fclose(f);
        static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};   // the page is ink and paper only: the greys become a fine pattern
        if (face) for (int dy = -22; dy <= 22; dy++) for (int dx = -22; dx <= 22; dx++) {
          if (dx * dx + dy * dy > 22 * 22) continue;
          int v = px[(size_t)((dy + 22) * ph / 45) * pw + (dx + 22) * pw / 45]; bool ink = v < BAYER[(y + dy) & 3][(x + dx) & 3] * 16 + 8;
          cv.set(x + 24 + dx, y + 24 + dy, (ink != cfg.dark) ? BLACK : WHITE);
        }
      }
      if (!face) { cv.fillCircle(x + 24, y + 24, 22, LIGHT); for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) if (dx || dy) text(F22B, x + 24 + dx, y + 24 + dy, in, CENTER, WHITE); text(F22B, x + 24, y + 24, in, CENTER); }
      text(F20M, x + 64, y + (t.when.empty() ? 24 : 13), fit(F20M, caps(t.author), w - 64 - 24), LEFT, BLACK, 1);
      if (!t.when.empty()) text(F20, x + 64, y + (t.author.empty() ? 24 : 37), fit(F20, t.when, w - 64));
      y += 48;
    }
    rule(x, y + 19, w);
  }
  // where the card's parts are on this page; on: this page has the card
  struct EndGeo { bool on = false, next = false; int x = 0, y = 0, w = 0; Rect card{0, 0, 0, 0}, btn[3]; int n = 0; };   // btn: Read next (when there is a next), Keep, Back to list
  EndGeo endGeo() {
    EndGeo g; if (!book::art.on || !bk.isOpen()) return g;
    book::eachLine([&](const book::Line &L, int x, int y) { if (L.kind == 4 && L.span) { g.on = true; g.x = x; g.y = y; } });
    if (!g.on) return g;
    bool tall = portrait(); int bh = tall ? 64 : 56, y = g.y + (tall ? 52 : 36), half = (bk.textW - 16) / 2; g.w = bk.textW; g.next = !book::art.nextPath.empty();
    if (g.next) { g.card = {g.x, g.y + (tall ? 92 : 56), g.w, tall ? 128 : 96}; y = g.card.y + g.card.h + (tall ? 16 : 12); g.btn[g.n++] = {g.x, y, g.w, bh}; y += bh + (tall ? 16 : 12); }
    g.btn[g.n++] = {g.x, y, half, bh}; g.btn[g.n++] = {g.x + g.w - half, y, half, bh};
    return g;
  }
  void drawEnd() {
    EndGeo g = endGeo(); if (!g.on) return; bool tall = portrait(); const book::Article &t = book::art; int i = 0;
    rule(g.x, g.y + (tall ? 31 : 19), g.w);
    if (g.next) {
      std::string o = "NEXT UNREAD"; if (!t.pub.empty()) { o += " \xC2\xB7 "; for (char c : t.pub) o += c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
      text(F20M, g.x, g.y + (tall ? 68 : 38), fit(F20M, o, g.w - (int)o.size()), LEFT, BLACK, 1);   // less the tracking, a pixel a letter
      const Rect &c = g.card; card(c); char pc[8]; snprintf(pc, sizeof pc, "%d%%", t.nextPct);
      text(F24S, c.x + 20, c.y + (tall ? 29 : 26), fit(F24S, t.nextTitle, c.w - 40));
      if (tall) {
        text(F22, c.x + 20, c.y + 63, fit(F22, t.nextMeta, c.w - 40));
        if (t.nextPct >= 0) { bar(c.x + 20, c.y + 100, 120, t.nextPct); text(F22S, c.x + 152, c.y + 100, pc); }
        else { outline(c.x + 20, c.y + 84, 68, 32, 16); text(F20S, c.x + 54, c.y + 100, "New", CENTER); }
      } else {   // the short card: the percent at the end of the second line
        int pw = t.nextPct >= 0 ? text(F22S, c.x + c.w - 20, c.y + 64, pc, RIGHT) : text(F22S, c.x + c.w - 20, c.y + 64, "New", RIGHT);
        text(F22, c.x + 20, c.y + 64, fit(F22, t.nextMeta, c.w - 40 - pw - 12));
      }
      button(g.btn[i++], "Read next", true, tall ? F24B : F22B);
    }
    bool kept = book::articleKeep && book::articleKeep(bk.path, false); const Font &f = tall ? F24B : F22B; const Rect &k = g.btn[i];
    outline(k.x, k.y, k.w, k.h, 16);
    if (kept) text(f, k.x + k.w / 2, k.y + k.h / 2, "Stop keeping", CENTER);
    else { int tw = width(f, "Keep"), x0 = k.x + (k.w - 24 - 8 - tw) / 2; icon(IC24, x0 + 12, k.y + k.h / 2, IC_BOOKMARK); text(f, x0 + 32, k.y + k.h / 2, "Keep"); }
    button(g.btn[i + 1], "Back to list", false, f);
    if (endFocus >= g.n) endFocus = g.n - 1;
    if (endFocus >= 0) { const Rect &r = g.btn[endFocus]; outline(r.x - 6, r.y - 6, r.w + 12, r.h + 12, 20, 4); }
  }
  void pressEnd(const EndGeo &g, int i) {
    int what = i + (g.next ? 0 : 1);   // 0 Read next, 1 Keep, 2 Back to list
    if (what == 0) {   // the next post takes this one's place on the page; this one's place is saved first
      std::string p = book::art.nextPath; FILE *f = fopen(p.c_str(), "rb"); if (!f) { invalidate(); return; } fclose(f);
      leave(); if (book::open(cv, p)) { enter(); refresher.forceFull = true; invalidate(); } else pop();
    } else if (what == 1) { if (book::articleKeep) book::articleKeep(bk.path, true); invalidate(); }
    else { leave(); if (book::articleBack) book::articleBack(); else pop(); }
  }
  bool endEvent(const Event &e) {
    EndGeo g = endGeo(); if (!g.on) return false;
    if (e.type == Ev::Tap) {
      for (int i = 0; i < g.n; i++) if (inside(g.btn[i], e.x, e.y)) { endFocus = -1; pressEnd(g, i); return true; }
      if (g.next && inside(g.card, e.x, e.y)) { endFocus = -1; pressEnd(g, 0); return true; }
      if (endFocus >= 0) { endFocus = -1; invalidate(); }
      return false;
    }
    if (e.type != Ev::Key) return false;
    if (e.arg == hal::ACT_NEXT) { if (endFocus < g.n - 1) { endFocus++; invalidate(); } return true; }
    if (endFocus < 0) return false;
    if (e.arg == hal::ACT_PREV) { endFocus--; invalidate(); return true; }
    if (e.arg == hal::ACT_SELECT) { pressEnd(g, endFocus); return true; }
    return false;
  }
  // ---- highlighting: hold a word to select it, tap another word to stretch the selection to it, then Highlight.
  // Holding a highlighted word selects the whole highlight, with Remove instead. The buttons sit at the bottom, or at
  // the top when the selection starts in the lower half of the page.
  book::Range sel, anchor; int existing = -1;
  bool selecting() const { return !sel.empty(); }
  bool barTop() { return book::rangeY(sel) > H() / 2; }
  Rect barRect() { return barTop() ? Rect{0, 0, W(), 96} : Rect{0, H() - 96, W(), 96}; }
  // the bar: a round close button, then Define and Highlight side by side for one word; for more, how many words and
  // a Highlight button; for a highlight already made, Remove
  bool oneWord() const { return existing < 0 && sel.a == anchor.a && sel.b == anchor.b; }
  Rect cancelBtn() { Rect b = barRect(); return {24, b.y + 16, 64, 64}; }
  Rect defineBtn() { if (!oneWord()) return {0, 0, 0, 0}; Rect b = barRect(); int w = (W() - 104 - 24 - 16) / 2; return {104, b.y + 16, w, 64}; }
  Rect actBtn() {
    Rect b = barRect(); if (!oneWord()) return {W() - 24 - 220, b.y + 16, 220, 64};
    int w = (W() - 104 - 24 - 16) / 2; return {104 + w + 16, b.y + 16, w, 64};
  }
  static void pill(const Rect &r, const char *ic, const char *label, bool primary) {
    if (primary) fillRound(r.x, r.y, r.w, r.h, r.h / 2); else outline(r.x, r.y, r.w, r.h, r.h / 2);
    Ink ink = primary ? WHITE : BLACK; int tw = width(F24B, label), x = r.x + (r.w - 26 - 10 - tw) / 2, cy = r.y + r.h / 2;
    icon(IC26, x + 13, cy, ic, ink); text(F24B, x + 36, cy, label, LEFT, ink);
  }
  void drawBar() {
    Rect b = barRect(); fill(b.x, b.y, b.w, b.h, WHITE); fill(0, barTop() ? b.y + b.h - 2 : b.y, W(), 2);
    Rect c = cancelBtn(); outline(c.x, c.y, c.w, c.h, 32); icon(IC28, c.x + 32, c.y + 32, IC_X);
    if (oneWord()) pill(defineBtn(), IC_BOOK_A, "Define", false);
    else if (existing < 0) {   // how many words; a highlight already made needs no label beside Remove
      int n = 0; bool in = false; for (char ch : book::plain(sel.a, sel.b, 100000)) { bool sp = ch == ' '; if (!sp && !in) n++; in = !sp; }
      char t[24]; snprintf(t, sizeof t, n == 1 ? "1 word" : "%d words", n);
      Rect a = actBtn(); text(F22S, 104, b.y + 48, fit(F22S, t, a.x - 16 - 104));
    }
    pill(actBtn(), existing >= 0 ? IC_TRASH_2 : IC_HIGHLIGHTER, existing >= 0 ? "Remove" : "Highlight", true);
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
    if (bk.ml && !book::mlReady() && e.type == Ev::Tap && e.y > 56) { if (fontpack::state(fontpack::ML[book::mlId()].id) == fontpack::FAILED) { book::mlUse(); invalidate(); } return true; }   // no font yet: nothing to turn or select
    if (selecting() && selectEvent(e)) return true;
    if (e.type == Ev::LongPress) {   // hold a word: select it, or the highlight it is part of
      book::Range w = book::wordAt(e.x, e.y); if (w.empty()) return true;
      existing = book::noteAt(w); sel = anchor = existing >= 0 ? book::rangeOf(book::notes[existing]) : w; invalidate(); return true;
    }
    if (book::art.on && endEvent(e)) return true;
    if (e.type == Ev::Key && e.arg == hal::ACT_NEXT) { turn(1); return true; }
    if (e.type == Ev::Key && e.arg == hal::ACT_PREV) { turn(-1); return true; }
    if (e.type == Ev::Swipe && (e.arg == DIR_LEFT || e.arg == DIR_RIGHT)) { turn(e.arg == DIR_LEFT ? 1 : -1); return true; }
    if (e.type == Ev::Swipe && book::art.on && (e.arg == DIR_UP || e.arg == DIR_DOWN)) { turn(e.arg == DIR_UP ? 1 : -1); return true; }   // an article also turns up and down, as a page on the web scrolls
    if (e.type == Ev::Tilt) { if (cfg.tiltTurn) turn(e.arg ? 1 : -1); return true; }
    if (e.type == Ev::Tap) {
      if (e.y < 56 && e.x < W() / 2) { book::savePlace(); push(menu()); }   // the chapter name: the Reading menu
      else if (e.y < 56) { book::toggleMark(); invalidate(); }   // the top right corner: bookmark this page, or take the mark away
      else if (e.x < W() / 3) turn(-1); else if (e.x >= W() - W() / 3) turn(1); else { book::savePlace(); push(menu()); }   // the middle: the Reading menu, over the page
      return true;
    }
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
      if (num) text(cur ? F24B : F24S, r.x + 24, cy, nb, LEFT, cur ? WHITE : BLACK);
      text(cur ? F24B : F24, r.x + 72, cy, fit(cur ? F24B : F24, title, r.w - 72 - 24 - (cur ? 36 : 0)), LEFT, cur ? WHITE : BLACK);
      bool lastInCol = k % perCol() == perCol() - 1 || c == n - 1, nextCur = c + 1 == bk.ch && !lastInCol;
      if (!cur && !lastInCol && !nextCur) rule(r.x + 24, r.y + CROW - 1, r.w - 48);
    }
    if (cols() == 2) fill(W() / 2, CONTENT_Y + 16, 1, perCol() * CROW - 32);
    drawPaging();
  }
  void activate(int i) override { book::openChapter(cv, i); book::touched(); book::savePlace(); pop(); pop(); }   // chapters and the menu close onto the page
} chaptersScreen;

// ---- notes: bookmarks and highlights in reading order, filtered All / Highlights / Bookmarks. Each row: the kind,
// chapter and percent with a bin, then two lines of the words; a highlight's set in italics behind an ink rule.
// Four rows to a portrait page, one in each of two columns in landscape ----
struct Notes : Paged {
  static constexpr int ROW = 134;
  struct Item { bool hl; int i; };   // a highlight (book::notes[i]) or a bookmark (book::marks[i])
  std::vector<Item> items; int filter = 0;   // 0 all, 1 highlights, 2 bookmarks
  void collect() {
    items.clear(); size_t m = 0, n = 0;
    auto markPos = [](int i) { return std::make_pair(book::marks[i].ch, book::markAt(book::marks[i])); };
    auto notePos = [](int i) { return std::make_pair(book::notes[i].ch, book::rangeOf(book::notes[i]).a); };
    while (m < book::marks.size() || n < book::notes.size()) {
      bool takeNote = m == book::marks.size() || (n < book::notes.size() && notePos(n) < markPos(m));
      Item it = takeNote ? Item{true, (int)n++} : Item{false, (int)m++};
      if (filter == 0 || (filter == 1) == it.hl) items.push_back(it);
    }
  }
  Rect filterRect() const { return portrait() ? Rect{24, 128, 432, 56} : Rect{24, 124, 480, 48}; }
  int count() override { return (int)items.size(); }
  int perPage() override { return portrait() ? 4 : 2; }
  int dotsY() override { return H() - 21; }
  Rect slot(int k) override { return portrait() ? Rect{24, 196 + k * ROW, W() - 48, ROW} : Rect{k ? 416 : 24, 176, 360, ROW}; }
  Rect del(int k) { Rect r = slot(k); return {r.x + r.w - 38, r.y + 8, 48, 48}; }
  Rect focusRect(int k) override { Rect r = slot(k); return {r.x - 12, r.y + 4, r.w + 24, r.h - 8}; }
  void enter() override { filter = 0; collect(); page = 0; focus = -1; }
  void draw() override {
    static const char *const F[] = {"All", "Highlights", "Bookmarks"};
    clamp(); cv.clear(); statusBar(); navHeader("Notes");
    bool p = portrait(); int per = perPage(), n = count();
    segmented(filterRect(), F, 3, filter, p ? F22 : F20, p ? F22S : F20S);
    if (!n) {
      static const char *const E[] = {"No notes yet", "No highlights yet", "No bookmarks yet"};
      int cy = (filterRect().y + filterRect().h + H()) / 2;
      text(F28B, W() / 2, cy - 40, E[filter], CENTER);
      if (filter != 1) text(F22, W() / 2, cy + 4, "Tap a page's top right corner to bookmark it", CENTER);
      if (filter != 2) text(F22, W() / 2, cy + (filter ? 4 : 36), "Hold a word to highlight", CENTER);
      return;
    }
    for (int k = 0; k < per && page * per + k < n; k++) {
      const Item &it = items[page * per + k]; Rect r = slot(k); int ch, pct; std::string words;
      if (it.hl) { const book::Note &h = book::notes[it.i]; book::Range g = book::rangeOf(h); ch = h.ch; pct = h.pct; words = "\xe2\x80\x9c" + book::plain(g.a, g.b, 240) + "\xe2\x80\x9d"; }
      else { const book::Mark &m = book::marks[it.i]; ch = m.ch; pct = m.pct; words = book::markText(m, 160); }
      std::string title; int num = book::chapterNum(bk.chapters[ch], title); char where[64];
      if (num) snprintf(where, sizeof where, "Ch %d \xc2\xb7 %d%%", num, pct); else snprintf(where, sizeof where, "%d%%", pct);
      std::string head = num ? std::string(where) : fit(F20S, title, r.w - 140) + " \xc2\xb7 " + where;
      icon(IC28, r.x + 14, r.y + 32, it.hl ? IC_HIGHLIGHTER : IC_BOOKMARK);
      text(F20S, r.x + 40, r.y + 32, fit(F20S, head, r.w - 40 - 48));
      icon(IC26, r.x + r.w - 14, r.y + 32, IC_TRASH_2);
      std::string ls[2]; int tx = it.hl ? r.x + 16 : r.x, nl = wrap(it.hl ? RD22I : F22, words, r.x + r.w - tx, 2, ls);
      if (it.hl) fill(r.x, r.y + 56, 4, nl * 30);
      for (int i = 0; i < nl; i++) text(it.hl ? RD22I : F22, tx, r.y + 56 + i * 30 + 15, ls[i]);
      if (p && k + 1 < per && page * per + k + 1 < n) rule(r.x, r.y + ROW - 1, r.w);
    }
    if (!p && n - page * per > 1) fill(400, 192, 1, 200);
    drawPaging();
  }
  void activate(int i) override { const Item &it = items[i]; if (it.hl) book::goNote(cv, it.i); else book::goMark(cv, it.i); pop(); pop(); }   // closes onto the page
  bool onEvent(const Event &e) override {
    int s; if (e.type == Ev::Tap && (s = segmentAt(filterRect(), 3, e.x, e.y)) >= 0) { if (s != filter) { filter = s; collect(); page = 0; focus = -1; invalidate(); } return true; }
    if (e.type == Ev::Tap) for (int k = 0; k < perPage() && page * perPage() + k < count(); k++)
      if (inside(del(k), e.x, e.y)) {
        const Item &it = items[page * perPage() + k];
        if (it.hl) book::removeNote(it.i); else book::removeMark(it.i);
        collect(); invalidate(); return true;
      }
    return Paged::onEvent(e);
  }
} notesScreen;

// ---- go to a position: the percent, the chapter it falls in, a track of the book with a notch at each chapter (tap
// it to jump to the start of the chapter under the finger), steppers of 1 and 10, Go ----
struct GoTo : Screen {
  int pct = 0, jump = -1;   // jump: a chapter picked on the track, gone to at its start
  static constexpr int D[4] = {-10, -1, 1, 10};
  struct Geo { Rect track, step[4], go; int numX, numY, chY; Align al; };
  Geo geo() const {
    Geo g;
    if (portrait()) {
      g = {{40, 400, 400, 16}, {}, {24, 696, 432, 80}, W() / 2, 210, 290, CENTER};
      for (int i = 0; i < 4; i++) g.step[i] = {24 + i * 112, 520, 96, 72};
    } else {   // the number and the track on the left, the steppers in a 2 x 2 grid and Go on the right
      g = {{32, 372, 344, 16}, {}, {416, 372, 360, 80}, 24, 190, 268, LEFT};
      static const int order[4] = {0, 3, 1, 2};   // -10 +10 / -1 +1
      for (int i = 0; i < 4; i++) g.step[order[i]] = {416 + (i % 2) * 188, 136 + (i / 2) * 84, 172, 72};
    }
    return g;
  }
  static int startPct(int ch) { return bk.data.empty() ? 0 : (int)((bk.chapters[ch].text - bk.data.data()) * 100 / (long long)bk.data.size()); }
  void enter() override { pct = bk.percent(); jump = -1; }
  void draw() override {
    static const char *const L[] = {"-10", "-1", "+1", "+10"};
    Geo g = geo(); char b[8]; snprintf(b, sizeof b, "%d%%", pct);
    cv.clear(); statusBar(); navHeader("Go to");
    text(F112X, g.numX, g.numY, b, g.al);
    int ch = jump >= 0 ? jump : book::chapterAtPercent(pct); std::string title; int num = book::chapterNum(bk.chapters[ch], title);
    std::string line = num ? "Ch " + std::to_string(num) + (title.empty() ? "" : " \xc2\xb7 " + title) : title;
    text(F24S, g.numX, g.chY, fit(F24S, line, portrait() ? W() - 48 : 360), g.al);
    Rect t = g.track; outline(t.x, t.y, t.w, t.h, 8);
    int fx = t.w * pct / 100; if (fx > 4) fill(t.x + 2, t.y + 2, fx - 2, t.h - 4);
    for (int c = 1; c < (int)bk.chapters.size(); c++) fill(t.x + t.w * startPct(c) / 100 - 1, t.y - 6, 3, 28);
    int kx = t.x + fx, ky = t.y + t.h / 2; cv.fillCircle(kx, ky, 14, BLACK); cv.fillCircle(kx, ky, 10, WHITE);
    text(F20S, t.x, t.y + t.h + 28, "Start"); text(F20S, t.x + t.w, t.y + t.h + 28, "End", RIGHT);
    for (int i = 0; i < 4; i++) button(g.step[i], L[i], false, F28B);
    button(g.go, "Go", true, F28B);
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Key && (e.arg == hal::ACT_NEXT || e.arg == hal::ACT_PREV)) { step(e.arg == hal::ACT_NEXT ? 1 : -1); return true; }
    if (e.type != Ev::Tap) return false;
    Geo g = geo(); Rect t = g.track;
    for (int i = 0; i < 4; i++) if (inside(g.step[i], e.x, e.y)) { step(D[i]); return true; }
    if (e.x >= t.x - 16 && e.x < t.x + t.w + 16 && e.y >= t.y - 24 && e.y < t.y + t.h + 24) {   // the track: the chapter under the finger, from its start
      int at = std::max(0, std::min(100, (e.x - t.x) * 100 / t.w)); jump = book::chapterAtPercent(at); pct = startPct(jump); invalidate(); return true;
    }
    if (inside(g.go, e.x, e.y)) {
      if (jump >= 0) { book::goTo(cv, jump, bk.chapters[jump].text); } else book::goPercent(cv, pct);
      pop(); pop(); return true;
    }
    return false;
  }
  void step(int d) { pct = std::max(0, std::min(100, pct + d)); jump = -1; invalidate(); }
} goToScreen;

// ---- Font: the reader's typefaces, each name set in itself; the one in use is inked. Eight rows in portrait, two
// columns of four in landscape. A Malayalam book lists the Malayalam typefaces instead, a row each the full width:
// the name and a sample in that typeface side by side (one under the other in portrait). One not on the device yet
// shows its size and a download mark; a tap fetches it (a bar in quarters and "Downloading…" in its slot) and,
// once it is here, chooses it. A failed fetch says why in the slot for four seconds. ----
struct Fonts : Paged {
  static constexpr int FROW = 80;
  bool ml() const { return bk.isOpen() && bk.ml; }
  int rowH() { return ml() && portrait() ? 120 : FROW; }
  int count() override { return ml() ? fontpack::NML : book::NFACES; }
  int perCol() { return (H() - CONTENT_Y - 48) / rowH(); }
  int cols() { return portrait() || ml() ? 1 : 2; }
  int perPage() override { return perCol() * cols(); }
  int dotsY() override { return H() - 17; }
  Rect slot(int k) override { int cw = W() / cols(); return {(k / perCol()) * cw, CONTENT_Y + (k % perCol()) * rowH(), cw, rowH()}; }
  int fetching = -1, failRow = -1, failWhy = 0; uint32_t failAt = 0;   // the row being fetched; the row whose fetch failed, why and when
  const char *packOf(int i) const { return ml() ? fontpack::ML[i].id : book::FACES[i].pack; }   // row i's pack, or null for a built-in face
  // a Latin face's name in itself at 26 px (bold for the one in use), or null for a pack face that is not here
  const Font *own(int c, bool bold) {
    const book::Face &F = book::FACES[c]; if (!F.pack) return F.f[1][bold ? 2 : 0];
    const fontpack::Pack *pk = fontpack::have(F.pack) ? fontpack::preview(F.pack) : nullptr; return pk ? fontpack::latinIn(*pk, bold ? 2 : 0, 26) : nullptr;
  }
  void enter() override { focus = -1; page = 0; fetching = failRow = -1; }
  void onBack() override { fontpack::dropPreviews(); }
  bool busy() override { return failRow >= 0; }
  void work() override { if (failRow >= 0 && hal::ms() - failAt >= 4000) { failRow = -1; invalidate(); } }   // the size comes back
  bool onEvent(const Event &e) override {   // a fetch that ended: the font is chosen, or its row says why not
    if (e.type == Ev::Tick && fetching >= 0) {
      const char *id = packOf(fetching); fontpack::State s = fontpack::state(id);
      if (s == fontpack::HERE) { int i = fetching; fetching = -1; choose(i); return true; }
      if (s == fontpack::FAILED) { failRow = fetching; failWhy = fontpack::failed; failAt = hal::ms(); fetching = -1; invalidate(); }
    }
    return Paged::onEvent(e);
  }
  void choose(int i) {   // set it, lay the chapter out again at the same place, and go back to the menu
    if (ml()) { cfg.mlFace = i; book::mlUse(false); } else cfg.bookFace = i;
    book::paginate(cv, cfg.bookFont, cfg.bookSpacing, bk.pageStart(bk.page)); store::saveSettings(); fontpack::dropPreviews(); pop();
  }
  void drawMl() {
    static const char SAMPLE[] = "\xE0\xB4\xAE\xE0\xB4\xB2\xE0\xB4\xAF\xE0\xB4\xBE\xE0\xB4\xB3\xE0\xB4\x82 \xE0\xB4\x85\xE0\xB4\x95\xE0\xB5\x8D\xE0\xB4\xB7\xE0\xB4\xB0\xE0\xB4\x99\xE0\xB5\x8D\xE0\xB4\x99\xE0\xB5\xBE";   // "Malayalam letters"
    int n = count(), now = book::mlId(); bool p = portrait();
    for (int k = 0; k < n; k++) {
      const fontpack::Info &in = fontpack::ML[k]; Rect r = slot(k); const fontpack::Pack *pk = fontpack::preview(in.id); bool cur = k == now && pk;
      int nameY = p ? r.y + 40 : r.y + r.h / 2, sx = p ? r.x + 24 : r.x + 424, sy = p ? r.y + 80 : r.y + r.h / 2, mark = r.x + r.w - 24 - 14; Ink ink = cur ? WHITE : BLACK;
      if (cur) { fill(r.x, r.y, r.w, r.h); icon(IC28, mark, r.y + r.h / 2, IC_CHECK, WHITE); }
      if (pk) { const Font &f = *fontpack::fontIn(*pk, 26, cur); text(f, r.x + 24, nameY, in.name, LEFT, ink); text(f, sx, sy, SAMPLE, LEFT, ink); }
      else {
        text(F24, r.x + 24, nameY, fit(F24, in.name, p ? r.w - 48 : 384));
        if (k == failRow) text(F22, sx, sy, failWhy == 1 ? "No Wi-Fi" : "Couldn't download");
        else if (fontpack::state(in.id) == fontpack::NO_WIFI) text(F22, sx, sy, "No Wi-Fi");   // fetched once it is back
        else if (fontpack::want == in.id) { bar(sx, sy, 120, fontpack::busy && shelf::progress > 0 ? shelf::progress / 25 * 25 : 0); text(F22, sx + 132, sy, "Downloading\xE2\x80\xA6"); }
        else { text(F22, sx, sy, in.size); icon(IC28, mark, r.y + r.h / 2, IC_DOWNLOAD); }
      }
      if (!cur && k + 1 < n && !(k + 1 == now && fontpack::have(fontpack::ML[k + 1].id))) rule(r.x + 24, r.y + r.h - 1, r.w - 48);
    }
  }
  void draw() override {
    clamp(); cv.clear(); statusBar(); navHeader("Font");
    if (ml()) { drawMl(); return; }
    int per = perPage(), n = count(), now = book::faceId();
    for (int k = 0; k < per && page * per + k < n; k++) {
      int c = page * per + k; Rect r = slot(k); int cy = r.y + FROW / 2; const Font *o = own(c, c == now); bool cur = c == now && o;
      if (cur) { fill(r.x, r.y, r.w, r.h); icon(IC28, r.x + r.w - 24 - 14, cy, IC_CHECK, WHITE); }
      if (o) text(*o, r.x + 24, cy, fit(*o, book::FACES[c].name, r.w - 48 - (cur ? 40 : 0)), LEFT, cur ? WHITE : BLACK);
      else packRow(c, r);
      bool lastInCol = k % perCol() == perCol() - 1 || c == n - 1, nextCur = c + 1 == now && !lastInCol;
      if (!cur && !lastInCol && !nextCur) rule(r.x + 24, r.y + FROW - 1, r.w - 48);
    }
    if (cols() == 2) fill(W() / 2, CONTENT_Y + 16, 1, perCol() * FROW - 32);
    drawPaging();
  }
  // a pack face that is not here: its name, and its size and the download mark, or how its fetch is going
  void packRow(int c, const Rect &r) {
    // as designed (Design v2, Font list): the name on the first line, the state on the second, the mark where the check goes
    const char *id = book::FACES[c].pack; int x = r.x + 24, mark = r.x + r.w - 38, base2 = r.y + 56;   // line centres: 25 and 56
    text(F24, x, r.y + 25, fit(F24, book::FACES[c].name, r.w - 24 - 52 - 8));
    if (c == failRow) text(F22M, x, base2, failWhy == 1 ? "No Wi-Fi" : "Couldn't download");
    else if (fontpack::state(id) == fontpack::NO_WIFI) text(F22M, x, base2, "No Wi-Fi");
    else if (fontpack::want == id) { bar(x, r.y + 56, 120, fontpack::busy && shelf::progress > 0 ? shelf::progress / 25 * 25 : 0); text(F22M, x + 132, base2, "Downloading\xE2\x80\xA6"); }
    else { const fontpack::Info *in = fontpack::info(id); text(F22M, x, base2, in ? in->size : ""); icon(IC28, mark, r.y + 40, IC_DOWNLOAD); }
  }
  void activate(int i) override {
    const char *id = packOf(i);
    if (id && !fontpack::have(id)) { fontpack::get(id); fetching = i; if (failRow == i) failRow = -1; invalidate(); return; }   // fetched first, then chosen
    choose(i);
  }
} fontsScreen;

// ---- Reading menu: the book, then a row each for the typeface, text size, weight, line height and paragraph gap,
// then Chapters, Notes and Continue reading. As designed on Design v2 ("Reading menu"), one screen in both orientations.
// A stepper changes the setting at once; the book is laid out again only when it is next needed (Page::relay): back on
// the page, or before Chapters, Notes or Go to, which read its pages.
struct Menu : Screen {
  enum { ROW_FONT, ROW_SIZE, ROW_WEIGHT, ROW_LINE, ROW_GAP, ROWS };
  struct Geo { Rect cover, rows, chapters, marks, go, progress; int rowH, minusX, valueX, plusX, nameR, chevX; };
  Geo geo() const {
    if (portrait()) return {{24, 120, 112, 168}, {24, 300, 432, 60}, {24, 616, 208, 72}, {248, 616, 208, 72}, {24, 704, 432, 72}, {152, 236, 312, 56}, 60, 310, 372, 434, 416, 442};
    return {{24, 136, 88, 132}, {392, 112, 384, 56}, {392, 404, 184, 60}, {592, 404, 184, 60}, {24, 404, 336, 60}, {16, 308, 352, 56}, 56, 630, 692, 754, 736, 762};
  }
  Rect row(const Geo &g, int i) const { return {g.rows.x, g.rows.y + i * g.rowH, g.rows.w, g.rowH}; }
  // a stepper's value as shown, and its range: text size by its px, weight and line height from 1, the gap from 0
  static int &setting(int i) { return i == ROW_SIZE ? cfg.bookFont : i == ROW_WEIGHT ? cfg.bookWeight : i == ROW_LINE ? cfg.bookSpacing : cfg.bookGap; }
  static int top(int i) { return i == ROW_SIZE ? book::NSIZES - 1 : i == ROW_WEIGHT ? 2 : i == ROW_LINE ? 4 : 3; }
  static int shown(int i) { int v = setting(i); return i == ROW_SIZE ? book::TEXT_PX[v < 0 ? 0 : v >= book::NSIZES ? book::NSIZES - 1 : v] : i == ROW_GAP ? v : v + 1; }
  // a round − or + button 44 px across; at the end of its range a ring of dots
  static void stepButton(int cx, int cy, bool plus, bool on) {
    if (on) outline(cx - 22, cy - 22, 44, 44, 22);
    else for (int k = 0; k < 22; k++) { float a = k * 6.2831853f / 22; cv.fillRect(cx + (int)lroundf(21 * cosf(a)) - 1, cy + (int)lroundf(21 * sinf(a)) - 1, 2, 2, BLACK); }
    cv.fillRect(cx - 9, cy - 1, 18, 3, BLACK); if (plus) cv.fillRect(cx - 1, cy - 9, 3, 18, BLACK);
  }
  void draw() override {
    static const char *const LABEL[] = {"Font", "Text size", "Weight", "Line height", "Paragraph gap"};
    Geo g = geo(); bool p = portrait(); char b[16]; std::string lines[3];
    cv.clear(); statusBar(); navHeader("Reading");
    cover(g.cover, bk.title, F28B, bk.path); snprintf(b, sizeof b, "%d%%", bk.percent());
    if (p) {   // title, author and progress beside the cover
      int n = wrap(F28B, bk.title, W() - 160 - 24, 2, lines);
      for (int i = 0; i < n; i++) text(F28B, 160, 141 + i * 36, lines[i]);
      text(F24, 160, 218, fit(F24, bk.author, W() - 160 - 24));
      bar(160, 263, 194, bk.percent()); text(F22S, 366, 263, b); icon(IC28, 442, 263, IC_CHEVRON_RIGHT);   // tap: Go to
    } else {   // title and author beside the cover, progress under it
      int n = wrap(F24S, bk.title, 228, 2, lines);
      for (int i = 0; i < n; i++) text(F24S, 132, 170 + i * 30, lines[i]);
      text(F22, 132, 235, fit(F22, bk.author, 228));
      bar(24, 336, 234, bk.percent()); text(F22S, 270, 336, b); icon(IC28, 346, 336, IC_CHEVRON_RIGHT);
    }
    for (int i = 0; i < ROWS; i++) {
      Rect r = row(g, i); int cy = r.y + r.h / 2;
      text(F24, r.x, cy, LABEL[i]);
      if (i == ROW_FONT) {
        const char *name = bk.ml ? fontpack::ML[book::mlId()].name : book::FACES[book::faceId()].name;
        text(F24S, g.nameR, cy, fit(F24S, name, g.nameR - r.x - 120), RIGHT); icon(IC28, g.chevX, cy, IC_CHEVRON_RIGHT);
      } else {
        int v = setting(i); snprintf(b, sizeof b, "%d", shown(i));
        stepButton(g.minusX, cy, false, v > 0); text(F24S, g.valueX, cy, b, CENTER); stepButton(g.plusX, cy, true, v < top(i));
      }
      if (i < ROWS - 1) rule(r.x, r.y + r.h - 1, r.w);
    }
    // two cards: Chapters with the current chapter's number, Notes with how many there are
    auto half = [&](const Rect &r, const char *label, int n) {
      card(r); int cy = r.y + r.h / 2; char nb[8]; snprintf(nb, sizeof nb, "%d", n);
      int bw = std::max(32, width(F20B, nb) + 16); fillRound(r.x + r.w - 16 - bw, cy - 16, bw, 32, 16);
      text(F20B, r.x + r.w - 16 - bw / 2, cy, nb, CENTER, WHITE); text(F24, r.x + 18, cy, label);
    };
    std::string ct; int cn = book::chapterNum(bk.chapters[bk.ch], ct);
    half(g.chapters, "Chapters", cn ? cn : bk.ch + 1); half(g.marks, "Notes", (int)(book::marks.size() + book::notes.size()));
    button(g.go, "Continue reading", true, F28B);
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Key && e.arg == hal::ACT_NEXT) { pop(); return true; }   // Next from the menu goes back to reading
    if (e.type != Ev::Tap || e.y < CONTENT_Y) return false;
    Geo g = geo();
    for (int i = 0; i < ROWS; i++) {
      Rect r = row(g, i); if (e.y < r.y || e.y >= r.y + r.h || e.x < r.x - 8 || e.x >= r.x + r.w + 8) continue;
      if (i == ROW_FONT) { push(&fontsScreen); return true; }
      int &v = setting(i), was = v;   // the − and + targets: 60 px wide round each button, the row's height
      if (e.x >= g.minusX - 30 && e.x < g.minusX + 30 && v > 0) v--;
      else if (e.x >= g.plusX - 30 && e.x < g.plusX + 30 && v < top(i)) v++;
      if (v != was) { store::saveSettings(); invalidate(); }
      return true;
    }
    if (inside(g.chapters, e.x, e.y)) { Page::relay(); push(&chaptersScreen); return true; }
    if (inside(g.marks, e.x, e.y)) { Page::relay(); push(&notesScreen); return true; }
    if (inside(g.progress, e.x, e.y)) { Page::relay(); push(&goToScreen); return true; }
    if (inside(g.go, e.x, e.y) || inside(g.cover, e.x, e.y)) { pop(); return true; }
    return true;
  }
} menuScreen;
Screen *menu() { return &menuScreen; }

// ---- library: folders first, then the books outside them; 148 px rows in portrait, a 2 x 2 shelf of cards in
// landscape. The same screen shows one folder's books and a search's results. Search and the order are at the right
// end of the header: the order's name with its glyph, then the magnifier. ----
inline void chooseSort(bool keys = false) {   // the order: a sheet over the library, the one in use inked
  chooser.open("Sort by", std::vector<std::string>(book::SORT_NAMES, book::SORT_NAMES + book::NSORTS), cfg.librarySort,
               [](int i) { cfg.librarySort = i; store::saveSettings(); book::sortLib(); }, keys);
}

struct Library : Paged {
  enum Mode { TOP, FOLDER, SEARCH } mode; std::string folder, query;
  struct Item { int book; std::string folder; int n; };   // a book (an index into book::lib), or a folder and its count
  std::vector<Item> items;
  explicit Library(Mode m) : mode(m) {}
  void build() {   // cheap, so done before every use: the order or the books may have changed under it
    items.clear();
    if (mode == TOP) for (auto &f : book::folders()) items.push_back({-1, f.first, f.second});
    for (int i = 0; i < (int)book::lib.size(); i++) {
      const book::Entry &b = book::lib[i];
      if (mode == SEARCH ? book::matches(b, query) : b.folder == (mode == FOLDER ? folder : std::string())) items.push_back({i, "", 0});
    }
    // upright, a folder is a row half a book's height, so a page is filled by height and not by count
    starts.clear(); if (!rowsByHeight()) return;
    for (int i = 0, used = PAGE_H; i < (int)items.size(); i++) { int h = itemH(i); if (used + h > PAGE_H) { starts.push_back(i); used = 0; } used += h; }
  }
  static constexpr int FOLDER_H = 72, BOOK_H = 148, PAGE_H = 4 * BOOK_H;
  std::vector<int> starts;   // the first item of each page, when pages are filled by height
  bool rowsByHeight() { return mode == TOP && portrait(); }
  int itemH(int i) { return items[i].book < 0 ? FOLDER_H : BOOK_H; }
  int pages() override { if (!rowsByHeight()) return Paged::pages(); count(); return starts.empty() ? 1 : (int)starts.size(); }
  int firstOn(int pg) override { if (!rowsByHeight()) return Paged::firstOn(pg); return pg >= 0 && pg < (int)starts.size() ? starts[pg] : (int)items.size(); }
  int pageOf(int i) override { if (!rowsByHeight()) return Paged::pageOf(i); int pg = 0; while (pg + 1 < (int)starts.size() && starts[pg + 1] <= i) pg++; return pg; }
  int count() override { build(); return (int)items.size(); }
  int chips() { return mode == SEARCH ? 56 : 0; }   // a search's results start under its chip
  int perPage() override { return mode == SEARCH && portrait() ? 3 : mode == SEARCH ? 2 : 4; }
  int dotsY() override { return portrait() ? H() - 45 : H() - 17; }
  Rect slot(int k) override {
    if (rowsByHeight()) { int f = firstOn(page), y = CONTENT_Y; for (int i = f; i < f + k && i < (int)items.size(); i++) y += itemH(i); return {0, y, W(), f + k < (int)items.size() ? itemH(f + k) : BOOK_H}; }
    return portrait() ? Rect{0, CONTENT_Y + chips() + k * 148, W(), 148} : Rect{24 + (k % 2) * 384, 128 + chips() + (k / 2) * 156, 368, 140};
  }
  static constexpr Rect BACK = {0, 48, 56, 64};   // a folder's chevron
  Rect chipRect() { std::string q = "\xE2\x80\x9C" + query + "\xE2\x80\x9D"; int w = std::min(width(F22S, q) + 16 + 24 + 16, W() - 2 * M - 120); return {M, CONTENT_Y + 4, w, 40}; }
  Rect focusRect(int k) override { Rect r = slot(k); return portrait() ? Rect{8, r.y + 4, r.w - 16, r.h - 8} : r; }
  // the header's controls: the magnifier at the end, the order before it (not in search results, which keep it)
  // and, in the library itself with a cloud shelf set up, "check now" after them: they move over for it
  CheckNow chk; CheckStop stop;
  bool canCheck() { return mode == TOP && cloud::on(); }
  bool wordsForSort() { return canCheck() && chk.showing() && portrait(); }   // upright, the words take the order's place while they show
  Rect searchRect() { return canCheck() ? Rect{W() - 152, SB_H + 8, 64, 48} : Rect{W() - M - 48, SB_H + 8, 48 + M, 48}; }
  int searchX() { Rect s = searchRect(); return canCheck() ? s.x + 32 : s.x + 24; }
  Rect sortRect() { return choicePill(canCheck() ? W() - 160 : W() - M - 48 - 12, book::SORT_NAMES[cfg.librarySort]); }
  void checkNow() {   // the shelf asked now; what it brought is counted by file, so a book that only moved is not "new"
    auto before = std::make_shared<std::set<std::string>>(); for (auto &b : book::lib) before->insert(book::keyFor(b.path));
    chk.start([] { shelf::err.clear(); shelf::check(); }, [] { return !shelf::want; }, [before](CheckNow &c) {
      book::scan(); int n = 0; for (auto &b : book::lib) n += !before->count(book::keyFor(b.path));
      if (!shelf::err.compare(0, 6, "shelf ")) c.result("Couldn't check"); else c.result(foundWords(n, "book", "books"), n > 0);
    }, [] { return shelf::fetched; });   // each file that lands is a step: a big book takes longer than the wait for an answer
  }
  bool busy() override { return chk.busy(); }
  void work() override { chk.work(); }
  void enter() override {
    page = 0; focus = -1; chk.reset(); stop.on = false;
    if (mode == TOP) { book::scan(); shelf::check(); }   // and see what the cloud shelf holds
  }
  void ask() {   // the keyboard, for a search; an empty one closes the results
    textEntry.secret = false;
    textEntry.open("Search", "Words from a title or an author.", IC_SEARCH, mode == SEARCH ? query : "", [this](const std::string &q) {
      if (mode == SEARCH) { if (q.empty()) pop(); else { query = q; page = 0; invalidate(); } return; }
      if (q.empty()) return;
      searchScreen().query = q; push(&searchScreen());
    });
    textEntry.shift = false;
  }
  static Library &searchScreen();
  static Library &folderScreen();
  bool onEvent(const Event &e) override {   // books that arrived from the shelf, or left
    if (e.type == Ev::Tick && shelf::changed) { shelf::changed = false; book::scan(); invalidate(); }
    if (e.type == Ev::Tap && mode == FOLDER && inside(BACK, e.x, e.y)) { pop(); return true; }
    if (stop.keys(*this, e, canCheck(), [this] { checkNow(); })) return true;
    if (canCheck() && chk.hit(e)) { checkNow(); return true; }
    if (e.type == Ev::Tap && inside(searchRect(), e.x, e.y)) { ask(); return true; }
    if (e.type == Ev::Tap && !wordsForSort() && inside(sortRect(), e.x, e.y)) { chooseSort(); return true; }
    if (e.type == Ev::Tap && mode == SEARCH && inside(chipRect(), e.x, e.y)) { pop(); return true; }   // the chip's cross: the search is done
    return Paged::onEvent(e);
  }
  std::string title() { return mode == FOLDER ? folder : "Library"; }
  void header() {
    Rect o = sortRect(); int cy = SB_H + NAV_H / 2;
    icon(IC28, searchX(), cy, IC_SEARCH); int left = o.x;   // where the controls begin: the title has what is before it
    if (canCheck()) chk.drawButton(stop.on);
    if (wordsForSort()) { chk.drawWords(o.x + o.w, cy); left = o.x + o.w - chk.wordsWidth(); }
    else drawChoicePill(o, book::SORT_NAMES[cfg.librarySort]);
    if (canCheck() && chk.showing() && !portrait()) { chk.drawWords(o.x - 16, cy); left = o.x - 16 - chk.wordsWidth(); }
    if (mode == FOLDER) { icon(IC32, 32, cy, IC_CHEVRON_LEFT); text(F32B, 56, cy, fit(F32B, title(), left - 8 - 56)); }   // a folder has the way back before its name
    else navHeader(title(), W() - left + 8 - M);
    if (mode == SEARCH) {   // what was searched for, in a chip that clears it, and how many books it found
      Rect c = chipRect(); int ccy = c.y + c.h / 2; char n[24]; snprintf(n, sizeof n, items.size() == 1 ? "1 book" : "%d books", (int)items.size());
      outline(c.x, c.y, c.w, c.h, c.h / 2); text(F22S, c.x + 16, ccy, fit(F22S, "\xE2\x80\x9C" + query + "\xE2\x80\x9D", c.w - 16 - 24 - 16)); icon(IC22, c.x + c.w - 16 - 11, ccy, IC_X);
      text(F22, W() - M, ccy, n, RIGHT); rule(0, CONTENT_Y + chips() - 4, W());
    }
  }
  void drawFolder(const Rect &r, const Item &it, bool p) {
    // upright a row of 72: the glyph where a cover's column is, the name and the count, a chevron. Sideways a card.
    char n[24]; snprintf(n, sizeof n, it.n == 1 ? "1 book" : "%d books", it.n);
    if (p) {
      icon(IC40, 64, r.y + 36, IC_FOLDER); text(F24S, 124, r.y + 21, fit(F24S, it.folder, 428 - 16 - 124)); text(F22, 124, r.y + 50, n);
      icon(IC28, 442, r.y + 36, IC_CHEVRON_RIGHT); return;
    }
    icon(IC56, r.x + 54, r.y + 70, IC_FOLDER); text(F24S, r.x + 110, r.y + 54, fit(F24S, it.folder, 322 - 12 - 110)); text(F22, r.x + 110, r.y + 87, n);
    icon(IC28, r.x + 336, r.y + 70, IC_CHEVRON_RIGHT);
  }
  void drawBook(const Rect &r, const book::Entry &b, bool p) {
    int cy = r.y + r.h / 2, cw = p ? 80 : 72, ch = p ? 120 : 108, x = r.x + (p ? 24 : 18), tx = x + cw + 20, tw = r.x + r.w - (p ? 24 : 18) - tx;
    cover({x, cy - ch / 2, cw, ch}, b.title, F20B, b.path);
    std::string lines[2]; int nl = wrap(F24S, b.title, tw, 2, lines), h = nl * 30 + 4 + 28 + 4 + 28, y = cy - h / 2;
    for (int i = 0; i < nl; i++, y += 30) text(F24S, tx, y + 15, lines[i]);
    y += 4; text(F22, tx, y + 14, fit(F22, mode == SEARCH && !b.folder.empty() ? b.author + (b.author.empty() ? "" : " \xC2\xB7 ") + b.folder : b.author, tw)); y += 28 + 4;
    if (b.stamp) { char pc[8]; snprintf(pc, sizeof pc, "%d%%", b.pct); bar(tx, y + 14, 120, b.pct, 6); text(F20, tx + 132, y + 14, pc); }
    else { int pw = width(F20S, "New") + 20; outline(tx, y, pw, 28, 14); text(F20S, tx + pw / 2, y + 14, "New", CENTER); }
  }
  void draw() override {
    int n = count(); clamp(); bool p = portrait();
    cv.clear(); statusBar(); header();
    if (!n) {
      const char *what = mode == SEARCH ? "No books match" : mode == FOLDER ? "This folder is empty" : "No books yet";
      text(F28S, W() / 2, H() / 2 - (mode == SEARCH ? 16 : 0), what, CENTER);
      if (mode == SEARCH) text(F22, W() / 2, H() / 2 + 20, "Try fewer or other words", CENTER);
      return;
    }
    for (int k = 0, first = firstOn(page), sh = shownOn(page); k < sh; k++) {
      const Item &it = items[first + k]; Rect r = slot(k);
      if (!p) card(r); else if (k < sh - 1) rule(0, r.y + r.h - 1, W());
      if (it.book < 0) drawFolder(r, it, p); else drawBook(r, book::lib[it.book], p);
    }
    if (p) rule(0, 712, W());
    drawPaging();
  }
  void activate(int i) override {
    build(); if (i < 0 || i >= (int)items.size()) return;
    if (items[i].book < 0) { folderScreen().folder = items[i].folder; push(&folderScreen()); return; }
    if (book::open(cv, book::lib[items[i].book].path)) push(&pageScreen);   // straight to the page, as on the LCD Perch
  }
};
Library libraryScreen(Library::TOP), folderView(Library::FOLDER), searchView(Library::SEARCH);
Library &Library::searchScreen() { return searchView; }
Library &Library::folderScreen() { return folderView; }

// the Home card: straight to the page, with the menu behind it
inline void openLast() { if (book::open(cv, book::locate(last.path))) push(&pageScreen); }   // it may have moved to a folder since

}  // namespace reader
