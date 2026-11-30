#pragma once
// Home: the resting screen. Clock and date, a weather card, a continue-reading card and the four app tiles.
// Mono, so the clock ticks over by partial refresh once a minute.
#include "../ui/ui.h"

namespace home {
using namespace ui;

struct App { const char *name, *icon; };
static const App APPS[] = {{"Books", IC_BOOK_OPEN}, {"Weather", IC_CLOUD_SUN}, {"Spotify", IC_MUSIC}, {"Settings", IC_SETTINGS}};
static constexpr int NAPPS = 4;
Screen *target[NAPPS];        // the screen each tile opens; null until that app exists
Screen *weatherTarget;        // the weather card opens the same screen as its tile
void (*openLastBook)();       // the continue-reading card; set by the reader
static const char *const WDAYS[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const WDAYS3[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *const MONTHS[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};

// WMO weather code to a line icon
inline const char *weatherIcon(int code) {
  if (code == 0) return IC_SUN;
  if (code <= 2) return IC_CLOUD_SUN;
  if (code == 3) return IC_CLOUD;
  if (code == 45 || code == 48) return IC_CLOUD_FOG;
  if (code >= 51 && code <= 57) return IC_CLOUD_DRIZZLE;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return IC_CLOUD_SNOW;
  if (code >= 95) return IC_CLOUD_LIGHTNING;
  return IC_CLOUD_RAIN;
}
inline int shownTemp(int celsius) { return cfg.fahrenheit ? (celsius * 9 + (celsius < 0 ? -2 : 2)) / 5 + 32 : celsius; }

// Layout. Portrait, top to bottom: the status bar; the clock and date, centred; a rule; the weather, its temperature
// over a labelled table; a rule; one compact line for the book being read (small cover, title, author, chapter and
// percent over a bar); a rule; three equal keys for Books, Spotify and Settings. Landscape sets the same pieces with
// the clock on the left and the weather beside it. The focused key, when the buttons are in use, is drawn inverted.
static const int KEYS[] = {0, 2, 3};   // Books, Spotify, Settings (the weather opens from its own lines)
static constexpr int NKEYS = 3;
inline int inkLeft(const Font &f, char c) { for (int i = 0; i < f.n; i++) if (f.g[i].code == (uint16_t)c) return f.g[i].dx; return 0; }

struct Home : Paged {
  // items, in focus order: weather, the book, then the keys
  int count() override { return 2 + NKEYS; }
  int perPage() override { return 2 + NKEYS; }
  // portrait: the clock fills the measure in 24-hour mode; with AM or PM after it, a size down
  const Font &clockFont() { return !portrait() ? F184M : cfg.h24 ? F168M : F144M; }
  int capTop() { return portrait() ? 76 : 150 - clockFont().cap / 2; }
  int baseLine() { return capTop() + clockFont().cap; }
  int rule() { return baseLine() + 44; }   // portrait: the heavy rule under the clock
  Rect keys() { return portrait() ? Rect{24, 700, 432, 76} : Rect{24, 416, 752, 56}; }
  Rect slot(int k) override {
    bool p = portrait();
    if (k == 0) return p ? Rect{24, rule() + 44, 432, 92} : Rect{528, capTop(), 248, baseLine() - capTop()};
    if (k == 1) return p ? Rect{24, rule() + 44 + 92 + 80, 432, 700 - 44 - (rule() + 44 + 92 + 80)} : Rect{24, baseLine() + 36, 752, 128};
    Rect b = keys(); int i = k - 2; return {b.x + b.w * i / NKEYS, b.y, b.w / NKEYS, b.h};
  }
  Rect focusRect(int k) override { Rect r = slot(k); return k < 2 ? Rect{r.x - 8, r.y - 8, r.w + 16, r.h + 16} : Rect{0, 0, 0, 0}; }   // keys show focus by inverting
  void activate(int i) override {
    if (i == 0) { if (weatherTarget) push(weatherTarget); }
    else if (i == 1) { if (last.valid && openLastBook) openLastBook(); else if (target[0]) push(target[0]); }
    else if (target[KEYS[i - 2]]) push(target[KEYS[i - 2]]);
  }

  void weather(const Rect &r) {   // the temperature with its sky, then rows of small tracked labels with figures set right
    bool p = portrait(); char b[48]; int x0 = r.x, x1 = r.x + r.w;
    if (!wx.valid) { text(F22M, x0, r.y + 20, "Weather appears once Wi-Fi is set up"); return; }
    snprintf(b, sizeof b, "%d°", shownTemp(wx.temp));
    int tw = cv.text(F52M, x0, r.y + F52M.cap, b); icon(IC44, x0 + tw + 14 + 22, r.y + F52M.cap / 2, weatherIcon(wx.code));
    if (p) {   // quiet labels, heavier figures in two fixed columns: high and low on the temperature's line, the room below
      int c2 = x1, c1 = x1 - 116, y = r.y + F52M.cap / 2;
      auto cell = [&](int right, int cy, const char *label, const char *v) { int w = text(F24S, right, cy, v, RIGHT); text(F20M, right - w - 8, cy + 1, label, RIGHT, BLACK, 2); };
      snprintf(b, sizeof b, "%d°", shownTemp(wx.hi)); cell(c1, y, "H", b); snprintf(b, sizeof b, "%d°", shownTemp(wx.lo)); cell(c2, y, "L", b);
      y = r.y + r.h - 12; std::string u = wx.cond; for (auto &c : u) if (c >= 'a' && c <= 'z') c -= 32;
      if (st.envValid) { float t = cfg.fahrenheit ? st.inTemp * 9 / 5 + 32 : st.inTemp;
        snprintf(b, sizeof b, "%.1f°", t); cell(c1, y, "IN", b); snprintf(b, sizeof b, "%d%%", (int)(st.inHum + 0.5f)); cell(c2, y, "RH", b); }
      text(F20M, x0, y + 1, fit(F20M, u, c1 - 150 - x0), LEFT, BLACK, 2);
      return;
    }
    if (!p && width(F22M, wx.cond) <= r.w - tw - 90) text(F22M, x1, r.y + F52M.cap / 2, wx.cond, RIGHT);   // landscape: the sky in words only if it fits
    int rows = 2 + (st.envValid ? 1 : 0), y = r.y + r.h - 8 - (rows - 1) * (p ? 34 : 30);
    auto row = [&](const char *label, const std::string &v) { caption(x0, y, label); text(F22M, x1, y, v, RIGHT); y += p ? 34 : 30; };
    snprintf(b, sizeof b, "%d°", shownTemp(wx.hi)); row("HIGH", b);
    snprintf(b, sizeof b, "%d°", shownTemp(wx.lo)); row("LOW", b);
    if (st.envValid) { float t = cfg.fahrenheit ? st.inTemp * 9 / 5 + 32 : st.inTemp; snprintf(b, sizeof b, "%.1f° · %d%% RH", t, (int)(st.inHum + 0.5f)); row("INSIDE", b); }
  }
  void book(const Rect &r) {   // one compact line: the small cover, then the book and how far
    char b[48];
    if (portrait() && last.valid) {   // the cover and the book's lines over one full-width progress rule with a tick a chapter
      int by = r.y + r.h - 5, chh = r.h - 28, cw = chh * 2 / 3, tx = r.x + cw + 20, tw = r.x + r.w - tx;
      Rect c{r.x, r.y, cw, chh}; if (!coverImage(c, last.path, 2, 0)) cover(c, last.title, F22B, last.path);
      text(F20M, tx, r.y + 9, "CONTINUE READING", LEFT, BLACK, 2);
      std::string lines[2]; int n = wrap(RD32, last.title, tw, 2, lines);
      for (int i = 0; i < n; i++) text(RD32, tx, r.y + 46 + i * 36, lines[i]);
      if (!last.author.empty()) text(RD22I, tx, r.y + 46 + n * 36 - 4, fit(RD22I, last.author, tw));
      if (last.chapters > 0) snprintf(b, sizeof b, "CHAPTER %d OF %d", last.chapter, last.chapters); else snprintf(b, sizeof b, "CHAPTER %d", last.chapter);
      text(F20M, tx, r.y + chh - 9, b, LEFT, BLACK, 2); snprintf(b, sizeof b, "%d%%", last.pct); text(F24S, r.x + r.w, r.y + chh - 10, b, RIGHT);
      fill(r.x, by, r.w, 1); int f = r.w * std::max(0, std::min(100, last.pct)) / 100; if (f > 0) fill(r.x, by - 4, std::max(f, 6), 8);
      for (int i = 1; i < last.chapters && last.chapters <= 60; i++) { int x = r.x + r.w * i / last.chapters; fill(x, by - 6, 1, 13, x < r.x + f ? WHITE : BLACK); }
      return;
    } int ch = r.h, cw = ch * 2 / 3, tx = r.x + cw + 20, tw = r.x + r.w - tx;
    if (!last.valid) {
      icon(IC44, r.x + cw / 2, r.y + ch / 2, IC_BOOK_OPEN); caption(tx, r.y + 14, "NOTHING OPEN YET");
      text(RD26B, tx, r.y + 52, "Choose a book in Books"); return;
    }
    Rect c{r.x, r.y, cw, ch}; if (!coverImage(c, last.path, 2, 3)) cover(c, last.title, F22B, last.path);
    caption(tx, r.y + 10, "CONTINUE READING");
    text(RD26B, tx, r.y + 44, fit(RD26B, last.title, tw));
    if (!last.author.empty()) text(F22M, tx, r.y + 74, fit(F22M, last.author, tw));
    int by = r.y + r.h - 3;
    if (last.chapters > 0) snprintf(b, sizeof b, "Chapter %d of %d", last.chapter, last.chapters); else snprintf(b, sizeof b, "Chapter %d", last.chapter);
    { std::string u = b; for (auto &c : u) if (c >= 'a' && c <= 'z') c -= 32; caption(tx, by - 24, u.c_str()); }
    snprintf(b, sizeof b, "%d%%", last.pct); caption(tx + tw, by - 24, b, RIGHT);
    fill(tx, by, tw, 1); int f = tw * std::max(0, std::min(100, last.pct)) / 100; if (f > 0) { fill(tx, by - 4, std::max(f, 6), 8); fill(tx + std::max(f, 6), by - 8, 2, 16); }
  }
  void status(int right, int cy) {   // landscape: Wi-Fi, and the battery drawn at its level; the figure only when it is low
    char b[8]; int x = right, bw = 30, bh = 14;
    outline(x - bw - 3, cy - bh / 2, bw, bh, 3, 2); fill(x - 3, cy - 3, 3, 6);
    int fw = (bw - 8) * std::max(0, std::min(100, st.batPct)) / 100; if (fw > 0) fill(x - bw + 1, cy - bh / 2 + 4, fw, bh - 8);
    x -= bw + 3 + 10; if (st.batPct <= 20 && !st.external) { snprintf(b, sizeof b, "%d%%", st.batPct); x -= text(F20M, x, cy, b, RIGHT) + 10; }
    icon(IC22, x - 11, cy, cfg.airplane ? IC_PLANE : st.wifi && cfg.wifiOn ? IC_WIFI : IC_WIFI_OFF);
  }
  void draw() override {
    bool p = portrait(); char d[48];
    cv.clear(); if (p) statusBar(false); else status(W() - 24, 28);
    {   // the clock, medium weight, with AM or PM after it on the same baseline (none in 24-hour mode); centred in portrait
      const Font &f = clockFont(); std::string t = timeText(); const char *ap = cfg.h24 ? "" : st.hour < 12 ? "AM" : "PM";
      int tr = -3, x = 24 - inkLeft(f, t[0]);   // hung so the first figure's ink sits on the margin
      if (p && !*ap && t.size() > 1) { int ink = cv.textWidth(f, t.c_str(), 0) - 2 * inkLeft(f, t[0]); tr = std::max(-8, std::min(6, (W() - 48 - ink) / (int)(t.size() - 1))); }   // portrait: tracked to end on the right margin
      int tw = cv.textWidth(f, t.c_str(), tr);
      cv.text(f, x, baseLine(), t.c_str(), BLACK, LEFT, tr); if (*ap) cv.text(F32S, x + tw + 12, baseLine(), ap);
    }
    if (p) { snprintf(d, sizeof d, "%s %d %s", WDAYS[st.wday % 7], st.day, MONTHS[(st.month + 11) % 12]); std::string u = d; for (auto &c : u) if (c >= 'a' && c <= 'z') c -= 32; caption(24, SB_H / 2, u.c_str()); }
    else {   // the dated line: day, date and place, tracked
      snprintf(d, sizeof d, "%s %d %s · %s", WDAYS[st.wday % 7], st.day, MONTHS[(st.month + 11) % 12], cfg.city);
      std::string u = d; for (auto &c : u) if (c >= 'a' && c <= 'z') c -= 32; caption(24, 28, u.c_str());
    }
    Rect wr = slot(0), br = slot(1), kb = keys();
    if (p) { fill(24, rule(), W() - 48, 3); fill(24, br.y - 40, W() - 48, 1); } else fill(24, br.y - 18, W() - 48, 2);
    weather(wr); book(br);
    fill(kb.x, kb.y, kb.w, p ? 3 : 1);
    for (int i = 0; i < NKEYS; i++) {   // equal cells between hairlines; the focused one inverted
      Rect r = slot(2 + i); const char *name = APPS[KEYS[i]].name; bool on = focus == 2 + i; Ink k = on ? WHITE : BLACK;
      std::string u = name; for (auto &c : u) if (c >= 'a' && c <= 'z') c -= 32;
      if (on) fill(r.x, r.y + 1, r.w, r.h - 1); else if (i) { if (p) fill(r.x, r.y, 1, r.h); else fill(r.x, r.y + 20, 1, r.h - 40); }
      if (p) caption(r.x + r.w / 2, r.y + r.h / 2, u.c_str(), CENTER, k);   // three equal cells of small capitals
      else { int lw = width(F20S, u, 2); int gx = r.x + (r.w - 28 - 12 - lw) / 2; icon(IC28, gx + 14, r.y + r.h / 2, APPS[KEYS[i]].icon, k); caption(gx + 40, r.y + r.h / 2, u.c_str(), LEFT, k); }
    }
    drawPaging();
  }
};

}  // namespace home
