#pragma once
// Manga: series followed in the portal, their new chapters fetched by themselves onto the card, each page prepared
// ahead of time so turning to it is one file read and one grey refresh.
//   GET <url>/v1/manga                 the series followed: {"items":[{"id":..,"title":..,"t":..} | {"id":..,"del":1,"t":..}]}
//   GET <url>/v1/manga/<id>/chapters   the newest English chapters: {"items":[{"c":..,"n":"112","title":..,"pages":19,"t":..}]}
//   GET <url>/v1/manga/cover/<id>      the cover, as grey pixels 256 px wide ("PG", below)
//   GET <url>/v1/manga/page/<c>/<i>    page i (from 1) of chapter c, as grey pixels at most 800 px wide
//   POST <url>/v1/manga/<id>/session   a stretch of reading: {"c":..,"n":"112","from":4,"to":11,"pages":19,"done":0,"start":..,"end":..,"dev":..}
// The Worker reads MangaDex for these (its pages are progressive JPEGs, which the board cannot decode) and sends the
// pixels instead: "PG", bits a pixel (4 asked for: sixteen greys), flags (bit 0: the rows are deflated, raw RFC 1951,
// asked for when the board can inflate), width and height (two bytes each, little-endian), then rows top to bottom,
// each a whole number of bytes, the left pixel in the high bits, 0 black. Deflated, a page is about half the bytes,
// and the bytes are what take the time: the board's network stack takes a page in at some 20 KB a second.
// The board never talks to MangaDex itself.
// On the card: manga/<series>/series (what is known of it), cover.pg then cover.pl, and <chapter>/ with NN.pg as
// downloaded, then NN.pp (the page upright, fitted to the screen) and NN.pl (the page at the full width of the screen
// turned sideways, taller than it, shown a screen at a time: three stops for a usual page). A prepared file is "MP", width and height
// (two bytes each, little-endian), then rows of four greys at two bits a pixel, 0 ink to 3 paper, each row PackBits.
// A followed series gets its newest chapter at once and, after that, every chapter that comes out; any other chapter
// in its list is fetched when asked for. Once a chapter is read to its end it counts as finished, and only the three
// finished most recently keep their pages.
// Nothing here holds a file open between calls: the card may be switched off after any of them.
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include <map>
#include <math.h>
#include <algorithm>
#include "../hal/hal.h"
#include "../gfx/dither.h"
#include "store.h"
#include "sync.h"
#include "shelf.h"
#include "photos.h"

namespace manga {

static constexpr int KEEP_READ = 3, MAX_PAGES = 200, FAILS = 3;
static constexpr uint32_t LIST_EVERY_MS = 15 * 60000, LIST_RETRY_MS = 60000, CHAPTERS_EVERY_S = 6 * 3600, OPENED_EVERY_S = 10 * 60;
static constexpr int LOOK = 2;   // the way pages are prepared: 2, darker greys (gamma 1.8)
static constexpr int PW = 480, PH = 800, LW = 800, LH = 480;   // the page upright; the screen sideways
static constexpr int MAX_TALL = 4000, OVERLAP = 40;   // a page sideways, at the full width: as tall as it comes, read a screen at a time

enum : uint8_t { WANT = 1, ASKED = 2, FAILED = 4 };
struct Chapter {
  std::string id, num, title; uint32_t t = 0; int pages = 0; uint8_t flags = 0;
  int got = 0, ready = 0;   // pages downloaded (or already prepared), pages prepared; counted from the card
};
struct Series { std::string id, title; uint32_t since = 0, checked = 0, cv = 0; std::vector<Chapter> chapters; bool hasCover = false, hasBig = false, coverWaiting = false, retried = false; };   // chapters newest first; hasBig: the screen-sized cover too; coverWaiting: downloaded, not prepared
std::vector<Series> all;
bool want = false, changed = false, loaded = false, fresh = false;   // changed: the screens should look again; fresh: chapter lists are wanted now
uint32_t lastList = 0; bool listed = false; int listFails = 0; std::string err;   // listed: the list of series was read, at lastList
std::map<std::string, int> fails;   // downloads that went wrong, by chapter, since start

inline uint32_t epoch() { uint32_t e = 0; hal::Clock *c = hal::board().clock; return c && c->now(e) ? e : 0; }
inline hal::Storage *card() { hal::Storage *c = hal::board().card; return c && c->mount() ? c : nullptr; }
inline std::string root() { hal::Storage *c = hal::board().card; return c ? std::string(c->root()) + "/manga" : ""; }
inline std::string seriesDir(const Series &s) { return root() + "/" + s.id; }
inline std::string chapterDir(const Series &s, const Chapter &c) { return seriesDir(s) + "/" + c.id; }
inline std::string pagePath(const Series &s, const Chapter &c, int i, const char *ext) { char b[16]; snprintf(b, sizeof b, "/%02d.%s", i, ext); return chapterDir(s, c) + b; }
inline long sizeOf(const std::string &p) { struct stat st; return stat(p.c_str(), &st) ? -1 : (long)st.st_size; }
// a MangaDex id: hex and dashes
inline bool safeId(const std::string &s) {
  if (s.size() < 8 || s.size() > 40) return false;
  for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '-')) return false;
  return true;
}
inline std::string clean(std::string s, size_t max) {   // a line of the series file: no line breaks in it
  for (auto &c : s) if ((unsigned char)c < 32) c = ' ';
  if (s.size() > max) { s.resize(max); while (!s.empty() && ((uint8_t)s.back() & 0xC0) == 0x80) s.pop_back(); if (!s.empty() && (uint8_t)s.back() >= 0xC0) s.pop_back(); }
  return s;
}
inline void rmTree(const std::string &p) {
  if (DIR *d = opendir(p.c_str())) {
    std::vector<std::string> names; while (dirent *e = readdir(d)) { std::string n = e->d_name; if (n != "." && n != "..") names.push_back(n); }
    closedir(d);
    for (auto &n : names) { std::string q = p + "/" + n; struct stat st; if (!stat(q.c_str(), &st) && S_ISDIR(st.st_mode)) rmTree(q); else remove(q.c_str()); }
  }
  rmdir(p.c_str());
}

// ---- reading places: page (from 0), whether the chapter was read to its end and when, by chapter id ----
struct Place { int page = 0; bool done = false; uint32_t doneT = 0, t = 0; };
inline std::string placeKey(const std::string &cid) { uint32_t h = 2166136261u; for (char c : cid) { h ^= (uint8_t)c; h *= 16777619u; } char k[16]; snprintf(k, sizeof k, "m%08lx", (unsigned long)h); return k; }
inline Place place(const std::string &cid) {
  Place p; std::string v = store::get(placeKey(cid)); unsigned long a = 0, b = 0; int d = 0;
  if (!v.empty()) { sscanf(v.c_str(), "%d %d %lu %lu", &p.page, &d, &a, &b); p.done = d; p.doneT = a; p.t = b; }
  return p;
}
inline void setPlace(const std::string &cid, const Place &p) {
  char b[64]; snprintf(b, sizeof b, "%d %d %lu %lu", p.page, (int)p.done, (unsigned long)p.doneT, (unsigned long)p.t); store::set(placeKey(cid), b); store::save();
}

// ---- the series files ----
inline void count(const Series &s, Chapter &c) {   // what of the chapter is on the card
  c.got = c.ready = 0; std::vector<bool> got(c.pages + 1), ready(c.pages + 1);
  if (DIR *d = opendir(chapterDir(s, c).c_str())) {
    while (dirent *e = readdir(d)) {
      int i = 0; char ext[8] = ""; if (sscanf(e->d_name, "%d.%7s", &i, ext) != 2 || i < 1 || i > c.pages) continue;
      if (!strcmp(ext, "pp")) ready[i] = got[i] = true; else if (!strcmp(ext, "pg")) got[i] = true;
    }
    closedir(d);
  }
  for (int i = 1; i <= c.pages; i++) { c.got += got[i]; c.ready += ready[i]; }
}
inline void save(const Series &s) {
  mkdir(root().c_str(), 0755); mkdir(seriesDir(s).c_str(), 0755);
  std::string p = seriesDir(s) + "/series", tmp = p + ".tmp"; FILE *f = fopen(tmp.c_str(), "w"); if (!f) return;
  fprintf(f, "title %s\nsince %lu\nchecked %lu\ncover %lu\n", s.title.c_str(), (unsigned long)s.since, (unsigned long)s.checked, (unsigned long)s.cv);
  for (auto &c : s.chapters) fprintf(f, "ch %s %lu %d %d %s %s\n", c.id.c_str(), (unsigned long)c.t, c.pages, c.flags, c.num.empty() ? "-" : c.num.c_str(), c.title.c_str());
  bool ok = !fclose(f); if (ok) { remove(p.c_str()); rename(tmp.c_str(), p.c_str()); } else remove(tmp.c_str());
}
inline bool readSeries(const std::string &id, Series &s) {
  s = Series(); s.id = id; FILE *f = fopen((root() + "/" + id + "/series").c_str(), "r"); if (!f) return false;
  char line[512];
  while (fgets(line, sizeof line, f)) {
    line[strcspn(line, "\r\n")] = 0; unsigned long a = 0;
    if (!strncmp(line, "title ", 6)) s.title = line + 6;
    else if (sscanf(line, "since %lu", &a) == 1) s.since = a;
    else if (sscanf(line, "checked %lu", &a) == 1) s.checked = a;
    else if (sscanf(line, "cover %lu", &a) == 1) s.cv = a;
    else if (!strncmp(line, "ch ", 3)) {
      Chapter c; char cid[48], num[16]; int pages = 0, flags = 0, used = 0;
      if (sscanf(line + 3, "%47s %lu %d %d %15s %n", cid, &a, &pages, &flags, num, &used) < 5) continue;
      c.id = cid; c.t = a; c.pages = std::min(std::max(pages, 0), MAX_PAGES); c.flags = flags; c.num = strcmp(num, "-") ? num : ""; c.title = used ? line + 3 + used : "";
      if (safeId(c.id)) s.chapters.push_back(c);
    }
  }
  fclose(f);
  for (auto &c : s.chapters) count(s, c);
  s.hasCover = sizeOf(seriesDir(s) + "/cover.pl") > 0; s.hasBig = sizeOf(seriesDir(s) + "/cover.pv") > 0; s.coverWaiting = (!s.hasCover || !s.hasBig) && sizeOf(seriesDir(s) + "/cover.pg") > 0;   // a download left by a restart is prepared, not fetched again
  return true;
}
// every series on the card, by title
inline void load() {
  all.clear(); loaded = true; if (!card()) return;
  if (DIR *d = opendir(root().c_str())) {
    std::vector<std::string> ids; while (dirent *e = readdir(d)) if (safeId(e->d_name)) ids.push_back(e->d_name);
    closedir(d);
    for (auto &id : ids) { Series s; if (readSeries(id, s)) all.push_back(s); }
  }
  std::sort(all.begin(), all.end(), [](const Series &a, const Series &b) { return a.title < b.title; });
  // once, when the way pages are prepared changes (LOOK): chapters not read yet are fetched again, so they get the new
  // look; their places are kept. Finished chapters stay as they are.
  if (store::getInt("mangalook", 1) < LOOK) {
    for (auto &s : all) {
      bool any = false;
      for (auto &c : s.chapters) if (c.got > 0 && !place(c.id).done) { rmTree(chapterDir(s, c)); c.flags = (c.flags | WANT) & ~FAILED; count(s, c); any = true; }
      if (any) { save(s); want = true; changed = true; }
    }
    store::setInt("mangalook", LOOK); store::save();
  }
}
inline Series *find(const std::string &id) { for (auto &s : all) if (s.id == id) return &s; return nullptr; }
// chapters not read yet that are on the card whole
inline int unread(const Series &s) { int n = 0; for (auto &c : s.chapters) if (c.pages && c.ready == c.pages && !place(c.id).done) n++; return n; }
inline bool downloading(const Series &s) { for (auto &c : s.chapters) if ((c.flags & WANT) && !(c.flags & FAILED) && c.ready < c.pages) return true; return false; }

// ---- asking for work ----
// a pass soon: the list of series when it is due (or now, `opened`: the app was opened), chapter lists likewise
inline void check(bool opened = false) {
  if (!cloud::on() || !hal::board().card) return;
  if (opened) { fresh = true; listed = false; }   // the list now, then any chapter list ten minutes old
  if (!listed || hal::ms() - lastList >= LIST_EVERY_MS) want = true;
}
// "check now", from the button: the list of series again and every chapter list, whatever their age; or one series'
// chapter list alone. listsDone() says when those answers are in (or will not come), listsFailed() how it went.
inline void refresh(Series *only = nullptr) {
  if (!cloud::on() || !hal::board().card) return;
  err.clear(); fresh = true; want = true;
  if (only) only->checked = 0; else { listed = false; for (auto &s : all) s.checked = 0; }
}
inline bool listsDone() { return !want || !fresh; }
inline bool listsFailed() { return fresh || !err.compare(0, 10, "manga list") || !err.compare(0, 8, "chapters"); }
// a chapter the reader asked for: fetched first, and tried again if it had failed
inline void ask(Series &s, Chapter &c) { c.flags = (c.flags | WANT | ASKED) & ~FAILED; fails.erase(c.id); save(s); want = true; }

// ---- applying what the service says ----
inline void applyList(const std::string &out) {
  size_t at = out.find("\"items\""); if (at == std::string::npos) return;
  std::map<std::string, bool> keep; std::string it; uint32_t now = epoch();
  while (cloud::nextItem(out, at, it)) {
    std::string id = cloud::str(it, "id"); long del = 0; uint32_t t = 0; cloud::num(it, "del", del); cloud::unum(it, "t", t);
    if (!safeId(id)) continue;
    if (del) continue;
    keep[id] = true;
    Series *s = find(id);
    if (!s) { Series n; n.id = id; n.since = t ? t : now; all.push_back(n); s = &all.back(); changed = true; }
    std::string title = clean(cloud::str(it, "title"), 120); if (title.empty()) title = "Untitled";
    if (s->title != title) { s->title = title; changed = true; }
    uint32_t cv = 0; cloud::unum(it, "cv", cv);   // when an imported series' cover was last set: a new time, a new cover
    if (s->cv != cv) {
      for (const char *f : {"/cover.pl", "/cover.pv", "/cover.pg"}) remove((seriesDir(*s) + f).c_str());
      s->cv = cv; s->hasCover = s->hasBig = s->coverWaiting = false; fails.erase(id); changed = true;
    }
    save(*s);
  }
  for (size_t i = 0; i < all.size();) {   // unfollowed: gone from the card with everything in it
    if (keep.count(all[i].id)) { i++; continue; }
    rmTree(seriesDir(all[i])); all.erase(all.begin() + i); changed = true;
  }
  std::sort(all.begin(), all.end(), [](const Series &a, const Series &b) { return a.title < b.title; });
}
inline void applyChapters(Series &s, const std::string &out) {
  size_t at = out.find("\"items\""); if (at == std::string::npos) return;
  bool first = !s.checked && s.chapters.empty(); std::vector<Chapter> in; std::string it;
  while (cloud::nextItem(out, at, it)) {
    Chapter c; c.id = cloud::str(it, "c"); if (!safeId(c.id)) continue;
    long pages = 0; cloud::num(it, "pages", pages); cloud::unum(it, "t", c.t); if (pages < 1 || pages > MAX_PAGES) continue;
    c.pages = (int)pages; c.num = clean(cloud::str(it, "n"), 12); c.title = clean(cloud::str(it, "title"), 120);
    for (auto &ch : c.num) if (ch == ' ') ch = '_';
    in.push_back(c);
  }
  std::vector<Chapter> next;
  for (auto &c : in) {
    auto was = std::find_if(s.chapters.begin(), s.chapters.end(), [&](const Chapter &o) { return o.id == c.id; });
    if (was != s.chapters.end()) { was->t = c.t; was->num = c.num; was->title = c.title; if (was->pages != c.pages) { was->pages = c.pages; count(s, *was); } next.push_back(*was); continue; }
    if (!first && c.t > s.since) c.flags = WANT;   // out since the series was followed
    count(s, c); next.push_back(c); changed = true;
  }
  for (auto &c : s.chapters)   // no longer listed (older than the newest twenty): kept while its pages are here
    if (c.got && std::none_of(next.begin(), next.end(), [&](const Chapter &o) { return o.id == c.id; })) next.push_back(c);
  // in the order the service lists them, the last to be read first (an imported series is in the order its owner
  // gave it, which may differ from when each was sent); chapters it no longer lists follow, newest first
  std::map<std::string, size_t> rank; for (size_t i = 0; i < in.size(); i++) rank.emplace(in[i].id, i);
  std::stable_sort(next.begin(), next.end(), [&](const Chapter &a, const Chapter &b) {
    auto ra = rank.find(a.id), rb = rank.find(b.id); bool la = ra != rank.end(), lb = rb != rank.end();
    if (la != lb) return la; if (la) return ra->second < rb->second;
    return a.t != b.t ? a.t > b.t : atof(a.num.c_str()) > atof(b.num.c_str());
  });
  if (first && !next.empty()) next[0].flags |= WANT;   // just followed: the newest chapter at once
  s.chapters = next; s.checked = epoch() ? epoch() : 1; save(s);   // 1: listed, with no clock to say when
}

// ---- reading sessions: what was read, from which page to which, when, on this device. The portal and the phone app
// show them. Kept in manga.sess on the internal volume until the service has them, oldest first, at most fifty ----
static constexpr int MAX_SESSIONS = 50;
inline std::string sessPath() { hal::Storage *v = hal::board().storage; return v ? std::string(v->root()) + "/manga.sess" : ""; }
inline std::vector<std::string> sessions() {
  std::vector<std::string> out; FILE *f = fopen(sessPath().c_str(), "r"); if (!f) return out;
  char line[512]; while (fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; if (*line) out.push_back(line); }
  fclose(f); return out;
}
inline void keepSessions(const std::vector<std::string> &v) {
  std::string p = sessPath(), tmp = p + ".tmp"; if (v.empty()) { remove(p.c_str()); return; }
  FILE *f = fopen(tmp.c_str(), "w"); if (!f) return; for (auto &l : v) fprintf(f, "%s\n", l.c_str());
  if (!fclose(f)) { remove(p.c_str()); rename(tmp.c_str(), p.c_str()); } else remove(tmp.c_str());
}
// pages from 1; done: read to the end
inline void addSession(const Series &s, const Chapter &c, int from, int to, bool done, uint32_t start, uint32_t end) {
  if (!start || !end || sessPath().empty()) return;
  std::string dev = store::get("devid"); char b[400];
  snprintf(b, sizeof b, "%s {\"c\":\"%s\",\"n\":\"%s\",\"from\":%d,\"to\":%d,\"pages\":%d,\"done\":%d,\"start\":%lu,\"end\":%lu,\"dev\":\"%s\"}",
           s.id.c_str(), c.id.c_str(), c.num.c_str(), from, to, c.pages, (int)done, (unsigned long)start, (unsigned long)end, dev.c_str());
  std::vector<std::string> v = sessions(); v.push_back(b); if ((int)v.size() > MAX_SESSIONS) v.erase(v.begin(), v.end() - MAX_SESSIONS);
  keepSessions(v); want = true;
}
inline bool sendSession() {   // the oldest one; true when one was tried
  std::vector<std::string> v = sessions(); if (v.empty()) return false;
  size_t sp = v[0].find(' '); std::string id = v[0].substr(0, sp), out;
  if (sp == std::string::npos || !safeId(id)) { v.erase(v.begin()); keepSessions(v); return true; }
  int code = cloud::http("POST", cloud::url + "/v1/manga/" + id + "/session", cloud::key, v[0].substr(sp + 1), out);
  if (code == 200 || (code >= 400 && code < 500)) { v.erase(v.begin()); keepSessions(v); return true; }   // taken, or never will be
  err = "session " + std::to_string(code); return false;   // later
}

// ---- the network, one request a call ----
inline bool chaptersDue(const Series &s) {
  uint32_t now = epoch(); if (!s.checked) return true; if (!now) return false;
  return now - s.checked >= (fresh ? OPENED_EVERY_S : CHAPTERS_EVERY_S);
}
// the next page to fetch: asked-for chapters first, then the oldest wanted; {series, chapter, page} or page 0
struct Next { Series *s = nullptr; Chapter *c = nullptr; int page = 0; };
inline Next nextPage() {
  Next best; uint32_t bestT = 0; bool bestAsked = false;
  for (auto &s : all) for (auto &c : s.chapters) {
    if (!(c.flags & WANT) || (c.flags & FAILED) || c.got >= c.pages) continue;
    bool asked = c.flags & ASKED;
    if (best.c && ((bestAsked && !asked) || (bestAsked == asked && c.t >= bestT))) continue;
    for (int i = 1; i <= c.pages; i++) if (sizeOf(pagePath(s, c, i, "pp")) < 0 && sizeOf(pagePath(s, c, i, "pg")) < 0) { best = {&s, &c, i}; bestT = c.t; bestAsked = asked; break; }
  }
  return best;
}
// set by the board: raw deflate into exactly outLen bytes; null where there is none (then pages come uncompressed)
bool (*inflate)(const uint8_t *in, size_t inLen, uint8_t *out, size_t outLen) = nullptr;
// grey pixels as the Worker sends them: its header, and as many bytes as it promises
inline bool pgHeader(FILE *f, int &bits, int &w, int &h, bool *packed = nullptr) {
  uint8_t hd[8]; if (fread(hd, 1, 8, f) != 8 || hd[0] != 'P' || hd[1] != 'G') return false;
  bits = hd[2]; w = hd[4] | hd[5] << 8; h = hd[6] | hd[7] << 8; if (packed) *packed = hd[3] & 1;
  return (bits == 1 || bits == 2 || bits == 4 || bits == 8) && (hd[3] == 0 || (hd[3] == 1 && inflate)) && w > 0 && h > 0 && w <= 2048 && h <= 8192;
}
// an imported chapter's pages (and its cover) come as the Portal made them: grey baseline JPEGs, kept as they are
inline bool isJpeg(const std::string &p) { FILE *f = fopen(p.c_str(), "rb"); if (!f) return false; int a = fgetc(f), b = fgetc(f); fclose(f); return a == 0xFF && b == 0xD8; }
inline bool isPicture(const std::string &p) {
  if (isJpeg(p)) return sizeOf(p) > 100;
  FILE *f = fopen(p.c_str(), "rb"); if (!f) return false; int bits, w, h; bool packed = false, ok = pgHeader(f, bits, w, h, &packed); fclose(f);
  return ok && (packed ? sizeOf(p) > 8 : sizeOf(p) == 8 + (long)((w * bits + 7) / 8) * h);   // deflated: its length is known once inflated
}
// a "PG" file, or a JPEG, as 8-bit grey; false when it is neither
inline bool loadPicture(const std::string &p, std::vector<uint8_t> &lum, int &w, int &h, int need = 800) {
  if (isJpeg(p)) return photos::decode && photos::decode(p, need, lum, w, h) && w > 0 && h > 0 && lum.size() >= (size_t)w * h;   // the board's decoder; a progressive one is refused
  FILE *f = fopen(p.c_str(), "rb"); if (!f) return false; int bits; bool packed = false; if (!pgHeader(f, bits, w, h, &packed)) { fclose(f); return false; }
  int stride = (w * bits + 7) / 8, per = 8 / bits, mask = (1 << bits) - 1, scale = 255 / mask; std::vector<uint8_t> rows; bool ok = true;
  if (packed) {   // all of it inflated at once: a page is a few hundred KB, in PSRAM
    long n = sizeOf(p) - 8; std::vector<uint8_t> in(n > 0 ? n : 0); ok = n > 0 && fread(in.data(), 1, n, f) == (size_t)n;
    rows.resize((size_t)stride * h); ok = ok && inflate(in.data(), in.size(), rows.data(), rows.size());
  } else { rows.resize((size_t)stride * h); ok = fread(rows.data(), 1, rows.size(), f) == rows.size(); }
  fclose(f); if (!ok) return false;
  lum.resize((size_t)w * h);
  for (int y = 0; y < h; y++) { const uint8_t *row = rows.data() + (size_t)y * stride; for (int x = 0; x < w; x++) lum[(size_t)y * w + x] = ((row[x / per] >> ((per - 1 - x % per) * bits)) & mask) * scale; }
  return true;
}
inline bool pass() {
  if (!card()) return false;
  if (!loaded) load();
  std::string out;
  if (!listed || hal::ms() - lastList >= LIST_EVERY_MS) {
    lastList = hal::ms(); listed = true; int code = cloud::http("GET", cloud::url + "/v1/manga", cloud::key, "", out);
    if (code != 200) {   // asked again in a minute, a few times, and meanwhile the pages already wanted keep coming
      err = "manga list " + std::to_string(code);
      if (++listFails < 3) lastList = hal::ms() - (LIST_EVERY_MS - LIST_RETRY_MS); else listFails = 0;
      return true;
    }
    listFails = 0; if (!card()) return false; applyList(out); err.clear(); return true;
  }
  if (sendSession()) return true;
  for (auto &s : all) if (chaptersDue(s)) {
    int code = cloud::http("GET", cloud::url + "/v1/manga/" + s.id + "/chapters", cloud::key, "", out);
    if (!card()) return false;
    if (code <= 0 && !s.retried) { s.retried = true; return true; }   // no answer at all: asked again once, at once
    s.retried = false;
    if (code != 200) { err = "chapters " + std::to_string(code); s.checked = epoch() ? epoch() : 1; return true; }   // tried: not again until it is due
    applyChapters(s, out); return true;
  }
  fresh = false;
  if (!shelf::fetch) return false;
  for (auto &s : all) if ((!s.hasCover || !s.hasBig) && !s.coverWaiting && fails[s.id] < 2) {   // a card from before the screen-sized cover fetches it once
    std::string dst = seriesDir(s) + "/cover.pg", part = dst + ".part"; mkdir(seriesDir(s).c_str(), 0755);
    int code = shelf::fetch(cloud::url + "/v1/manga/cover/" + s.id + (inflate ? "?bits=4&z=1" : "?bits=4"), cloud::key, part); card();
    if (code == 200 && isPicture(part)) { remove(dst.c_str()); if (!rename(part.c_str(), dst.c_str())) { s.coverWaiting = true; return true; } }   // the card will not rename onto a file that is there
    remove(part.c_str()); if (code > 0 || ++fails[s.id] >= 2) fails[s.id] = FAILS; return true;   // no cover: the title's letters stand in for it; no answer: asked once more
  }
  Next n = nextPage(); if (!n.c) return false;
  mkdir(chapterDir(*n.s, *n.c).c_str(), 0755);
  std::string dst = pagePath(*n.s, *n.c, n.page, "pg"), part = dst + ".part";
  int code = shelf::fetch(cloud::url + "/v1/manga/page/" + n.c->id + "/" + std::to_string(n.page) + (inflate ? "?bits=4&z=1" : "?bits=4"), cloud::key, part); card();
  if (code == 200 && isPicture(part)) { remove(dst.c_str()); if (!rename(part.c_str(), dst.c_str())) { n.c->got++; changed = true; return true; } }
  remove(part.c_str()); err = "page " + std::to_string(code);
  if (++fails[n.c->id] >= FAILS) { n.c->flags |= FAILED; save(*n.s); changed = true; }
  return true;
}
inline void service() {
  if (!want || !cloud::http || !cloud::on()) return;
  if (!pass()) want = false;
}

// ---- preparing pages, between touches ----
inline void packRow(std::vector<uint8_t> &o, const uint8_t *row, int n) {   // PackBits, as tools/picpack.py writes it
  int i = 0;
  while (i < n) {
    int j = i + 1; while (j < n && row[j] == row[i] && j - i < 128) j++;
    if (j - i >= 3) { o.push_back(257 - (j - i)); o.push_back(row[i]); i = j; continue; }
    int k = i; while (k < n && k - i < 128 && !(k + 2 < n && row[k] == row[k + 1] && row[k] == row[k + 2])) k++;
    o.push_back(k - i - 1); o.insert(o.end(), row + i, row + k); i = k;
  }
}
// the size a w x h picture takes fitted into bw x bh: the full width, or the full height when that is less
inline void fitSize(int w, int h, int bw, int bh, int &ow, int &oh) {
  ow = bw; oh = (int)((long long)h * bw / w); if (oh > bh) { oh = bh; ow = std::max(1, (int)((long long)w * bh / h)); }
}
// scans: near-white to paper, near-black to ink, and the greys between pressed darker (gamma 1.8), so small lettering
// dithers to solid ink rather than a broken grey
inline const uint8_t *pageLut() {
  static uint8_t lut[256]; static bool made = false;
  if (!made) { for (int v = 0; v < 256; v++) { float t = std::max(0.f, std::min(1.f, (v - 16) / 216.f)); lut[v] = (uint8_t)(255.f * powf(t, 1.8f) + 0.5f); } made = true; }
  return lut;
}
// One page or cover being made ready, a little at a time, so a touch never waits long. The download is read a piece a
// turn; a "PG" page is then inflated in one turn and unpacked to 8-bit grey a few rows a turn, while an imported JPEG
// is handed to the board, which decodes it aside (the chip's decoder cannot stop part way) and each turn only asks
// whether it is done. Then the page sideways (.pl) and upright (.pp), each dithered a few rows per turn into memory, or
// a cover shrunk for the shelf (cover.pl) and the sleep screen (cover.pv). Each is written a piece a turn (no file stays
// open between turns, as the card is let go around every screen refresh). A page's .pp is written last: its presence
// says the page is ready. Then the download is removed.
static constexpr uint32_t SLICE_MS = 40;
static constexpr size_t CHUNK = 32768;   // the card read or written in pieces this size, one a turn
// set by the board: a JPEG held in memory decoded where it holds up no turn. start takes the bytes, and is false while
// the last one is still running; poll gives 0 while running, 1 when done (the pixels handed over), -1 when it failed;
// cancel asks a running one to stop. Null: the file is decoded in one turn.
bool (*jpegStart)(std::vector<uint8_t> &bytes, int need) = nullptr;
int (*jpegPoll)(std::vector<uint8_t> &lum, int &w, int &h) = nullptr;
void (*jpegCancel)() = nullptr;
struct Prep {   // stage: -4 decoding aside, -3 reading, -2 inflating, -1 unpacking rows, 0 decoded, 1 sideways, 2 upright, 3 the shelf's cover, 4 the sleep screen's
  bool on = false, packed = false, jpeg = false, cover = false, started = false; std::string sid, cid;
  int page = 0, stage = 0, ow = 0, oh = 0, w = 0, h = 0, bits = 0, ey = 0, k = 1, turns = 0;
  size_t rpos = 0; long wpos = -1; uint32_t decodeAt = 0;   // wpos: how much of out is written; -1 not yet begun
  std::vector<uint8_t> raw, lum, out, row; FitDitherer d; uint32_t ms[7] = {0, 0, 0, 0, 0, 0, 0};   // read, inflate, unpack, sideways (or the small cover), upright (or the big), writing, decoding aside
} prep;
std::string prepStat;   // how the last page went, for the serial log
inline void prepReset() { if (prep.stage == -4 && prep.started && jpegCancel) jpegCancel(); prep = Prep(); }
inline std::string prepSrc(Series &s, Chapter *c) { return prep.cover ? seriesDir(s) + "/cover.pg" : pagePath(s, *c, prep.page, "pg"); }
inline void prepStage(int stage) {   // 1 sideways, 2 upright
  prep.stage = stage; int bw = stage == 1 ? LW : PW, bh = stage == 1 ? MAX_TALL : PH; fitSize(prep.w, prep.h, bw, bh, prep.ow, prep.oh);
  uint8_t hd[6] = {'M', 'P', (uint8_t)prep.ow, (uint8_t)(prep.ow >> 8), (uint8_t)prep.oh, (uint8_t)(prep.oh >> 8)};
  prep.out.assign(hd, hd + 6); prep.row.assign((prep.ow + 3) / 4, 0xFF);
  prep.d.begin(prep.lum.data(), prep.w, prep.w, prep.h, prep.ow, prep.oh, 4, pageLut());
}
inline void prepShrink(int stage) {   // 3: about 300 px, for the shelf's cards; 4: as large as covers the whole glass, for the sleep screen
  prep.stage = stage; int w = prep.w, h = prep.h;
  prep.k = stage == 3 ? std::max(1, std::max(w, h) / 300) : std::max({1, std::min(w, h) / PH, (w + 2047) / 2048, (h + 2047) / 2048});
  prep.ow = w / prep.k; prep.oh = h / prep.k; prep.ey = 0;
  uint8_t hd[6] = {'P', 'L', (uint8_t)prep.ow, (uint8_t)(prep.ow >> 8), (uint8_t)prep.oh, (uint8_t)(prep.oh >> 8)};   // as photos::save writes it
  prep.out.assign(hd, hd + 6); prep.out.reserve(6 + (size_t)prep.ow * prep.oh);
}
inline void prepDecoded() { if (prep.cover) prepShrink(3); else prepStage(1); }
inline void prepFailed(Series &s, Chapter &c, int i) {   // a page that cannot be decoded is fetched again, a few times
  remove(pagePath(s, c, i, "pg").c_str()); c.got--; fails[c.id]++; if (fails[c.id] >= FAILS) c.flags |= FAILED; changed = true;
}
inline void coverDone(Series &s, bool ok) {   // a cover that cannot be made is not fetched again this time awake
  if (!ok) fails[s.id] = FAILS; remove((seriesDir(s) + "/cover.pg").c_str()); s.coverWaiting = false; changed = true;
}
// the download's kind and size; false when it is neither a picture nor readable
inline bool prepOpen(const std::string &src) {
  prep.jpeg = isJpeg(src);
  if (prep.jpeg && !jpegStart) { prep.stage = 0; return loadPicture(src, prep.lum, prep.w, prep.h); }   // no decoder that runs aside: all of it now
  long n = 0;
  if (prep.jpeg) n = sizeOf(src) > 100 ? sizeOf(src) : 0;
  else {
    FILE *f = fopen(src.c_str(), "rb"); bool ok = f && pgHeader(f, prep.bits, prep.w, prep.h, &prep.packed); if (f) fclose(f);
    if (ok) n = prep.packed ? sizeOf(src) - 8 : (long)((prep.w * prep.bits + 7) / 8) * prep.h;
  }
  if (n <= 0) return false;
  prep.raw.resize(n); prep.stage = -3; return true;
}
inline void prepStart(Series &s, Chapter &c, int i) {
  prepReset(); uint32_t t = hal::ms(); prep.sid = s.id; prep.cid = c.id; prep.page = i;
  if (!prepOpen(pagePath(s, c, i, "pg"))) { prepReset(); prepFailed(s, c, i); return; }
  prep.on = true; prep.ms[0] = hal::ms() - t; if (prep.stage == 0) prepStage(1);
}
inline void prepCoverStart(Series &s) {
  prepReset(); uint32_t t = hal::ms(); prep.sid = s.id; prep.cover = true;
  if (!prepOpen(seriesDir(s) + "/cover.pg")) { prepReset(); coverDone(s, false); return; }
  prep.on = true; prep.ms[0] = hal::ms() - t; if (prep.stage == 0) prepShrink(3);
}
// prep.out written a piece a turn to .part, then renamed: whole, or not at all. -1 failed, 0 more to write, 1 written
inline int prepWrite(const std::string &dst) {
  uint32_t t = hal::ms(); std::string part = dst + ".part";
  long at = std::max(0L, prep.wpos); size_t n = std::min(CHUNK, prep.out.size() - (size_t)at);
  FILE *f = fopen(part.c_str(), prep.wpos < 0 ? "wb" : "ab"); bool ok = f && fwrite(prep.out.data() + at, 1, n, f) == n; ok = f && !fclose(f) && ok;
  if (ok) prep.wpos = at + (long)n;
  bool whole = ok && (size_t)prep.wpos >= prep.out.size();
  if (whole) { remove(dst.c_str()); ok = !rename(part.c_str(), dst.c_str()); }   // the card will not rename onto a file that is there
  prep.ms[5] += hal::ms() - t;
  if (!ok) { remove(part.c_str()); return -1; }
  if (!whole) return 0;
  prep.wpos = -1; return 1;
}
inline void prepStep() {
  Series *s = find(prep.sid); Chapter *c = nullptr;
  if (s && !prep.cover) for (auto &ch : s->chapters) if (ch.id == prep.cid) c = &ch;
  if (!s || (!prep.cover && !c)) { prepReset(); return; }   // unfollowed or gone meanwhile
  uint32_t t = hal::ms(); prep.turns++; std::string src = prepSrc(*s, c);
  auto fail = [&] {   // a page whose download is gone went with its chapter meanwhile
    bool cover = prep.cover; int i = prep.page; prepReset();
    if (cover) coverDone(*s, false); else if (sizeOf(src) > 0) prepFailed(*s, *c, i);
  };
  if (prep.stage == -3) {
    FILE *f = fopen(src.c_str(), "rb"); size_t n = std::min(CHUNK, prep.raw.size() - prep.rpos);
    bool ok = f && !fseek(f, (prep.jpeg ? 0 : 8) + (long)prep.rpos, SEEK_SET) && fread(prep.raw.data() + prep.rpos, 1, n, f) == n; if (f) fclose(f);
    prep.ms[0] += hal::ms() - t;
    if (!ok) { fail(); return; }
    prep.rpos += n;
    if (prep.rpos >= prep.raw.size()) { prep.stage = prep.jpeg ? -4 : prep.packed ? -2 : -1; if (prep.stage == -1) prep.lum.resize((size_t)prep.w * prep.h); }
    return;
  }
  if (prep.stage == -4) {   // decoded by the board aside; started once it has finished the last one
    if (!prep.started) { if (jpegStart(prep.raw, 800)) { prep.started = true; prep.decodeAt = hal::ms(); } return; }
    int r = jpegPoll(prep.lum, prep.w, prep.h); if (r == 0) return;
    prep.started = false; prep.ms[6] = hal::ms() - prep.decodeAt; std::vector<uint8_t>().swap(prep.raw);
    if (r < 0 || prep.w <= 0 || prep.h <= 0 || prep.lum.size() < (size_t)prep.w * prep.h) { fail(); return; }
    prep.stage = 0; prepDecoded(); return;
  }
  if (prep.stage == -2) {   // inflated at once: a page is a few hundred KB, in PSRAM
    std::vector<uint8_t> rows((size_t)((prep.w * prep.bits + 7) / 8) * prep.h);
    bool ok = inflate(prep.raw.data(), prep.raw.size(), rows.data(), rows.size()); prep.ms[1] = hal::ms() - t;
    if (!ok) { fail(); return; }
    prep.raw.swap(rows); prep.stage = -1; prep.lum.resize((size_t)prep.w * prep.h); return;
  }
  if (prep.stage == -1) {
    int stride = (prep.w * prep.bits + 7) / 8, per = 8 / prep.bits, mask = (1 << prep.bits) - 1, scale = 255 / mask;
    while (prep.ey < prep.h && hal::ms() - t < SLICE_MS) {
      for (int k = 0; k < 16 && prep.ey < prep.h; k++, prep.ey++) {
        const uint8_t *r = prep.raw.data() + (size_t)prep.ey * stride; uint8_t *o = prep.lum.data() + (size_t)prep.ey * prep.w;
        if (prep.bits == 4) { int x = 0; for (; x + 1 < prep.w; x += 2) { uint8_t b = r[x >> 1]; o[x] = (b >> 4) * 17; o[x + 1] = (b & 15) * 17; } if (x < prep.w) o[x] = (r[x >> 1] >> 4) * 17; }
        else for (int x = 0; x < prep.w; x++) o[x] = ((r[x / per] >> ((per - 1 - x % per) * prep.bits)) & mask) * scale;
      }
    }
    prep.ms[2] += hal::ms() - t;
    if (prep.ey >= prep.h) { std::vector<uint8_t>().swap(prep.raw); prepDecoded(); }
    return;
  }
  if (prep.cover) {   // each pixel the mean of a k x k block
    int k = prep.k, w = prep.w;
    while (prep.ey < prep.oh && hal::ms() - t < SLICE_MS) {
      for (int x = 0; x < prep.ow; x++) {
        unsigned sum = 0;
        for (int q = 0; q < k; q++) { const uint8_t *r = prep.lum.data() + (size_t)(prep.ey * k + q) * w + x * k; for (int u = 0; u < k; u++) sum += r[u]; }
        prep.out.push_back(sum / (k * k));
      }
      prep.ey++;
    }
    prep.ms[prep.stage] += hal::ms() - t;
    if (prep.ey < prep.oh) return;
  } else {
    while (!prep.d.done() && hal::ms() - t < SLICE_MS)
      prep.d.next([](int x, int, int k) {
        uint8_t &b = prep.row[x >> 2]; int sh = (3 - (x & 3)) * 2; b = (b & ~(3 << sh)) | (k << sh);
        if (x == prep.ow - 1) { packRow(prep.out, prep.row.data(), (int)prep.row.size()); std::fill(prep.row.begin(), prep.row.end(), 0xFF); }
      });
    prep.ms[prep.stage + 2] += hal::ms() - t;
    if (!prep.d.done()) return;
  }
  std::string dst = prep.cover ? seriesDir(*s) + (prep.stage == 3 ? "/cover.pl" : "/cover.pv") : pagePath(*s, *c, prep.page, prep.stage == 1 ? "pl" : "pp");
  int w = prepWrite(dst); if (w < 0) { fail(); return; }
  if (w == 0) return;
  char b[220];
  if (prep.cover) {
    if (prep.stage == 3) { s->hasCover = true; prepShrink(4); return; }
    s->hasBig = true; coverDone(*s, s->hasCover);
    snprintf(b, sizeof b, "cover: read %lu ms, decode %lu ms aside, inflate %lu ms, unpack %lu ms, shelf %lu ms, sleep screen %lu ms, writing %lu ms, in %d turns",
             (unsigned long)prep.ms[0], (unsigned long)prep.ms[6], (unsigned long)prep.ms[1], (unsigned long)prep.ms[2], (unsigned long)prep.ms[3], (unsigned long)prep.ms[4], (unsigned long)prep.ms[5], prep.turns);
    prepStat = b; prepReset(); return;
  }
  if (prep.stage == 1) { prepStage(2); return; }
  remove(src.c_str()); c->ready++; changed = true;
  if (c->ready == c->pages && (c->flags & ASKED)) { c->flags &= ~ASKED; save(*s); }
  snprintf(b, sizeof b, "page %d: read %lu ms, decode %lu ms aside, inflate %lu ms, unpack %lu ms, sideways %lu ms, upright %lu ms, writing %lu ms, in %d turns", prep.page,
           (unsigned long)prep.ms[0], (unsigned long)prep.ms[6], (unsigned long)prep.ms[1], (unsigned long)prep.ms[2], (unsigned long)prep.ms[3], (unsigned long)prep.ms[4], (unsigned long)prep.ms[5], prep.turns);
  prepStat = b; prepReset();
}
// how many screens a page takes sideways, and where the n-th starts: evenly spread so neighbours overlap a little
inline int stops(int tall) { return tall <= LH ? 1 : (tall - LH + (LH - OVERLAP) - 1) / (LH - OVERLAP) + 1; }
inline int stopAt(int tall, int k) { int n = stops(tall); return n < 2 ? 0 : (int)((long long)(tall - LH) * k / (n - 1)); }
inline bool busy() {   // pages downloaded and not prepared yet
  if (prep.on) return true;
  for (auto &s : all) { if (s.coverWaiting) return true; for (auto &c : s.chapters) if (c.got > c.ready) return true; }
  return false;
}
// one piece of preparing, the asked-for chapters first; true when something was done
inline bool prepareOne() {
  if (!loaded || !card()) return false;
  if (prep.on) { prepStep(); return true; }
  for (auto &s : all) if (s.coverWaiting) { prepCoverStart(s); return true; }
  for (int pass = 0; pass < 2; pass++)
    for (auto &s : all) for (auto &c : s.chapters) {
      if (c.got <= c.ready || (pass == 0 && !(c.flags & ASKED))) continue;
      for (int i = 1; i <= c.pages; i++) if (sizeOf(pagePath(s, c, i, "pg")) > 0 && sizeOf(pagePath(s, c, i, "pp")) < 0) {
        prepStart(s, c, i); return true;
      }
      count(s, c);   // the counts were off: what is really there
    }
  return false;
}

// ---- reading ----
// the chapter was read to its end: it is finished, and only the three finished last keep their pages
inline void finished(Series &s, Chapter &c) {
  Place p = place(c.id); if (!p.done) { p.done = true; p.doneT = epoch() ? epoch() : 1; setPlace(c.id, p); }
  std::vector<std::pair<uint32_t, Chapter *>> done;
  for (auto &o : s.chapters) { Place q = place(o.id); if (q.done && o.got) done.push_back({q.doneT, &o}); }
  std::sort(done.begin(), done.end(), [](const std::pair<uint32_t, Chapter *> &a, const std::pair<uint32_t, Chapter *> &b) { return a.first > b.first; });
  for (size_t i = KEEP_READ; i < done.size(); i++) { rmTree(chapterDir(s, *done[i].second)); done[i].second->flags &= ~(WANT | ASKED); done[i].second->got = done[i].second->ready = 0; }
  if (done.size() > (size_t)KEEP_READ) { save(s); changed = true; }
}

// ---- while asleep ----
static const char *const CHECK_NAMES[3] = {"Every 6 hours", "Nightly", "Off"};
// how long to sleep before looking for new chapters, from the setting and the time now; 0: not at all
inline uint32_t sleepFor(int setting, int hour, int min) {
  if (setting == 0) return 6 * 3600;
  if (setting != 1) return 0;
  int s = ((27 - hour) % 24) * 3600 - min * 60; if (s <= 600) s += 24 * 3600;   // the next three in the morning
  return (uint32_t)s;
}
inline int unreadAll() { int n = 0; for (auto &s : all) n += unread(s); return n; }
// what the manga on the card takes, in bytes
inline uint64_t used(const std::string &p = "") {
  std::string d = p.empty() ? root() : p; uint64_t n = 0;
  if (DIR *dp = opendir(d.c_str())) {
    std::vector<std::string> subs;
    while (dirent *e = readdir(dp)) { std::string f = e->d_name; if (f == "." || f == "..") continue; struct stat st; if (stat((d + "/" + f).c_str(), &st)) continue; if (S_ISDIR(st.st_mode)) subs.push_back(d + "/" + f); else n += st.st_size; }
    closedir(dp); for (auto &q : subs) n += used(q);
  }
  return n;
}

}  // namespace manga
