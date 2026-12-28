#pragma once
// The cards of Home's second screenful, drawn from sys/widgets.h: Claude usage, the GitHub contribution calendar and the
// next calendar event. They show and are not tapped. Upright they are 432 wide, one under
// another; sideways usage and GitHub share a column of 316 and the event has a tall card beside it.
#include "../ui/ui.h"
#include "../sys/widgets.h"

namespace home {
using namespace ui;
static const char *const WDAYS[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const MONTHS[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
#define DOT " \xC2\xB7 "

inline std::string caps(std::string s) { for (char &c : s) if (c >= 'a' && c <= 'z') c -= 32; return s; }
inline std::string clockAt(int minute, bool ampm = true) {   // as the clock setting has it: "16:30", "4:30 PM"
  char b[16]; int h = minute / 60; snprintf(b, sizeof b, "%d:%02d%s", cfg.h24 ? h : h % 12 ? h % 12 : 12, minute % 60, cfg.h24 || !ampm ? "" : h < 12 ? " AM" : " PM"); return b;
}
// why a card has nothing to show, or "" when it has
inline std::string missing(bool set, uint32_t at) {
  if (!widgets::loaded) widgets::load();
  if (cloud::on() && !widgets::known) return "Not loaded yet";
  return !set || !cloud::on() ? "Set up in the portal" : !at ? "Waiting for data" : "";
}
inline bool older(uint32_t at, int hours) { uint32_t t = widgets::now(); return t > at && t - at >= (uint32_t)hours * 3600; }

// ---- Claude usage: the five-hour session and the week, how much is used and when each starts afresh ----
inline void usageCard(const Rect &r) {
  using widgets::claude; bool p = portrait(); card(r); int in = p ? 22 : 20, x0 = r.x + in, x1 = r.x + r.w - in, w = x1 - x0, top = r.y + (p ? 22 : 30);
  text(F16S, x0, top, "CLAUDE USAGE", LEFT, BLACK, 1);
  std::string no = missing(claude.set, claude.at); if (!no.empty()) { text(F22, r.x + r.w / 2, r.y + r.h / 2 + (p ? 6 : 10), no, CENTER); return; }
  text(older(claude.at, 1) ? F20S : F20, x1, top, widgets::ago(claude.at), RIGHT);
  for (int i = 0; i < 2; i++) {
    int pct = i ? claude.w : claude.s, cy = r.y + (p ? 52 : 66) + i * (p ? 52 : 54); uint32_t at = i ? claude.wr : claude.sr, t = widgets::now(); bool reset = at && at <= t;   // a window that has started afresh since the reading: what is used of it now is not known
    std::string when = reset ? (p ? "Reset since last reading" : "Reset since then") : pct < 0 ? "No reading" : !at ? "" : (p ? "Resets " : "") + (widgets::dayOf(at) == widgets::today() || at - t < 12 * 3600 ? clockAt(widgets::minuteOf(at)) : std::string(WDAYS[widgets::wdayOf(widgets::dayOf(at))], 3));
    char b[8]; snprintf(b, sizeof b, "%d%%", pct); if (reset || pct < 0) b[0] = 0;
    int lw = text(F22S, x0, cy, i ? "Week" : "Session"), by = cy + 18;
    text(F22B, x0 + lw + 12, cy, b); text(F20, x1, cy, when, RIGHT);
    outline(x0, by, w, 12, 6); if (b[0] && pct > 0) fillRound(x0, by, std::max(12, w * pct / 100), 12, 6);
  }
}

// ---- GitHub: a box a day, a column a week from Sunday down, this week last; the fuller the box the busier the day ----
// Boxes 4 apart, 16 px upright and 12 sideways. The panel has no greys here, so a level is a pattern of 2 px dots: none, dots, a checker, ink with
// holes, ink. Nothing finer: single pixels blur into each other on the glass.
inline void dayBox(int x, int y, int size, int level) {
  outline(x, y, size, size, 0, 1); if (level <= 0) return; bool big = size == 16;
  auto dot = [&](int v) { return big ? (v & 3) == 0 || (v & 3) == 3 : v == 2 || v == 3 || v == 8 || v == 9; };   // where the dots, and the holes, are
  auto half = [&](int v) { return big ? dot(v) : (((v - 1) / 2) & 1) == 0; };                                   // the checker's squares
  for (int j = 1; j < size - 1; j++) for (int i = 1; i < size - 1; i++) if (level >= 4 || (level == 1 ? dot(i) && dot(j) : level == 2 ? half(i) == half(j) : !(dot(i) && dot(j)))) cv.set(x + i, y + j, BLACK);
}
inline void githubCard(const Rect &r) {
  using widgets::github; bool p = portrait(); card(r); int in = p ? 22 : 20, x0 = r.x + in, x1 = r.x + r.w - in, top = r.y + (p ? 20 : 30);
  text(F16S, x0, top, "GITHUB", LEFT, BLACK, 1);
  std::string no = missing(github.set, github.at); if (no.empty() && github.lv.empty()) no = "Waiting for data";
  if (!no.empty()) { text(F22, r.x + r.w / 2, r.y + r.h / 2 + (p ? 6 : 10), no, CENTER); return; }
  int td = widgets::today(); std::string s = std::to_string(github.streak) + "-day streak";
  if (older(github.at, 24) || github.end < td - 1) text(F20S, x1, top, "Updated " + widgets::ago(github.at), RIGHT);   // today's count and the streak are not known any more
  else text(F20, x1, top, !p && github.streak > 1 ? s : github.end >= td ? std::to_string(github.today) + " today" + (p && github.streak ? DOT + s : "") : s, RIGHT);   // sideways there is room for one: the streak, as today is the grid's last box
  int weeks = p ? 19 : 17, size = p ? 16 : 12, step = size + 4, wide = weeks * step - 4, gx = r.x + (r.w - wide) / 2, gy = r.y + (p ? 56 : 76), my = r.y + (p ? 42 : 60), first = github.end - widgets::wdayOf(github.end) - (weeks - 1) * 7, was = 0, free = 0;
  for (int c = 0; c < weeks; c++) {
    int y, m, d; widgets::civil(first + c * 7, y, m, d); int x = gx + c * step;
    if (c && m != was) { std::string l = caps(std::string(MONTHS[m - 1], 3)); int lw = width(F16S, l, 1); if (x >= free && x + lw <= gx + wide) { text(F16S, x, my, l, LEFT, BLACK, 1); free = x + lw + 6; } }
    was = m;
    for (int k = 0; k < 7; k++) {
      int day = first + c * 7 + k, i = (int)github.lv.size() - 1 - (github.end - day); if (day > github.end || i < 0) continue;
      dayBox(x, gy + k * step, size, github.lv[i] - '0');
    }
  }
}

// ---- the next event ----
inline std::string inTime(uint32_t t) { int m = (int)((t - widgets::now() + 59) / 60); return m < 60 ? "in " + std::to_string(m) + " min" : "in " + std::to_string(m / 60) + " h"; }
inline std::string span(const widgets::Event &e) {   // "11:00 – 11:45"; in 12-hour time AM or PM is said once when both ends share it
  if (e.all) return "All day"; int a = widgets::minuteOf(e.t), b = widgets::minuteOf(e.e); if (e.e <= e.t) return clockAt(a);
  return clockAt(a, a / 720 != b / 720) + " \xE2\x80\x93 " + clockAt(b);
}
inline std::string dayName(int day) { int td = widgets::today(); return day == td ? "today" : day == td + 1 ? "tomorrow" : WDAYS[widgets::wdayOf(day)]; }
inline std::string daysOff(int day) { int n = day - widgets::today(); return n < 2 ? dayName(day) : "in " + std::to_string(n) + " days"; }
// the day the card's date is of: the event's, so the two are read together; today's while there is no event
inline int cardDay(bool has, const widgets::Next &n) { return has && n.ev ? n.day : widgets::today(); }
// upright: that date on a tile, and beside it three lines
inline void eventCard(const Rect &r) {
  using namespace widgets; card(r); std::string no = missing(cal.set, cal.at); Next n = widgets::next();
  int td = widgets::today(), on = cardDay(no.empty(), n), y, m, d, x = r.x + 104, w = r.x + r.w - 22 - x; civil(on, y, m, d);
  auto lines = [&](const std::string &cap, const Font &f, const std::string &title, const std::string &detail) { text(F16S, x, r.y + 28, caps(cap), LEFT, BLACK, 1); text(f, x, r.y + 54, fit(f, title, w)); text(F20, x, r.y + 82, fit(F20, detail, w)); };
  fillRound(r.x + 16, r.y + 16, 72, 72, 12); text(F16S, r.x + 52, r.y + 36, caps(std::string(WDAYS[wdayOf(on)], 3)), CENTER, WHITE, 1); text(F28B, r.x + 52, r.y + 64, std::to_string(d), CENTER, WHITE);
  if (!no.empty()) { text(F16S, x, r.y + 28, "CALENDAR", LEFT, BLACK, 1); text(F22, x, r.y + 58, no); return; }
  bool old = older(cal.at, 6); std::string upd = "pdated " + ago(cal.at);
  if (!n.ev) { lines("Calendar", F24S, "Nothing coming up", old ? "U" + upd : "No events in the next 7 days"); return; }
  const widgets::Event &e = *n.ev;
  auto at = [&](uint32_t t) { return dayOf(t) == td ? clockAt(minuteOf(t)) : std::string(WDAYS[wdayOf(dayOf(t))]); };
  std::string cap = n.when == NOW ? "Now" DOT "until " + at(e.e) : n.when == SOON ? "Next" DOT + inTime(e.t) : n.when == ALLDAY ? "Today" DOT "all day" : daysOff(n.day), det = n.when == NOW ? "Started " + at(e.t) : span(e);
  det += old ? DOT "u" + upd : !n.more ? "" : n.day == td ? DOT + std::to_string(n.more) + " more today" : DOT + std::to_string(n.more) + " more";
  if (n.day == td && width(F20, det) > w && !old && n.more) det.erase(det.size() - 6);   // " today" goes first
  lines(cap, F24S, e.n.empty() ? "Busy" : e.n, det);
}
// sideways: a tall card, the event's date large at its head, the event in the middle and one quiet line at the foot
inline void eventTall(const Rect &r) {
  using namespace widgets; card(r); std::string no = missing(cal.set, cal.at); Next n = widgets::next();
  int td = widgets::today(), on = cardDay(no.empty(), n), y, m, d, x = r.x + 20, w = r.w - 40; civil(on, y, m, d);
  text(F16S, x, r.y + 30, caps(std::string(WDAYS[wdayOf(on)], 3)), LEFT, BLACK, 1); text(F52B, x, r.y + 74, std::to_string(d)); text(F20, x, r.y + 118, MONTHS[m - 1]);
  auto two = [&](const Font &f, const char *a, const char *b) { text(f, x, r.y + 176, a); text(f, x, r.y + 204, b); };
  if (!no.empty()) { std::string l[2]; int k = wrap(F22, no, no == "Set up in the portal" ? 120 : w, 2, l); two(F22, l[0].c_str(), k > 1 ? l[1].c_str() : ""); return; }
  bool old = older(cal.at, 6); std::string foot = "in the next 7 days", l[3];
  if (!n.ev) two(F22S, "Nothing", "coming up");
  else {
    const widgets::Event &e = *n.ev; std::string day = dayName(n.day);
    text(F22S, x, r.y + 176, n.when == NOW ? "Now" : e.all ? "All day" : clockAt(minuteOf(e.t)));
    text(F20, x, r.y + 202, n.when == NOW ? "until " + (dayOf(e.e) == td ? clockAt(minuteOf(e.e)) : std::string(WDAYS[wdayOf(dayOf(e.e))])) : n.when == SOON ? inTime(e.t) : daysOff(n.day));
    int k = wrap(F22S, e.n.empty() ? "Busy" : e.n, w, 3, l); for (int i = 0; i < k; i++) text(F22S, x, r.y + 240 + i * 28, l[i]);
    foot = n.more ? std::to_string(n.more) + " more " + (n.day > td + 1 ? "that day" : day) : "";
  }
  if (old) text(F20S, x, r.y + 362, fit(F20S, "Updated " + ago(cal.at), w)); else text(F20, x, r.y + 362, foot);
}
#undef DOT

}  // namespace home
