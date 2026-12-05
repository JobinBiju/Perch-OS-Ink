#pragma once
// Home: the resting screen. Clock and date, a weather card, a continue-reading card and four app tiles. The apps beyond
// the first four are on further pages of tiles: a swipe sideways turns to them, and only the tiles change.
// Mono, so the clock ticks over by partial refresh once a minute.
#include "../ui/ui.h"
#include "../sys/photos.h"

namespace home {
using namespace ui;

struct App { const char *name, *icon; };
static const App APPS[] = {{"Books", IC_BOOK_OPEN}, {"Weather", IC_CLOUD_SUN}, {"Spotify", IC_MUSIC}, {"Settings", IC_SETTINGS}, {"Photos", IC_IMAGE}, {"Manga", IC_MANGA_PANELS}, {"Articles", IC_NEWSPAPER}, {"Games", IC_DICE_5}};
static constexpr int NAPPS = 8, PER = 4;   // tiles a page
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
  // items of a page, in focus order: weather card, continue-reading card, then that page's tiles. Every page has the
  // two cards, so a page is six items wide and the last one may be short of tiles.
  int count() override { int pg = (NAPPS + PER - 1) / PER; return (pg - 1) * (2 + PER) + 2 + NAPPS - (pg - 1) * PER; }
  int perPage() override { return 2 + PER; }
  int dotsX() override { return portrait() ? W() / 2 : 616; }   // under the tiles
  Rect slot(int k) override {
    bool p = portrait();
    if (k == 0) return p ? Rect{24, 248, 432, 140} : Rect{24, 228, 408, 116};
    if (k == 1) return p ? Rect{24, 404, 432, 144} : Rect{24, 356, 408, 100};
    int i = k - 2;
    return p ? Rect{24 + (i % 2) * 224, 564 + (i / 2) * 104, 208, 88} : Rect{456 + (i % 2) * 168, 64 + (i / 2) * 192, 152, 176};
  }
  void activate(int i) override {
    int k = i % perPage(), app = i / perPage() * PER + k - 2;
    if (k == 0) { if (weatherTarget) push(weatherTarget); }
    else if (k == 1) { if (last.valid && openLastBook) openLastBook(); else if (target[0]) push(target[0]); }
    else if (app < NAPPS && target[app]) push(target[app]);
  }
  bool onEvent(const Event &e) override {   // sideways turns the tiles, as up and down do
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
    if (p) text(F28, W() / 2, 210, d, CENTER); else text(F28, 24, 194, d);
    weatherCard(slot(0)); continueCard(slot(1));
    clamp();
    for (int i = 0; i < PER && page * PER + i < NAPPS; i++) {
      Rect r = slot(2 + i); const App &a = APPS[page * PER + i]; card(r);
      if (p) { icon(IC40, r.x + 24 + 20, r.y + r.h / 2, a.icon); text(F24S, r.x + 24 + 40 + 14, r.y + r.h / 2, a.name); }   // a 40 px glyph box and one label edge, 24 in from the border
      else { icon(IC56, r.x + r.w / 2, r.y + 64, a.icon); text(F24S, r.x + r.w / 2, r.y + 131, a.name, CENTER); }
    }
    drawPaging();
  }
};

}  // namespace home
