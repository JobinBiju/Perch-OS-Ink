#pragma once
// The cards of Home's second screenful, drawn from sys/widgets.h: Claude usage, the GitHub contribution calendar and the
// next calendar event. They show and are not tapped. Upright each is 432 wide; sideways usage and event are 260.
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
  using widgets::claude; bool p = portrait(); card(r); int in = p ? 22 : 20, x0 = r.x + in, x1 = r.x + r.w - in, w = x1 - x0;
  text(F16S, x0, r.y + 22, "CLAUDE USAGE", LEFT, BLACK, 1);
  std::string no = missing(claude.set, claude.at); if (!no.empty()) { text(F22, r.x + r.w / 2, r.y + r.h / 2 + 6, no, CENTER); return; }
  std::string age = widgets::ago(claude.at); bool old = older(claude.at, 1);
  if (p) text(old ? F20S : F20, x1, r.y + 22, age, RIGHT);
  else { size_t a = age.find(" ago"); if (!old && a != std::string::npos) age.erase(a); if (width(F16S, "CLAUDE USAGE", 1) + width(F16S, caps(age), 1) + 8 > w && a != std::string::npos) age.erase(std::min(a, age.size())); text(F16S, x1, r.y + 22, caps(age), RIGHT, BLACK, 1); }
  for (int i = 0; i < 2; i++) {
    int pct = i ? claude.w : claude.s, cy = r.y + (p ? 52 : 50) + i * (p ? 52 : 70); uint32_t at = i ? claude.wr : claude.sr, t = widgets::now(); bool reset = at && at <= t;   // a window that has started afresh since the reading: what is used of it now is not known
    std::string when = reset ? (p ? "Reset since last reading" : "Reset since reading") : pct < 0 ? "No reading" : !at ? "" : "Resets " + (widgets::dayOf(at) == widgets::today() || at - t < 12 * 3600 ? clockAt(widgets::minuteOf(at)) : std::string(WDAYS[widgets::wdayOf(widgets::dayOf(at))], 3));
    char b[8]; snprintf(b, sizeof b, "%d%%", pct); const char *name = i ? "Week" : "Session"; if (reset || pct < 0) b[0] = 0;
    int lw = text(F22S, x0, cy, name), bh = p ? 12 : 10, by = cy + (p ? 18 : 16);
    if (p) { text(F22B, x0 + lw + 12, cy, b); text(F20, x1, cy, when, RIGHT); } else { text(F22B, x1, cy, b, RIGHT); text(F20, x0, cy + 42, when); }
    outline(x0, by, w, bh, bh / 2); if (b[0] && pct > 0) fillRound(x0, by, std::max(bh, w * pct / 100), bh, bh / 2);
  }
}

// ---- GitHub: a box a day, a column a week from Sunday down, this week last; the fuller the box the busier the day ----
// 16 px boxes 4 apart. The panel has no greys here, so a level is a pattern of 2 px dots: none, dots, a checker, ink with
// holes, ink. Nothing finer: single pixels blur into each other on the glass.
inline void dayBox(int x, int y, int level) {
  outline(x, y, 16, 16, 0, 1); if (level <= 0) return;
  auto on = [](int v) { return (v & 3) == 0 || (v & 3) == 3; };
  for (int j = 1; j < 15; j++) for (int i = 1; i < 15; i++) if (level >= 4 || (level == 1 ? on(i) && on(j) : level == 2 ? on(i) == on(j) : !(on(i) && on(j)))) cv.set(x + i, y + j, BLACK);
}
inline void githubCard(const Rect &r) {
  using widgets::github; bool p = portrait(); card(r); int x0 = r.x + 22, x1 = r.x + r.w - 22;
  text(F16S, x0, r.y + 20, "GITHUB", LEFT, BLACK, 1);
  std::string no = missing(github.set, github.at); if (no.empty() && github.lv.empty()) no = "Waiting for data";
  if (!no.empty()) { text(F22, r.x + r.w / 2, r.y + r.h / 2 + 6, no, CENTER); return; }
  int td = widgets::today(); std::string s = std::to_string(github.streak) + "-day streak";
  if (older(github.at, 24) || github.end < td - 1) text(F20S, x1, r.y + 20, "Updated " + widgets::ago(github.at), RIGHT);   // today's count and the streak are not known any more
  else text(F20, x1, r.y + 20, github.end >= td ? std::to_string(github.today) + " today" + (github.streak ? DOT + s : "") : s, RIGHT);
  int weeks = p ? 19 : 24, gx = r.x + (r.w - (weeks * 20 - 4)) / 2, gy = r.y + 56, first = github.end - widgets::wdayOf(github.end) - (weeks - 1) * 7, was = 0, free = 0;
  for (int c = 0; c < weeks; c++) {
    int y, m, d; widgets::civil(first + c * 7, y, m, d); int x = gx + c * 20;
    if (c && m != was) { std::string l = caps(std::string(MONTHS[m - 1], 3)); int lw = width(F16S, l, 1); if (x >= free && x + lw <= gx + weeks * 20 - 4) { text(F16S, x, r.y + 42, l, LEFT, BLACK, 1); free = x + lw + 6; } }
    was = m;
    for (int k = 0; k < 7; k++) {
      int day = first + c * 7 + k, i = (int)github.lv.size() - 1 - (github.end - day); if (day > github.end || i < 0) continue;
      dayBox(x, gy + k * 20, github.lv[i] - '0');
    }
  }
}

// ---- the next event ----
inline std::string inTime(uint32_t t) { int m = (int)((t - widgets::now() + 59) / 60); return m < 60 ? "in " + std::to_string(m) + " min" : "in " + std::to_string(m / 60) + " h"; }
inline std::string span(const widgets::Event &e) {   // "11:00 – 11:45"; in 12-hour time AM or PM is said once when both ends share it
  if (e.all) return "All day"; int a = widgets::minuteOf(e.t), b = widgets::minuteOf(e.e); if (e.e <= e.t) return clockAt(a);
  return clockAt(a, a / 720 != b / 720) + " \xE2\x80\x93 " + clockAt(b);
}
inline void eventCard(const Rect &r) {
  using namespace widgets; bool p = portrait(); card(r); int td = widgets::today(), y, m, d; civil(td, y, m, d); const char *wd = WDAYS[wdayOf(td)];
  int x = p ? r.x + 104 : r.x + 20, x1 = r.x + r.w - (p ? 22 : 20), w = x1 - x;
  if (p) { fillRound(r.x + 16, r.y + 16, 72, 72, 12); text(F16S, r.x + 52, r.y + 36, caps(std::string(wd, 3)), CENTER, WHITE, 1); text(F28B, r.x + 52, r.y + 64, std::to_string(d), CENTER, WHITE); }
  else text(F16S, x, r.y + 22, caps(std::string(wd, 3) + " " + std::to_string(d) + " " + std::string(MONTHS[m - 1], 3)), LEFT, BLACK, 1);
  std::string no = missing(cal.set, cal.at);
  if (!no.empty()) { if (p) { text(F16S, x, r.y + 28, "CALENDAR", LEFT, BLACK, 1); text(F22, x, r.y + 58, no); } else text(F22, r.x + r.w / 2, r.y + r.h / 2 + 6, no, CENTER); return; }
  Next n = widgets::next(); bool old = older(cal.at, 6); std::string upd = "pdated " + ago(cal.at);
  if (!n.ev) {
    if (p) { text(F16S, x, r.y + 28, "CALENDAR", LEFT, BLACK, 1); text(F24S, x, r.y + 54, "Nothing coming up"); text(F20, x, r.y + 82, old ? "U" + upd : "No events in the next 7 days"); }
    else { text(F22S, x, r.y + 54, "Nothing coming up"); if (old) text(F20, x, r.y + 82, "U" + upd); else { text(F20, x, r.y + 82, "No events in the"); text(F20, x, r.y + 106, "next 7 days"); } }
    return;
  }
  const widgets::Event &e = *n.ev; bool tomorrow = n.day == td + 1; std::string day = n.day == td ? "today" : tomorrow ? "tomorrow" : WDAYS[wdayOf(n.day)], title = e.n.empty() ? "Busy" : e.n;
  if (p) {
    std::string cap = n.when == NOW ? "Now" DOT "until " + (dayOf(e.e) == td ? clockAt(minuteOf(e.e)) : std::string(WDAYS[wdayOf(dayOf(e.e))])) : n.when == SOON ? "Next" DOT + inTime(e.t) : n.when == ALLDAY ? "Today" DOT "all day" : day;
    std::string det = n.when == NOW ? "Started " + (dayOf(e.t) == td ? clockAt(minuteOf(e.t)) : std::string(WDAYS[wdayOf(dayOf(e.t))])) : span(e);
    det += old ? DOT "u" + upd : !n.more ? "" : n.day == td ? DOT + std::to_string(n.more) + " more today" : DOT + std::to_string(n.more + 1) + " events " + day;
    if (n.day == td && width(F20, det) > w && !old && n.more) det.erase(det.size() - 6);   // " today" goes first
    text(F16S, x, r.y + 28, caps(cap), LEFT, BLACK, 1); text(F24S, x, r.y + 54, fit(F24S, title, w)); text(F20, x, r.y + 82, fit(F20, det, w)); return;
  }
  text(F22S, x, r.y + 54, e.all ? "All day" : clockAt(minuteOf(e.t)));
  text(F20, x1, r.y + 54, n.when == NOW ? "until " + clockAt(minuteOf(e.e), false) : n.when == SOON ? inTime(e.t) : n.when == LATER && !tomorrow ? day.substr(0, 3) : day, RIGHT);
  std::string l[2]; int k = wrap(F22S, title, w, 2, l); for (int i = 0; i < k; i++) text(F22S, x, r.y + 82 + i * 28, l[i]);
  if (old || n.after) rule(x, r.y + 132, w);
  if (old) text(F20, x, r.y + 158, "U" + upd);
  else if (n.after) {
    int rw = n.more > 1 ? text(F20, x1, r.y + 158, "+" + std::to_string(n.more - 1), RIGHT) + 12 : 0, tw = text(F20, x, r.y + 158, n.after->all ? "All day" : clockAt(minuteOf(n.after->t))) + 12;
    text(F20, x + tw, r.y + 158, fit(F20, n.after->n.empty() ? "Busy" : n.after->n, w - tw - rw));
  }
}
#undef DOT

}  // namespace home
