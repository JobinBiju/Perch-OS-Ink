#pragma once
// The cloud shelf: books the portal uploaded to the sync Worker, which every Perch downloads when it is next online
// (github.com/JobinBiju/Perch-Cloud, whose README is the contract).
//   GET <url>/v1/shelf          {"items":[{"f":"book.txt","size":..,"t":..,"dir":"Folder"} | {"f":..,"del":1,"t":..}]}   dir: optional
//   GET <url>/v1/shelf/<file>   the bytes
//   PUT <url>/v1/dev/<id>       this device's report of itself, for the portal; the answer may carry "rename", a new name for it
// A file is book.txt or a sidecar (.cov, .cvl, .img). The `t` last applied for each name is kept in shelf.cfg, so a
// file is fetched once per upload and a book deleted on the device stays deleted. check() asks for a pass; the board's
// network service calls service(), which downloads at most one file a call so the screen is never held for long.
#include <dirent.h>
#include <sys/stat.h>
#include <map>
#include <vector>
#include <algorithm>
#include "../hal/hal.h"
#include "sync.h"

namespace shelf {

// set by the board: GET url into the file at path, with the home key; returns the HTTP status, or < 0
std::function<int(const std::string &url, const std::string &key, const std::string &path)> fetch;
uint32_t fetched = 0;          // files downloaded since the start: a check that is still bringing a big book is not given up on
volatile int progress = -1;   // how much of the download under way has arrived, 0..100, when the board can tell (font packs show it); -1 otherwise
std::function<std::string()> openBook;   // the open book's file name, or "": it is not replaced under the reader
std::function<std::string()> report;     // the body of this device's report; set by the library
bool want = false, changed = false;      // changed: books arrived or left, so the library should be read again
uint32_t lastCheck = 0; std::string err;
static constexpr uint32_t EVERY_MS = 15 * 60000, REPORT_S = 14 * 60;   // a report with each shelf check: the portal reads a recent one as "online"

inline void check(bool force = true) { if (cloud::on() && (force || !lastCheck || hal::ms() - lastCheck >= EVERY_MS)) want = true; }

inline std::string cfgPath() { return std::string(hal::board().storage->root()) + "/shelf.cfg"; }
inline std::map<std::string, long> load() {
  std::map<std::string, long> m; FILE *f = fopen(cfgPath().c_str(), "r"); if (!f) return m;
  char n[80]; long t; while (fscanf(f, "%79s %ld", n, &t) == 2) m[n] = t; fclose(f); return m;
}
inline void save(const std::map<std::string, long> &m) {
  FILE *f = fopen(cfgPath().c_str(), "w"); if (!f) return; for (auto &e : m) fprintf(f, "%s %ld\n", e.first.c_str(), e.second); fclose(f);
}
inline bool wanted(const std::string &f) {   // a safe name with an extension this device uses
  if (f.size() < 5 || f.size() > 48 || f[0] == '.' || f.find("..") != std::string::npos) return false;
  for (char c : f) if (!(isalnum((uint8_t)c) || c == '-' || c == '_' || c == '.')) return false;
  std::string e = f.substr(f.size() - 4); return e == ".txt" || e == ".cov" || e == ".cvl" || e == ".img";
}
inline bool isDir(const std::string &p) { struct stat s; return !stat(p.c_str(), &s) && S_ISDIR(s.st_mode); }
inline long sizeOf(const std::string &p) { struct stat s; return stat(p.c_str(), &s) ? -1 : (long)s.st_size; }
// A book may sit in a folder: books/<dir>/, one level down. The shelf says which (its `dir`, "" for none); a file from
// a book in a folder goes there, and a book whose folder changed is moved, not fetched again.
inline bool folderOk(const std::string &d) {
  if (d.empty()) return true;
  if (d.size() > 32 || d[0] == '.' || d.find("..") != std::string::npos) return false;
  for (unsigned char c : d) if (c < 32 || c == '/' || c == '\\' || c == 127) return false;
  return true;
}
// every books directory of a volume: books/ itself, then its folders
inline std::vector<std::string> bookDirs(hal::Storage *v) {
  std::vector<std::string> out; if (!v) return out;
  std::string top = std::string(v->root()) + "/books"; out.push_back(top);
  if (DIR *d = opendir(top.c_str())) {
    while (dirent *e = readdir(d)) { std::string n = e->d_name; if (n[0] != '.' && folderOk(n) && isDir(top + "/" + n)) out.push_back(top + "/" + n); }
    closedir(d);
  }
  return out;
}
// where a file is now, as a full path, or ""
inline std::string findFile(const std::string &f) {
  hal::Board &b = hal::board();
  for (hal::Storage *v : {b.card, b.storage}) for (auto &d : bookDirs(v)) if (sizeOf(d + "/" + f) >= 0) return d + "/" + f;
  return "";
}
// where a file lives now, or where a new one goes: the card when there is one, else the internal volume
inline hal::Storage *volumeFor(const std::string &f) {
  hal::Board &b = hal::board(); std::string stem = f.substr(0, f.size() - 4) + ".txt";
  for (hal::Storage *v : {b.card, b.storage}) if (v) for (auto &d : bookDirs(v)) if (sizeOf(d + "/" + f) >= 0 || sizeOf(d + "/" + stem) >= 0) return v;
  return b.card && isDir(std::string(b.card->root()) + "/books") ? b.card : b.storage;
}
inline void removeEverywhere(const std::string &f) {
  hal::Board &b = hal::board(); for (hal::Storage *v : {b.card, b.storage}) for (auto &d : bookDirs(v)) remove((d + "/" + f).c_str());
}

inline void sendReport() {
  if (!report || !cloud::http) return; uint32_t now = 0; hal::Clock *c = hal::board().clock; if (!c || !c->now(now)) return;
  std::string body = report(), id = store::get("devid");
  if (id.empty()) { char b[12]; snprintf(b, sizeof b, "%08lx", (unsigned long)hal::entropy()); id = b; store::set("devid", id); store::save(); }
  size_t bat = body.find("\"bat\""), h = 5381; for (size_t i = 0; i < body.size(); i++) if (bat == std::string::npos || i < bat || i > bat + 9) h = h * 33 + (uint8_t)body[i];   // the battery alone is no news
  char tag[40]; snprintf(tag, sizeof tag, "%lx", (unsigned long)h);
  long last = atol(store::get("shrept", "0").c_str());
  if (store::get("shreph") == tag && now - (uint32_t)last < REPORT_S) return;
  std::string out; if (cloud::http("PUT", cloud::url + "/v1/dev/" + id, cloud::key, body, out) != 200) return;
  store::set("shreph", tag); store::set("shrept", std::to_string(now));
  // A new name for this device, given in the phone app, comes back with the answer until a report carries it. It is
  // kept with the settings and reported at once, so the service stops offering it.
  std::string name = cloud::str(out, "rename"); bool ok = !name.empty() && name.size() <= 32 && name != store::get("name", "Perch Ink");
  for (unsigned char c : name) if (c < 32 || c == 127) ok = false;
  { size_t at = out.find("\"rename\""), end = at == std::string::npos ? at : out.find('"', out.find('"', at + 8) + 1);   // a \u escape is how a control character would arrive: not taken
    while (end != std::string::npos && end && out[end - 1] == '\\') end = out.find('"', end + 1);
    if (at != std::string::npos && out.substr(at, end == std::string::npos ? end : end - at).find("\\u") != std::string::npos) ok = false; }
  if (ok) {
    store::set("name", name); changed = true;
    body = report(); if (cloud::http("PUT", cloud::url + "/v1/dev/" + id, cloud::key, body, out) != 200) store::set("shreph", "");   // not told yet: the next check tells it
  }
  store::save();
}

// A sidecar on one volume whose book is on the other is moved beside its book: that is where covers are looked for.
// (Before the card was mounted at the start of each pass, where a file went depended on whether the card happened to
// be on at that moment, so a book's cover could land on the internal volume and its text on the card.)
inline void reunite() {
  hal::Board &b = hal::board(); if (!b.card || !b.storage) return;
  for (int k = 0; k < 2; k++) {
    hal::Storage *fv = k ? b.card : b.storage, *tv = k ? b.storage : b.card;
    std::string fromTop = std::string(fv->root()) + "/books", toTop = std::string(tv->root()) + "/books";
    for (auto &from : bookDirs(fv)) {
      std::string sub = from.substr(fromTop.size()), to = toTop + sub;   // the same folder on the other volume
      std::vector<std::string> move;
      if (DIR *d = opendir(from.c_str())) {
        while (dirent *e = readdir(d)) {
          std::string f = e->d_name; if (!wanted(f) || f.compare(f.size() - 4, 4, ".txt") == 0) continue;
          std::string txt = f.substr(0, f.size() - 4) + ".txt";
          if (sizeOf(from + "/" + txt) < 0 && sizeOf(to + "/" + txt) >= 0) move.push_back(f);
        }
        closedir(d);
      }
      for (auto &f : move) {
        FILE *in = fopen((from + "/" + f).c_str(), "rb"), *out = in ? fopen((to + "/" + f + ".part").c_str(), "wb") : nullptr; bool ok = in && out; static char buf[4096]; size_t n;
        while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0) ok = fwrite(buf, 1, n, out) == n;
        if (in) fclose(in); if (out) ok = !fclose(out) && ok;
        if (ok) { remove((to + "/" + f).c_str()); ok = !rename((to + "/" + f + ".part").c_str(), (to + "/" + f).c_str()); }
        if (ok) { remove((from + "/" + f).c_str()); changed = true; } else remove((to + "/" + f + ".part").c_str());
      }
    }
  }
}

// one pass over the shelf; true when a file was downloaded and more may be waiting
inline bool pass() {
  std::string out; int code = cloud::http("GET", cloud::url + "/v1/shelf", cloud::key, "", out);
  if (code != 200) { err = "shelf " + std::to_string(code); return false; }
  // The card is switched off whenever the screen is drawn, which may have happened while the request was out. It is
  // put back before anything is decided: where a file goes, and what is already here, must not depend on that.
  if (hal::board().card) hal::board().card->mount();
  reunite();
  err.clear(); std::map<std::string, long> done = load(); bool dirty = false, more = false; std::string open = openBook ? openBook() : "";
  std::string openStem = open.size() > 4 ? open.substr(0, open.size() - 4) : "\x01";
  size_t at = out.find("\"items\""); if (at == std::string::npos) return false;
  // a book at a time, its sidecars first and its text last, so each book appears whole and the first one soon
  std::vector<std::string> items; { size_t i = at; std::string it; while (cloud::nextItem(out, i, it)) items.push_back(it); }
  auto rank = [](const std::string &it) { std::string f = cloud::str(it, "f"); bool txt = f.size() > 4 && f.compare(f.size() - 4, 4, ".txt") == 0; return (f.size() > 4 ? f.substr(0, f.size() - 4) : f) + (txt ? "\x7f" : ""); };
  std::stable_sort(items.begin(), items.end(), [&](const std::string &a, const std::string &b) { return rank(a) < rank(b); });
  // a book's folder is the one its text is given; its sidecars follow it there
  auto stemOf = [](const std::string &f) { return f.size() > 4 ? f.substr(0, f.size() - 4) : f; };
  std::map<std::string, std::string> folderOf;
  for (const std::string &it : items) { std::string f = cloud::str(it, "f"); if (f.size() > 4 && f.compare(f.size() - 4, 4, ".txt") == 0) folderOf[stemOf(f)] = cloud::str(it, "dir"); }
  for (const std::string &it : items) {
      std::string f = cloud::str(it, "f"); long t = 0, del = 0, size = 0; cloud::num(it, "t", t); cloud::num(it, "del", del); cloud::num(it, "size", size);
      bool isTxt = f.size() > 4 && f.compare(f.size() - 4, 4, ".txt") == 0;
      if (!wanted(f) || !t) continue;
      auto was = done.find(f); if (was != done.end() && was->second == t) continue;
      if (f.compare(0, f.size() - 4, openStem) == 0) continue;   // the book being read: next time
      if (del) {
        removeEverywhere(f);
        if (isTxt) for (const char *e : {".cov", ".cvl", ".img"}) removeEverywhere(f.substr(0, f.size() - 4) + e);
        done[f] = t; dirty = changed = true; continue;
      }
      std::string sub = folderOf.count(stemOf(f)) ? folderOf[stemOf(f)] : cloud::str(it, "dir"); if (!folderOk(sub)) sub.clear();
      hal::Storage *v = volumeFor(f); uint64_t used = 0, total = 0;
      std::string top = std::string(v->root()) + "/books", dir = sub.empty() ? top : top + "/" + sub, dst = dir + "/" + f, part = dst + ".part";
      mkdir(top.c_str(), 0755); mkdir(dir.c_str(), 0755);
      std::string now = findFile(f);
      if (!now.empty() && now != dst && sizeOf(now) == size && !rename(now.c_str(), dst.c_str())) {   // the same file, moved to another folder
        done[f] = t; dirty = true; if (isTxt) changed = true; continue;
      }
      if (v->usage(used, total) && total && total - used < (uint64_t)size + 65536) { err = "no room for " + f; continue; }
      int c = fetch ? fetch(cloud::url + "/v1/shelf/" + f, cloud::key, part) : -1;
      if (c != 200 || sizeOf(part) != size) { remove(part.c_str()); err = "fetch " + f + " " + std::to_string(c); continue; }
      remove(dst.c_str()); if (rename(part.c_str(), dst.c_str())) { remove(part.c_str()); continue; }
      if (!now.empty() && now != dst) remove(now.c_str());   // a changed book that also moved: no older copy left in its old folder
      done[f] = t; dirty = true; if (isTxt) changed = true; more = true; fetched++; break;   // one download a call; the library is read again when a book's text lands
  }
  if (dirty) save(done);
  return more;
}
inline void service() {
  if (!want || !cloud::http || !cloud::on()) return;
  lastCheck = hal::ms() | 1;
  if (pass()) return;   // more to fetch: stay wanted
  want = false; sendReport();
}

}  // namespace shelf
