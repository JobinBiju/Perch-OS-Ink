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
//
// A book's pictures are in a pack beside it, "name.img" for "name.txt" (tools/book_convert.py has the layout): each
// already scaled for the portrait page in the panel's four greys, with the byte offset of the paragraph it comes
// before. The text carries no trace of them. A picture takes whole lines of the column it is in and is never split:
// when it does not fit in what is left of a column, the rest stays empty and it opens the next.
#include <dirent.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include "../gfx/canvas.h"
#include "../gfx/fonts_data.h"
#include "../hal/hal.h"
#include "../sys/store.h"
#include "../sys/sync.h"
#include "../sys/shelf.h"
#include "../sys/fontpack.h"

namespace book {

// The reader's typefaces, in the order the Reading menu lists them: each in three text sizes and four styles, with a
// bold 40 px for chapter titles. cfg.bookFace picks one; Lexend has no italic of its own, so its italics are the upright
// leaned. Three are built in (tools/fontgen.py); the others are font packs (`pack`, sys/fontpack.h LATIN), fetched
// the first time one is chosen. Until it is here a book is set in Literata.
static constexpr int NSIZES = 4;
struct Face { const char *name; const char *pack; const Font *f[NSIZES][4]; const Font *title; };
#define PERCH_FACE(NAME, P) {NAME, nullptr, {{&P##22, &P##22I, &P##22B, &P##22Z}, {&P##24, &P##24I, &P##24B, &P##24Z}, {&P##28, &P##28I, &P##28B, &P##28Z}, {&P##32, &P##32I, &P##32B, &P##32Z}}, &P##40B}
#define PERCH_PACK(NAME, ID) {NAME, ID, {}, nullptr}
static const Face FACES[] = {PERCH_FACE("Literata", RD), PERCH_PACK("Source Serif 4", "sourceserif"), PERCH_PACK("Newsreader", "newsreader"),
                             PERCH_FACE("IBM Plex Serif", RP), PERCH_PACK("Atkinson Hyperlegible", "atkinson"), PERCH_FACE("Lexend", RX)};
#undef PERCH_FACE
#undef PERCH_PACK
static constexpr int NFACES = sizeof FACES / sizeof FACES[0];
inline int faceId() { return cfg.bookFace < 0 || cfg.bookFace >= NFACES ? 0 : cfg.bookFace; }
// A Malayalam book (most of its letters are) is set in one of the font packs instead (sys/fontpack.h), chosen apart
// from the Latin typeface: cfg.mlFace. Until its pack is here the book cannot be set, and the reader says so.
inline int mlId() { return cfg.mlFace < 0 || cfg.mlFace >= fontpack::NML ? fontpack::ML_DEFAULT : cfg.mlFace; }
inline const Font *mlFont(int px, bool bold);   // the open Malayalam book's font at px, or null: below
static const int TEXT_PX[NSIZES] = {22, 24, 28, 32};
// the chosen typeface by text size (0..2) and style bits (1 italic, 2 bold)
// a pack face's font, loading the pack when it is here and asking for it once when it is not (a failed fetch is asked
// again only from the Font list); null until it is here
inline const Font *packFont(const char *id, int style, int px) {
  if (fontpack::latin.id == id) return fontpack::latinIn(fontpack::latin, style, px);
  static std::string missing; static uint32_t lookedAt = 0, seen = 0;   // a pack not here is looked for once a second (or when one arrives), not for every line drawn
  if (missing == id && hal::ms() - lookedAt < 1000 && seen == fontpack::arrivals) return nullptr;
  if (fontpack::loadLatin(id)) { missing.clear(); return fontpack::latinIn(fontpack::latin, style, px); }
  missing = id; lookedAt = hal::ms(); seen = fontpack::arrivals;
  if (fontpack::state(id) == fontpack::IDLE) fontpack::get(id);
  return nullptr;
}
// the face a book is set in: the chosen one, or Literata while a chosen pack is not here
inline int setIn() { const Face &F = FACES[faceId()]; return !F.pack || packFont(F.pack, 0, TEXT_PX[0]) ? faceId() : 0; }
inline const Font &face(int size, int style = 0) {
  int s = size < 0 ? 0 : size >= NSIZES ? NSIZES - 1 : size; if (const Font *m = mlFont(TEXT_PX[s], style & 2)) return *m;
  const Face &F = FACES[faceId()];
  if (F.pack) { if (const Font *l = packFont(F.pack, style & 3, TEXT_PX[s])) return *l; return *FACES[0].f[s][style & 3]; }
  return *F.f[s][style & 3];
}
inline const Font &titleFace() {
  if (const Font *m = mlFont(40, true)) return *m;
  const Face &F = FACES[faceId()];
  if (F.pack) { if (const Font *l = packFont(F.pack, 2, 40)) return *l; return *FACES[0].title; }
  return *F.title;
}

// ---- library ----
struct Entry { std::string path, title, author, folder; int pct = 0, stamp = 0; };   // folder: "" when the book is in books/ itself   // stamp: open order, 0 = never opened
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
// A folder is a directory in books/, one level deep, made on a computer or by the portal's shelf; a book keeps its
// place and its notes when it moves between folders, because those follow its file name (keyFor), not its path.
inline bool folderName(const std::string &n) {   // what may name a folder: no dots first (.cache and the like), no slashes
  if (n.empty() || n.size() > 32 || n[0] == '.') return false;
  for (unsigned char c : n) if (c < 32 || c == '/' || c == '\\' || c == 127) return false;
  return true;
}
inline bool isFolder(const std::string &p) { struct stat s; return !stat(p.c_str(), &s) && S_ISDIR(s.st_mode); }
inline void scanDir(const std::string &dir, const std::string &folder, std::vector<std::string> *subs) {
  DIR *d = opendir(dir.c_str()); if (!d) return;
  while (dirent *de = readdir(d)) {
    std::string name = de->d_name;
    if (subs && folderName(name) && isFolder(dir + "/" + name)) { subs->push_back(name); continue; }
    if (name.size() < 5 || name.compare(name.size() - 4, 4, ".txt")) continue;
    Entry e; e.path = dir + "/" + name; e.folder = folder; e.title = name.substr(0, name.size() - 4);
    FILE *f = fopen(e.path.c_str(), "rb"); if (!f) continue;
    char head[256]; size_t n = fread(head, 1, sizeof head - 1, f); fclose(f); head[n] = 0;
    if (n && head[0] == 2) { char *nl = strchr(head + 1, '\n'); if (nl) { e.title.assign(head + 1, nl - head - 1); char *nl2 = strchr(nl + 1, '\n'); if (nl2) e.author.assign(nl + 1, nl2 - nl - 1); } }
    Place p; if (loadPlace(e.path, p)) { e.pct = p.pct; e.stamp = p.stamp; }
    lib.push_back(e);
  }
  closedir(d);
}
inline void scanVolume(hal::Storage *vol) {
  if (!vol || !vol->mount()) return;
  std::string dir = std::string(vol->root()) + "/books"; std::vector<std::string> subs;
  scanDir(dir, "", &subs);
  for (auto &s : subs) scanDir(dir + "/" + s, s, nullptr);
}
// ---- order: Recent (last opened first, then never-opened by title), Title, Author, Progress (furthest read first) ----
enum Sort { RECENT, TITLE, AUTHOR, PROGRESS, NSORTS };
static const char *const SORT_NAMES[NSORTS] = {"Recent", "Title", "Author", "Progress"};
inline char fold(unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }   // case is ignored; accented letters keep their bytes
inline int compareText(const std::string &a, const std::string &b) {
  // "The" and "A" at the start do not decide where a title goes
  auto skip = [](const std::string &s) { for (const char *w : {"the ", "a ", "an "}) { size_t n = strlen(w); if (s.size() > n) { size_t i = 0; while (i < n && fold(s[i]) == w[i]) i++; if (i == n) return n; } } return (size_t)0; };
  size_t i = skip(a), j = skip(b);
  for (; i < a.size() && j < b.size(); i++, j++) { char x = fold(a[i]), y = fold(b[j]); if (x != y) return (unsigned char)x < (unsigned char)y ? -1 : 1; }
  return (i < a.size()) - (j < b.size());
}
inline bool before(const Entry &a, const Entry &b, int sort) {
  switch (sort) {
    case TITLE: break;
    case AUTHOR: { int c = compareText(a.author, b.author); if (a.author.empty() != b.author.empty()) return !a.author.empty(); if (c) return c < 0; break; }
    case PROGRESS: if ((a.stamp != 0) != (b.stamp != 0)) return a.stamp != 0; if (a.pct != b.pct) return a.pct > b.pct; break;
    default: if (a.stamp != b.stamp) return a.stamp > b.stamp; break;
  }
  int c = compareText(a.title, b.title); return c ? c < 0 : a.path < b.path;
}
inline void sortLib() { int s = cfg.librarySort; std::sort(lib.begin(), lib.end(), [s](const Entry &a, const Entry &b) { return before(a, b, s); }); }
// every book on the internal volume and the card, in folders or not, in the chosen order
inline void scan() { lib.clear(); scanVolume(hal::board().storage); scanVolume(hal::board().card); sortLib(); }
// the folders and how many books each holds, by name; a folder on both volumes is one folder
inline std::vector<std::pair<std::string, int>> folders() {
  std::map<std::string, int, bool (*)(const std::string &, const std::string &)> m([](const std::string &a, const std::string &b) { return compareText(a, b) < 0; });
  for (auto &e : lib) if (!e.folder.empty()) m[e.folder]++;
  return std::vector<std::pair<std::string, int>>(m.begin(), m.end());
}
// a search: every word of the query is in the title or the author, case ignored
inline bool matches(const Entry &e, const std::string &q) {
  std::string hay = e.title + " " + e.author; for (auto &c : hay) c = fold(c);
  size_t i = 0;
  while (i < q.size()) {
    while (i < q.size() && q[i] == ' ') i++; size_t j = q.find(' ', i); if (j == std::string::npos) j = q.size();
    if (j > i) { std::string w = q.substr(i, j - i); for (auto &c : w) c = fold(c); if (hay.find(w) == std::string::npos) return false; }
    i = j;
  }
  return true;
}
// where a book is now, by file name: it may have moved to another folder since its path was kept (the Home card)
inline std::string locate(const std::string &path) {
  if (!path.empty()) { FILE *f = fopen(path.c_str(), "rb"); if (f) { fclose(f); return path; } }
  size_t sl = path.find_last_of('/'); std::string name = sl == std::string::npos ? path : path.substr(sl + 1);
  if (lib.empty()) scan();
  for (auto &e : lib) { size_t s = e.path.find_last_of('/'); if (e.path.compare(s + 1, std::string::npos, name) == 0) return e.path; }
  return path;
}

// ---- an article: a post kept by Articles (sys/articles.h) is a small book, and the reader sets it as one, with two
// differences: its first page starts with a head (publication, title, subtitle, who wrote it and when) in place of the
// chapter heading, and its last page ends with a card (the next unread post, Keep, Back to list). What the file does
// not hold comes from the Articles app through the hooks; without them the head is made from the file alone. ----
struct Article {
  bool on = false;                               // the open book is one
  std::string pub, author, sub, when;            // the head; when: "DEC 04, 2026 \xC2\xB7 9 MIN"
  std::string face;                              // a file holding the writer's picture ("PG", 8 bits a pixel), when there is one
  std::string nextPath, nextTitle, nextMeta; int nextPct = -1;   // the next unread post of the publication; no path: there is none
  const char *skip = nullptr;                    // past an opening paragraph that only says the head's subtitle again
};
Article art;
void (*articleInfo)(const std::string &path, Article &a) = nullptr;   // fills the rest in, as the book opens
bool (*articleKeep)(const std::string &path, bool toggle) = nullptr;  // is it kept for good, after changing that when `toggle`
void (*articleBack)() = nullptr;                                      // "Back to list"
// a post's file: <volume>/articles/<source>/art-<post>.txt
inline bool isArticle(const std::string &path) {
  size_t f = path.find_last_of('/'); if (f == std::string::npos || f < 1 || path.compare(f + 1, 4, "art-")) return false;
  size_t d = path.find_last_of('/', f - 1); return d != std::string::npos && d >= 9 && !path.compare(d - 9, 9, "/articles");
}

// ---- the open book ----
struct Chapter { const char *title; int titleLen; const char *text, *end; };
struct Line {
  const char *s, *e; bool hyph, last, first; uint8_t style;   // hyph: ends in a drawn '-'; first/last of its paragraph; style at its start
  int16_t pic = -1, span = 0, pw = 0, ph = 0;   // a picture's lines: which one, and on its first line how many lines it takes and its size as drawn
  uint8_t kind = 0;   // its paragraph: 0 body, 1 a quote (the paragraph starts with \x05), 2 a list item (\x06), 3 centred (a rule, "* * *"), 4 room kept for an article's end card (span on its first line)
  uint8_t col = 0; int16_t y = 0;   // where paginate put it: the column of its page, and px down from that column's top
};
struct Pic { uint32_t at; int w, h; uint32_t off, len; };   // at: offset in the book's text; off, len: its pixels in the pack

struct Book {
  std::string path, title, author; std::vector<char> data; std::vector<Chapter> chapters; std::vector<Pic> pics;
  int ch = 0, page = 0, stamp = 0; uint32_t posT = 0; bool moved = false, ml = false;   // ml: a Malayalam book   // posT: when this place was read, for cloud sync; moved: turned since opened or last pushed
  std::vector<Line> lines; std::vector<int> pages;   // the chapter's lines; index of each page's first line
  // geometry of the current layout, px: `cols` columns of `perCol` lines; the chapter's first column starts lower
  int size = -1, spacing = -1, gap = -1, family = -1, laidW = 0, laidH = 0; uint32_t layMs = 0;   // layMs: how long the last layout took
  int textX = 0, textY = 0, textW = 0, colGap = 32, cols = 1, lineH = 0, perCol = 0, perFirst = 0, headH = 0;

  bool isOpen() const { return !chapters.empty(); }
  int npages() const { return (int)pages.size(); }
  const char *pageStart(int p) const { return lines.empty() ? chapters[ch].text : lines[pages[p]].s; }
  bool pagePic() const { if (lines.empty()) return false; int a = pages[page], b = page + 1 < npages() ? pages[page + 1] : (int)lines.size(); for (int i = a; i < b; i++) if (lines[i].pic >= 0) return true; return false; }   // a picture on the page being read
  // how far in: where the page starts, and 100 on the last page of the last chapter (a one-page post is read once it is seen)
  int percent() const {
    if (data.empty()) return 0; if (ch + 1 == (int)chapters.size() && page + 1 >= npages()) return 100;
    if (art.on && ch + 1 == (int)chapters.size() && page + 2 == npages() && lines[pages[page + 1]].s == chapters[ch].end) return 100;   // an article's last words, when its end card has a page to itself
    return (int)((pageStart(page) - data.data()) * 100LL / (long long)data.size());
  }
} bk;

// a book is Malayalam when it has more Malayalam letters than Latin ones
inline bool isMalayalam(const char *p, const char *e) {
  size_t ml = 0, latin = 0;
  for (; p < e; p++) { uint8_t c = (uint8_t)*p; if (c == 0xE0 && p + 1 < e && ((uint8_t)p[1] == 0xB4 || (uint8_t)p[1] == 0xB5)) { ml++; p += 2; } else if ((c | 32) >= 'a' && (c | 32) <= 'z') latin++; }
  return ml > latin;
}
// the open Malayalam book's pack is loaded: it can be set
inline bool mlReady() { return bk.ml && fontpack::pack.id == fontpack::ML[mlId()].id; }
inline const Font *mlFont(int px, bool bold) { return mlReady() ? fontpack::font(px, bold) : nullptr; }
// load the chosen pack for a Malayalam book, and when it is not here ask for it (`ask`); true when it is ready
inline bool mlUse(bool ask = true) { if (!bk.ml) return false; const char *id = fontpack::ML[mlId()].id; if (fontpack::load(id)) return true; if (ask) fontpack::get(id); return false; }
// what the layout was made for: the Latin typeface it is set in, or the Malayalam one and whether it was there yet
inline int familyId() { return bk.ml ? 100 + mlId() * 2 + (mlReady() ? 1 : 0) : setIn(); }   // a pack arriving lays the book out again

inline bool isToggle(char c) { return c == 3 || c == 4; }
inline bool isShy(const char *p, const char *e) { return p + 1 < e && (uint8_t)p[0] == 0xC2 && (uint8_t)p[1] == 0xAD; }
inline int adv(const Font &f, uint32_t cp) {
  if (f.shaper) {   // a space or hyphen, every line: kept for each font, until another pack loads
    static struct { const Font *f; uint32_t cp, loads; int w; } memo[16]; static int next = 0;
    for (auto &m : memo) if (m.f == &f && m.cp == cp && m.loads == fontpack::loads) return m.w;
    char u[4]; int n = cp < 0x80 ? (u[0] = (char)cp, 1) : cp < 0x800 ? (u[0] = (char)(0xC0 | cp >> 6), u[1] = (char)(0x80 | (cp & 63)), 2) : (u[0] = (char)(0xE0 | cp >> 12), u[1] = (char)(0x80 | ((cp >> 6) & 63)), u[2] = (char)(0x80 | (cp & 63)), 3); int w = shapeRun(f, u, u + n, nullptr, nullptr);
    memo[next] = {&f, cp, fontpack::loads, w}; next = (next + 1) % 16; return w;
  }
  const Glyph *g = f.find(cp); return g ? g->adv : 0;
}
// A Malayalam chapter shaped once, whole, paragraph by paragraph and in font units (sys/fontpack.h): every text size is
// the same glyphs scaled, so measuring words for the layout, laying the chapter out again at another size and drawing a
// page all read these, and HarfBuzz runs only when a chapter is first laid out. `at` is where in the book the glyph's
// letter starts; each weight's glyphs are in order of it. In PSRAM: some 12 bytes a glyph, a glyph about a letter.
struct UG { uint32_t at; uint16_t g; int16_t adv, dx, dy; };
struct ChapterGlyphs { int ch = -1; uint32_t loads = 0; int upem[2] = {1000, 1000}; std::vector<UG> g[2]; } cg;
inline void shapeChapter() {
  if (cg.ch == bk.ch && cg.loads == fontpack::loads) return;
  uint32_t t0 = hal::ms(); cg = ChapterGlyphs(); cg.ch = bk.ch; cg.loads = fontpack::loads; cg.upem[0] = fontpack::pack.upem[0]; cg.upem[1] = fontpack::pack.upem[1];
  const Chapter &c = bk.chapters[bk.ch]; const char *base = bk.data.data(); cg.g[0].reserve((c.end - c.text) / 2 + 16);
  struct Ctx { std::vector<UG> *v; uint32_t at; } k{nullptr, 0};
  for (const char *p = c.text; p < c.end;) {
    const char *nl = (const char *)memchr(p, '\n', c.end - p), *pe = nl ? nl : c.end; uint8_t style = 0;
    for (const char *s = p; s < pe;) {   // the runs between style marks: italic is set upright, so only bold is apart
      const char *t = s; while (t < pe && !isToggle(*t) && *t != 5 && *t != 6) t++;
      if (t > s) { int b = style & 2 ? 1 : 0; k = {&cg.g[b], (uint32_t)(s - base)};
        fontpack::shapeUnits(b, s, t, [](void *x, uint16_t g, uint32_t cl, int32_t a, int32_t dx, int32_t dy) { Ctx &k = *(Ctx *)x; k.v->push_back({k.at + cl, g, (int16_t)a, (int16_t)dx, (int16_t)dy}); }, &k); }
      if (t < pe && isToggle(*t)) style ^= *t == 3 ? 1 : 2;
      s = t + 1;
    }
    p = pe + 1;
  }
  if (hal::ms() - t0 >= 100) fprintf(stderr, "book: chapter %d shaped in %lu ms (%u glyphs)\n", bk.ch + 1, (unsigned long)(hal::ms() - t0), (unsigned)(cg.g[0].size() + cg.g[1].size()));   // the serial log, on the Sticky
}
// the glyphs of [p, e) in that weight, when the chapter's glyphs hold it
inline bool unitRange(const char *p, const char *e, int bold, size_t &i0, size_t &i1) {
  if (cg.ch != bk.ch || cg.loads != fontpack::loads || p >= e) return false;
  const Chapter &c = bk.chapters[bk.ch]; if (p < c.text || e > c.end) return false;
  const std::vector<UG> &v = cg.g[bold]; uint32_t a = (uint32_t)(p - bk.data.data()), b = (uint32_t)(e - bk.data.data());
  i0 = std::lower_bound(v.begin(), v.end(), a, [](const UG &u, uint32_t x) { return u.at < x; }) - v.begin();
  i1 = std::lower_bound(v.begin() + i0, v.end(), b, [](const UG &u, uint32_t x) { return u.at < x; }) - v.begin();
  return i1 > i0 && v[i0].at == a;   // starts on a letter of its own (a cut inside one is shaped afresh)
}
inline int scaled(int64_t u, int px, int um) { int64_t n = u * px; return (int)(n >= 0 ? (n + um / 2) / um : -((-n + um / 2) / um)); }
inline bool unitsWidth(const char *p, const char *e, int bold, int px, int &w) {
  size_t i0, i1; if (!unitRange(p, e, bold, i0, i1)) return false;
  int64_t sum = 0; for (size_t i = i0; i < i1; i++) sum += cg.g[bold][i].adv; w = scaled(sum, px, cg.upem[bold]); return true;
}
inline bool unitsDraw(Canvas &cv, const Font &f, const char *p, const char *e, int bold, int x, int y, Ink ink) {
  size_t i0, i1; if (!unitRange(p, e, bold, i0, i1)) return false;
  int64_t pen = 0; int um = cg.upem[bold];
  for (size_t i = i0; i < i1; i++) {
    const UG &u = cg.g[bold][i];
    if (u.g) cv.put(f, u.g, x + scaled(pen + u.dx, f.px, um), y - scaled(u.dy, f.px, um), ink);   // glyph 0: a letter the font lacks, left out
    pen += u.adv;
  }
  return true;
}
inline int runWidth(const char *p, const char *e, int size, int style) {
  const Font &f = face(size, style);
  if (f.shaper) { int w; if (unitsWidth(p, e, style & 2 ? 1 : 0, f.px, w)) return w; return shapeRun(f, p, e, nullptr, nullptr); }
  int w = 0;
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
// a heading wrapped greedily into at most three lines (or `maxLines`) of `maxw` px; what is left over after that ends in an ellipsis
inline std::vector<std::string> wrapTitle(const std::string &t, const Font &f, int maxw, const Canvas &cv, size_t maxLines = 3) {
  std::vector<std::string> out; std::string line; size_t i = 0;
  while (i < t.size()) {
    size_t sp = t.find(' ', i); std::string word = t.substr(i, sp == std::string::npos ? std::string::npos : sp - i);
    std::string trial = line.empty() ? word : line + " " + word;
    if (!line.empty() && cv.textWidth(f, trial.c_str()) > maxw && out.size() + 1 < maxLines) { out.push_back(line); line = word; } else line = trial;
    if (sp == std::string::npos) break; i = sp + 1;
  }
  if (!line.empty()) out.push_back(line);
  for (auto &l : out) {   // the last line of a very long heading, or one word wider than the column
    if (cv.textWidth(f, l.c_str()) <= maxw) continue;
    while (!l.empty() && cv.textWidth(f, (l + "\xE2\x80\xA6").c_str()) > maxw) { do l.pop_back(); while (!l.empty() && ((unsigned char)l.back() & 0xC0) == 0x80); }
    while (!l.empty() && l.back() == ' ') l.pop_back();
    l += "\xE2\x80\xA6";
  }
  return out;
}

// ---- line breaking ----
struct Frag { const char *s, *e; int w; bool word, hyph; uint8_t style; };   // word: a space precedes it; hyph: a soft hyphen follows it
// a cut between codepoints a and b would split a Malayalam letter: b is a vowel sign, a sign or a joiner, or a is a
// virama (the consonant after it joins it) or a joiner
inline bool joins(uint32_t a, uint32_t b) {
  auto dep = [](uint32_t c) { return (c >= 0xD00 && c <= 0xD03) || (c >= 0xD3B && c <= 0xD4D && c != 0xD3D) || c == 0xD57 || c == 0xD62 || c == 0xD63 || c == 0x200C || c == 0x200D; };
  return dep(b) || a == 0xD4D || a == 0x200C || a == 0x200D;
}
inline void pushFrag(std::vector<Frag> &fr, const char *s, const char *e, bool word, bool hyph, uint8_t style, int size, int maxw) {
  int w = runWidth(s, e, size, style); const Font &f = face(size, style);
  if (f.shaper) {   // shaped: a word wider than the line is cut only between letters; with no such place that fits, it overflows
    while (w > maxw) {
      const char *q = s, *fit = nullptr; uint32_t prev = 0;
      while (q < e) { const char *n = q; uint32_t cp = utf8Next(n, e); if (q > s && !joins(prev, cp)) { if (runWidth(s, q, size, style) > maxw) break; fit = q; } prev = cp; q = n; }
      if (!fit) break;
      fr.push_back({s, fit, runWidth(s, fit, size, style), word, false, style}); word = false; s = fit; w = runWidth(s, e, size, style);
    }
    fr.push_back({s, e, w, word, hyph, style}); return;
  }
  while (w > maxw && e - s > 1) {   // a word wider than the line: cut it at a codepoint boundary
    const char *q = s, *fit = s; int ww = 0;
    while (q < e) { const char *n = q; uint32_t cp = utf8Next(n, e); int a = cp == 0xAD ? 0 : adv(f, cp); if (ww + a > maxw && q > s) break; ww += a; q = n; fit = q; }
    fr.push_back({s, fit, ww, word, false, style}); word = false; s = fit; w = runWidth(s, e, size, style);
  }
  fr.push_back({s, e, w, word, hyph, style});
}
// Malayalam hyphenation: a word may break before a letter that starts a syllable (a consonant or a vowel), never inside
// a conjunct (after a virama or a joiner) nor before a vowel sign, and with at least two letters on either side. With
// it a Malayalam book is justified as a Latin one is: its words are long, and without breaks its lines were left ragged.
inline bool mlStarts(uint32_t c) { return (c >= 0xD05 && c <= 0xD14) || (c >= 0xD15 && c <= 0xD3A); }
inline bool mlEndsSyllable(uint32_t c) { return (c >= 0xD02 && c <= 0xD03) || (c >= 0xD05 && c <= 0xD3A) || (c >= 0xD3E && c <= 0xD4C) || c == 0xD57 || (c >= 0xD7A && c <= 0xD7F); }
inline void fragments(std::vector<Frag> &fr, const char *p, const char *pe, int size, int maxw) {
  fr.clear(); bool word = true; uint8_t style = 0; const char *s = p; bool hyph = bk.ml;
  auto flush = [&](const char *e, bool hy) { if (e > s) { pushFrag(fr, s, e, word, hy, style, size, maxw); word = false; } };
  const char *ws = p; int letters = 0, total = -1; uint32_t prev = 0;   // the word: where it starts, letters into it, letters in all
  while (p < pe) {
    char c = *p;
    if (c == ' ') { flush(p, false); p++; s = p; word = true; ws = p; total = -1; continue; }
    if (isToggle(c)) { flush(p, false); style ^= (c == 3 ? 1 : 2); p++; s = p; continue; }
    if (isShy(p, pe)) { flush(p, true); p += 2; s = p; continue; }
    if (hyph && (uint8_t)c >= 0x80) {
      if (total < 0) { total = 0; letters = 0; prev = 0; for (const char *q = ws; q < pe && *q != ' ' && !isToggle(*q);) { uint32_t u = utf8Next(q, pe); if (mlStarts(u)) total++; } }
      const char *q = p; uint32_t cp = utf8Next(q, pe);
      if (mlStarts(cp)) { if (letters >= 2 && total - letters >= 2 && mlEndsSyllable(prev) && p > s) flush(p, true), s = p; letters++; }
      prev = cp; p = q; continue;
    }
    if ((uint8_t)c < 0x80) prev = (uint8_t)c;
    p++;
  }
  flush(pe, false);
}
inline void breakParagraph(const std::vector<Frag> &fr, std::vector<Line> &out, int maxw, int indent, int spaceW, int hyphW) {
  int n = (int)fr.size(); if (!n) return;
  int hp = bk.ml ? maxw / 20 : maxw / 7;   // Malayalam's words are long and break between syllables: a break costs less than a loose line
  const long long HYPH_PEN = (long long)hp * hp, INF = 1LL << 62;
  std::vector<long long> cost(n + 1); std::vector<int> nxt(n + 1); std::vector<char> hyEnd(n + 1, 0); cost[n] = 0;   // hyEnd: the best line from there ends in a hyphen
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
      if (hy && j + 1 < n && hyEnd[j + 1]) c += 2 * HYPH_PEN;      // and so does a hyphen on the line after another
      if (c < best) { best = c; bestJ = j; }
    }
    cost[i] = best; nxt[i] = bestJ; hyEnd[i] = nxt[i] + 1 < n && !fr[nxt[i] + 1].word;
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
inline int indentPx() { static const int IND[NSIZES] = {24, 26, 30, 34}; return IND[bk.size]; }
// An article's head, as the design measures it: publication 32, title lines of 40, subtitle lines of 30 after 12, the
// byline (48) after 18, a hairline 19 under it, and 20 to the body. Sideways the column is short: two lines each.
struct ArticleHead { std::vector<std::string> title, sub; bool by; int h; };
inline ArticleHead articleHead(const Canvas &cv, int w) {
  ArticleHead a; bool tall = cv.H > cv.W;
  a.title = wrapTitle(bk.title, F32B, w, cv, tall ? 3 : 2); if (!art.sub.empty()) a.sub = wrapTitle(art.sub, F24, w, cv, tall ? 3 : 2);
  a.by = !art.author.empty() || !art.when.empty();
  a.h = 32 + (int)a.title.size() * 40 + (a.sub.empty() ? 0 : 12 + (int)a.sub.size() * 30) + (a.by ? 18 + 48 : 0) + 19 + 1 + 20;
  return a;
}
// the end card's height in a column of width w: the hairline, then the next post's card and "Read next" when there is
// one, then Keep and Back to list. A portrait column gets the designed sizes, a landscape one a shorter set.
inline int articleEndH(bool tall, bool next) { return tall ? (next ? 380 : 116) : (next ? 288 : 92); }
inline int headingLines(const Canvas &cv, int w) { std::string t; chapterNum(bk.chapters[bk.ch], t); return (int)wrapTitle(t, titleFace(), w, cv).size(); }
// lay the current chapter out for the canvas as it is now; keeps the reading position when `at` is given
inline void paginate(const Canvas &cv, int size, int spacing, const char *at = nullptr) {
  uint32_t t0 = hal::ms(); struct Timed { uint32_t t0; ~Timed() { bk.layMs = hal::ms() - t0; } } timed{t0};
  // [text size][line height]: the first, middle and last are the Tight, Normal and Loose there were before
  static const int LINE[NSIZES][5] = {{34, 36, 38, 40, 42}, {37, 39, 42, 44, 47}, {43, 46, 50, 53, 56}, {50, 53, 56, 59, 62}};
  bk.size = size < 0 ? 0 : size >= NSIZES ? NSIZES - 1 : size; bk.spacing = spacing < 0 ? 0 : spacing > 4 ? 4 : spacing; bk.family = familyId(); bk.laidW = cv.W; bk.laidH = cv.H;
  const Font &f = face(bk.size); bool tall = cv.H > cv.W; int room = tall ? 672 : 360;
  bk.lineH = LINE[bk.size][bk.spacing]; bk.cols = tall ? 1 : 2; bk.textX = 32;
  int boxH = room / bk.lineH * bk.lineH; bk.textY = tall ? 48 + (704 - boxH) / 2 : 56 + (360 - boxH) / 2;
  bk.textW = (cv.W - 2 * bk.textX - (bk.cols - 1) * bk.colGap) / bk.cols;
  const Chapter &c = bk.chapters[bk.ch]; std::string title; int num = chapterNum(c, title);
  bk.headH = (num ? 36 : 0) + headingLines(cv, bk.textW) * 48 + 20;
  bool head = art.on && bk.ch == 0, alone = false;   // an article's head: the body starts on the next whole line under it
  if (head) { bk.headH = (articleHead(cv, bk.textW).h + bk.lineH - 1) / bk.lineH * bk.lineH; alone = !tall && boxH - bk.headH < 3 * bk.lineH; }   // sideways it may fill the first column
  bk.perCol = boxH / bk.lineH; bk.perFirst = alone ? 0 : (boxH - bk.headH) / bk.lineH;
  if (bk.perCol < 1) bk.perCol = 1; if (bk.perFirst < 1 && !alone) bk.perFirst = 1;
  bk.lines.clear(); bk.pages.clear();
  // Placing lines: each goes under the one before in its column, after a gap when it starts a paragraph (cfg.bookGap,
  // a third of a line a step; none at a column's top), and to the next column, or page, when it would not fit.
  bk.gap = cfg.bookGap < 0 ? 0 : cfg.bookGap > 3 ? 3 : cfg.bookGap; int gapPx = bk.gap * bk.lineH / 3;
  struct Cursor { int col = 0, used = 0, cap = 0; size_t placed = 0; } at0; Cursor &cur = at0;
  cur.cap = bk.perFirst * bk.lineH; bk.pages.push_back(0);
  auto nextCol = [&](size_t i) { cur.used = 0; cur.cap = bk.perCol * bk.lineH; if (++cur.col == bk.cols) { cur.col = 0; bk.pages.push_back((int)i); } };
  auto place = [&]() {   // the lines added since the last call
    for (; cur.placed < bk.lines.size(); cur.placed++) {
      Line &L = bk.lines[cur.placed]; int g = L.first && L.pic < 0 && L.kind != 4 && cur.used > 0 ? gapPx : 0;
      if (cur.used + g + bk.lineH > cur.cap) { nextCol(cur.placed); g = 0; if (cur.used + bk.lineH > cur.cap) nextCol(cur.placed); }   // (a first column with no room at all: on to the next)
      L.col = (uint8_t)cur.col; L.y = (int16_t)(cur.used + g); cur.used += g + bk.lineH;
    }
  };
  auto roomLines = [&]() { place(); return (cur.cap - cur.used) / bk.lineH; };   // whole lines left in the column
  if (bk.ml && mlReady()) shapeChapter();
  int spaceW = adv(f, ' '), hyphW = adv(f, '-'); std::vector<Frag> fr;
  // pictures due at or before p: each scaled down to the column if it must be, on whole lines, centred when drawn
  size_t pic = 0; const char *base = bk.data.data(); while (pic < bk.pics.size() && base + bk.pics[pic].at < c.text) pic++;
  auto pictures = [&](const char *p) {
    for (; pic < bk.pics.size() && base + bk.pics[pic].at <= p; pic++) {
      const Pic &pc = bk.pics[pic]; int room = roomLines();
      int maxH = bk.perCol * bk.lineH - 16, w = pc.w, h = pc.h;
      if (w > bk.textW) { h = std::max(1, h * bk.textW / w); w = bk.textW; }
      if (h > maxH) { w = std::max(1, w * maxH / h); h = maxH; }
      int span = std::min(bk.perCol, (h + 16 + bk.lineH - 1) / bk.lineH);
      if (span > room) for (int i = 0; i < room; i++) bk.lines.push_back({p, p, false, true, false, 0});   // the rest of this column stays empty
      for (int i = 0; i < span; i++) { Line L{p, p, false, true, false, 0}; L.pic = (int16_t)pic; if (!i) { L.span = span; L.pw = w; L.ph = h; } bk.lines.push_back(L); }
      place();
    }
  };
  for (const char *p = head && art.skip && art.skip > c.text && art.skip <= c.end ? art.skip : c.text; p < c.end;) {
    const char *nl = (const char *)memchr(p, '\n', c.end - p), *pe = nl ? nl : c.end;
    pictures(p);
    if (pe > p) {   // an article's quotes and list items are set in from the body, with no first-line indent
      uint8_t kind = *p == 5 ? 1 : *p == 6 ? 2 : (pe - p == 5 && !memcmp(p, "* * *", 5)) ? 3 : 0; const char *ps = kind == 1 || kind == 2 ? p + 1 : p;
      int w = bk.textW - (kind == 1 ? 2 * indentPx() : kind == 2 ? indentPx() : 0); size_t n0 = bk.lines.size();
      if (pe > ps) { fragments(fr, ps, pe, bk.size, w); breakParagraph(fr, bk.lines, w, kind ? 0 : indentPx(), spaceW, hyphW); }
      for (size_t i = n0; i < bk.lines.size(); i++) bk.lines[i].kind = kind;
    }
    p = pe + 1;
  }
  pictures(c.end);
  if (art.on && bk.ch + 1 == (int)bk.chapters.size()) {   // room for the end card after the last words, kept whole as a picture is
    int room = roomLines(), span = std::min(bk.perCol, (articleEndH(tall, !art.nextPath.empty()) + bk.lineH - 1) / bk.lineH);
    if (span > room) for (int i = 0; i < room; i++) bk.lines.push_back({c.end, c.end, false, true, false, 0});
    for (int i = 0; i < span; i++) { Line L{c.end, c.end, false, true, false, 0}; L.kind = 4; if (!i) L.span = span; bk.lines.push_back(L); }
  }
  place();
  if (bk.pages.size() > 1 && bk.pages.back() >= (int)bk.lines.size()) bk.pages.pop_back();   // a page begun by nothing
  bk.page = 0;
  if (at) while (bk.page + 1 < bk.npages() && (bk.pageStart(bk.page + 1) < at || (bk.pageStart(bk.page + 1) == at && bk.pageStart(bk.page) < at))) bk.page++;   // the first page that starts there: a picture's page and the text after it start at the same place
}

// ---- open, save ----
inline void savePlace() {
  if (!bk.isOpen()) return;
  const Chapter &c = bk.chapters[bk.ch]; char v[80];
  snprintf(v, sizeof v, "%d %d %d %d %d %lu", bk.ch, (int)(bk.pageStart(bk.page) - c.text), (int)(c.end - c.text), bk.stamp, bk.percent(), (unsigned long)bk.posT);
  store::set(keyFor(bk.path), v); store::set("lastbook", bk.path); store::set("lasttitle", bk.title);
  std::string t; int num = chapterNum(c, t); last = {true, bk.title, bk.path, num ? num : bk.ch + 1, bk.percent(), art.on ? 2 : 0, art.on ? art.pub : std::string()};
  if (art.on) store::set("lastdetail", art.pub);   // Home's card names the publication
  store::setInt("lastch", last.chapter); store::save();
}
// the book Home offers to continue, as the store remembers it
inline void loadLast() {
  last = LastBook(); last.path = store::get("lastbook"); if (last.path.empty()) return;
  if (!last.path.compare(0, 6, "manga:")) { last.valid = true; last.kind = 1; last.title = store::get("lasttitle"); last.detail = store::get("lastdetail"); last.pct = store::getInt("lastpct", 0); return; }
  Place p; if (!loadPlace(last.path, p)) return;
  if (isArticle(last.path)) { last.kind = 2; last.detail = store::get("lastdetail"); }
  last.valid = true; last.title = store::get("lasttitle"); last.chapter = store::getInt("lastch", p.ch + 1); last.pct = p.pct;
}
inline void openChapter(const Canvas &cv, int ch, const char *at = nullptr) {
  bk.ch = ch < 0 ? 0 : ch >= (int)bk.chapters.size() ? (int)bk.chapters.size() - 1 : ch;
  paginate(cv, cfg.bookFont, cfg.bookSpacing, at);
}
// the table of the book's pictures, from name.img; none when the file is missing or not as expected
inline std::string picsPath() { return bk.path.size() > 4 ? bk.path.substr(0, bk.path.size() - 4) + ".img" : std::string(); }
inline void loadPics() {
  bk.pics.clear(); FILE *f = fopen(picsPath().c_str(), "rb"); if (!f) return;
  uint8_t h[8]; if (fread(h, 1, 8, f) == 8 && h[0] == 'P' && h[1] == 'I' && h[2] == 1 && h[3] == 2) {
    int n = h[4] | h[5] << 8; auto u32 = [](const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; };
    for (int i = 0; i < n; i++) {
      uint8_t e[16]; if (fread(e, 1, 16, f) != 16) break;
      Pic pc{u32(e), e[4] | e[5] << 8, e[6] | e[7] << 8, u32(e + 8), u32(e + 12)};
      if (pc.w < 1 || pc.h < 1 || pc.w > 2048 || pc.h > 4096 || pc.at > bk.data.size() || (!bk.pics.empty() && pc.at < bk.pics.back().at)) break;
      bk.pics.push_back(pc);
    }
  }
  fclose(f);
}
inline void loadMarks(); inline void loadNotes(); inline void loadTombs(); inline void notesSync(); inline bool oneMarkAPlace(); inline void saveMarks(); inline void saveTombs();
bool marksGivenIds = false;   // loadMarks() had to give a mark its id
// the words of a paragraph or a subtitle as said: no italic or bold marks, no soft hyphens, spaces trimmed
inline std::string plainWords(const char *p, const char *e) {
  std::string o; for (; p < e; p++) { if (*p == 3 || *p == 4) continue; if ((uint8_t)*p == 0xC2 && p + 1 < e && (uint8_t)p[1] == 0xAD) { p++; continue; } o += *p; }
  size_t a = o.find_first_not_of(' '), b = o.find_last_not_of(' '); return a == std::string::npos ? std::string() : o.substr(a, b - a + 1);
}
// a post's text opens with its subtitle in italics, which the head already shows under the title: where the text
// starts without it. The service's subtitle may be cut short ("\xE2\x80\xA6" or not), the text's line never is.
inline const char *pastSubtitle() {
  if (!art.on || art.sub.empty() || bk.chapters.empty()) return nullptr;
  const Chapter &c = bk.chapters[0]; const char *p = c.text; if (p >= c.end || *p != 3) return nullptr;
  const char *nl = (const char *)memchr(p, '\n', c.end - p), *pe = nl ? nl : c.end;
  std::string para = plainWords(p, pe), sub = plainWords(art.sub.data(), art.sub.data() + art.sub.size());
  bool cut = false;
  if (sub.size() >= 3 && !sub.compare(sub.size() - 3, 3, "\xE2\x80\xA6")) { sub.resize(sub.size() - 3); cut = true; }
  else if (sub.size() >= 3 && !sub.compare(sub.size() - 3, 3, "...")) { sub.resize(sub.size() - 3); cut = true; }
  while (!sub.empty() && sub.back() == ' ') sub.pop_back();
  if (sub.empty()) return nullptr;
  bool same = para == sub || ((cut || sub.size() >= 150) && sub.size() >= 24 && para.size() > sub.size() && !para.compare(0, sub.size(), sub));
  return same ? (nl ? nl + 1 : c.end) : nullptr;
}
inline bool open(const Canvas &cv, const std::string &path) {
  uint32_t t0 = hal::ms(); FILE *f = fopen(path.c_str(), "rb"); if (!f) return false;
  setvbuf(f, nullptr, _IOFBF, 32768);   // a card answers small reads slowly (the buffer is PSRAM: it is over the 4 KB that stays internal)
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  bk = Book(); art = Article(); bk.path = path; bk.data.resize(n > 0 ? n : 0);
  bool ok = n > 0 && fread(bk.data.data(), 1, n, f) == (size_t)n; fclose(f); if (!ok) { bk = Book(); return false; }
  uint32_t tRead = hal::ms() - t0;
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
  cg = ChapterGlyphs(); bk.ml = isMalayalam(bk.data.data(), bk.data.data() + n); mlUse();
  loadPics();
  if (isArticle(path)) {   // its second line is "Author \xC2\xB7 Publication"
    art.on = true; size_t d = bk.author.rfind(" \xC2\xB7 ");
    if (d == std::string::npos) art.author = bk.author; else { art.author = bk.author.substr(0, d); art.pub = bk.author.substr(d + 4); }
    if (articleInfo) articleInfo(path, art);
    art.skip = pastSubtitle();
  }
  Place pl; bool had = loadPlace(path, pl); bk.posT = had ? pl.t : 0;
  bk.stamp = store::getInt("bookseq", 0) + 1; store::setInt("bookseq", bk.stamp);
  if (had && pl.ch < (int)bk.chapters.size()) {
    const Chapter &c = bk.chapters[pl.ch]; long long len = c.end - c.text;
    openChapter(cv, pl.ch, c.text + (pl.len > 0 ? std::min(len, pl.rel * len / pl.len) : 0));
  } else openChapter(cv, 0);
  loadMarks(); loadNotes(); loadTombs();
  if (oneMarkAPlace() || marksGivenIds) { saveMarks(); saveTombs(); store::save(); }   // an id, once given, is kept: a mark must never go out under two
  savePlace(); notesSync();
  if (hal::ms() - t0 >= 100) fprintf(stderr, "book: opened in %lu ms (%ld bytes read in %lu ms, layout %lu ms)\n", (unsigned long)(hal::ms() - t0), n, (unsigned long)tRead, (unsigned long)bk.layMs);   // the serial log, on the Sticky
  return true;
}
// ---- cloud sync (sys/sync.h) ----
inline uint32_t epoch() { uint32_t e = 0; hal::Clock *c = hal::board().clock; return c && c->now(e) ? e : 0; }
inline void touched() { if (uint32_t e = epoch()) { bk.posT = e; bk.moved = true; } }   // the reader moved: this place is now the newest
inline void syncPush() {
  // opening is not reading: a place nobody turned from is never pushed, or it could walk a synced place backwards
  if (!bk.isOpen() || !bk.moved || !epoch()) return; const Chapter &c = bk.chapters[bk.ch]; bk.moved = false;
  cloud::push(bk.path, {bk.ch, (int)(bk.pageStart(bk.page) - c.text), (int)(c.end - c.text), bk.percent(), bk.posT, store::get("name", "Perch Ink")});
}
inline void syncPull() { if (bk.isOpen()) cloud::pull(bk.path); }
// the cloud shelf: which book must not be replaced under the reader, and what this device tells the portal about itself
inline void shelfSetup() {
  shelf::openBook = [] { return bk.isOpen() ? cloud::nameOf(bk.path) : std::string(); };
  shelf::report = [] {
    scan(); hal::Board &b = hal::board(); uint64_t used = 0, total = 0; hal::Storage *v = b.card && b.card->usage(used, total) && total ? b.card : b.storage;
    if (v != b.card) v->usage(used, total);
    char n[96]; std::string o = "{\"name\":" + cloud::jsonStr(store::get("name", "Perch Ink")) + ",\"kind\":" + cloud::jsonStr(b.name) + ",\"type\":\"epaper\",\"fw\":\"" PERCH_VERSION "\"";
    snprintf(n, sizeof n, ",\"free\":%llu,\"books\":[", (unsigned long long)(total > used ? total - used : 0)); o += n;
    for (size_t i = 0; i < lib.size(); i++) { snprintf(n, sizeof n, "%s{\"f\":%s,\"pct\":%d}", i ? "," : "", cloud::jsonStr(cloud::nameOf(lib[i].path)).c_str(), lib[i].stamp ? lib[i].pct : -1); o += n; }
    snprintf(n, sizeof n, "],\"charging\":%d,\"bat\":%d}", st.charging ? 1 : 0, st.batPct); return o + n;
  };
}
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
// "ch rel len pct id t,..." under "m<hash>", in reading order. id and t are for syncing (sys/sync.h): a random
// non-zero number given when it is made, and when it was made ----
struct Mark { int ch = 0, rel = 0, len = 0, pct = 0; uint32_t id = 0, t = 0; };
inline uint32_t newId();   // a fresh id, not one the book already has, below
inline void notesChanged();   // save and sync, below
inline void forget(uint32_t id, uint32_t made);   // a tombstone for a removed note, below
std::vector<Mark> marks;   // the open book's
constexpr int MAX_MARKS = 32;
inline std::string marksKey() { return "m" + keyFor(bk.path).substr(1); }
inline void loadMarks() {
  marks.clear(); marksGivenIds = false; std::string v = store::get(marksKey()); const char *q = v.c_str();
  while (*q && (int)marks.size() < MAX_MARKS) {
    Mark m; unsigned long id = 0, t = 0;
    if (sscanf(q, "%d %d %d %d %lu %lu", &m.ch, &m.rel, &m.len, &m.pct, &id, &t) >= 4 && m.ch >= 0 && m.ch < (int)bk.chapters.size()) {
      if (!id) { id = newId(); marksGivenIds = true; }   // older saves have no id: give one, and open() saves it
      m.id = id; m.t = t; marks.push_back(m);
    }
    const char *c = strchr(q, ','); if (!c) break; q = c + 1;
  }
}
inline void saveMarks() {
  std::string v; char b[80];
  for (auto &m : marks) { snprintf(b, sizeof b, "%s%d %d %d %d %lu %lu", v.empty() ? "" : ",", m.ch, m.rel, m.len, m.pct, (unsigned long)m.id, (unsigned long)m.t); v += b; }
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
inline void removeMark(int i) { if (i >= 0 && i < (int)marks.size()) { forget(marks[i].id, marks[i].t); marks.erase(marks.begin() + i); notesChanged(); } }
// add a mark for this page, or take it away; false when the list is full
inline bool toggleMark() {
  int i = markHere(); if (i >= 0) { removeMark(i); return true; }
  if ((int)marks.size() >= MAX_MARKS) return false;
  const Chapter &c = bk.chapters[bk.ch]; Mark m{bk.ch, (int)(bk.pageStart(bk.page) - c.text), (int)(c.end - c.text), bk.percent(), newId(), epoch()};
  auto at = std::find_if(marks.begin(), marks.end(), [&](const Mark &o) { return o.ch > m.ch || (o.ch == m.ch && markAt(o) > c.text + m.rel); });
  marks.insert(at, m); notesChanged(); return true;
}
// the first words at a mark, for the list: markers and soft hyphens dropped
inline std::string markText(const Mark &m, size_t max = 80) {
  std::string o; const char *p = markAt(m), *e = bk.chapters[m.ch].end;
  while (p > bk.chapters[m.ch].text && p[-1] != ' ' && p[-1] != '\n') p--;   // a page may start mid-word: show it whole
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
// A line is laid out as pieces: the runs of text between spaces and style markers, each with its x and width, and the
// drawn hyphen at the end as an empty piece at L.e. Drawing, the selection and finding the word under a finger all
// use the same layout.
struct Piece { const char *p, *q; int x, w; uint8_t st; };
struct Range { const char *a = nullptr, *b = nullptr; bool empty() const { return a >= b; } };
inline int layLine(const Line &L, int x0, int y, std::vector<Piece> &out) {   // returns the baseline
  const Font &base = face(bk.size); int spaceW = adv(base, ' '), hyphW = adv(base, '-');
  // measure: the pieces between spaces, and the gaps to spread the spare space over
  int gaps = 0, width = L.hyph ? hyphW : 0; uint8_t st = L.style;
  for (const char *p = L.s; p < L.e;) {
    if (*p == ' ') { gaps++; p++; continue; } if (isToggle(*p)) { st ^= *p == 3 ? 1 : 2; p++; continue; }
    const char *q = p; while (q < L.e && *q != ' ' && !isToggle(*q)) q++;
    width += runWidth(p, q, bk.size, st); p = q;
  }
  int inset = L.kind == 1 || L.kind == 2 ? indentPx() : 0, tw = bk.textW - (L.kind == 1 ? 2 : 1) * inset;
  int indent = L.kind ? inset : L.first ? indentPx() : 0, slack = tw + (L.kind ? inset : 0) - indent - width - gaps * spaceW;
  bool just = L.kind != 3 && !L.last && gaps > 0 && slack > 0 && slack <= (L.kind ? tw / 4 : bk.textW / 3)   // a very loose line reads better ragged
              && (!bk.ml || slack <= gaps * spaceW * 3 / 2);   // Malayalam: a space stretched to at most two and a half
  int extra = just ? slack / gaps : 0, rem = just ? slack % gaps : 0, x = x0 + indent + (L.kind == 3 && slack > 0 ? slack / 2 : 0);
  out.clear(); st = L.style;
  for (const char *p = L.s; p < L.e;) {
    if (*p == ' ') { x += spaceW + extra + (rem > 0 ? 1 : 0); rem--; p++; continue; }
    if (isToggle(*p)) { st ^= *p == 3 ? 1 : 2; p++; continue; }
    const char *q = p; while (q < L.e && *q != ' ' && !isToggle(*q)) q++;
    int w = runWidth(p, q, bk.size, st); out.push_back({p, q, x, w, st}); x += w; p = q;
  }
  if (L.hyph) out.push_back({L.e, L.e, x, hyphW, st});
  return y + (bk.lineH + base.ascent - base.descent + 1) / 2;
}
inline bool covers(const Range &r, const Piece &pc) { return pc.p == pc.q ? pc.p > r.a && pc.p <= r.b : pc.p < r.b && pc.q > r.a; }
std::vector<Range> shown;   // highlights to shade, as ranges of the open chapter's text
// A range's block on one line, behind the words and the spaces between: 4 px inside the line top and bottom, round
// caps 6 px out from the first and last words, square where the range carries on to the next or previous line.
inline void rangeBlock(Canvas &cv, const std::vector<Piece> &ps, const Range &r, int y, Ink ink) {
  int n = (int)ps.size(), h = bk.lineH - 8, rad = h / 2;
  for (int i = 0; i < n; i++) {
    if (!covers(r, ps[i])) continue;
    int j = i; while (j + 1 < n && covers(r, ps[j + 1])) j++;
    bool start = r.a >= ps[i].p, end = r.b <= std::max(ps[j].p, ps[j].q);
    int x0 = ps[i].x - (start ? 6 : 0), x1 = ps[j].x + ps[j].w + (end ? 6 : 0);
    cv.fillRoundRect(x0, y + 4, x1 - x0, h, rad, ink);
    if (!start) cv.fillRect(x0, y + 4, rad, h, ink);
    if (!end) cv.fillRect(x1 - rad, y + 4, rad, h, ink);
    i = j;
  }
}
inline void drawLine(Canvas &cv, const Line &L, int x0, int y, const Range &sel) {
  static std::vector<Piece> ps; int by = layLine(L, x0, y, ps);
  if (L.kind == 1) cv.fillRect(art.on ? x0 : x0 + 4, y, art.on ? 4 : 3, bk.lineH, BLACK);   // a quote: a bar down its side (an article's as its design draws it)
  for (auto &h : shown) rangeBlock(cv, ps, h, y, LIGHT);   // highlights: light grey under black words
  if (!sel.empty()) rangeBlock(cv, ps, sel, y, BLACK);     // the selection: ink, the words in paper
  for (auto &pc : ps) {
    Ink ink = !sel.empty() && covers(sel, pc) ? WHITE : BLACK; const Font &f = face(bk.size, pc.st); int x = pc.x;
    if (f.shaper && pc.p != pc.q && unitsDraw(cv, f, pc.p, pc.q, pc.st & 2 ? 1 : 0, x, by, ink)) continue;   // Malayalam: the chapter's glyphs
    if (f.shaper && pc.p == pc.q) {   // the hyphen at a line's end: its glyph kept for each font, until another pack loads
      static struct { const Font *f; uint32_t loads; int g; } hy[4]; static int next = 0; int g = -1;
      for (auto &h : hy) if (h.f == &f && h.loads == fontpack::loads) g = h.g;
      if (g < 0) { static const char HY[] = "-"; shapeRun(f, HY, HY + 1, [](void *c, uint16_t id, int, int) { *(int *)c = id; }, &g); hy[next] = {&f, fontpack::loads, g < 0 ? 0 : g}; next = (next + 1) % 4; }
      if (g > 0) cv.put(f, (uint32_t)g, x, by, ink);
      continue;
    }
    if (f.shaper) { cv.run(f, pc.p, pc.q, x, by, ink); continue; }   // Malayalam outside the chapter's glyphs: shaped, a run at a time
    if (pc.p == pc.q) { cv.put(f, '-', x, by, ink); continue; }
    uint32_t prev = 0;   // kerned within the run, as runWidth measured it
    for (const char *p = pc.p; p < pc.q;) { uint32_t cp = utf8Next(p, pc.q); if (cp == 0xAD) continue; if (prev) x += f.kern(prev, cp); x += cv.put(f, cp, x, by, ink); prev = cp; }
  }
}
// A picture, w x h as laid out, with its top left at (x, y). Its rows are read from the pack one at a time and never
// held whole. At its own size the greys are drawn as stored; smaller (a landscape column, a short page) the rows and
// pixels under each drawn pixel are averaged and dithered back to four greys with an ordered pattern.
inline void drawPic(Canvas &cv, const Pic &pc, int x, int y, int w, int h) {
  FILE *f = fopen(picsPath().c_str(), "rb"); if (!f) return;
  if (fseek(f, pc.off, SEEK_SET) != 0) { fclose(f); return; }
  int stride = (pc.w + 3) / 4; std::vector<uint8_t> row(stride); std::vector<int> sum(w), cnt(w); long left = pc.len;
  auto readRow = [&]() {   // one PackBits row
    int n = 0;
    while (n < stride && left > 0) {
      int c = fgetc(f); left--; if (c < 0) return false;
      if (c < 128) { int k = c + 1; if (n + k > stride || fread(row.data() + n, 1, k, f) != (size_t)k) return false; left -= k; n += k; }
      else if (c > 128) { int k = 257 - c, v = fgetc(f); left--; if (v < 0 || n + k > stride) return false; memset(row.data() + n, v, k); n += k; }
    }
    return n == stride;
  };
  static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  bool same = w == pc.w && h == pc.h; int dy = 0, flip = cfg.dark ? 3 : 0;   // dark mode turns the frame over on its way out: the picture is turned first
  for (int sy = 0; sy < pc.h; sy++) {
    if (!readRow()) break;
    if (same) { for (int i = 0; i < w; i++) cv.set(x + i, y + sy, (Ink)(((row[i >> 2] >> ((3 - (i & 3)) * 2)) & 3) ^ flip)); continue; }
    for (int i = 0; i < pc.w; i++) { int d = i * w / pc.w; sum[d] += (row[i >> 2] >> ((3 - (i & 3)) * 2)) & 3; cnt[d]++; }
    if ((sy + 1) * h / pc.h > dy || sy == pc.h - 1) {   // the last source row of this drawn row
      for (int i = 0; i < w; i++) {
        int v = cnt[i] ? sum[i] * 255 / (cnt[i] * 3) : 255, k = (v + (BAYER[dy & 3][i & 3] - 8) * 5 + 42) / 85;
        cv.set(x + i, y + dy, (Ink)((k < 0 ? 0 : k > 3 ? 3 : k) ^ flip)); sum[i] = cnt[i] = 0;
      }
      dy++;
    }
  }
  fclose(f);
}
// every line of the page with where it goes
template <class F> inline void eachLine(F fn) {
  int first = bk.pages[bk.page], end = bk.page + 1 < bk.npages() ? bk.pages[bk.page + 1] : (int)bk.lines.size();
  for (int i = first; i < end; i++) {
    const Line &L = bk.lines[i];
    fn(L, bk.textX + L.col * (bk.textW + bk.colGap), bk.textY + L.y + (bk.page == 0 && L.col == 0 ? bk.headH : 0));   // the chapter's first column starts under its heading
  }
}
inline void drawPage(Canvas &cv, const Range &sel = Range()) {
  const Chapter &c = bk.chapters[bk.ch]; int y = bk.textY;
  if (bk.page == 0 && !(art.on && bk.ch == 0)) {   // chapter heading at the top of the first column (an article's head is the reader's to draw)
    std::string title; int num = chapterNum(c, title);
    if (num) { char b[24]; snprintf(b, sizeof b, "CHAPTER %d", num); cv.textMid(F20S, bk.textX, y + 14, b, BLACK, LEFT, 1); y += 36; }
    for (auto &l : wrapTitle(title, titleFace(), bk.textW, cv)) { cv.textMid(titleFace(), bk.textX, y + 24, l.c_str()); y += 48; }
  }
  struct Weight { Canvas &cv; ~Weight() { cv.weight = 0; } } restore{cv}; cv.weight = (uint8_t)cfg.bookWeight;   // the book's text only
  eachLine([&](const Line &L, int x, int ly) {
    if (L.pic < 0) { drawLine(cv, L, x, ly, sel); return; }
    if (L.span) drawPic(cv, bk.pics[L.pic], x + (bk.textW - L.pw) / 2, ly + (L.span * bk.lineH - L.ph) / 2, L.pw, L.ph);
  });
}
// the word under a point of the page (from space to space, markers and all), or an empty range
inline Range wordAt(int x, int y) {
  Range r; const Chapter &c = bk.chapters[bk.ch]; std::vector<Piece> ps; int spaceW = adv(face(bk.size), ' ');   // spaceW: how far off a word a finger may be
  eachLine([&](const Line &L, int lx, int ly) {
    if (!r.empty() || y < ly || y >= ly + bk.lineH || x < lx - 8 || x > lx + bk.textW + 8) return;
    layLine(L, lx, ly, ps);
    const Piece *best = nullptr; int bd = spaceW * 3;   // the nearest word, so a tap in a wide justified gap still lands
    for (auto &pc : ps) if (pc.p < pc.q) { int d = x < pc.x ? pc.x - x : x >= pc.x + pc.w ? x - (pc.x + pc.w) + 1 : 0; if (d < bd) { bd = d; best = &pc; } }
    if (best) {
      const char *a = best->p, *b = best->q;
      while (a > c.text && a[-1] != ' ' && a[-1] != '\n') a--;
      while (b < c.end && *b != ' ' && *b != '\n') b++;
      r = {a, b}; return;
    }
  });
  return r;
}
// the line a range starts on is in the lower half of the screen: where to put the selection's buttons
inline int rangeY(const Range &r) { int y = -1; eachLine([&](const Line &L, int, int ly) { if (y < 0 && r.a < L.e && r.a >= L.s) y = ly; }); return y; }

// ---- highlights: ranges of text, kept per book as "ch rel end len pct,..." under "h<hash>", in reading order. Each
// new highlight is also appended to clippings.txt on the internal volume, in the Kindle's "My Clippings" layout ----
struct Note { int ch = 0, rel = 0, end = 0, len = 0, pct = 0; uint32_t id = 0, t = 0; };   // stored "ch rel end len pct id t"
std::vector<Note> notes;
constexpr int MAX_NOTES = 200;
inline std::string notesKey() { return "h" + keyFor(bk.path).substr(1); }
inline void loadNotes() {
  notes.clear(); std::string v = store::get(notesKey()); const char *q = v.c_str();
  while (*q && (int)notes.size() < MAX_NOTES) {
    Note n; unsigned long id = 0, t = 0;
    if (sscanf(q, "%d %d %d %d %d %lu %lu", &n.ch, &n.rel, &n.end, &n.len, &n.pct, &id, &t) >= 5 && n.ch >= 0 && n.ch < (int)bk.chapters.size() && n.end > n.rel) {
      n.id = id ? id : newId(); n.t = t; notes.push_back(n);
    }
    const char *c = strchr(q, ','); if (!c) break; q = c + 1;
  }
}
inline void saveNotes() {
  std::string v; char b[96];
  for (auto &n : notes) { snprintf(b, sizeof b, "%s%d %d %d %d %d %lu %lu", v.empty() ? "" : ",", n.ch, n.rel, n.end, n.len, n.pct, (unsigned long)n.id, (unsigned long)n.t); v += b; }
  store::set(notesKey(), v); store::save();
}
inline Range rangeOf(const Note &n) {   // scaled to this copy of the chapter
  const Chapter &c = bk.chapters[n.ch]; long long now = c.end - c.text, len = n.len > 0 ? n.len : now;
  return {c.text + std::min(now, n.rel * now / len), c.text + std::min(now, n.end * now / len)};
}
// the open chapter's highlights, for drawLine
inline void showNotes() { shown.clear(); for (auto &n : notes) if (n.ch == bk.ch) shown.push_back(rangeOf(n)); }
// the highlight a range lies inside, or -1
inline int noteAt(const Range &r) {
  for (int i = 0; i < (int)notes.size(); i++) if (notes[i].ch == bk.ch) { Range h = rangeOf(notes[i]); if (r.a >= h.a && r.b <= h.b) return i; }
  return -1;
}
// plain text of a range: markers and soft hyphens dropped, paragraph ends as spaces
inline std::string plain(const char *p, const char *e, size_t max = 100000) {
  std::string o;
  while (p < e && o.size() < max) {
    unsigned char c = *p++;
    if (c == '\n') { if (!o.empty() && o.back() != ' ') o += ' '; continue; }
    if (c < 0x20) continue;
    if (c == 0xC2 && p < e && (unsigned char)*p == 0xAD) { p++; continue; }
    o += (char)c;
  }
  while (!o.empty() && o.back() == ' ') o.pop_back();
  return o;
}
inline std::string clippingsPath() { return std::string(hal::board().storage->root()) + "/clippings.txt"; }
inline void addClipping(const std::string &text, int ch, int pct) {
  FILE *f = fopen(clippingsPath().c_str(), "a"); if (!f) return;
  std::string t; int num = chapterNum(bk.chapters[ch], t); char when[40] = "";
  uint32_t e = epoch(); if (e) { time_t tt = e; struct tm tmv; gmtime_r(&tt, &tmv); strftime(when, sizeof when, " | Added on %Y-%m-%d %H:%M UTC", &tmv); }
  fprintf(f, "%s (%s)\n- Highlight in %s%s | %d%%%s\n\n%s\n==========\n", bk.title.c_str(), bk.author.c_str(), num ? "Chapter " : "", num ? std::to_string(num).c_str() : t.c_str(), pct, when, text.c_str());
  fclose(f);
}
// highlight a range of the open chapter; false when the list is full
inline bool addNote(const Range &r) {
  if (r.empty() || (int)notes.size() >= MAX_NOTES) return false;
  const Chapter &c = bk.chapters[bk.ch];
  Note n{bk.ch, (int)(r.a - c.text), (int)(r.b - c.text), (int)(c.end - c.text), (int)((r.a - bk.data.data()) * 100LL / (long long)bk.data.size()), newId(), epoch()};
  for (int i = (int)notes.size() - 1; i >= 0; i--) if (notes[i].ch == bk.ch) {   // overlapping highlights merge into one
    Range h = rangeOf(notes[i]); if (h.a < r.b && h.b > r.a) { n.rel = std::min(n.rel, (int)(h.a - c.text)); n.end = std::max(n.end, (int)(h.b - c.text)); forget(notes[i].id, notes[i].t); notes.erase(notes.begin() + i); }   // the merged one is new; the ones it replaces are removed
  }
  auto at = std::find_if(notes.begin(), notes.end(), [&](const Note &o) { return o.ch > n.ch || (o.ch == n.ch && rangeOf(o).a > c.text + n.rel); });
  notes.insert(at, n); notesChanged(); addClipping(plain(r.a, r.b), bk.ch, n.pct); return true;
}
inline void removeNote(int i) { if (i >= 0 && i < (int)notes.size()) { forget(notes[i].id, notes[i].t); notes.erase(notes.begin() + i); notesChanged(); } }
inline void goNote(const Canvas &cv, int i) { if (i >= 0 && i < (int)notes.size()) goTo(cv, notes[i].ch, rangeOf(notes[i]).a); }

// ---- syncing notes (the Perch Cloud contract): every bookmark, highlight and tombstone of the book goes up, and the
// merged set that comes back replaces them. A removal leaves a tombstone {id, t}, up to 64 a book, under "x<hash>" ----
struct Tomb { uint32_t id, t; };
std::vector<Tomb> tombs;
constexpr int MAX_TOMBS = 64;
inline std::string tombsKey() { return "x" + keyFor(bk.path).substr(1); }
inline void loadTombs() {
  tombs.clear(); std::string v = store::get(tombsKey()); const char *q = v.c_str(); unsigned long id, t;
  while (*q) { if (sscanf(q, "%lu %lu", &id, &t) == 2 && id) tombs.push_back({(uint32_t)id, (uint32_t)t}); const char *c = strchr(q, ','); if (!c) break; q = c + 1; }
}
inline void saveTombs() {
  std::string v; char b[32];
  for (auto &x : tombs) { snprintf(b, sizeof b, "%s%lu %lu", v.empty() ? "" : ",", (unsigned long)x.id, (unsigned long)x.t); v += b; }
  store::set(tombsKey(), v);
}
inline uint32_t newId() {
  for (;;) {
    uint32_t v = hal::entropy(); bool used = !v;
    for (auto &m : marks) used |= m.id == v; for (auto &n : notes) used |= n.id == v; for (auto &x : tombs) used |= x.id == v;
    if (!used) return v;
  }
}
// The service keeps whichever of two entries for an id is newer, so a removal is stamped later than the thing removed:
// a note made while the clock ran fast would otherwise outlive its own removal and come back.
inline void forget(uint32_t id, uint32_t made) { tombs.push_back({id, std::max(epoch(), made + 1)}); if ((int)tombs.size() > MAX_TOMBS) tombs.erase(tombs.begin()); }
// One bookmark a place. Two at the same spot (one page that went out under two ids) become one: the lower id stays,
// so every device keeps the same one, and the other is removed as any mark is, with a tombstone that takes the
// service's copy too. True if any went.
inline bool oneMarkAPlace() {
  bool any = false;
  for (size_t i = 0; i < marks.size(); i++) for (size_t j = i + 1; j < marks.size();) {
    if (marks[i].ch != marks[j].ch || markAt(marks[i]) != markAt(marks[j])) { j++; continue; }
    if (marks[j].id < marks[i].id) std::swap(marks[i], marks[j]);
    forget(marks[j].id, marks[j].t); marks.erase(marks.begin() + j); any = true;
  }
  return any;
}
// at most max bytes of s, cut before a character, not inside one
inline std::string cutUtf8(std::string s, size_t max) {
  if (s.size() <= max) return s;
  size_t k = max; while (k > 0 && ((unsigned char)s[k] & 0xC0) == 0x80) k--;
  s.resize(k); while (!s.empty() && s.back() == ' ') s.pop_back(); return s;
}
// Each item carries "q", the words it is about, for the portal's Notes: up to 500 bytes of a highlight, 200 of a
// bookmarked page's first words, as the LCD Perch sends them. The reader's own note ("n") is the portal's: the device
// leaves it out, which keeps what the service has.
inline std::string notesBody() {
  std::string o = "{\"items\":["; char b[160]; bool first = true;
  auto add = [&](const char *s) { if (!first) o += ','; o += s; first = false; };
  auto withQ = [&](std::string q) { b[strlen(b) - 1] = 0; return std::string(b) + ",\"q\":" + cloud::jsonStr(q) + "}"; };
  for (auto &m : marks) { snprintf(b, sizeof b, "{\"id\":%lu,\"k\":\"m\",\"ch\":%d,\"rel\":%d,\"len\":%d,\"pct\":%d,\"t\":%lu}", (unsigned long)m.id, m.ch, m.rel, m.len, m.pct, (unsigned long)m.t); add(withQ(cutUtf8(markText(m, 240), 200)).c_str()); }
  for (auto &n : notes) { snprintf(b, sizeof b, "{\"id\":%lu,\"k\":\"h\",\"ch\":%d,\"rel\":%d,\"end\":%d,\"len\":%d,\"pct\":%d,\"t\":%lu}", (unsigned long)n.id, n.ch, n.rel, n.end, n.len, n.pct, (unsigned long)n.t); Range r = rangeOf(n); add(withQ(cutUtf8(plain(r.a, r.b, 540), 500)).c_str()); }
  for (auto &x : tombs) { snprintf(b, sizeof b, "{\"id\":%lu,\"del\":1,\"t\":%lu}", (unsigned long)x.id, (unsigned long)x.t); add(b); }
  return o + "],\"dev\":" + cloud::jsonStr(store::get("name", "Perch Ink")) + "}";
}
// send the book's notes (when it opens, and after every change)
inline void notesSync() { if (bk.isOpen() && epoch()) cloud::notes(bk.path, notesBody(), cloud::notesGen); }
inline void notesChanged() { saveMarks(); saveNotes(); saveTombs(); store::save(); showNotes(); cloud::notesGen++; notesSync(); }
// take the merged set the service sent back; true when it was applied (redraw)
inline bool notesSynced() {
  if (!cloud::notesDone || !bk.isOpen() || cloud::notesFile != cloud::nameOf(bk.path)) return false;
  cloud::notesDone = false;
  if (cloud::notesSentGen != cloud::notesGen) { notesSync(); return false; }   // changed while it was out: send again
  std::vector<Mark> m2; std::vector<Note> n2; std::vector<Tomb> t2; const std::string &j = cloud::notesGot;
  size_t i = j.find("\"items\""); if (i == std::string::npos) return false;
  std::string it;
  while (cloud::nextItem(j, i, it)) {   // each item is a flat object
    long del = 0, ch = 0, rel = 0, end = 0, len = 0, pct = 0; uint32_t id = 0, t = 0;
    if (!cloud::unum(it, "id", id) || !id) continue; cloud::unum(it, "t", t);
    if (cloud::num(it, "del", del) && del) { t2.push_back({id, t}); continue; }
    cloud::num(it, "ch", ch); cloud::num(it, "rel", rel); cloud::num(it, "len", len); cloud::num(it, "pct", pct);
    if (ch < 0 || ch >= (long)bk.chapters.size()) continue;
    std::string k = cloud::str(it, "k");
    if (k == "m") m2.push_back({(int)ch, (int)rel, (int)len, (int)pct, (uint32_t)id, (uint32_t)t});
    else if (k == "h" && cloud::num(it, "end", end) && end > rel) n2.push_back({(int)ch, (int)rel, (int)end, (int)len, (int)pct, (uint32_t)id, (uint32_t)t});
  }
  // reading order
  std::sort(m2.begin(), m2.end(), [](const Mark &a, const Mark &b) { return a.ch != b.ch ? a.ch < b.ch : markAt(a) < markAt(b); });
  std::sort(n2.begin(), n2.end(), [](const Note &a, const Note &b) { return a.ch != b.ch ? a.ch < b.ch : rangeOf(a).a < rangeOf(b).a; });
  if ((int)m2.size() > MAX_MARKS) m2.resize(MAX_MARKS); if ((int)n2.size() > MAX_NOTES) n2.resize(MAX_NOTES);
  if ((int)t2.size() > MAX_TOMBS) t2.erase(t2.begin(), t2.end() - MAX_TOMBS);
  marks = m2; notes = n2; tombs = t2; bool twice = oneMarkAPlace();
  saveMarks(); saveNotes(); saveTombs(); store::save(); showNotes();
  if (twice) { cloud::notesGen++; notesSync(); }   // the removal goes back to the service
  return true;
}

}  // namespace book
