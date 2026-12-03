#pragma once
// Cloud sync of reading positions through the Cloudflare Worker shared with the LCD Perch: github.com/JobinBiju/Perch-Cloud,
// whose README is the contract (endpoints, the position, the rules for devices). Every device of one owner holds the same "home key"; positions are stored under a hash of
// it, so there are no accounts.
//   PUT <url>/v1/pos/<book file name>   {ch, rel, len, pct, t, dev}   kept if newer than what is stored
//   GET <url>/v1/pos/<book file name>   the newest position, or {}
//   POST <url>/v1/notes/<book>   {"items":[...],"dev":...}: bookmarks, highlights and tombstones; the merged set back
// rel/len are the bytes into the chapter and the chapter's length, so copies converted differently still land on the
// same paragraph; t is when the position was read (epoch seconds) and the newest wins.
// The reader asks for a push when it is left or the device sleeps (book::syncPush(), for the power code to call), and a pull when a book is opened. Requests wait in
// `want` until the board's network service calls service(), which uses the board's `http` transport; the portal's
// POST /api/sync calls configure().
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <functional>
#include <string>
#include "store.h"

namespace cloud {

struct Pos { int ch = -1, rel = 0, len = 0, pct = 0; uint32_t t = 0; std::string dev; };

std::string url, key;   // the Worker's address and the home key
// set by the board: one HTTPS request with "Authorization: Bearer <key>"; returns the status, or < 0 on no connection
std::function<int(const char *method, const std::string &url, const std::string &key, const std::string &body, std::string &out)> http;

std::string pushFile, pullFile, lastPushed, err; Pos pushPos, got;
bool pushWant = false, pullWant = false, pullDone = false, gotOk = false;
// bookmarks and highlights: POST /v1/notes/<book> with the device's whole set, and the merged set comes back.
// gen counts local changes, so an answer to a request sent before a change is dropped and the set sent again.
std::string notesFile, notesBody, notesGot; bool notesWant = false, notesDone = false; uint32_t notesGen = 0, notesSentGen = 0;

inline bool on() { return url.compare(0, 8, "https://") == 0 && key.size() >= 24 && key.size() <= 128; }
inline void load() { url = store::get("surl"); key = store::get("skey"); }
// what the portal's POST /api/sync does: an empty address turns sync off. false (and nothing changes) on a bad pair.
// What the Perch app scans to join this home: the address and the home key as a link, each value percent-encoded
// (everything but letters, digits and - . _ ~). It holds the key, so it is made only for the screen that someone
// holding the device has asked for, and it is never printed or logged. Empty when sync is not set up.
inline std::string invite() {
  if (url.empty() || key.empty()) return "";
  auto enc = [](const std::string &v) { static const char *H = "0123456789ABCDEF"; std::string o; for (unsigned char c : v) { if (isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') o += (char)c; else { o += '%'; o += H[c >> 4]; o += H[c & 15]; } } return o; };
  std::string u = url; while (!u.empty() && u.back() == '/') u.pop_back();
  return "perch://connect?u=" + enc(u) + "&k=" + enc(key);
}
inline bool configure(std::string u, std::string k) {
  while (!u.empty() && u.back() == '/') u.pop_back();
  if (!u.empty() && (u.compare(0, 8, "https://") != 0 || k.size() < 24 || k.size() > 128)) return false;
  url = u; key = u.empty() ? "" : k; store::set("surl", url); store::set("skey", key); store::save();
  lastPushed.clear(); err.clear(); return true;
}
// the book's name on every device: the file name without its folder
inline std::string nameOf(const std::string &path) { size_t s = path.find_last_of('/'); return s == std::string::npos ? path : path.substr(s + 1); }

inline void push(const std::string &path, const Pos &p) {
  if (!on() || p.ch < 0 || !p.t) return;
  char k[48]; snprintf(k, sizeof k, " %d %d %lu", p.ch, p.rel, (unsigned long)p.t);
  std::string tag = path + k; if (tag == lastPushed) return;   // already sent
  pushFile = nameOf(path); pushPos = p; lastPushed = tag; pushWant = true;
}
inline void pull(const std::string &path) { if (!on()) return; pullFile = nameOf(path); pullDone = false; pullWant = true; }
// queue the book's notes; body is {"items":[...],"dev":...}
inline void notes(const std::string &path, const std::string &body, uint32_t gen) {
  if (!on()) return; notesFile = nameOf(path); notesBody = body; notesSentGen = gen; notesDone = false; notesWant = true;
}

// a small reader for the flat JSON object the Worker returns
// Keys are matched only outside strings, so free text in a value (a note's "q", say) can't pass for a key.
// where a key's value starts (just after its colon), or npos
inline size_t valueAt(const std::string &j, const char *name) {
  size_t nl = strlen(name);
  for (size_t k = 0; k < j.size(); k++) {
    if (j[k] != '"') continue;
    size_t s = k + 1, e = s; while (e < j.size() && j[e] != '"') e += j[e] == '\\' ? 2 : 1;   // the string's end
    if (e >= j.size()) return std::string::npos;
    size_t c = e + 1; while (c < j.size() && j[c] == ' ') c++;
    if (e - s == nl && !j.compare(s, nl, name) && c < j.size() && j[c] == ':') return c + 1;
    k = e;
  }
  return std::string::npos;
}
inline bool num(const std::string &j, const char *name, long &v) {
  size_t i = valueAt(j, name); if (i == std::string::npos) return false;
  char *e; const char *s = j.c_str() + i; v = strtol(s, &e, 10); return e != s;
}
// ids and times: the whole of 32 bits. A board's long is 32 bits and signed, so num() would stop at 2147483647 and
// give every id above it that one value.
inline bool unum(const std::string &j, const char *name, uint32_t &v) {
  size_t i = valueAt(j, name); if (i == std::string::npos) return false;
  char *e; const char *s = j.c_str() + i; v = (uint32_t)strtoull(s, &e, 10); return e != s;
}
inline std::string str(const std::string &j, const char *name) {
  size_t i = valueAt(j, name); if (i == std::string::npos) return "";
  i = j.find('"', i); if (i == std::string::npos) return "";
  std::string o; for (size_t k = i + 1; k < j.size() && j[k] != '"'; k++) { if (j[k] == '\\' && k + 1 < j.size()) k++; o += j[k]; }
  return o;
}
// the next object at or after i in an array of flat objects, braces and quotes inside strings skipped; false at the end
inline bool nextItem(const std::string &j, size_t &i, std::string &it) {
  i = j.find('{', i); if (i == std::string::npos) return false;
  bool in = false;
  for (size_t k = i + 1; k < j.size(); k++) {
    if (in) { if (j[k] == '\\') k++; else if (j[k] == '"') in = false; }
    else if (j[k] == '"') in = true;
    else if (j[k] == '}') { it = j.substr(i, k - i + 1); i = k + 1; return true; }
  }
  return false;
}
inline std::string jsonStr(const std::string &s) {
  std::string o = "\""; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; if ((uint8_t)c >= 0x20) o += c; } return o + "\"";
}

// run what is waiting; the board calls this from its network service while it is connected. With `one`, a single
// request a call, so a board whose requests hold up its screen can look for a touch between them; true if one was made.
inline bool service(bool one = false) {
  if (!http || !on()) return false;
  bool did = false;
  if (pushWant) {
    pushWant = false; const Pos &p = pushPos; std::string out; char b[96];
    snprintf(b, sizeof b, "{\"ch\":%d,\"rel\":%d,\"len\":%d,\"pct\":%d,\"t\":%lu,\"dev\":", p.ch, p.rel, p.len, p.pct, (unsigned long)p.t);
    int code = http("PUT", url + "/v1/pos/" + pushFile, key, b + jsonStr(p.dev) + "}", out);
    if (code == 200) err.clear(); else { err = "push " + std::to_string(code); lastPushed.clear(); }   // try again at the next chance
    did = true; if (one) return true;
  }
  if (pullWant) {
    pullWant = false; std::string out, asked = pullFile; int code = http("GET", url + "/v1/pos/" + asked, key, "", out);
    if (pullWant || asked != pullFile) return true;   // another book was opened meanwhile: this answer is not for it
    long ch = -1, rel = 0, len = 0, pct = 0, t = 0;
    gotOk = code == 200 && num(out, "t", t) && t > 0 && num(out, "ch", ch);
    if (gotOk) { num(out, "rel", rel); num(out, "len", len); num(out, "pct", pct); got = {(int)ch, (int)rel, (int)len, (int)pct, (uint32_t)t, str(out, "dev")}; }
    err = code == 200 ? "" : "pull " + std::to_string(code); pullDone = true;
    did = true; if (one) return true;
  }
  if (notesWant) {
    // The board may run the screen while the request is out, and a bookmark made then asks for another request. The
    // answer to this one would not have that bookmark: taken, it would drop it here while the newer request still
    // sends it, and marking the page again would give it a second id. So an answer is taken only if nothing newer waits.
    notesWant = false; std::string out, f = notesFile, body = notesBody; uint32_t g = notesSentGen; int code = http("POST", url + "/v1/notes/" + f, key, body, out);
    if (notesWant || g != notesSentGen || f != notesFile) {}   // superseded: the next pass sends the newer set
    else if (code == 200) { notesGot = out; notesDone = true; err.clear(); } else err = "notes " + std::to_string(code);
    did = true;
  }
  return did;
}

}  // namespace cloud
