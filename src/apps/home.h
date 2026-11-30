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

// Layout, landscape: a top band with the clock and date on the left and the weather on the right, set as open type and
// sharing the date's baseline; a full-width rule; then the book being read as the one solid black block, its cover
// bleeding to the edges, beside three plain keys. Portrait stacks the same pieces. Bold is kept for the time-of-day
// figures, the temperature and the book's title.
static const int KEYS[] = {0, 2, 3};   // Books, Spotify, Settings (the weather opens from its own lines)
static constexpr int NKEYS = 3;
inline int inkLeft(const Font &f, char c) { for (int i = 0; i < f.n; i++) if (f.g[i].code == (uint16_t)c) return f.g[i].dx; return 0; }

struct Home : Paged {
  // items, in focus order: weather, the book, then the keys
  int count() override { return 2 + NKEYS; }
  int perPage() override { return 2 + NKEYS; }
  int line() { return portrait() ? 226 : 236; }   // landscape: the weather's last line, which the clock band ends on
  Rect keys() { return portrait() ? Rect{24, 672, 432, 104} : Rect{528, 288, 248, 168}; }
  Rect slot(int k) override {
    bool p = portrait();
    if (k == 0) return p ? Rect{24, 276, 432, 104} : Rect{528, 80, 248, 172};
    if (k == 1) return p ? Rect{24, 400, 432, 248} : Rect{24, 288, 480, 168};
    Rect b = keys(); int i = k - 2;
    return p ? Rect{b.x + b.w * i / NKEYS, b.y, b.w / NKEYS, b.h} : Rect{b.x, b.y + b.h * i / NKEYS, b.w, b.h / NKEYS};
  }
  Rect focusRect(int k) override { Rect r = slot(k); return k == 1 ? Rect{r.x - 6, r.y - 6, r.w + 12, r.h + 12} : Rect{r.x + 2, r.y + 4, r.w - 4, r.h - 8}; }
  void activate(int i) override {
    if (i == 0) { if (weatherTarget) push(weatherTarget); }
    else if (i == 1) { if (last.valid && openLastBook) openLastBook(); else if (target[0]) push(target[0]); }
    else if (target[KEYS[i - 2]]) push(target[KEYS[i - 2]]);
  }

  void weather(const Rect &r) {   // now outside, then the place and the room, each figure labelled
    bool p = portrait(); char b[48]; int x0 = r.x, x1 = r.x + r.w, cy = r.y + 36, bot = p ? r.y + r.h - 18 : line();
    if (!wx.valid) { text(F22M, x0, cy, "Weather appears once Wi-Fi is set up"); return; }
    if (!p) {   // landscape: one left-aligned lockup on the column line, its top on the clock's figures
      icon(IC48, x0 + 24, r.y + 26, weatherIcon(wx.code)); snprintf(b, sizeof b, "%d°", shownTemp(wx.temp)); text(F52B, x0 + 60, r.y + 26, b);
      std::string l = std::string(cfg.city) + " · " + wx.cond; text(F22M, x0, r.y + 92, fit(F22M, l, r.w));
      snprintf(b, sizeof b, "High %d°  Low %d°", shownTemp(wx.hi), shownTemp(wx.lo)); text(F22M, x0, r.y + 124, b);
      if (st.envValid) { float t = cfg.fahrenheit ? st.inTemp * 9 / 5 + 32 : st.inTemp; snprintf(b, sizeof b, "Inside %.1f° · %d%% RH", t, (int)(st.inHum + 0.5f)); text(F22M, x0, bot, b); }
      return;
    }
    icon(IC44, x0 + 22, cy, weatherIcon(wx.code));
    snprintf(b, sizeof b, "%d°", shownTemp(wx.temp)); text(F44B, x0 + 56, cy, b);
    text(F22M, x1, cy - 13, wx.cond, RIGHT);
    snprintf(b, sizeof b, "%d° / %d°", shownTemp(wx.hi), shownTemp(wx.lo)); text(F22M, x1, cy + 14, b, RIGHT);
    text(F22M, x0, bot, fit(F22M, cfg.city, 120));
    if (st.envValid) {   // boards with a sensor show the room as well
      float t = cfg.fahrenheit ? st.inTemp * 9 / 5 + 32 : st.inTemp;
      snprintf(b, sizeof b, "%.1f°  %d%%", t, (int)(st.inHum + 0.5f)); int w = text(F22M, x1, bot, b, RIGHT);
      caption(x1 - w - 10, bot, "INSIDE", RIGHT);
    }
  }
  void book(const Rect &r) {   // the one solid black thing: the cover to its edges, the title, how far
    char b[32]; fill(r.x, r.y, r.w, r.h);
    int pad = 24;
    if (!last.valid) {
      icon(IC48, r.x + pad + 24, r.y + pad + 24, IC_BOOK_OPEN, WHITE);
      text(F28B, r.x + pad, r.y + r.h - pad - 46, "Nothing open yet", LEFT, WHITE); text(F22M, r.x + pad, r.y + r.h - pad - 12, "Choose a book in Books", LEFT, WHITE); return;
    }
    int in = 16, ch = r.h - 2 * in, cw = ch * 2 / 3; Rect c{r.x + in, r.y + in, cw, ch};
    fill(c.x - 1, c.y - 1, c.w + 2, c.h + 2, WHITE);   // a paper keyline
    if (!coverImage(c, last.path, 2, 0)) cover(c, last.title, F28B, last.path);
    int tx = c.x + cw + pad, tw = r.x + r.w - pad - tx;
    std::string lines[3]; int n = wrap(F30B, last.title, tw, portrait() ? 3 : 2, lines);
    for (int i = 0; i < n; i++) text(F30B, tx, r.y + pad + 14 + i * 36, lines[i], LEFT, WHITE);
    int by = r.y + r.h - pad - 3;   // how far: chapter and percent over a 6 px bar on a 2 px track
    snprintf(b, sizeof b, "Chapter %d", last.chapter); text(F22M, tx, by - 26, b, LEFT, WHITE);
    snprintf(b, sizeof b, "%d%%", last.pct); text(F22M, tx + tw, by - 26, b, RIGHT, WHITE);
    fill(tx, by - 1, tw, 2, WHITE); int f = tw * std::max(0, std::min(100, last.pct)) / 100; if (f > 0) fill(tx, by - 3, std::max(f, 6), 6, WHITE);
  }
  void status(int right, int cy) {   // battery and Wi-Fi, small, in the corner
    char b[8]; int x = right, bw = 30, bh = 14;
    outline(x - bw - 3, cy - bh / 2, bw, bh, 3, 2); fill(x - 3, cy - 3, 3, 6);
    int fw = (bw - 8) * std::max(0, std::min(100, st.batPct)) / 100; if (fw > 0) fill(x - bw + 1, cy - bh / 2 + 4, fw, bh - 8);
    x -= bw + 3 + 8; snprintf(b, sizeof b, "%d%%", st.batPct); x -= text(F20M, x, cy, b, RIGHT) + 12;
    icon(IC22, x - 11, cy, cfg.airplane ? IC_PLANE : st.wifi && cfg.wifiOn ? IC_WIFI : IC_WIFI_OFF);
  }
  void draw() override {
    bool p = portrait(); char d[40];
    cv.clear(); if (p) statusBar(false); else status(W() - 24, 28);
    snprintf(d, sizeof d, "%s, %d %s", WDAYS[st.wday % 7], st.day, MONTHS[(st.month + 11) % 12]);
    {   // the clock, medium weight, with AM or PM after it on the same baseline (none in 24-hour mode); centred in portrait
      const Font &f = F144M; std::string t = timeText(); const char *ap = cfg.h24 ? "" : st.hour < 12 ? "AM" : "PM";
      int tw = cv.textWidth(f, t.c_str(), -3), aw = *ap ? 12 + cv.textWidth(F32S, ap) : 0, cy = p ? 136 : 166;
      int x = p ? (W() - tw - aw) / 2 : 24 - inkLeft(f, t[0]), base = cy + (f.ascent - f.descent + 1) / 2;   // hung so the first figure's ink sits on the margin
      cv.text(f, x, base, t.c_str(), BLACK, LEFT, -3); if (*ap) cv.text(F32S, x + tw + 12, base, ap);
    }
    if (p) { text(F30M, W() / 2, line(), d, CENTER); fill(24, 258, W() - 48, 2); }
    else { snprintf(d, sizeof d, "%s %d %s", WDAYS[st.wday % 7], st.day, MONTHS[(st.month + 11) % 12]); std::string u = d; for (auto &c : u) if (c >= 'a' && c <= 'z') c -= 32; caption(24, 28, u.c_str()); }
    weather(slot(0)); book(slot(1));
    Rect kb = keys();
    for (int i = 0; i < NKEYS; i++) {
      Rect r = slot(2 + i); const char *name = APPS[KEYS[i]].name;
      if (p) { if (i) fill(r.x, r.y + 20, 1, r.h - 40); icon(IC28, r.x + r.w / 2, r.y + r.h / 2 - 16, APPS[KEYS[i]].icon); text(F22M, r.x + r.w / 2, r.y + r.h / 2 + 22, name, CENTER); }
      else { if (i) fill(r.x, r.y, r.w, 1); icon(IC28, r.x + 14, r.y + r.h / 2, APPS[KEYS[i]].icon); text(F26M, r.x + 46, r.y + r.h / 2, name); }
    }
    if (p) fill(kb.x, kb.y, kb.w, 1);
    drawPaging();
  }
};

}  // namespace home
