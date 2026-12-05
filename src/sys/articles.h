#pragma once
// Articles: the publications followed in the portal (Substack ones, and any other feed), their posts listed, and the
// posts themselves kept on the device as small books, so they are read like one and read with no network.
//   GET <url>/v1/articles                     the sources followed: {"items":[{"id":..,"kind":"substack","title":..,"fav":1,"t":..} | {"id":..,"del":1,"t":..}]}
//   GET <url>/v1/articles/<id>/posts          its newest posts: {"items":[{"p":..,"title":..,"by":..,"date":..,"words":..,"pics":..,"gate":0}]}
//   GET <url>/v1/articles/<id>/post/<p>/text  a post in the reader's own text format (apps/book.h)
//   GET <url>/v1/articles/<id>/post/<p>/pics  its pictures, in a pack as a book's are; 404 when it has none
// The Worker reads the feeds and does the converting; the board never talks to a publisher itself. gate 1 is a post
// of which only the opening is public (it wants a subscription): it is listed, marked, and not fetched.
// On the device, on the card when there is one and in the flash storage when not:
//   articles/<source>/source      what is known of it
//   articles/<source>/art-<p>.txt a post, and art-<p>.img beside it when it has pictures
// The newest posts of a favourite come by themselves (NEWEST of them); any other post when it is asked for. A post
// marked kept stays for good. The others stay while the service still lists them, and go with their source.
// Nothing here holds a file open between calls: the card may be switched off after any of them.
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include "../hal/hal.h"
#include "store.h"
#include "sync.h"
#include "shelf.h"

namespace articles {

static constexpr int NEWEST = 3, FAILS = 3, MAX_POSTS = 40;
static constexpr uint32_t LIST_EVERY_MS = 15 * 60000, POSTS_EVERY_S = 3 * 3600, OPENED_EVERY_S = 10 * 60;
enum : int { WANT = 1, FAILED = 2, KEEP = 4, NOPICS = 8 };   // NOPICS: the service has no pack for it, whatever its count said

struct Post { std::string id, title, by; uint32_t date = 0; int words = 0, pics = 0, gate = 0, flags = 0; bool here = false; };   // here: its text is on the device
struct Source { std::string id, kind, title; bool fav = false; uint32_t checked = 0; std::vector<Post> posts; };   // posts newest first
std::vector<Source> all; bool loaded = false, changed = false, want = false, listed = false, fresh = false;
uint32_t lastList = 0; std::string err; std::map<std::string, int> fails;

inline uint32_t epoch() { uint32_t e = 0; hal::Clock *c = hal::board().clock; return c && c->now(e) ? e : 0; }
// where they are kept: the card when one is in, else the flash storage
inline hal::Storage *vol() { hal::Storage *c = hal::board().card; if (c && c->mount()) return c; return hal::board().storage; }
inline std::string root() { hal::Storage *v = vol(); return v ? std::string(v->root()) + "/articles" : ""; }
inline std::string dirOf(const Source &s) { return root() + "/" + s.id; }
inline std::string textPath(const Source &s, const Post &p) { return dirOf(s) + "/art-" + p.id + ".txt"; }
inline std::string picsPath(const Source &s, const Post &p) { return dirOf(s) + "/art-" + p.id + ".img"; }
inline long sizeOf(const std::string &p) { struct stat st; return stat(p.c_str(), &st) ? -1 : (long)st.st_size; }
inline bool safeId(const std::string &s) {
  if (s.empty() || s.size() > 40) return false;
  for (char c : s) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
  return true;
}
inline std::string clean(std::string s, size_t max) {   // a field of the source file: no line breaks or tabs in it
  for (char &c : s) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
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
// a post's text is a book: it starts with the title mark
inline bool isText(const std::string &p) { FILE *f = fopen(p.c_str(), "rb"); if (!f) return false; int a = fgetc(f); fclose(f); return a == 2 && sizeOf(p) > 8; }
inline bool isPack(const std::string &p) { FILE *f = fopen(p.c_str(), "rb"); if (!f) return false; int a = fgetc(f), b = fgetc(f); fclose(f); return a == 'P' && b == 'I'; }

inline void save(const Source &s) {
  std::string d = dirOf(s), p = d + "/source", tmp = p + ".tmp"; mkdir(root().c_str(), 0755); mkdir(d.c_str(), 0755);
  FILE *f = fopen(tmp.c_str(), "wb"); if (!f) return;
  fprintf(f, "title %s\nkind %s\nfav %d\nchecked %lu\n", s.title.c_str(), s.kind.c_str(), (int)s.fav, (unsigned long)s.checked);
  for (auto &p2 : s.posts) fprintf(f, "po %s %lu %d %d %d %d\t%s\t%s\n", p2.id.c_str(), (unsigned long)p2.date, p2.words, p2.pics, p2.gate, p2.flags, p2.by.c_str(), p2.title.c_str());
  if (!fclose(f)) { remove(p.c_str()); rename(tmp.c_str(), p.c_str()); } else remove(tmp.c_str());
}
inline bool readSource(const std::string &id, Source &s) {
  s = Source(); s.id = id; FILE *f = fopen((root() + "/" + id + "/source").c_str(), "rb"); if (!f) return false;
  char line[640];
  while (fgets(line, sizeof line, f)) {
    size_t n = strlen(line); while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
    if (!strncmp(line, "title ", 6)) s.title = line + 6;
    else if (!strncmp(line, "kind ", 5)) s.kind = line + 5;
    else if (!strncmp(line, "fav ", 4)) s.fav = atoi(line + 4);
    else if (!strncmp(line, "checked ", 8)) s.checked = strtoul(line + 8, nullptr, 10);
    else if (!strncmp(line, "po ", 3)) {
      Post p; char pid[48] = ""; unsigned long date = 0; char *t1 = strchr(line, '\t'); if (!t1) continue; *t1 = 0;
      if (sscanf(line + 3, "%47s %lu %d %d %d %d", pid, &date, &p.words, &p.pics, &p.gate, &p.flags) < 6 || !safeId(pid)) continue;
      char *t2 = strchr(t1 + 1, '\t'); if (!t2) continue; *t2 = 0;
      p.id = pid; p.date = date; p.by = t1 + 1; p.title = t2 + 1; p.here = isText(textPath(s, p)); s.posts.push_back(p);
    }
  }
  fclose(f); return true;
}
inline void sortAll() { std::stable_sort(all.begin(), all.end(), [](const Source &a, const Source &b) { return a.fav != b.fav ? a.fav : a.title < b.title; }); }   // favourites first
inline void load() {
  all.clear(); loaded = true;
  if (DIR *d = opendir(root().c_str())) {
    std::vector<std::string> ids; while (dirent *e = readdir(d)) { std::string n = e->d_name; if (safeId(n)) ids.push_back(n); }
    closedir(d);
    for (auto &id : ids) { Source s; if (readSource(id, s)) all.push_back(s); }
  }
  sortAll();
}
inline Source *find(const std::string &id) { for (auto &s : all) if (s.id == id) return &s; return nullptr; }

// ---- how far a post has been read: the reader keeps a book's place under its file name, and a post is a book ----
inline int readPct(const Source &s, const Post &p) {
  std::string name = "art-" + p.id + ".txt"; uint32_t h = 2166136261u; for (char c : name) { h ^= (uint8_t)c; h *= 16777619u; }
  char k[16]; snprintf(k, sizeof k, "b%08lx", (unsigned long)h); std::string v = store::get(k);
  int ch = 0, rel = 0, len = 0, stamp = 0, pct = -1; if (v.empty() || sscanf(v.c_str(), "%d %d %d %d %d", &ch, &rel, &len, &stamp, &pct) < 5) return -1;
  (void)s; return pct;
}
inline bool isRead(const Source &s, const Post &p) { return readPct(s, p) >= 97; }
inline bool isNew(const Source &s, const Post &p) { return p.here && readPct(s, p) < 0; }
inline int unread(const Source &s) { int n = 0; for (auto &p : s.posts) n += isNew(s, p); return n; }
inline int unreadAll() { int n = 0; for (auto &s : all) n += unread(s); return n; }
inline bool downloading(const Source &s) { for (auto &p : s.posts) if ((p.flags & WANT) && !(p.flags & FAILED) && !p.here) return true; return false; }

// ---- asking for work ----
inline void check(bool opened = false) {
  if (!cloud::on() || !vol()) return;
  if (opened) { fresh = true; listed = false; }
  if (!listed || hal::ms() - lastList >= LIST_EVERY_MS) want = true;
}
inline void ask(Source &s, Post &p) { if (p.gate) return; p.flags = (p.flags | WANT) & ~FAILED; fails.erase(p.id); save(s); want = true; changed = true; }
inline void removePost(Source &s, Post &p) { remove(textPath(s, p).c_str()); remove(picsPath(s, p).c_str()); p.here = false; p.flags &= ~(WANT | FAILED | KEEP | NOPICS); }
inline void keep(Source &s, Post &p, bool on) { if (on) { p.flags |= KEEP; if (!p.here) { ask(s, p); return; } } else p.flags &= ~KEEP; save(s); changed = true; }
inline void forget(Source &s, Post &p) { removePost(s, p); save(s); changed = true; }   // off the device; it can be fetched again while it is listed

// ---- applying what the service says ----
inline void applyList(const std::string &out) {
  size_t at = out.find("\"items\""); if (at == std::string::npos) return;
  std::map<std::string, bool> keepIds; std::string it;
  while (cloud::nextItem(out, at, it)) {
    std::string id = cloud::str(it, "id"); long del = 0, fav = 0; cloud::num(it, "del", del); cloud::num(it, "fav", fav);
    if (!safeId(id) || del) continue;
    keepIds[id] = true; Source *s = find(id); std::string title = clean(cloud::str(it, "title"), 80), kind = clean(cloud::str(it, "kind"), 16);
    if (!s) { Source n; n.id = id; all.push_back(n); s = &all.back(); changed = true; s->title = title; s->kind = kind; s->fav = fav; save(*s); continue; }
    if (s->title != title || s->kind != kind || s->fav != (bool)fav) {
      if (fav && !s->fav) s->checked = 0;   // a new favourite: its newest posts now
      s->title = title; s->kind = kind; s->fav = fav; save(*s); changed = true;
    }
  }
  for (size_t i = 0; i < all.size();) {   // unfollowed: gone from the device with everything in it
    if (keepIds.count(all[i].id)) { i++; continue; }
    rmTree(dirOf(all[i])); all.erase(all.begin() + i); changed = true;
  }
  sortAll();
}
inline void applyPosts(Source &s, const std::string &out) {
  size_t at = out.find("\"items\""); s.checked = epoch() ? epoch() : 1; if (at == std::string::npos) { save(s); return; }
  std::vector<Post> in; std::string it;
  while (cloud::nextItem(out, at, it) && (int)in.size() < MAX_POSTS) {
    Post p; p.id = cloud::str(it, "p"); if (!safeId(p.id)) continue;
    long v = 0; cloud::unum(it, "date", p.date); if (cloud::num(it, "words", v)) p.words = (int)v; if (cloud::num(it, "pics", v)) p.pics = (int)v; if (cloud::num(it, "gate", v)) p.gate = (int)v;
    p.title = clean(cloud::str(it, "title"), 160); p.by = clean(cloud::str(it, "by"), 60); in.push_back(p);
  }
  std::stable_sort(in.begin(), in.end(), [](const Post &a, const Post &b) { return a.date > b.date; });
  int fresh2 = 0;
  for (auto &p : in) {
    auto was = std::find_if(s.posts.begin(), s.posts.end(), [&](const Post &o) { return o.id == p.id; });
    if (was != s.posts.end()) { p.flags = was->flags; p.here = was->here; if (p.gate) p.flags &= ~WANT; }
    if (s.fav && fresh2 < NEWEST && !p.gate && !p.here && !(p.flags & FAILED)) p.flags |= WANT;   // a favourite's newest come by themselves
    if (!p.gate) fresh2++;
  }
  for (auto &o : s.posts) {   // no longer listed: a kept one stays in the list, any other leaves the device
    if (std::any_of(in.begin(), in.end(), [&](const Post &p) { return p.id == o.id; })) continue;
    if ((o.flags & KEEP) && o.here) in.push_back(o); else if (o.here) { remove(textPath(s, o).c_str()); remove(picsPath(s, o).c_str()); }
  }
  s.posts = in; save(s); changed = true;
  for (auto &p : s.posts) if ((p.flags & WANT) && !p.here) want = true;
}

inline bool postsDue(const Source &s) {
  uint32_t now = epoch(); if (!s.checked) return true; if (!now) return false;
  return now - s.checked >= (fresh ? OPENED_EVERY_S : POSTS_EVERY_S);
}
struct Next { Source *s = nullptr; Post *p = nullptr; };
inline Next nextPost() {
  Next n;
  for (auto &s : all) for (auto &p : s.posts) if ((p.flags & WANT) && !(p.flags & FAILED) && !p.gate && (!p.here || (p.pics && !(p.flags & NOPICS) && sizeOf(picsPath(s, p)) < 0))) { if (!n.p || p.date > n.p->date) n = {&s, &p}; }
  return n;
}
// one request; true when there may be more to do
inline bool pass() {
  if (!vol()) return false;
  if (!loaded) load();
  std::string out;
  if (!listed || hal::ms() - lastList >= LIST_EVERY_MS) {
    lastList = hal::ms(); listed = true; int code = cloud::http("GET", cloud::url + "/v1/articles", cloud::key, "", out);
    if (code != 200) { err = "articles list " + std::to_string(code); return false; }
    if (!vol()) return false; applyList(out); err.clear(); return true;
  }
  for (auto &s : all) if (postsDue(s)) {
    int code = cloud::http("GET", cloud::url + "/v1/articles/" + s.id + "/posts", cloud::key, "", out);
    if (!vol()) return false;
    if (code != 200) { err = "posts " + std::to_string(code); s.checked = epoch() ? epoch() : 1; return true; }   // tried: not again until it is due
    applyPosts(s, out); return true;
  }
  fresh = false;
  if (!shelf::fetch) return false;
  Next n = nextPost(); if (!n.p) return false;
  std::string base = cloud::url + "/v1/articles/" + n.s->id + "/post/" + n.p->id; mkdir(root().c_str(), 0755); mkdir(dirOf(*n.s).c_str(), 0755);
  if (!n.p->here) {
    std::string dst = textPath(*n.s, *n.p), part = dst + ".part"; int code = shelf::fetch(base + "/text", cloud::key, part); vol();
    if (code == 200 && isText(part)) { remove(dst.c_str()); if (!rename(part.c_str(), dst.c_str())) { n.p->here = true; if (!n.p->pics) n.p->flags &= ~WANT; save(*n.s); changed = true; return true; } }
    remove(part.c_str()); err = "post " + std::to_string(code);
    if (++fails[n.p->id] >= FAILS) { n.p->flags |= FAILED; save(*n.s); changed = true; }
    return true;
  }
  std::string dst = picsPath(*n.s, *n.p), part = dst + ".part"; int code = shelf::fetch(base + "/pics", cloud::key, part); vol();
  if (code == 200 && isPack(part) && (remove(dst.c_str()), !rename(part.c_str(), dst.c_str()))) n.p->flags &= ~WANT;
  else { remove(part.c_str()); if (code == 404 || ++fails[n.p->id + "/pics"] >= FAILS) n.p->flags = (n.p->flags | NOPICS) & ~WANT; else err = "pictures " + std::to_string(code); }   // the words are here either way
  save(*n.s); changed = true; return true;
}
inline void service() {
  if (!want || !cloud::http || !cloud::on()) return;
  if (!pass()) want = false;
}

// every post kept for good, newest first
struct Kept { Source *s; Post *p; };
inline std::vector<Kept> kept() {
  std::vector<Kept> v; for (auto &s : all) for (auto &p : s.posts) if ((p.flags & KEEP) && p.here) v.push_back({&s, &p});
  std::sort(v.begin(), v.end(), [](const Kept &a, const Kept &b) { return a.p->date > b.p->date; }); return v;
}
// what the articles on the device take, in bytes
inline uint64_t used() {
  uint64_t n = 0;
  for (auto &s : all) if (DIR *d = opendir(dirOf(s).c_str())) { while (dirent *e = readdir(d)) { struct stat st; if (!stat((dirOf(s) + "/" + e->d_name).c_str(), &st) && !S_ISDIR(st.st_mode)) n += st.st_size; } closedir(d); }
  return n;
}

}  // namespace articles
