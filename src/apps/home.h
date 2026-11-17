#pragma once
// Home: the resting screen. Clock and date, a weather card, and the app tiles. Mono, so the clock can tick over
// by partial refresh once a minute.
#include "../ui/ui.h"

namespace home {
using namespace ui;

struct App { const char *name, *icon; };
static const App APPS[] = {{"Books", IC_BOOK_OPEN}, {"Weather", IC_CLOUD_SUN}, {"Spotify", IC_PLAY}, {"Settings", IC_SETTINGS}};
static constexpr int NAPPS = 4;
Screen *target[NAPPS];   // the screen each tile opens; null until that app exists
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

// app tile rectangles, shared by drawing and (later) touch
inline Rect tile(int i) {
  if (portrait()) return {12 + (i % 2) * 112, 264 + (i / 2) * 68, 104, 56};
  return {240 + (i % 2) * 76, 32 + (i / 2) * 100, 68, 92};
}

inline void weatherCard(int x, int y, int w) {   // 96 pt high
  char b[48]; card(x, y, w, 96);
  if (!wx.valid) { text(F12, x + w / 2, y + 48, "Weather appears once WiFi is set up", CENTER); return; }
  icon(IC32, x + 28, y + 28, weatherIcon(wx.code));
  snprintf(b, sizeof b, "%d°", wx.temp); text(F24B, x + 56, y + 28, b);
  text(F12B, x + w - 12, y + 20, wx.cond, RIGHT);
  snprintf(b, sizeof b, "H %d°  L %d°", wx.hi, wx.lo); text(F12, x + w - 12, y + 36, b, RIGHT);
  rule(x + 12, y + 56, w - 24);
  icon(IC16, x + 20, y + 76, IC_MAP_PIN); text(F12, x + 32, y + 76, cfg.city);
  if (st.envValid) {   // boards with a temperature sensor show the room as well
    snprintf(b, sizeof b, "%.1f°  %d%%", st.inTemp, (int)(st.inHum + 0.5f));
    int tw = text(F12, x + w - 12, y + 76, b, RIGHT); icon(IC16, x + w - 12 - tw - 12, y + 76, IC_THERMOMETER);
  }
}

struct Home : Screen {
  void draw() override {
    cv.clear(); statusBar(false);
    char t[16], d[40]; fmtTime(t, sizeof t);
    snprintf(d, sizeof d, "%s, %d %s", WDAYS[st.wday % 7], st.day, MONTHS[(st.month + 11) % 12]);
    if (portrait()) {
      text(F72B, W() / 2, 80, t, CENTER); text(F16, W() / 2, 128, d, CENTER);
      weatherCard(12, 152, 216);
    } else {
      text(F72B, 16, 64, t); text(F16, 18, 110, d);
      weatherCard(16, 128, 208);
    }
    for (int i = 0; i < NAPPS; i++) {
      Rect r = tile(i); card(r.x, r.y, r.w, r.h);
      if (portrait()) { icon(IC32, r.x + 26, r.y + r.h / 2, APPS[i].icon); text(F12B, r.x + 48, r.y + r.h / 2, APPS[i].name); }
      else { icon(IC32, r.x + r.w / 2, r.y + 36, APPS[i].icon); text(F12B, r.x + r.w / 2, r.y + 72, APPS[i].name, CENTER); }
    }
  }
  bool onEvent(const Event &e) override {
    if (e.type != Ev::Tap) return false;
    for (int i = 0; i < NAPPS; i++) { Rect r = tile(i); if (e.x >= r.x && e.x < r.x + r.w && e.y >= r.y && e.y < r.y + r.h && target[i]) { push(target[i]); return true; } }
    return false;
  }
};

}  // namespace home
