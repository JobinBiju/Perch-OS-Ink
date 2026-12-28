#pragma once
// Home: the resting screen, two screenfuls of it. First the clock and date, a weather card, a continue-reading card and
// four app tiles; then three widgets (Claude usage, GitHub activity, the next event: apps/home_widgets.h) over the other
// four tiles. A swipe any way turns the whole screen, not the tiles alone.
// Mono, so the clock ticks over by partial refresh once a minute.
#include "../ui/ui.h"
#include "../sys/photos.h"
#include "home_widgets.h"

namespace home {
using namespace ui;

struct App { const char *name, *icon; };
static const App APPS[] = {{"Books", IC_BOOK_OPEN}, {"Weather", IC_CLOUD_SUN}, {"Spotify", IC_MUSIC}, {"Settings", IC_SETTINGS}, {"Photos", IC_IMAGE}, {"Manga", IC_MANGA_PANELS}, {"Articles", IC_NEWSPAPER}, {"Games", IC_DICE_5}};
static constexpr int NAPPS = 8, PER = 4;   // tiles a page
Screen *target[NAPPS];        // the screen each tile opens; null until that app exists
Screen *weatherTarget;        // the weather card opens the same screen as its tile
void (*openLastBook)();       // the continue-reading card; set by the reader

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
  // items in focus order: the weather card, the continue-reading card and four tiles; then the second screenful's four
  // tiles. Its widgets only show, so they are not items.
  int count() override { return 2 + NAPPS; }
  int perPage() override { return 2 + PER; }
  int pages() override { return 2; }
  int firstOn(int pg) override { return pg ? 2 + PER : 0; }
  int pageOf(int i) override { return i >= 2 + PER; }
  int dotsX() override { return portrait() ? W() / 2 : 616; }
  Rect slot(int k) override {
    bool p = portrait();
    if (page) { if (!p) return {584, 64 + k * 96, 192, 80}; k += 2; }   // sideways a column of four; upright where the first screenful has them
    if (k == 0) return p ? Rect{24, 248, 432, 140} : Rect{24, 228, 408, 116};
    if (k == 1) return p ? Rect{24, 404, 432, 144} : Rect{24, 356, 408, 100};
    int i = k - 2;
    return p ? Rect{24 + (i % 2) * 224, 564 + (i / 2) * 104, 208, 88} : Rect{456 + (i % 2) * 168, 64 + (i / 2) * 192, 152, 176};
  }
  void activate(int i) override {
    int app = i - 2;
    if (i == 0) { if (weatherTarget) push(weatherTarget); }
    else if (i == 1) { if (last.valid && openLastBook) openLastBook(); else if (target[0]) push(target[0]); }
    else if (app < NAPPS && target[app]) push(target[app]);
  }
  void toStart() override { focus = -1; if (page) { page = 0; invalidate(); } }
  bool onEvent(const Event &e) override {   // sideways turns the screen, as up and down do
    if (e.type == Ev::Swipe && (e.arg == DIR_LEFT || e.arg == DIR_RIGHT)) { clamp(); turn(e.arg == DIR_LEFT ? 1 : -1); return true; }
    return Paged::onEvent(e);
  }

  void weatherCard(const Rect &r) {
    bool p = portrait(); char b[48]; card(r);
    int x0 = r.x + 22, x1 = r.x + r.w - 22, top = r.y + (p ? 16 : 12), rowH = p ? 60 : 52, cy = top + rowH / 2, bot = r.y + r.h - (p ? 16 : 12) - 14;
    if (!wx.valid) {   // two lines where one would run past the card
      std::string l[2]; int n = wrap(F22, "Weather appears once Wi-Fi is set up", r.w - 44, 2, l);
      for (int i = 0; i < n; i++) text(F22, r.x + r.w / 2, r.y + r.h / 2 + (2 * i - n + 1) * 14, l[i], CENTER);
      return;
    }
    icon(p ? IC56 : IC48, x0 + (p ? 28 : 24), cy, weatherIcon(wx.code));
    snprintf(b, sizeof b, "%d°", shownTemp(wx.temp)); text(p ? F52B : F44B, x0 + (p ? 56 : 48) + 14, cy, b);
    text(F24S, x1, cy - 14, wx.cond, RIGHT);
    snprintf(b, sizeof b, "H %d°   L %d°", shownTemp(wx.hi), shownTemp(wx.lo)); text(F22, x1, cy + 14, b, RIGHT);
    rule(x0, (top + rowH + bot - 14) / 2, x1 - x0);
    icon(IC22, x0 + 11, bot, IC_MAP_PIN); text(F22, x0 + 30, bot, fit(F22, cfg.city, 150));
    if (st.envValid) {   // boards with a sensor show the room as well
      snprintf(b, sizeof b, "%d%%", (int)(st.inHum + 0.5f)); int x = x1 - text(F22, x1, bot, b, RIGHT) - 8;
      icon(IC22, x - 11, bot, IC_DROPLETS); x -= 22 + 22;
      float t = cfg.fahrenheit ? st.inTemp * 9 / 5 + 32 : st.inTemp; snprintf(b, sizeof b, "%.1f°", t);
      x -= text(F22, x, bot, b, RIGHT) + 8; icon(IC22, x - 11, bot, IC_HOUSE);   // the room, not the forecast
    }
  }
  // cover, then the title over a bar that ends in "Ch 6 · 34%"; portrait has a caption above the title and a larger cover
  void continueCard(const Rect &r) {
    bool p = portrait(); char b[32]; card(r);
    int cw = p ? 72 : 48, ch = p ? 108 : 72, x = r.x + (p ? 18 : 16), cy = r.y + r.h / 2, tx = x + cw + 16, tw = p ? 264 : 260;
    if (!last.valid) {
      icon(IC44, x + cw / 2, cy, IC_BOOK_OPEN);
      text(F24S, tx, cy - 14, "Nothing open yet"); text(F22, tx, cy + 16, "Pick a book from Books"); return;
    }
    if (last.kind == 1) {   // a manga chapter: the series' cover, kept beside it on the card
      std::vector<uint8_t> px; int w = 0, h = 0; std::string cov = lastMangaCover();
      if (!cov.empty() && photos::load(cov, px, w, h) == 1) greyImage({x, cy - ch / 2, cw, ch}, px, w, h, 2, 6, true); else cover({x, cy - ch / 2, cw, ch}, last.title, F20B);
    } else if (last.kind == 2) tile({x, cy - cw / 2, cw, cw}, last.detail.empty() ? last.title : last.detail, F24B);   // a post: its publication's tile
    else cover({x, cy - ch / 2, cw, ch}, last.title, F20B, last.path);
    std::string lines[2]; int n = wrap(F24S, last.title, tw, 2, lines), y = r.y + (p ? 16 : 8);
    if (p) { text(F16S, tx, y + 10, "CONTINUE READING", LEFT, BLACK, 1); y += 24; }
    if (n < 2) y += 15;   // one line sits in the middle of the room for two
    for (int i = 0; i < n; i++, y += 30) text(F24S, tx, y + 15, lines[i]);
    int by = r.y + (p ? 120 : 84);
    if (last.kind == 2) {   // "Publication · 34%" after a shorter bar: the name is the long part
      snprintf(b, sizeof b, " \xC2\xB7 %d%%", last.pct); bar(tx, by, 132, last.pct);
      text(F14M, tx + 140, by, fit(F14M, last.detail, r.x + r.w - 20 - (tx + 140) - width(F14M, b)) + b); icon(IC28, r.x + r.w - 32, cy, IC_CHEVRON_RIGHT); return;
    }
    bar(tx, by, 180, last.pct);
    if (last.kind == 1) snprintf(b, sizeof b, "%s", last.detail.c_str()); else snprintf(b, sizeof b, "Ch %d \xC2\xB7 %d%%", last.chapter, last.pct);
    text(F14M, tx + 188, by, b);
    icon(IC28, r.x + r.w - 32, cy, IC_CHEVRON_RIGHT);
  }
  void drawTile(const Rect &r, const App &a) {
    card(r); int cy = r.y + r.h / 2, in = portrait() ? 24 : 20;   // a 40 px glyph box and one label edge, the box this far in from the border
    icon(IC40, r.x + in + 20, cy, a.icon); text(F24S, r.x + in + 40 + 14, cy, a.name);
  }
  void draw() override {
    bool p = portrait(); char d[40]; clamp();
    cv.clear(); statusBar(page > 0);
    if (page) {
      usageCard(p ? Rect{24, 56, 432, 152} : Rect{24, 64, 316, 170}); githubCard(p ? Rect{24, 224, 432, 204} : Rect{24, 250, 316, 206}); if (p) eventCard({24, 444, 432, 104}); else eventTall({356, 64, 212, 392});
      for (int i = 0; i < PER && PER + i < NAPPS; i++) drawTile(slot(i), APPS[PER + i]);
      drawPaging(); return;
    }
    snprintf(d, sizeof d, "%s, %d %s", WDAYS[st.wday % 7], st.day, MONTHS[(st.month + 11) % 12]);
    {   // the clock, bold, with AM or PM after it on the same baseline (none in 24-hour mode); centred in portrait
      const Font &f = p ? F128B : F116B; std::string t = timeText(); const char *ap = cfg.h24 ? "" : st.hour < 12 ? "AM" : "PM";
      int tw = cv.textWidth(f, t.c_str(), -3), aw = *ap ? 12 + cv.textWidth(F32S, ap) : 0, cy = p ? 120 : 112;
      int x = p ? (W() - tw - aw) / 2 : 20, base = cy + (f.ascent - f.descent + 1) / 2;
      cv.text(f, x, base, t.c_str(), BLACK, LEFT, -3); if (*ap) cv.text(F32S, x + tw + 12, base, ap);
    }
    if (p) text(F28, W() / 2, 210, d, CENTER); else text(F28, 24, 194, d);
    weatherCard(slot(0)); continueCard(slot(1));
    for (int i = 0; i < PER; i++) {
      Rect r = slot(2 + i); const App &a = APPS[i];
      if (p) drawTile(r, a);
      else { card(r); icon(IC56, r.x + r.w / 2, r.y + 64, a.icon); text(F24S, r.x + r.w / 2, r.y + 131, a.name, CENTER); }
    }
    drawPaging();
  }
};

}  // namespace home
