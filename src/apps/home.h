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

struct Home : Paged {
  // items, in focus order: weather card, continue-reading card, then the tiles
  int count() override { return 2 + NAPPS; }
  int perPage() override { return 2 + NAPPS; }
  Rect slot(int k) override {
    bool p = portrait();
    if (k == 0) return p ? Rect{24, 248, 432, 140} : Rect{24, 228, 408, 116};
    if (k == 1) return p ? Rect{24, 404, 432, 144} : Rect{24, 356, 408, 100};
    int i = k - 2;
    return p ? Rect{24 + (i % 2) * 224, 564 + (i / 2) * 116, 208, 100} : Rect{456 + (i % 2) * 168, 64 + (i / 2) * 204, 152, 188};
  }
  void activate(int i) override {
    if (i == 0) { if (weatherTarget) push(weatherTarget); }
    else if (i == 1) { if (last.valid && openLastBook) openLastBook(); else if (target[0]) push(target[0]); }
    else if (target[i - 2]) push(target[i - 2]);
  }

  void weatherCard(const Rect &r) {
    bool p = portrait(); char b[48]; card(r);
    int x0 = r.x + 22, x1 = r.x + r.w - 22, top = r.y + (p ? 16 : 12), rowH = p ? 60 : 52, cy = top + rowH / 2, bot = r.y + r.h - (p ? 16 : 12) - 14;
    if (!wx.valid) {   // two lines where one would run past the card
      std::string l[2]; int n = wrap(F22M, "Weather appears once Wi-Fi is set up", r.w - 44, 2, l);
      for (int i = 0; i < n; i++) text(F22M, r.x + r.w / 2, r.y + r.h / 2 + (2 * i - n + 1) * 14, l[i], CENTER);
      return;
    }
    icon(p ? IC56 : IC48, x0 + (p ? 28 : 24), cy, weatherIcon(wx.code));
    snprintf(b, sizeof b, "%d°", shownTemp(wx.temp)); text(p ? F52B : F44B, x0 + (p ? 56 : 48) + 14, cy, b);
    text(F24S, x1, cy - 14, wx.cond, RIGHT);
    snprintf(b, sizeof b, "H %d°   L %d°", shownTemp(wx.hi), shownTemp(wx.lo)); text(F22M, x1, cy + 14, b, RIGHT);
    rule(x0, (top + rowH + bot - 14) / 2, x1 - x0);
    icon(IC22, x0 + 11, bot, IC_MAP_PIN); text(F22M, x0 + 30, bot, fit(F22M, cfg.city, 150));
    if (st.envValid) {   // boards with a sensor show the room as well
      snprintf(b, sizeof b, "%d%%", (int)(st.inHum + 0.5f)); int x = x1 - text(F22M, x1, bot, b, RIGHT) - 8;
      icon(IC22, x - 11, bot, IC_DROPLETS); x -= 22 + 22;
      float t = cfg.fahrenheit ? st.inTemp * 9 / 5 + 32 : st.inTemp; snprintf(b, sizeof b, "%.1f°", t);
      x -= text(F22M, x, bot, b, RIGHT) + 8; icon(IC22, x - 11, bot, IC_HOUSE);   // the room, not the forecast
    }
  }
  void continueCard(const Rect &r) {
    bool p = portrait(); char b[32]; card(r);
    int cw = p ? 64 : 44, ch = p ? 96 : 66, x = r.x + 22, cy = r.y + r.h / 2, tx = x + cw + 18, right = r.x + r.w - 22, tw = right - tx;   // the text and the bar run to the same inset as the weather card
    const Font &tf = p ? F26S : F24S; int lh = p ? 32 : 30; std::string lines[2];
    if (!last.valid) {
      icon(IC44, x + cw / 2, cy, IC_BOOK_OPEN);
      text(tf, tx, cy - 14, "Nothing open yet"); text(F22M, tx, cy + 16, "Pick a book from Books"); return;
    }
    cover({x, cy - ch / 2, cw, ch}, last.title, F20B, last.path);
    int n = wrap(tf, last.title, tw, 2, lines), h = (p ? 24 + 4 : 0) + n * lh + 4 + 28, y = cy - h / 2;
    if (p) { caption(tx, y + 12, "CONTINUE READING"); y += 28; }
    for (int i = 0; i < n; i++, y += lh) text(tf, tx, y + lh / 2, lines[i]);
    y += 4; snprintf(b, sizeof b, "%d%%", last.pct); int lw = text(F22S, right, y + 14, b, RIGHT);   // chapter, the bar, then the percent at its end
    snprintf(b, sizeof b, "Ch %d", last.chapter); int cwid = text(F22M, tx, y + 14, b); bar(tx + cwid + 12, y + 14, tw - cwid - lw - 24, last.pct);
  }
  void draw() override {
    bool p = portrait(); char d[40];
    cv.clear(); statusBar(false);
    snprintf(d, sizeof d, "%s, %d %s", WDAYS[st.wday % 7], st.day, MONTHS[(st.month + 11) % 12]);
    {   // the clock, bold, with AM or PM after it on the same baseline (none in 24-hour mode); centred in portrait
      const Font &f = p ? F128B : F116B; std::string t = timeText(); const char *ap = cfg.h24 ? "" : st.hour < 12 ? "AM" : "PM";
      int tw = cv.textWidth(f, t.c_str(), -3), aw = *ap ? 12 + cv.textWidth(F32S, ap) : 0, cy = p ? 120 : 112;
      int x = p ? (W() - tw - aw) / 2 : 20, base = cy + (f.ascent - f.descent + 1) / 2;
      cv.text(f, x, base, t.c_str(), BLACK, LEFT, -3); if (*ap) cv.text(F32S, x + tw + 12, base, ap);
    }
    if (p) text(F30M, W() / 2, 210, d, CENTER); else text(F28M, 24, 194, d);
    weatherCard(slot(0)); continueCard(slot(1));
    for (int i = 0; i < NAPPS; i++) {
      Rect r = slot(2 + i); card(r);
      if (p) { icon(IC40, r.x + 24 + 20, r.y + r.h / 2, APPS[i].icon); text(F26S, r.x + 24 + 40 + 14, r.y + r.h / 2, APPS[i].name); }   // a 40 px glyph box and one label edge, 24 in from the border
      else { icon(IC56, r.x + r.w / 2, r.y + 68, APPS[i].icon); text(F26S, r.x + r.w / 2, r.y + 131, APPS[i].name, CENTER); }
    }
    drawPaging();
  }
};

}  // namespace home
