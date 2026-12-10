#pragma once
// Articles: the publications followed in the portal (Substack ones, and any other feed), their posts listed, and the
// posts themselves kept on the device as small books, so they are read like one and read with no network.
//   GET <url>/v1/articles                     the sources followed: {"items":[{"id":..,"kind":"substack","title":..,"fav":1,"t":..} | {"id":..,"del":1,"t":..}]}
//   GET <url>/v1/articles/<id>/posts          its newest posts: {"items":[{"p":..,"title":..,"sub":..,"by":..,"date":..,"words":..,"pics":..,"gate":0}]}
//                                             ("sub", a post's subtitle, may be absent)
//   GET <url>/v1/articles/<id>/post/<p>/text  a post in the reader's own text format (apps/book.h)
//   GET <url>/v1/articles/<id>/post/<p>/pics  its pictures, in a pack as a book's are; 404 when it has none
//   GET <url>/v1/reading                      the reading list, single posts saved by their links: {"items":[{"id":..,
//                                             "title":..,"by":..,"pub":..,"date":..,"added":..,"words":..,"pics":..,
//                                             "gate":0,"v":..} | {"id":..,"del":1}]}
//   GET <url>/v1/reading/<p>/text|pics|avatar one of them, as a followed post's; DELETE <url>/v1/reading/<p> takes it off
// On the device the reading list is one more source, "_reading", of kind "reading": its posts are kept as a followed
// source's are, all of them come by themselves, and the posts kept from followed sources are shown with them.
// The Worker reads the feeds and does the converting; the board never talks to a publisher itself. gate 1 is a post
// of which only the opening is public (it wants a subscription): it is listed, marked, and not fetched.
// On the device, on the card when there is one and in the flash storage when not:
//   articles/<source>/source      what is known of it: "title", "kind", "fav", "checked", a "po" line a post, and a
//                                 "ps <post>" line for each subtitle (its own line, so the first firmware, which reads
//                                 a "po" line's last field to its end as the title, still reads the file)
//   articles/<source>/art-<p>.txt a post, and art-<p>.img beside it when it has pictures
// The newest posts of a favourite come by themselves (three, five, ten or none: Settings > Articles); any other post
// when it is asked for. A post marked kept stays for good. The others stay while the service still lists them, and go
// with their source. A post taken off the device by the reader does not come back by itself.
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

static constexpr int FAILS = 3, MAX_POSTS = 40, MAX_LATEST = 20;
static const int NEWEST[4] = {3, 5, 10, 0};   // cfg.articlesNewest picks one
inline int newest() { return NEWEST[cfg.articlesNewest & 3]; }
static constexpr uint32_t LIST_EVERY_MS = 15 * 60000, POSTS_EVERY_S = 3 * 3600, OPENED_EVERY_S = 10 * 60;
enum : int { WANT = 1, FAILED = 2, KEEP = 4, NOPICS = 8, GONE = 16, NOFACE = 32, REDO = 64, DROP = 128, SAVE = 256 };   // DROP: taken off the reading list here, and the service not yet told; SAVE: a followed post kept here, which the service is still to put on the reading list   // REDO: the service has converted it again since the copy here was made, so it is fetched again;   // NOFACE: the service has no picture of its writer;   // NOPICS: the service has no pack for it, whatever its count said; GONE: removed here by the reader, so it is not fetched again unasked

struct Post { std::string id, title, by, sub, pub; uint32_t date = 0, added = 0; int words = 0, pics = 0, gate = 0, flags = 0, v = 0, got = 0; bool here = false; };   // v: the service's conversion of it, got: the one here   // here: its text is on the device
struct Source { std::string id, kind, title; bool fav = false, gone = false; int lv = 0, failed = 0; uint32_t checked = 0, tried = 0; bool retried = false, asked = false; std::vector<Post> posts; };   // posts newest first; checked: its list last came, tried: last asked for in vain, asked: by the button
// gone: the service says it is no longer at its address (404 on its posts), kept until its posts come again;
// failed: the answer its posts last got, when not 200 (not kept); the last three not kept either
std::vector<Source> all; bool loaded = false, changed = false, want = false, listed = false, fresh = false;
static const char *const READING = "_reading";   // the reading list's source
inline bool isReading(const Source &s) { return s.kind == "reading"; }
bool readListed = false; uint32_t lastRead = 0;
uint32_t lastList = 0, listedAt = 0; std::string err; std::map<std::string, int> fails;
int postsAsked = 0, postsFailed = 0;   // this check: lists of posts answered, and those that failed (one gone is not a failure)   // listedAt: when the list of sources last came, epoch seconds, kept in the store ("artlisted")

inline uint32_t epoch() { uint32_t e = 0; hal::Clock *c = hal::board().clock; return c && c->now(e) ? e : 0; }
// where they are kept: the card when one is in, else the flash storage
inline hal::Storage *vol() { hal::Storage *c = hal::board().card; if (c && c->mount()) return c; return hal::board().storage; }
inline std::string root() { hal::Storage *v = vol(); return v ? std::string(v->root()) + "/articles" : ""; }
inline std::string dirOf(const Source &s) { return root() + "/" + s.id; }
inline std::string textPath(const Source &s, const Post &p) { return dirOf(s) + "/art-" + p.id + ".txt"; }
inline std::string picsPath(const Source &s, const Post &p) { return dirOf(s) + "/art-" + p.id + ".img"; }
inline std::string facePath(const Source &s, const Post &p) { return dirOf(s) + "/art-" + p.id + ".av"; }   // its writer's picture: "PG", 8 bits a pixel, 48 x 48
inline std::string logoPath(const Source &s) { return dirOf(s) + "/logo.av"; }   // its picture, as a writer's is; "logo.no" beside it when the service has none
inline void dropLogo(const Source &s) { remove((dirOf(s) + "/logo.av").c_str()); remove((dirOf(s) + "/logo.no").c_str()); }   // asked for again on a later pass
inline long sizeOf(const std::string &p) { struct stat st; return stat(p.c_str(), &st) ? -1 : (long)st.st_size; }
inline bool listRetried = false;   // the list of publications got no answer once, and is being asked again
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
  if (s.lv) fprintf(f, "lv %d\n", s.lv);
  if (s.gone) fprintf(f, "gone 1\n");
  for (auto &p2 : s.posts) fprintf(f, "po %s %lu %d %d %d %d\t%s\t%s\n", p2.id.c_str(), (unsigned long)p2.date, p2.words, p2.pics, p2.gate, p2.flags, p2.by.c_str(), p2.title.c_str());
  for (auto &p2 : s.posts) if (!p2.sub.empty()) fprintf(f, "ps %s\t%s\n", p2.id.c_str(), p2.sub.c_str());
  for (auto &p2 : s.posts) if (p2.v || p2.got) fprintf(f, "pv %s %d %d\n", p2.id.c_str(), p2.v, p2.got);
  for (auto &p2 : s.posts) if (p2.added || !p2.pub.empty()) fprintf(f, "pa %s %lu\t%s\n", p2.id.c_str(), (unsigned long)p2.added, p2.pub.c_str());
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
    else if (!strncmp(line, "lv ", 3)) s.lv = atoi(line + 3);
    else if (!strncmp(line, "gone ", 5)) s.gone = atoi(line + 5);
    else if (!strncmp(line, "po ", 3)) {
      Post p; char pid[48] = ""; unsigned long date = 0; char *t1 = strchr(line, '\t'); if (!t1) continue; *t1 = 0;
      if (sscanf(line + 3, "%47s %lu %d %d %d %d", pid, &date, &p.words, &p.pics, &p.gate, &p.flags) < 6 || !safeId(pid)) continue;
      char *t2 = strchr(t1 + 1, '\t'); if (!t2) continue; *t2 = 0;
      p.id = pid; p.date = date; p.by = t1 + 1; p.title = t2 + 1; p.here = isText(textPath(s, p)); s.posts.push_back(p);
    }
    else if (!strncmp(line, "pv ", 3)) {   // which conversion of a post the service has, and which is here
      char pid[48] = ""; int v = 0, got = 0; if (sscanf(line + 3, "%47s %d %d", pid, &v, &got) < 3) continue;
      for (auto &p : s.posts) if (p.id == pid) { p.v = v; p.got = got; }
    }
    else if (!strncmp(line, "pa ", 3)) {   // a saved post: when it was added, and its publication
      char *t1 = strchr(line, '\t'); if (!t1) continue; *t1 = 0; char pid[48] = ""; unsigned long a = 0; if (sscanf(line + 3, "%47s %lu", pid, &a) < 2) continue;
      for (auto &p : s.posts) if (p.id == pid) { p.added = a; p.pub = t1 + 1; }
    }
    else if (!strncmp(line, "ps ", 3)) {   // a subtitle, for a post already read above
      char *t1 = strchr(line, '\t'); if (!t1) continue; *t1 = 0;
      for (auto &p : s.posts) if (p.id == line + 3) p.sub = t1 + 1;
    }
  }
  fclose(f); return true;
}
inline void sortAll() { std::stable_sort(all.begin(), all.end(), [](const Source &a, const Source &b) { return a.kind == "reading" || b.kind == "reading" ? b.kind == "reading" && a.kind != "reading" : a.fav != b.fav ? a.fav : a.title < b.title; }); }   // favourites first, the reading list last
static constexpr int LOGOS = 1;   // raised when every stored picture should be fetched again (1: a publication without its own now has its writer's)
inline void load() {
  all.clear(); loaded = true; listedAt = strtoul(store::get("artlisted").c_str(), nullptr, 10);
  if (DIR *d = opendir(root().c_str())) {
    std::vector<std::string> ids; while (dirent *e = readdir(d)) { std::string n = e->d_name; if (safeId(n)) ids.push_back(n); }
    closedir(d);
    for (auto &id : ids) { Source s; if (readSource(id, s)) all.push_back(s); }
  }
  if (store::getInt("artlogos", 0) < LOGOS) { for (auto &s : all) dropLogo(s); store::setInt("artlogos", LOGOS); store::save(); }
  sortAll();
}
inline Source *find(const std::string &id) { for (auto &s : all) if (s.id == id) return &s; return nullptr; }
inline Source *readingSource(bool make) {
  if (Source *s = find(READING)) return s; if (!make) return nullptr;
  Source n; n.id = READING; n.kind = "reading"; n.title = "Reading list"; all.push_back(n); return &all.back();
}
inline int following() { int n = 0; for (auto &s : all) n += !isReading(s); return n; }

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
  if (opened) { fresh = true; listed = false; readListed = false; postsAsked = postsFailed = 0; }
  if (!listed || !readListed || hal::ms() - lastList >= LIST_EVERY_MS) want = true;
}
// "check now", from the button: the list of publications again and every list of posts, whatever their age; or one
// publication's posts alone
inline void refresh(Source *only = nullptr) {
  if (!cloud::on() || !vol()) return;
  err.clear(); fresh = true; want = true; postsAsked = postsFailed = 0;
  for (auto &s : all) if (!only || &s == only) for (auto &p : s.posts) if ((p.flags & (WANT | FAILED)) == (WANT | FAILED) && !p.here) { p.flags &= ~FAILED; fails.erase(p.id); save(s); changed = true; }   // a download that gave up is tried again
  if (only) { only->asked = true; only->retried = false; } else { listed = false; readListed = false; for (auto &s : all) { s.asked = true; s.retried = false; } }
}
inline bool listsDone() { return !want || !fresh; }
// a check failed when the list of publications did not come, or every list of posts asked for failed. One source
// that fails while the others come does not spoil the check: its own row says so (failed, gone)
inline bool listsFailed() { return fresh || !err.compare(0, 13, "articles list") || (postsFailed && postsFailed == postsAsked); }
inline void ask(Source &s, Post &p) { if (p.gate) return; p.flags = (p.flags | WANT) & ~(FAILED | GONE); fails.erase(p.id); save(s); want = true; changed = true; }
inline void removePost(Source &s, Post &p) { remove(textPath(s, p).c_str()); remove(picsPath(s, p).c_str()); remove(facePath(s, p).c_str()); p.here = false; p.flags = (p.flags & ~(WANT | FAILED | KEEP | NOPICS | NOFACE | REDO)) | GONE; }
inline void unsave(Source &s, Post &p);
// kept: on the reading list, here and on the service (PUT /v1/reading/<p> naming its source, on the next pass); let go:
// off it in both
inline void keep(Source &s, Post &p, bool on) {
  if (on) { p.flags |= KEEP | SAVE; want = true; if (!p.here) { ask(s, p); return; } }
  else {
    p.flags &= ~(KEEP | SAVE);
    if (Source *r = readingSource(false)) for (auto &q : r->posts) if (q.id == p.id && !(q.flags & DROP)) unsave(*r, q);
  }
  save(s); changed = true;
}
inline void forget(Source &s, Post &p) { removePost(s, p); save(s); changed = true; }   // off the device; it can be fetched again while it is listed

// ---- applying what the service says ----
inline void applyList(const std::string &out) {
  size_t at = out.find("\"items\""); if (at == std::string::npos) return;
  std::map<std::string, bool> keepIds; std::string it;
  while (cloud::nextItem(out, at, it)) {
    std::string id = cloud::str(it, "id"); long del = 0, fav = 0, lv = 0; cloud::num(it, "del", del); cloud::num(it, "fav", fav); cloud::num(it, "lv", lv);
    if (!safeId(id) || del) continue;
    keepIds[id] = true; Source *s = find(id); std::string title = clean(cloud::str(it, "title"), 80), kind = clean(cloud::str(it, "kind"), 16);
    if (!s) { Source n; n.id = id; all.push_back(n); s = &all.back(); changed = true; s->title = title; s->kind = kind; s->fav = fav; s->lv = (int)lv; save(*s); continue; }
    if (s->lv != (int)lv) { s->lv = (int)lv; dropLogo(*s); save(*s); changed = true; }   // its picture changed on the service
    if (s->title != title || s->kind != kind || s->fav != (bool)fav) {
      if (fav && !s->fav) s->checked = 0;   // a new favourite: its newest posts now
      s->title = title; s->kind = kind; s->fav = fav; save(*s); changed = true;
    }
  }
  for (size_t i = 0; i < all.size();) {   // unfollowed: gone from the device with everything in it
    if (keepIds.count(all[i].id) || isReading(all[i])) { i++; continue; }
    rmTree(dirOf(all[i])); all.erase(all.begin() + i); changed = true;
  }
  sortAll();
}
inline void applyPosts(Source &s, const std::string &out) {
  size_t at = out.find("\"items\""); s.checked = epoch() ? epoch() : 1; if (at == std::string::npos) { save(s); return; }
  std::vector<Post> in; std::string it;
  while (cloud::nextItem(out, at, it) && (int)in.size() < MAX_POSTS) {
    Post p; p.id = cloud::str(it, "p"); if (!safeId(p.id)) continue;
    long v = 0; cloud::unum(it, "date", p.date); if (cloud::num(it, "words", v)) p.words = (int)v; if (cloud::num(it, "pics", v)) p.pics = (int)v; if (cloud::num(it, "gate", v)) p.gate = (int)v; if (cloud::num(it, "v", v)) p.v = (int)v;
    p.title = clean(cloud::str(it, "title"), 160); p.by = clean(cloud::str(it, "by"), 60); p.sub = clean(cloud::str(it, "sub"), 240); in.push_back(p);
  }
  std::stable_sort(in.begin(), in.end(), [](const Post &a, const Post &b) { return a.date > b.date; });
  int fresh2 = 0;
  for (auto &p : in) {
    auto was = std::find_if(s.posts.begin(), s.posts.end(), [&](const Post &o) { return o.id == p.id; });
    if (was != s.posts.end()) { p.flags = was->flags; p.here = was->here; p.got = was->got; if (p.gate) p.flags &= ~WANT; }
    if (p.here && !p.gate && p.got != p.v && !(p.flags & REDO)) { p.flags = (p.flags | WANT | REDO) & ~(FAILED | NOPICS | NOFACE); fails.erase(p.id); }   // converted again: the copy here is replaced, its place kept
    if (s.fav && fresh2 < newest() && !p.gate && !p.here && !(p.flags & (FAILED | GONE))) p.flags |= WANT;   // a favourite's newest come by themselves
    if (!p.gate) fresh2++;
  }
  for (auto &o : s.posts) {   // no longer listed: a kept one stays in the list, any other leaves the device
    if (std::any_of(in.begin(), in.end(), [&](const Post &p) { return p.id == o.id; })) continue;
    if ((o.flags & KEEP) && o.here) in.push_back(o); else if (o.here) { remove(textPath(s, o).c_str()); remove(picsPath(s, o).c_str()); remove(facePath(s, o).c_str()); }
  }
  s.posts = in; save(s); changed = true;
  for (auto &p : s.posts) if (p.here && !p.gate && !(p.flags & NOFACE) && sizeOf(facePath(s, p)) < 0) p.flags |= WANT;   // a post from before writers had pictures asks for its own, once
  for (auto &p : s.posts) if (p.flags & WANT) want = true;
}

// the reading list as the service has it: every post on it comes to the device; one gone from it leaves the device
inline void applyReading(const std::string &out) {
  size_t at = out.find("\"items\""); if (at == std::string::npos) return;
  std::vector<Post> in; std::string it; Source *rs = readingSource(false); Source empty; Source &s = rs ? *rs : empty;
  while (cloud::nextItem(out, at, it)) {
    Post p; p.id = cloud::str(it, "id"); long del = 0, v = 0; cloud::num(it, "del", del); if (del || !safeId(p.id)) continue;
    cloud::unum(it, "date", p.date); cloud::unum(it, "added", p.added); if (cloud::num(it, "words", v)) p.words = (int)v; if (cloud::num(it, "pics", v)) p.pics = (int)v; if (cloud::num(it, "gate", v)) p.gate = (int)v; if (cloud::num(it, "v", v)) p.v = (int)v;
    p.title = clean(cloud::str(it, "title"), 160); p.by = clean(cloud::str(it, "by"), 60); p.sub = clean(cloud::str(it, "sub"), 240); p.pub = clean(cloud::str(it, "pub"), 80);
    auto was = std::find_if(s.posts.begin(), s.posts.end(), [&](const Post &o) { return o.id == p.id; });
    if (was != s.posts.end()) { p.flags = was->flags; p.here = was->here; p.got = was->got; }
    if (p.flags & DROP) { in.push_back(p); continue; }   // the service is still to be told
    if (p.here && !p.gate && p.got != p.v && !(p.flags & REDO)) { p.flags = (p.flags | WANT | REDO) & ~(FAILED | NOPICS | NOFACE); fails.erase(p.id); }
    if (!p.gate && !p.here && !(p.flags & (FAILED | GONE))) p.flags |= WANT;
    in.push_back(p);
  }
  for (auto &o : s.posts) {   // taken off the list elsewhere: off the device
    if (std::any_of(in.begin(), in.end(), [&](const Post &p) { return p.id == o.id; })) continue;
    if (o.flags & DROP) continue;
    remove(textPath(s, o).c_str()); remove(picsPath(s, o).c_str()); remove(facePath(s, o).c_str());
  }
  if (!rs && in.empty()) return;   // nothing saved, and nothing here: no source for it either
  std::stable_sort(in.begin(), in.end(), [](const Post &a, const Post &b) { return a.added > b.added; });
  Source &r = rs ? *rs : *readingSource(true); r.posts = in; r.checked = epoch() ? epoch() : 1; save(r); changed = true;
  for (auto &p : r.posts) if (p.flags & WANT) want = true;
}
// taken off the reading list here: off the device at once, the service told on the next pass
inline void unsave(Source &s, Post &p) {
  removePost(s, p); p.flags |= DROP; save(s); want = true; changed = true;
  for (auto &o : all) if (&o != &s) for (auto &q : o.posts) if (q.id == p.id && (q.flags & (KEEP | SAVE))) { q.flags &= ~(KEEP | SAVE); save(o); }   // kept from a publication too: not any more
}

inline bool postsDue(const Source &s) {
  if (isReading(s)) return false;   // its list comes from /v1/reading
  uint32_t now = epoch(), last = s.checked > s.tried ? s.checked : s.tried, every = fresh ? OPENED_EVERY_S : POSTS_EVERY_S; if (s.asked || !last) return true; if (!now) return false;
  if (s.tried && now >= s.tried && now - s.tried < every) return false;   // failed lately: not again yet, even when the time its list last came is ahead of the clock
  return now - last >= every;
}
inline bool needPics(const Source &s, const Post &p) { return p.pics && !(p.flags & NOPICS) && sizeOf(picsPath(s, p)) < 0; }
inline bool needFace(const Source &s, const Post &p) { return !(p.flags & NOFACE) && sizeOf(facePath(s, p)) < 0; }
inline bool isFace(const std::string &p) { FILE *f = fopen(p.c_str(), "rb"); if (!f) return false; uint8_t h[8]; bool ok = fread(h, 1, 8, f) == 8 && h[0] == 'P' && h[1] == 'G' && h[2] == 8 && h[3] == 0; fclose(f); return ok && sizeOf(p) == 8 + (long)(h[4] | h[5] << 8) * (h[6] | h[7] << 8); }
struct Next { Source *s = nullptr; Post *p = nullptr; };
inline Next nextPost() {
  Next n;
  for (auto &s : all) for (auto &p : s.posts) if ((p.flags & WANT) && !(p.flags & (FAILED | DROP)) && !p.gate && (!p.here || (p.flags & REDO) || needPics(s, p) || needFace(s, p))) { if (!n.p || p.date > n.p->date) n = {&s, &p}; }
  return n;
}
// one request; true when there may be more to do
uint32_t passes = 0;   // requests begun, so a check sees it is moving
inline bool pass() {
  if (!vol()) return false;
  passes++;
  if (!loaded) load();
  std::string out;
  if (!listed || hal::ms() - lastList >= LIST_EVERY_MS) {
    lastList = hal::ms(); listed = true; int code = cloud::http("GET", cloud::url + "/v1/articles", cloud::key, "", out);
    if (code <= 0 && !listRetried) { listRetried = true; listed = false; return true; }   // no answer at all: once more, at once
    listRetried = false;
    if (code != 200) { err = "articles list " + std::to_string(code); return false; }
    if (!vol()) return false; applyList(out); err.clear();
    if (uint32_t e = epoch()) { bool stale = e - listedAt >= 60; listedAt = e; if (stale) { store::set("artlisted", std::to_string(e)); store::save(); } }   // the store is written a minute apart at most
    return true;
  }
  if (!readListed || hal::ms() - lastRead >= LIST_EVERY_MS) {   // the reading list, after the publications
    lastRead = hal::ms(); readListed = true; int code = cloud::http("GET", cloud::url + "/v1/reading", cloud::key, "", out);
    if (!vol()) return false;
    if (code == 200) applyReading(out); else if (code > 0 && code != 404) err = "reading list " + std::to_string(code);   // a service without one yet says 404
    return true;
  }
  if (Source *r = readingSource(false)) for (size_t i = 0; i < r->posts.size(); i++) if (r->posts[i].flags & DROP) {   // the service told of one taken off here
    int code = cloud::http("DELETE", cloud::url + "/v1/reading/" + r->posts[i].id, cloud::key, "", out);
    if (code == 200 || code == 404) { r->posts.erase(r->posts.begin() + i); save(*r); changed = true; return true; }
    return code > 0 ? false : true;   // tried again on a later pass
  }
  for (auto &s : all) if (!isReading(s)) for (auto &p : s.posts) if (p.flags & SAVE) {   // a post kept here, put on the service's reading list
    int code = cloud::http("PUT", cloud::url + "/v1/reading/" + p.id, cloud::key, "{\"src\":\"" + s.id + "\"}", out);
    if (code <= 0) return false;   // tried again on a later pass
    p.flags &= ~SAVE; save(s); if (code == 200) readListed = false;   // any other answer (a service without it): kept here alone
    return true;
  }
  for (auto &s : all) if (postsDue(s)) {
    int code = cloud::http("GET", cloud::url + "/v1/articles/" + s.id + "/posts", cloud::key, "", out);
    if (!vol()) return false;
    // a request that never got an answer (no connection, or the service slow to read a feed) is asked again once at
    // once; any other failure, or a second, waits until the list is due. Either way the list has not come, so the
    // time it last came stays what it was
    if (code <= 0 && !s.retried) { s.retried = true; return true; }
    s.retried = false; s.asked = false;
    postsAsked++;
    if (code == 404) { s.failed = 0; s.tried = epoch() ? epoch() : 1; if (!s.gone) { s.gone = true; save(s); changed = true; } return true; }   // gone from its site: not a failed check
    if (code != 200) { err = "posts " + std::to_string(code); postsFailed++; s.failed = code ? code : -1; s.tried = epoch() ? epoch() : 1; changed = true; return true; }
    if (s.failed) changed = true; s.failed = 0; s.gone = false;
    applyPosts(s, out); return true;
  }
  fresh = false;
  if (!shelf::fetch) return false;
  Next n = nextPost();
  if (!n.p) {   // last: each publication's picture, once (GET /v1/articles/<id>/logo)
    for (auto &s : all) if (!isReading(s) && sizeOf(logoPath(s)) < 0 && sizeOf(dirOf(s) + "/logo.no") < 0) {
      mkdir(root().c_str(), 0755); mkdir(dirOf(s).c_str(), 0755);
      std::string dst = logoPath(s), part = dst + ".part"; int code = shelf::fetch(cloud::url + "/v1/articles/" + s.id + "/logo", cloud::key, part); vol();
      if (code == 200 && isFace(part) && (remove(dst.c_str()), !rename(part.c_str(), dst.c_str()))) { changed = true; return true; }
      remove(part.c_str());
      if (code <= 0 || code >= 500) return false;   // asked again on a later pass
      if (FILE *f = fopen((dirOf(s) + "/logo.no").c_str(), "wb")) fclose(f);   // none: not asked again
      return true;
    }
    return false;
  }
  std::string base = isReading(*n.s) ? cloud::url + "/v1/reading/" + n.p->id : cloud::url + "/v1/articles/" + n.s->id + "/post/" + n.p->id; mkdir(root().c_str(), 0755); mkdir(dirOf(*n.s).c_str(), 0755);
  if (!n.p->here || (n.p->flags & REDO)) {   // the words; again, the reader's place is kept under the file's name
    std::string dst = textPath(*n.s, *n.p), part = dst + ".part"; int code = shelf::fetch(base + "/text", cloud::key, part); vol();
    if (code == 200 && isText(part)) {
      remove(dst.c_str());
      if (!rename(part.c_str(), dst.c_str())) {
        if (n.p->flags & REDO) { remove(picsPath(*n.s, *n.p).c_str()); remove(facePath(*n.s, *n.p).c_str()); n.p->flags &= ~REDO; }   // its pictures and writer come again too
        n.p->here = true; n.p->got = n.p->v; save(*n.s); changed = true; return true;
      }
    }
    remove(part.c_str()); err = "post " + std::to_string(code);
    if (code <= 0 || code >= 500) return false;   // no answer, or the service or the device out of breath: asked again on a later pass, and never counted against the post
    if (++fails[n.p->id] >= FAILS) { n.p->flags |= FAILED; save(*n.s); changed = true; }
    return true;
  }
  if (needPics(*n.s, *n.p)) {
    std::string dst = picsPath(*n.s, *n.p), part = dst + ".part"; int code = shelf::fetch(base + "/pics", cloud::key, part); vol();
    if (!(code == 200 && isPack(part) && (remove(dst.c_str()), !rename(part.c_str(), dst.c_str())))) { remove(part.c_str()); if (code <= 0 || code >= 500) { err = "pictures " + std::to_string(code); return false; } if (code == 404 || ++fails[n.p->id + "/pics"] >= FAILS) n.p->flags |= NOPICS; else err = "pictures " + std::to_string(code); }   // the words are here either way; a passing failure is asked again later, not counted
  } else if (needFace(*n.s, *n.p)) {   // last and least: the writer's picture, tried once
    std::string dst = facePath(*n.s, *n.p), part = dst + ".part"; int code = shelf::fetch(base + "/avatar", cloud::key, part); vol();
    if (!(code == 200 && isFace(part) && (remove(dst.c_str()), !rename(part.c_str(), dst.c_str())))) { remove(part.c_str()); if (code <= 0 || code >= 500) return false; n.p->flags |= NOFACE; }
  }
  if (!needPics(*n.s, *n.p) && !needFace(*n.s, *n.p)) n.p->flags &= ~WANT;
  save(*n.s); changed = true; return true;
}
inline void service() {
  if (!want || !cloud::http || !cloud::on()) return;
  if (!pass()) want = false;
}

// every post kept for good, newest first
struct Kept { Source *s; Post *p; };
// the reading list: the posts saved by their links, then every post kept from a followed source. `when` is when it
// was added: a kept post's own date stands in for it
inline uint32_t addedOf(const Kept &k) { return k.p->added ? k.p->added : k.p->date; }
inline std::vector<Kept> readingList() {
  std::vector<Kept> v;
  Source *r = readingSource(false); auto saved = [&](const Post &p) { if (r) for (auto &q : r->posts) if (q.id == p.id && !(q.flags & DROP)) return true; return false; };
  for (auto &s : all) for (auto &p : s.posts) if (isReading(s) ? !(p.flags & DROP) : (p.flags & KEEP) && p.here && !saved(p)) v.push_back({&s, &p});   // kept and on the service's list too: once
  std::stable_sort(v.begin(), v.end(), [](const Kept &a, const Kept &b) { return addedOf(a) > addedOf(b); }); return v;
}
inline const std::string &pubOf(const Kept &k) { return isReading(*k.s) ? k.p->pub : k.s->title; }
inline std::vector<Kept> kept() {
  std::vector<Kept> v; for (auto &s : all) for (auto &p : s.posts) if ((p.flags & KEEP) && p.here) v.push_back({&s, &p});
  std::sort(v.begin(), v.end(), [](const Kept &a, const Kept &b) { return a.p->date > b.p->date; }); return v;
}
// the newest posts of the favourites, whatever their publication, newest first; one that wants a subscription is left out
inline std::vector<Kept> latest() {
  std::vector<Kept> v; for (auto &s : all) if (s.fav) for (auto &p : s.posts) if (!p.gate) v.push_back({&s, &p});
  std::stable_sort(v.begin(), v.end(), [](const Kept &a, const Kept &b) { return a.p->date > b.p->date; });
  if ((int)v.size() > MAX_LATEST) v.resize(MAX_LATEST);
  return v;
}
inline int favourites() { int n = 0; for (auto &s : all) n += s.fav; return n; }
// the setting changed: a favourite's newest posts that are now within it are asked for (fewer never takes one away)
inline void applyNewest() {
  for (auto &s : all) if (s.fav) {
    int n = 0; bool any = false;
    for (auto &p : s.posts) { if (p.gate) continue; if (n++ >= newest()) break; if (!p.here && !(p.flags & (WANT | FAILED | GONE))) { p.flags |= WANT; any = true; } }
    if (any) { save(s); want = true; changed = true; }
  }
}
// what one post takes on the device, in bytes: its words and its pictures
inline uint64_t postBytes(const Source &s, const Post &p) { long a = sizeOf(textPath(s, p)), b = sizeOf(picsPath(s, p)); return (uint64_t)(a > 0 ? a : 0) + (uint64_t)(b > 0 ? b : 0); }
inline uint64_t keptBytes() { uint64_t n = 0; for (auto &s : all) for (auto &p : s.posts) if ((p.flags & KEEP) && p.here) n += postBytes(s, p); return n; }
// posts on the device that have been read to the end and are not kept: what "Remove read posts" takes away
inline bool removable(const Source &s, const Post &p) { return p.here && !(p.flags & KEEP) && !isReading(s) && isRead(s, p); }   // the reading list's stay until taken off it
inline uint64_t readBytes() { uint64_t n = 0; for (auto &s : all) for (auto &p : s.posts) if (removable(s, p)) n += postBytes(s, p); return n; }
inline uint64_t removeRead() {   // returns the bytes freed
  uint64_t n = 0;
  for (auto &s : all) { bool any = false; for (auto &p : s.posts) if (removable(s, p)) { n += postBytes(s, p); removePost(s, p); any = true; } if (any) { save(s); changed = true; } }
  return n;
}
struct Counts { int here = 0, read = 0, kept = 0; };
inline Counts counts() { Counts c; for (auto &s : all) for (auto &p : s.posts) if (p.here) { c.here++; c.read += isRead(s, p); c.kept += (p.flags & KEEP) != 0; } return c; }
// a source's downloads under way: how many of the posts coming have arrived unread (done) out of those and the ones still to come
inline bool progress(const Source &s, int &done, int &total) {
  int coming = 0; done = 0; for (auto &p : s.posts) { if ((p.flags & WANT) && !(p.flags & FAILED) && !p.here && !p.gate) coming++; else if (isNew(s, p)) done++; }
  total = done + coming; return coming > 0;
}
// the post to read after `cur`: the next one down the list that is on the device and not read to the end, else the newest such
inline Post *nextUnread(Source &s, const Post &cur) {
  bool after = false; Post *first = nullptr;
  for (auto &p : s.posts) {
    if (&p == &cur) { after = true; continue; }
    if (!p.here || isRead(s, p)) continue;
    if (after) return &p; if (!first) first = &p;
  }
  return first;
}
// the source and the post a file on the device belongs to (".../articles/<source>/art-<post>.txt")
inline bool byPath(const std::string &path, Source *&s, Post *&p) {
  size_t f = path.find_last_of('/'); if (f == std::string::npos || f < 1 || path.compare(f + 1, 4, "art-") || path.size() < f + 10) return false;
  size_t d = path.find_last_of('/', f - 1); if (d == std::string::npos) return false;
  if (!loaded) load();
  s = find(path.substr(d + 1, f - d - 1)); if (!s) return false;
  std::string id = path.substr(f + 5, path.size() - f - 9);
  for (auto &q : s->posts) if (q.id == id) { p = &q; return true; }
  return false;
}
// what the articles on the device take, in bytes
inline uint64_t used() {
  uint64_t n = 0;
  for (auto &s : all) if (DIR *d = opendir(dirOf(s).c_str())) { while (dirent *e = readdir(d)) { struct stat st; if (!stat((dirOf(s) + "/" + e->d_name).c_str(), &st) && !S_ISDIR(st.st_mode)) n += st.st_size; } closedir(d); }
  return n;
}

}  // namespace articles
