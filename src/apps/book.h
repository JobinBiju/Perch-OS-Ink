#pragma once
// Books: the file format, the library scan, each book's saved place, and the layout engine.
//
// A book is a UTF-8 text file in <volume>/books: "\x02Title\nAuthor\n", then chapters that start with a line
// "\x01Chapter title", one paragraph per line. \x03 toggles italic and \x04 bold within a paragraph. A soft hyphen
// (U+00AD) marks where a word may break and is never drawn. This is the format Perch OS's converters write.
//
// A book is loaded whole and one chapter is laid out at a time: each paragraph is split into fragments (words, or
// word parts at soft hyphens) and its line breaks are chosen to minimise the squared spare space over all its
// lines, with a penalty for hyphens. Lines are justified when drawn.
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <algorithm>
#include <string>
#include <vector>
#include "../gfx/canvas.h"
#include "../gfx/fonts_data.h"
#include "../hal/hal.h"
#include "../sys/store.h"
#include "../sys/sync.h"

namespace book {

// reader faces by text size (0..2) and style bits (1 italic, 2 bold)
inline const Font &face(int size, int style = 0) {
  static const Font *const F[3][4] = {{&RD22, &RD22I, &RD22B, &RD22Z}, {&RD26, &RD26I, &RD26B, &RD26Z}, {&RD32, &RD32I, &RD32B, &RD32Z}};
  return *F[size < 0 ? 0 : size > 2 ? 2 : size][style & 3];
}

// ---- library ----
struct Entry { std::string path, title, author; int pct = 0, stamp = 0; };   // stamp: open order, 0 = never opened
std::vector<Entry> lib;

// place of a book in the store: "chapter rel len stamp pct t". rel is the offset inside the chapter and len the chapter's
// length when saved, so a re-converted book reopens at the same place by scaling.
struct Place { int ch = 0, rel = 0, len = 0, stamp = 0, pct = 0; uint32_t t = 0; };   // t: when it was read, epoch seconds (cloud sync)
inline std::string keyFor(const std::string &path) {
  size_t sl = path.find_last_of('/'); std::string name = sl == std::string::npos ? path : path.substr(sl + 1);
  uint32_t h = 2166136261u; for (char c : name) { h ^= (uint8_t)c; h *= 16777619u; }
  char k[16]; snprintf(k, sizeof k, "b%08lx", (unsigned long)h); return k;
}
inline bool loadPlace(const std::string &path, Place &p) {
  std::string v = store::get(keyFor(path)); if (v.empty()) return false;
  unsigned long t = 0; int n = sscanf(v.c_str(), "%d %d %d %d %d %lu", &p.ch, &p.rel, &p.len, &p.stamp, &p.pct, &t); p.t = t; return n >= 3;
}
inline void scanVolume(hal::Storage *vol) {
  if (!vol || !vol->mount()) return;
  std::string dir = std::string(vol->root()) + "/books"; DIR *d = opendir(dir.c_str()); if (!d) return;
  while (dirent *de = readdir(d)) {
    std::string name = de->d_name; if (name.size() < 5 || name.compare(name.size() - 4, 4, ".txt")) continue;
    Entry e; e.path = dir + "/" + name; e.title = name.substr(0, name.size() - 4);
    FILE *f = fopen(e.path.c_str(), "rb"); if (!f) continue;
    char head[256]; size_t n = fread(head, 1, sizeof head - 1, f); fclose(f); head[n] = 0;
    if (n && head[0] == 2) { char *nl = strchr(head + 1, '\n'); if (nl) { e.title.assign(head + 1, nl - head - 1); char *nl2 = strchr(nl + 1, '\n'); if (nl2) e.author.assign(nl + 1, nl2 - nl - 1); } }
    Place p; if (loadPlace(e.path, p)) { e.pct = p.pct; e.stamp = p.stamp; }
    lib.push_back(e);
  }
  closedir(d);
}
// every book on the internal volume and the card, most recently opened first, then by title
inline void scan() {
  lib.clear(); scanVolume(hal::board().storage); scanVolume(hal::board().card);
  std::sort(lib.begin(), lib.end(), [](const Entry &a, const Entry &b) { return a.stamp != b.stamp ? a.stamp > b.stamp : a.title < b.title; });
}

// ---- the open book ----
struct Chapter { const char *title; int titleLen; const char *text, *end; };
struct Line { const char *s, *e; bool hyph, last, first; uint8_t style; };   // hyph: ends in a drawn '-'; first/last of its paragraph; style at its start

struct Book {
  std::string path, title, author; std::vector<char> data; std::vector<Chapter> chapters;
  int ch = 0, page = 0, stamp = 0; uint32_t posT = 0; bool moved = false;   // posT: when this place was read, for cloud sync; moved: turned since opened or last pushed
  std::vector<Line> lines; std::vector<int> pages;   // the chapter's lines; index of each page's first line
  // geometry of the current layout, px: `cols` columns of `perCol` lines; the chapter's first column starts lower
  int size = -1, spacing = -1, laidW = 0, laidH = 0;
  int textX = 0, textY = 0, textW = 0, colGap = 32, cols = 1, lineH = 0, perCol = 0, perFirst = 0, headH = 0;

  bool isOpen() const { return !chapters.empty(); }
  int npages() const { return (int)pages.size(); }
  const char *pageStart(int p) const { return lines.empty() ? chapters[ch].text : lines[pages[p]].s; }
  int percent() const { return data.empty() ? 0 : (int)((pageStart(page) - data.data()) * 100LL / (long long)data.size()); }
} bk;

inline bool isToggle(char c) { return c == 3 || c == 4; }
inline bool isShy(const char *p, const char *e) { return p + 1 < e && (uint8_t)p[0] == 0xC2 && (uint8_t)p[1] == 0xAD; }
inline int adv(const Font &f, uint32_t cp) { const Glyph *g = f.find(cp); return g ? g->adv : 0; }
inline int runWidth(const char *p, const char *e, int size, int style) {
  const Font &f = face(size, style); int w = 0;
  uint32_t prev = 0;
  while (p < e) { uint32_t cp = utf8Next(p, e); if (cp == 0xAD) continue; w += adv(f, cp) + (prev ? f.kern(prev, cp) : 0); prev = cp; }
  return w;
}

// chapter heading split: "2 The Anthropocene" -> number 2, title "The Anthropocene"; no number -> 0
inline int chapterNum(const Chapter &c, std::string &title) {
  const char *p = c.title; int len = c.titleLen, n = 0, i = 0;
  while (i < len && p[i] >= '0' && p[i] <= '9') { n = n * 10 + (p[i] - '0'); i++; }
  if (i && i < len && p[i] == ' ') { while (i < len && p[i] == ' ') i++; title.assign(p + i, len - i); return n; }
  title.assign(p, len); return 0;
}
// a heading wrapped greedily into at most two lines of `maxw` px
inline std::vector<std::string> wrapTitle(const std::string &t, const Font &f, int maxw, const Canvas &cv) {
  std::vector<std::string> out; std::string line; size_t i = 0;
  while (i < t.size()) {
    size_t sp = t.find(' ', i); std::string word = t.substr(i, sp == std::string::npos ? std::string::npos : sp - i);
    std::string trial = line.empty() ? word : line + " " + word;
    if (!line.empty() && cv.textWidth(f, trial.c_str()) > maxw && out.empty()) { out.push_back(line); line = word; } else line = trial;
    if (sp == std::string::npos) break; i = sp + 1;
  }
  if (!line.empty()) out.push_back(line);
  return out;
}

// ---- line breaking ----
struct Frag { const char *s, *e; int w; bool word, hyph; uint8_t style; };   // word: a space precedes it; hyph: a soft hyphen follows it
inline void pushFrag(std::vector<Frag> &fr, const char *s, const char *e, bool word, bool hyph, uint8_t style, int size, int maxw) {
  int w = runWidth(s, e, size, style); const Font &f = face(size, style);
  while (w > maxw && e - s > 1) {   // a word wider than the line: cut it at a codepoint boundary
    const char *q = s, *fit = s; int ww = 0;
    while (q < e) { const char *n = q; uint32_t cp = utf8Next(n, e); int a = cp == 0xAD ? 0 : adv(f, cp); if (ww + a > maxw && q > s) break; ww += a; q = n; fit = q; }
    fr.push_back({s, fit, ww, word, false, style}); word = false; s = fit; w = runWidth(s, e, size, style);
  }
  fr.push_back({s, e, w, word, hyph, style});
}
inline void fragments(std::vector<Frag> &fr, const char *p, const char *pe, int size, int maxw) {
  fr.clear(); bool word = true; uint8_t style = 0; const char *s = p;
  auto flush = [&](const char *e, bool hy) { if (e > s) { pushFrag(fr, s, e, word, hy, style, size, maxw); word = false; } };
  while (p < pe) {
    char c = *p;
    if (c == ' ') { flush(p, false); p++; s = p; word = true; }
    else if (isToggle(c)) { flush(p, false); style ^= (c == 3 ? 1 : 2); p++; s = p; }
    else if (isShy(p, pe)) { flush(p, true); p += 2; s = p; }
    else p++;
  }
  flush(pe, false);
}
inline void breakParagraph(const std::vector<Frag> &fr, std::vector<Line> &out, int maxw, int indent, int spaceW, int hyphW) {
  int n = (int)fr.size(); if (!n) return;
  const long long HYPH_PEN = (long long)(maxw / 7) * (maxw / 7), INF = 1LL << 62;
  std::vector<long long> cost(n + 1); std::vector<int> nxt(n + 1); cost[n] = 0;
  for (int i = n - 1; i >= 0; i--) {
    long long best = INF; int bestJ = i, w = 0, lim = i == 0 ? maxw - indent : maxw;
    for (int j = i; j < n; j++) {
      if (j > i && fr[j].word) w += spaceW;
      w += fr[j].w;
      bool wordEnd = j == n - 1 || fr[j + 1].word, hy = !wordEnd && fr[j].hyph;
      int lw = w + (hy ? hyphW : 0);
      if (lw > lim) { if (best == INF) { best = cost[j + 1] + 1000000; bestJ = j; } break; }
      if (!wordEnd && !hy) continue;
      long long slack = lim - lw, c = (j == n - 1 ? 0 : slack * slack) + cost[j + 1];
      if (hy) c += nxt[j + 1] == n - 1 ? 3 * HYPH_PEN : HYPH_PEN;   // like TeX, a hyphen right before the last line costs extra
      if (c < best) { best = c; bestJ = j; }
    }
    cost[i] = best; nxt[i] = bestJ;
  }
  for (int i = 0; i < n; i = nxt[i] + 1) {
    int j = nxt[i]; bool wordEnd = j == n - 1 || fr[j + 1].word;
    out.push_back({fr[i].s, fr[j].e, !wordEnd, j == n - 1, i == 0, fr[i].style});
  }
}

// ---- layout ----
// Portrait is one 416 px column; landscape is two 352 px columns, like an open book. Text is 22, 26 or 32 px; each
// size has three line heights and its own paragraph indent. As many whole lines as fit are centred between the top
// line of chrome and the footer.
inline int indentPx() { static const int IND[3] = {24, 28, 34}; return IND[bk.size]; }
inline int headingLines(const Canvas &cv, int w) { std::string t; chapterNum(bk.chapters[bk.ch], t); return (int)wrapTitle(t, RD40B, w, cv).size(); }
// lay the current chapter out for the canvas as it is now; keeps the reading position when `at` is given
inline void paginate(const Canvas &cv, int size, int spacing, const char *at = nullptr) {
  static const int LINE[3][3] = {{34, 38, 42}, {40, 46, 52}, {50, 56, 62}};   // [text size][line spacing]
  bk.size = size < 0 ? 0 : size > 2 ? 2 : size; bk.spacing = spacing < 0 ? 0 : spacing > 2 ? 2 : spacing; bk.laidW = cv.W; bk.laidH = cv.H;
  const Font &f = face(bk.size); bool tall = cv.H > cv.W; int room = tall ? 672 : 360;
  bk.lineH = LINE[bk.size][bk.spacing]; bk.cols = tall ? 1 : 2; bk.textX = 32;
  int boxH = room / bk.lineH * bk.lineH; bk.textY = tall ? 48 + (704 - boxH) / 2 : 56 + (360 - boxH) / 2;
  bk.textW = (cv.W - 2 * bk.textX - (bk.cols - 1) * bk.colGap) / bk.cols;
  const Chapter &c = bk.chapters[bk.ch]; std::string title; int num = chapterNum(c, title);
  bk.headH = (num ? 36 : 0) + headingLines(cv, bk.textW) * 48 + 20;
  bk.perCol = boxH / bk.lineH; bk.perFirst = (boxH - bk.headH) / bk.lineH;
  if (bk.perCol < 1) bk.perCol = 1; if (bk.perFirst < 1) bk.perFirst = 1;
  bk.lines.clear(); bk.pages.clear();
  int spaceW = adv(f, ' '), hyphW = adv(f, '-'); std::vector<Frag> fr;
  for (const char *p = c.text; p < c.end;) {
    const char *nl = (const char *)memchr(p, '\n', c.end - p), *pe = nl ? nl : c.end;
    if (pe > p) { fragments(fr, p, pe, bk.size, bk.textW); breakParagraph(fr, bk.lines, bk.textW, indentPx(), spaceW, hyphW); }
    p = pe + 1;
  }
  int full = bk.cols * bk.perCol, first = bk.perFirst + (bk.cols - 1) * bk.perCol;
  for (int l = 0; l < (int)bk.lines.size(); l += bk.pages.size() == 1 ? first : full) bk.pages.push_back(l);
  if (bk.pages.empty()) bk.pages.push_back(0);
  bk.page = 0;
  if (at) while (bk.page + 1 < bk.npages() && bk.pageStart(bk.page + 1) <= at) bk.page++;
}

// ---- open, save ----
inline void savePlace() {
  if (!bk.isOpen()) return;
  const Chapter &c = bk.chapters[bk.ch]; char v[80];
  snprintf(v, sizeof v, "%d %d %d %d %d %lu", bk.ch, (int)(bk.pageStart(bk.page) - c.text), (int)(c.end - c.text), bk.stamp, bk.percent(), (unsigned long)bk.posT);
  store::set(keyFor(bk.path), v); store::set("lastbook", bk.path); store::set("lasttitle", bk.title);
  std::string t; int num = chapterNum(c, t); last = {true, bk.title, bk.path, num ? num : bk.ch + 1, bk.percent()};
  store::setInt("lastch", last.chapter); store::save();
}
// the book Home offers to continue, as the store remembers it
inline void loadLast() {
  last = LastBook(); last.path = store::get("lastbook"); if (last.path.empty()) return;
  Place p; if (!loadPlace(last.path, p)) return;
  last.valid = true; last.title = store::get("lasttitle"); last.chapter = store::getInt("lastch", p.ch + 1); last.pct = p.pct;
}
inline void openChapter(const Canvas &cv, int ch, const char *at = nullptr) {
  bk.ch = ch < 0 ? 0 : ch >= (int)bk.chapters.size() ? (int)bk.chapters.size() - 1 : ch;
  paginate(cv, cfg.bookFont, cfg.bookSpacing, at);
}
inline void loadMarks();
inline bool open(const Canvas &cv, const std::string &path) {
  FILE *f = fopen(path.c_str(), "rb"); if (!f) return false;
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  bk = Book(); bk.path = path; bk.data.resize(n > 0 ? n : 0);
  bool ok = n > 0 && fread(bk.data.data(), 1, n, f) == (size_t)n; fclose(f); if (!ok) { bk = Book(); return false; }
  const char *p = bk.data.data(), *e = p + n;
  if (*p == 2) {
    const char *nl = (const char *)memchr(p + 1, '\n', e - p - 1); if (nl) { bk.title.assign(p + 1, nl - p - 1); p = nl + 1; }
    nl = (const char *)memchr(p, '\n', e - p); if (nl) { bk.author.assign(p, nl - p); p = nl + 1; }
  }
  while (p < e) {
    if (*p != 1) { p++; continue; }
    const char *nl = (const char *)memchr(p + 1, '\n', e - p - 1); if (!nl) break;
    const char *q = (const char *)memchr(nl + 1, 1, e - nl - 1);
    bk.chapters.push_back({p + 1, (int)(nl - p - 1), nl + 1, q ? q : e}); p = q ? q : e;
  }
  if (bk.chapters.empty()) { bk = Book(); return false; }
  Place pl; bool had = loadPlace(path, pl); bk.posT = had ? pl.t : 0;
  bk.stamp = store::getInt("bookseq", 0) + 1; store::setInt("bookseq", bk.stamp);
  if (had && pl.ch < (int)bk.chapters.size()) {
    const Chapter &c = bk.chapters[pl.ch]; long long len = c.end - c.text;
    openChapter(cv, pl.ch, c.text + (pl.len > 0 ? std::min(len, pl.rel * len / pl.len) : 0));
  } else openChapter(cv, 0);
  loadMarks(); savePlace(); return true;
}
// ---- cloud sync (sys/sync.h) ----
inline uint32_t epoch() { uint32_t e = 0; hal::Clock *c = hal::board().clock; return c && c->now(e) ? e : 0; }
inline void touched() { if (uint32_t e = epoch()) { bk.posT = e; bk.moved = true; } }   // the reader moved: this place is now the newest
inline void syncPush() {
  // opening is not reading: a place nobody turned from is never pushed, or it could walk a synced place backwards
  if (!bk.isOpen() || !bk.moved || !epoch()) return; const Chapter &c = bk.chapters[bk.ch]; bk.moved = false;
  cloud::push(bk.path, {bk.ch, (int)(bk.pageStart(bk.page) - c.text), (int)(c.end - c.text), bk.percent(), bk.posT, store::get("name", "Perch E-Paper")});
}
inline void syncPull() { if (bk.isOpen()) cloud::pull(bk.path); }
// a pulled position newer than ours moves the reader; returns the device it came from, or "" when nothing moved
inline std::string syncApply(const Canvas &cv) {
  if (!cloud::pullDone || !bk.isOpen() || cloud::pullFile != cloud::nameOf(bk.path)) return "";
  cloud::pullDone = false; const cloud::Pos &g = cloud::got;
  if (!cloud::gotOk || !epoch() || g.ch < 0 || g.ch >= (int)bk.chapters.size() || g.t <= bk.posT + 2) return "";
  const Chapter &c = bk.chapters[g.ch]; long long now = c.end - c.text;
  const char *at = c.text + (g.len > 0 ? std::min(now, (long long)g.rel * now / g.len) : 0);
  bool same = g.ch == bk.ch && std::abs((int)(at - bk.pageStart(bk.page))) < 200;   // the same page, give or take
  bk.posT = g.t; bk.moved = false; if (!same) openChapter(cv, g.ch, at);
  savePlace(); return same ? "" : g.dev.empty() ? "another device" : g.dev;
}
// ---- bookmarks: places in the text like the saved place (chapter, bytes into it, its length), kept per book as
// "ch rel len pct,ch rel len pct,..." under "m<hash>", in reading order ----
struct Mark { int ch = 0, rel = 0, len = 0, pct = 0; };
std::vector<Mark> marks;   // the open book's
constexpr int MAX_MARKS = 32;
inline std::string marksKey() { return "m" + keyFor(bk.path).substr(1); }
inline void loadMarks() {
  marks.clear(); std::string v = store::get(marksKey()); const char *q = v.c_str(); Mark m;
  while (*q && (int)marks.size() < MAX_MARKS) {
    if (sscanf(q, "%d %d %d %d", &m.ch, &m.rel, &m.len, &m.pct) == 4 && m.ch >= 0 && m.ch < (int)bk.chapters.size()) marks.push_back(m);
    const char *c = strchr(q, ','); if (!c) break; q = c + 1;
  }
}
inline void saveMarks() {
  std::string v; char b[48];
  for (auto &m : marks) { snprintf(b, sizeof b, "%s%d %d %d %d", v.empty() ? "" : ",", m.ch, m.rel, m.len, m.pct); v += b; }
  store::set(marksKey(), v); store::save();
}
inline const char *markAt(const Mark &m) {   // where a mark points in this copy of the book
  const Chapter &c = bk.chapters[m.ch]; long long now = c.end - c.text;
  return c.text + (m.len > 0 ? std::min(now, (long long)m.rel * now / m.len) : 0);
}
// the mark on the page being read, or -1
inline int markHere() {
  const char *a = bk.pageStart(bk.page), *b = bk.page + 1 < bk.npages() ? bk.pageStart(bk.page + 1) : bk.chapters[bk.ch].end;
  for (int i = 0; i < (int)marks.size(); i++) if (marks[i].ch == bk.ch) { const char *p = markAt(marks[i]); if (p >= a && p < b) return i; }
  return -1;
}
// add a mark for this page, or take it away; false when the list is full
inline bool toggleMark() {
  int i = markHere(); if (i >= 0) { marks.erase(marks.begin() + i); saveMarks(); return true; }
  if ((int)marks.size() >= MAX_MARKS) return false;
  const Chapter &c = bk.chapters[bk.ch]; Mark m{bk.ch, (int)(bk.pageStart(bk.page) - c.text), (int)(c.end - c.text), bk.percent()};
  auto at = std::find_if(marks.begin(), marks.end(), [&](const Mark &o) { return o.ch > m.ch || (o.ch == m.ch && markAt(o) > c.text + m.rel); });
  marks.insert(at, m); saveMarks(); return true;
}
// the first words at a mark, for the list: markers and soft hyphens dropped
inline std::string markText(const Mark &m, size_t max = 80) {
  std::string o; const char *p = markAt(m), *e = bk.chapters[m.ch].end;
  while (p < e && o.size() < max) {
    unsigned char c = *p++;
    if (c == '\n') { if (!o.empty() && o.back() != ' ') o += ' '; continue; }
    if (c < 0x20) continue;
    if (c == 0xC2 && p < e && (unsigned char)*p == 0xAD) { p++; continue; }   // soft hyphen
    o += (char)c;
  }
  while (!o.empty() && o[0] == ' ') o.erase(0, 1);
  return o;
}
inline void goTo(const Canvas &cv, int ch, const char *at) { openChapter(cv, ch, at); touched(); savePlace(); }
inline void goMark(const Canvas &cv, int i) { if (i >= 0 && i < (int)marks.size()) goTo(cv, marks[i].ch, markAt(marks[i])); }
// the page holding pct percent of the book's bytes, as the percent shown counts them
inline void goPercent(const Canvas &cv, int pct) {
  const char *t = bk.data.data() + (long long)bk.data.size() * (pct < 0 ? 0 : pct > 100 ? 100 : pct) / 100;
  int ch = 0; while (ch + 1 < (int)bk.chapters.size() && bk.chapters[ch + 1].text <= t) ch++;
  const Chapter &c = bk.chapters[ch]; goTo(cv, ch, t < c.text ? c.text : t >= c.end ? c.end - 1 : t);
}
// the chapter that holds pct percent, for the Go to screen
inline int chapterAtPercent(int pct) {
  const char *t = bk.data.data() + (long long)bk.data.size() * pct / 100; int ch = 0;
  while (ch + 1 < (int)bk.chapters.size() && bk.chapters[ch + 1].text <= t) ch++;
  return ch;
}
// one page forward or back, across chapter ends; false at either end of the book
inline bool turn(const Canvas &cv, int d) {
  if (d > 0) {
    if (bk.page + 1 < bk.npages()) bk.page++;
    else if (bk.ch + 1 < (int)bk.chapters.size()) openChapter(cv, bk.ch + 1);
    else return false;
  } else {
    if (bk.page > 0) bk.page--;
    else if (bk.ch > 0) { openChapter(cv, bk.ch - 1); bk.page = bk.npages() - 1; }
    else return false;
  }
  return true;
}

// ---- drawing ----
inline void drawLine(Canvas &cv, const Line &L, int x0, int y) {
  const Font &base = face(bk.size); int spaceW = adv(base, ' '), hyphW = adv(base, '-');
  // measure: the pieces between spaces, and the gaps to spread the spare space over
  int gaps = 0, width = L.hyph ? hyphW : 0; uint8_t st = L.style;
  for (const char *p = L.s; p < L.e;) {
    if (*p == ' ') { gaps++; p++; continue; } if (isToggle(*p)) { st ^= *p == 3 ? 1 : 2; p++; continue; }
    const char *q = p; while (q < L.e && *q != ' ' && !isToggle(*q)) q++;
    width += runWidth(p, q, bk.size, st); p = q;
  }
  int indent = L.first ? indentPx() : 0, slack = bk.textW - indent - width - gaps * spaceW;
  bool just = !L.last && gaps > 0 && slack > 0 && slack <= bk.textW / 3;   // a very loose line reads better ragged
  int extra = just ? slack / gaps : 0, rem = just ? slack % gaps : 0, x = x0 + indent, base_y = y + (bk.lineH + base.ascent - base.descent + 1) / 2;
  st = L.style;
  for (const char *p = L.s; p < L.e;) {
    if (*p == ' ') { x += spaceW + extra + (rem > 0 ? 1 : 0); rem--; p++; continue; }
    if (isToggle(*p)) { st ^= *p == 3 ? 1 : 2; p++; continue; }
    const char *q = p; while (q < L.e && *q != ' ' && !isToggle(*q)) q++;
    const Font &f = face(bk.size, st);
    uint32_t prev = 0;   // kerned within the run, as runWidth measured it
    while (p < q) { uint32_t cp = utf8Next(p, q); if (cp == 0xAD) continue; if (prev) x += f.kern(prev, cp); x += cv.put(f, cp, x, base_y); prev = cp; }
  }
  if (L.hyph) cv.put(face(bk.size, st), '-', x, base_y);
}
inline void drawPage(Canvas &cv) {
  const Chapter &c = bk.chapters[bk.ch]; int y = bk.textY, col = 0, inCol = 0, cap = bk.perCol;
  if (bk.page == 0) {   // chapter heading at the top of the first column
    std::string title; int num = chapterNum(c, title);
    if (num) { char b[24]; snprintf(b, sizeof b, "CHAPTER %d", num); cv.textMid(F20S, bk.textX, y + 14, b, BLACK, LEFT, 2); y += 36; }
    for (auto &l : wrapTitle(title, RD40B, bk.textW, cv)) { cv.textMid(RD40B, bk.textX, y + 24, l.c_str()); y += 48; }
    y += 20; cap = bk.perFirst;
  }
  int first = bk.pages[bk.page], end = bk.page + 1 < bk.npages() ? bk.pages[bk.page + 1] : (int)bk.lines.size();
  for (int i = first; i < end; i++) {
    if (inCol == cap) { col++; inCol = 0; cap = bk.perCol; y = bk.textY; }
    drawLine(cv, bk.lines[i], bk.textX + col * (bk.textW + bk.colGap), y); y += bk.lineH; inCol++;
  }
}

}  // namespace book
