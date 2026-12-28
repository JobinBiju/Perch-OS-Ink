#pragma once
// What Home's second screen shows besides apps: Claude usage, the GitHub contribution calendar and the next calendar
// event. The sync Worker gathers all three (github.com/JobinBiju/Perch-Cloud, whose README is the contract) from what
// was set up in its portal, so no address, account or token of theirs is ever on this device:
//   GET <url>/v1/widgets   {"now":..,"claude":{"set":1,"at":..,"s":42,"sr":..,"w":68,"wr":..},
//                           "github":{"set":1,"at":..,"end":"2026-12-28","today":5,"streak":23,"lv":"0120.."},
//                           "cal":{"set":1,"at":..,"events":[{"t":..,"e":..,"all":0,"d":"..","de":"..","n":".."},..]}}
// The answer is kept as it came in widgets.json on the internal storage, under the time it was asked for, so a restart
// or a day without Wi-Fi still shows the last one with its age. Times are epoch seconds; the screen's clock (st) and
// the "tz" setting place them in the day.
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "../hal/hal.h"
#include "state.h"
#include "store.h"
#include "sync.h"

namespace widgets {

struct Claude { bool set = false; uint32_t at = 0, sr = 0, wr = 0; int s = -1, w = -1; };   // percent used of the five-hour window and of the week, -1 not known; when each starts afresh
struct GitHub { bool set = false; uint32_t at = 0; int end = 0, today = 0, streak = 0; std::string lv; };   // end: the day of lv's last digit, in days since 1970
struct Event { uint32_t t = 0, e = 0; bool all = false; int d = 0, de = 0; std::string n; };   // d, de: an all-day event's first day and the day after its last
struct Calendar { bool set = false; uint32_t at = 0; std::vector<Event> events; };
Claude claude; GitHub github; Calendar cal;
bool loaded = false, want = false, changed = false, known = false;   // known: the service has answered at some time
uint32_t asked = 0, triedMs = 0; std::string err;
static constexpr uint32_t EVERY_S = 15 * 60, RETRY_MS = 5 * 60000; static constexpr size_t MAX = 8192;

// ---- days and times ----
inline int dayNo(int y, int m, int d) { if (m <= 2) { y--; m += 12; } return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d - 719469; }   // since 1 January 1970
inline int parseDay(const std::string &s) { int y, m, d; return s.size() == 10 && sscanf(s.c_str(), "%4d-%2d-%2d", &y, &m, &d) == 3 && y > 1970 && y < 2100 && m >= 1 && m <= 12 && d >= 1 && d <= 31 ? dayNo(y, m, d) : 0; }
inline void civil(int day, int &y, int &m, int &d) {
  int z = day + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1; m = mp < 10 ? mp + 3 : mp - 9; y = yoe + era * 400 + (m <= 2);
}
inline int wdayOf(int day) { return (day + 4) % 7; }   // 0 = Sunday
inline int today() { return dayNo(st.year, st.month, st.day); }
inline int32_t zone() { return atoi(store::get("tz", "330").c_str()) * 60; }   // seconds east of UTC
inline uint32_t now() { return (uint32_t)((int64_t)today() * 86400 + st.hour * 3600 + st.min * 60 - zone()); }   // to the minute, as the screen has it
inline int dayOf(uint32_t t) { return (int)(((int64_t)t + zone()) / 86400); }
inline int minuteOf(uint32_t t) { return (int)(((int64_t)t + zone()) % 86400 / 60); }

// ---- the answer ----
// the object a key holds, braces inside strings and inner objects minded; "" when there is none
inline std::string object(const std::string &j, const char *name) {
  size_t i = cloud::valueAt(j, name); if (i == std::string::npos) return "";
  while (i < j.size() && j[i] == ' ') i++;
  if (i >= j.size() || j[i] != '{') return "";
  bool in = false; int deep = 0;
  for (size_t k = i; k < j.size(); k++) {
    if (in) { if (j[k] == '\\') k++; else if (j[k] == '"') in = false; }
    else if (j[k] == '"') in = true;
    else if (j[k] == '{') deep++;
    else if (j[k] == '}' && !--deep) return j.substr(i, k - i + 1);
  }
  return "";
}
inline int percent(const std::string &j, const char *k) { long v; return cloud::num(j, k, v) && v >= 0 ? (v > 100 ? 100 : (int)v) : -1; }
inline bool parse(const std::string &j) {
  std::string c = object(j, "claude"), g = object(j, "github"), a = object(j, "cal"); if (c.empty() && g.empty() && a.empty()) return false;
  auto isSet = [](const std::string &o) { long v = 0; return cloud::num(o, "set", v) && v == 1; };
  Claude nc; GitHub ng; Calendar na; long v;
  if ((nc.set = isSet(c))) { cloud::unum(c, "at", nc.at); nc.s = percent(c, "s"); nc.w = percent(c, "w"); cloud::unum(c, "sr", nc.sr); cloud::unum(c, "wr", nc.wr); }
  if ((ng.set = isSet(g))) {
    cloud::unum(g, "at", ng.at); ng.end = parseDay(cloud::str(g, "end")); ng.lv = cloud::str(g, "lv");
    if (cloud::num(g, "today", v) && v > 0) ng.today = v > 9999 ? 9999 : (int)v;
    if (cloud::num(g, "streak", v) && v > 0) ng.streak = v > 99999 ? 99999 : (int)v;
    if (ng.lv.size() > 400) ng.lv.erase(0, ng.lv.size() - 400);
    if (!ng.end) ng.lv.clear();
  }
  if ((na.set = isSet(a))) {
    cloud::unum(a, "at", na.at); size_t i = cloud::valueAt(a, "events"); std::string it;
    while (i != std::string::npos && na.events.size() < 16 && cloud::nextItem(a, i, it)) {
      Event e; e.all = cloud::num(it, "all", v) && v == 1; e.n = cloud::str(it, "n"); if (e.n.size() > 160) continue;
      for (char &ch : e.n) if ((uint8_t)ch < 32) ch = ' ';
      if (e.all) { e.d = parseDay(cloud::str(it, "d")); e.de = parseDay(cloud::str(it, "de")); if (!e.d) continue; if (e.de <= e.d) e.de = e.d + 1; }
      else { if (!cloud::unum(it, "t", e.t) || !e.t) continue; if (!cloud::unum(it, "e", e.e) || e.e < e.t) e.e = e.t; }
      na.events.push_back(e);
    }
  }
  claude = nc; github = ng; cal = na; known = true; return true;
}

inline std::string path() { hal::Storage *s = hal::board().storage; return s ? std::string(s->root()) + "/widgets.json" : ""; }
inline void load() {
  loaded = true; FILE *f = fopen(path().c_str(), "rb"); if (!f) return;
  std::string s; char b[512]; size_t n; while (s.size() < MAX + 32 && (n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
  fclose(f); size_t nl = s.find('\n'); if (nl != std::string::npos && parse(s.substr(nl + 1))) asked = (uint32_t)strtoul(s.c_str(), nullptr, 10);
}
inline void save(const std::string &j) {
  std::string p = path(), t = p + ".tmp"; if (p.empty()) return; FILE *f = fopen(t.c_str(), "wb"); if (!f) return;
  bool ok = fprintf(f, "%lu\n", (unsigned long)asked) > 0 && fwrite(j.data(), 1, j.size(), f) == j.size(); ok = !fclose(f) && ok;
  if (ok) { remove(p.c_str()); rename(t.c_str(), p.c_str()); } else remove(t.c_str());
}

// ---- asking: when the copy here is a quarter of an hour old, and not again for five minutes after no answer ----
inline void check(bool force = false) {
  if (!cloud::on()) return; if (!loaded) load();
  if (!force && triedMs && hal::ms() - triedMs < RETRY_MS) return;
  uint32_t t = now(); if (force || !asked || t < asked || t - asked >= EVERY_S) want = true;
}
inline void service() {
  if (!want || !cloud::http || !cloud::on()) return;
  want = false; triedMs = hal::ms() | 1; std::string out; int code = cloud::http("GET", cloud::url + "/v1/widgets", cloud::key, "", out);
  if (code != 200 || out.size() > MAX || !parse(out)) { err = "widgets " + std::to_string(code); return; }
  err.clear(); asked = now(); save(out); changed = true;
}

// ---- what to say of it ----
inline std::string ago(uint32_t at) {   // "just now", "12 min ago", "3 h ago", "2 days ago"
  uint32_t t = now(), s = at && t > at ? t - at : 0; if (!at) return "";
  if (s < 120) return "just now"; if (s < 3600) return std::to_string(s / 60) + " min ago";
  if (s < 86400) return std::to_string(s / 3600) + " h ago"; int d = s / 86400; return std::to_string(d) + (d == 1 ? " day ago" : " days ago");
}
// The event to show: the first timed one not over, else (none today) an all-day one of today, else what comes first.
// more: how many others there still are on that event's day.
enum When { NOTHING, NOW, SOON, ALLDAY, LATER };   // running; later today; all of today; on another day
struct Next { When when = NOTHING; const Event *ev = nullptr, *after = nullptr; int day = 0, more = 0; };   // after: the one that follows it that day
inline Next next() {
  Next r; uint32_t t = now(); int td = today(); const Event *run = nullptr, *soon = nullptr, *all = nullptr, *later = nullptr; int ld = 0;
  auto over = [&](const Event &e) { return e.all ? e.de <= td : e.e > e.t ? e.e <= t : e.t + 60 <= t; };
  auto firstDay = [&](const Event &e) { int d = e.all ? e.d : dayOf(e.t); return d < td ? td : d; };
  for (auto &e : cal.events) {
    if (over(e)) continue; int d = firstDay(e);
    if (d == td) { if (e.all) { if (!all) all = &e; } else if (e.t <= t) { if (!run || e.t > run->t) run = &e; } else if (!soon || e.t < soon->t) soon = &e; }
    else if (!later || d < ld || (d == ld && later->all && !e.all) || (d == ld && later->all == e.all && e.t < later->t)) { later = &e; ld = d; }
  }
  bool gone = soon && soon->t - t <= 15 * 60;   // the next one is about to start: it matters more than the one still running
  if (run && !gone) { r.when = NOW; r.ev = run; } else if (soon) { r.when = SOON; r.ev = soon; } else if (all) { r.when = ALLDAY; r.ev = all; } else if (later) { r.when = LATER; r.ev = later; }
  if (!r.ev) return r;
  r.day = firstDay(*r.ev);
  for (auto &e : cal.events) if (&e != r.ev && !over(e) && firstDay(e) == r.day) {
    r.more++;   // what has not begun first, soonest first; then what is running or lasts all day
    auto rank = [&](const Event &v) { return v.all ? UINT32_MAX : v.t > t ? v.t : UINT32_MAX - 1; };
    if (!r.after || rank(e) < rank(*r.after)) r.after = &e;
  }
  return r;
}

}  // namespace widgets
