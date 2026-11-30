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
  const Font &clockFont() { return portrait() ? F144M : F184M; }
  int clockCy() { return portrait() ? 180 : 150; }
  int capTop() { return clockCy() - clockFont().cap / 2; }
  int baseLine() { return clockCy() + clockFont().cap / 2; }
  Rect keys() { return portrait() ? Rect{24, 700, 432, 76} : Rect{24, 416, 752, 56}; }
  Rect slot(int k) override {
    bool p = portrait();
    if (k == 0) return p ? Rect{24, 290, 432, 136} : Rect{528, capTop(), 248, baseLine() - capTop()};
    if (k == 1) return p ? Rect{24, 476, 432, 152} : Rect{24, baseLine() + 36, 752, 128};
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
    if (p) {   // the temperature and its sky; then the sky in words with high and low set right; then the room
      int cy = r.y + F52M.cap + 40, hx = x1; snprintf(b, sizeof b, "%d°", shownTemp(wx.lo)); hx -= text(F24M, hx, cy, b, RIGHT) + 6; hx -= caption(hx, cy, "L", RIGHT) + 18;
      snprintf(b, sizeof b, "%d°", shownTemp(wx.hi)); hx -= text(F24M, hx, cy, b, RIGHT) + 6; hx -= caption(hx, cy, "H", RIGHT);
      text(F24M, x0, cy, fit(F24M, wx.cond, hx - 16 - x0));
      if (st.envValid) { float t = cfg.fahrenheit ? st.inTemp * 9 / 5 + 32 : st.inTemp; int y = r.y + r.h - 14;
        caption(x0, y, "INSIDE"); snprintf(b, sizeof b, "%.1f°  ·  %d%% humidity", t, (int)(st.inHum + 0.5f)); text(F22M, x0 + 96, y, b); }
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
    char b[48]; int ch = r.h, cw = ch * 2 / 3, tx = r.x + cw + 20, tw = r.x + r.w - tx;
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
    text(F22M, tx, by - 22, b); snprintf(b, sizeof b, "%d%%", last.pct); text(F22M, tx + tw, by - 22, b, RIGHT);
    fill(tx, by, tw, 1); int f = tw * std::max(0, std::min(100, last.pct)) / 100; if (f > 0) fill(tx, by - 3, std::max(f, 6), 6);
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
      int tw = cv.textWidth(f, t.c_str(), -3), aw = *ap ? 12 + cv.textWidth(F32S, ap) : 0;
      int x = 24 - inkLeft(f, t[0]); (void)aw;   // hung so the first figure's ink sits on the margin
      cv.text(f, x, baseLine(), t.c_str(), BLACK, LEFT, -3); if (*ap) cv.text(F32S, x + tw + 12, baseLine(), ap);
    }
    if (p) { snprintf(d, sizeof d, "%s %d %s", WDAYS[st.wday % 7], st.day, MONTHS[(st.month + 11) % 12]); std::string u = d; for (auto &c : u) if (c >= 'a' && c <= 'z') c -= 32; caption(24, 88, u.c_str()); }
    else {   // the dated line: day, date and place, tracked
      snprintf(d, sizeof d, "%s %d %s · %s", WDAYS[st.wday % 7], st.day, MONTHS[(st.month + 11) % 12], cfg.city);
      std::string u = d; for (auto &c : u) if (c >= 'a' && c <= 'z') c -= 32; caption(24, 28, u.c_str());
    }
    Rect wr = slot(0), br = slot(1), kb = keys();
    if (p) { fill(24, 262, W() - 48, 3); fill(24, br.y - 24, W() - 48, 1); } else fill(24, br.y - 18, W() - 48, 2);
    weather(wr); book(br);
    fill(kb.x, kb.y, kb.w, p ? 1 : 1);
    for (int i = 0; i < NKEYS; i++) {   // equal cells between hairlines; the focused one inverted
      Rect r = slot(2 + i); const char *name = APPS[KEYS[i]].name; bool on = focus == 2 + i; Ink k = on ? WHITE : BLACK;
      std::string u = name; for (auto &c : u) if (c >= 'a' && c <= 'z') c -= 32;
      if (p) {   // text only, on one baseline: first set left, last set right
        Align al = i == 0 ? LEFT : i == NKEYS - 1 ? RIGHT : CENTER; int tx = i == 0 ? r.x : i == NKEYS - 1 ? r.x + r.w : r.x + r.w / 2, lw = width(F26M, name);
        if (on) { int bx = al == LEFT ? tx - 10 : al == RIGHT ? tx - lw - 10 : tx - lw / 2 - 10; fill(bx, r.y + 14, lw + 20, r.h - 28); }
        text(F26M, tx, r.y + r.h / 2, name, al, k); continue; }
      if (on) fill(r.x, r.y + 1, r.w, r.h - 1); else if (i) fill(r.x, r.y + 16, 1, r.h - 32);
      else { int lw = width(F20S, u, 2); int gx = r.x + (r.w - 28 - 12 - lw) / 2; icon(IC28, gx + 14, r.y + r.h / 2, APPS[KEYS[i]].icon, k); caption(gx + 40, r.y + r.h / 2, u.c_str(), LEFT, k); }
    }
    drawPaging();
  }
};

}  // namespace home
