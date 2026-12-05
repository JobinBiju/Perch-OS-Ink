#pragma once
// Settings: a paged list of 80 px rows, four to a page in landscape and eight in portrait. Rows that need hardware
// a board lacks (a frontlight) are left out.
#include "../ui/ui.h"
#include "../sys/store.h"
#include "../sys/sound.h"

namespace settings {
using namespace ui;

enum Id { R_WIFI, R_LOCATION, R_ROTATION, R_DARK, R_H24, R_SLEEP, R_UNITS, R_FULL, R_SOUNDS, R_TILT, R_BRIGHT, R_BATTERY, R_STORAGE, R_MANGA, R_ARTICLES, R_PORTAL, R_ABOUT, R_N };
Screen *sub[R_N];   // the screen a row opens; null until it exists

struct Settings : Paged {
  int rows[R_N], n = 0;
  void build() { n = 0; for (int i = 0; i < R_N; i++) { if (i == R_BRIGHT && !hal::board().light) continue; if (i == R_TILT && !hal::board().motion) continue; if ((i == R_MANGA || i == R_ARTICLES) && !sub[i]) continue; rows[n++] = i; } }
  int count() override { build(); return n; }
  int perPage() override { return (H() - CONTENT_Y - 48) / ROW_H; }
  Rect slot(int k) override { return {0, CONTENT_Y + k * ROW_H, W(), ROW_H}; }
  Rect focusRect(int k) override { return {8, CONTENT_Y + k * ROW_H + 4, W() - 16, ROW_H - 8}; }
  void enter() override { page = 0; focus = -1; }

  void drawRow(int id, int y, bool last) {
    char b[32];
    switch (id) {
      case R_WIFI: rowValue(y, IC_WIFI, "Wi-Fi", st.wifi ? st.ssid : "Off", last); break;
      case R_LOCATION: rowValue(y, IC_MAP_PIN, "Location", cfg.city, last); break;
      case R_ROTATION: snprintf(b, sizeof b, "%d°", cfg.rot * 90); rowValue(y, IC_ROTATE_CW, "Rotation", cfg.autoRotate ? "Auto" : b, last); break;
      case R_DARK: rowSwitch(y, IC_MOON, "Dark mode", cfg.dark, last); break;
      case R_H24: rowSwitch(y, IC_CLOCK, "24-hour clock", cfg.h24, last); break;
      case R_SLEEP: snprintf(b, sizeof b, "%d min", cfg.sleepMin); rowValue(y, IC_TIMER, "Sleep after", b, last); break;
      case R_UNITS: rowValue(y, IC_THERMOMETER, "Temperature", cfg.fahrenheit ? "°F" : "°C", last); break;
      case R_FULL: snprintf(b, sizeof b, "Every %d pages", cfg.fullEvery); rowValue(y, IC_SPARKLES, "Full refresh", b, last); break;
      case R_SOUNDS: { static const char *const L[] = {"Off", "Low", "Medium", "High"}; rowValue(y, IC_VOLUME_2, "Sounds", L[sound::level()], last); break; }
      case R_TILT: rowSwitch(y, IC_SMARTPHONE, "Tilt to turn pages", cfg.tiltTurn, last); break;
      case R_BRIGHT: snprintf(b, sizeof b, "%d%%", cfg.bright * 100 / 255); rowValue(y, IC_SUN, "Brightness", b, last); break;
      case R_BATTERY: snprintf(b, sizeof b, "%d%%", st.batPct); rowValue(y, batteryIcon(), "Battery", b, last); break;
      case R_STORAGE: rowValue(y, IC_HARD_DRIVE, "Storage", hal::board().card ? "SD card" : "Internal", last); break;
      case R_MANGA: { static const char *const C[] = {"Every 6 hours", "Nightly", "Off"}; rowValue(y, IC_MANGA_PANELS, "Manga", C[cfg.mangaCheck % 3], last); break; }
      case R_ARTICLES: { static const char *const N[] = {"3 newest", "5 newest", "10 newest", "Off"}; rowValue(y, IC_NEWSPAPER, "Articles", N[cfg.articlesNewest & 3], last); break; }
      case R_PORTAL: rowValue(y, IC_GLOBE, "Portal", st.wifi ? "perch.local" : "Offline", last); break;
      case R_ABOUT: rowValue(y, IC_INFO, "About", "", last); break;
    }
  }
  void draw() override {
    clamp(); cv.clear(); statusBar(); navHeader("Settings");
    int per = perPage();
    for (int k = 0; k < per && page * per + k < n; k++) drawRow(rows[page * per + k], CONTENT_Y + k * ROW_H, k == per - 1 || page * per + k == n - 1);
    drawPaging();
  }

  static int cycle(int v, const int *opts, int n) { for (int i = 0; i < n; i++) if (opts[i] == v) return opts[(i + 1) % n]; return opts[0]; }
  void activate(int i) override {
    static const int SLEEP[] = {1, 2, 5, 10, 30}, FULL[] = {5, 10, 20};
    int id = rows[i];
    switch (id) {
      // Auto follows the IMU; then the four fixed quarter turns, which hold whichever way the device is turned
      case R_ROTATION: if (cfg.autoRotate) { cfg.autoRotate = false; setRotation(0); } else if (cfg.rot == 3) cfg.autoRotate = true; else setRotation(cfg.rot + 1); break;
      case R_DARK: cfg.dark = !cfg.dark; refresher.forceFull = true; break;
      case R_H24: cfg.h24 = !cfg.h24; break;
      case R_SLEEP: cfg.sleepMin = cycle(cfg.sleepMin, SLEEP, 5); break;
      case R_UNITS: cfg.fahrenheit = !cfg.fahrenheit; break;
      case R_FULL: cfg.fullEvery = cycle(cfg.fullEvery, FULL, 3); break;
      case R_SOUNDS: { int l = (sound::level() + 1) % 4; cfg.buzzer = l > 0; if (l) cfg.sound = l; sound::play(sound::GOOD); break; }   // Off, Low, Medium, High; each is heard as it is chosen
      case R_TILT: cfg.tiltTurn = !cfg.tiltTurn; break;
      default: if (sub[id]) push(sub[id]); return;
    }
    store::saveSettings(); invalidate();
  }
};

}  // namespace settings
