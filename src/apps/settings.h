#pragma once
// Settings: a paged list. Rows that need hardware a board lacks (frontlight) are left out.
#include "../ui/ui.h"
#include "../sys/store.h"

namespace settings {
using namespace ui;

enum Id { R_WIFI, R_LOCATION, R_AUTOROT, R_ROTLOCK, R_ROTATION, R_DARK, R_H24, R_SLEEP, R_FULL, R_TOUCHWAKE, R_BUZZER, R_BRIGHT, R_BATTERY, R_STORAGE, R_ABOUT, R_N };

struct Settings : Screen {
  int page = 0;
  int rows[R_N], n = 0;

  void build() {
    n = 0;
    for (int i = 0; i < R_N; i++) { if (i == R_BRIGHT && !hal::board().light) continue; rows[n++] = i; }
  }
  int perPage() const { return (H() - CONTENT_Y - 28) / ROW_H; }   // 28 pt at the bottom for the page marker
  int pages() const { return (n + perPage() - 1) / perPage(); }

  void drawRow(int id, int y, bool last) {
    char b[32];
    switch (id) {
      case R_WIFI: rowValue(y, IC_WIFI, "WiFi", st.wifi ? st.ssid : "Off", last); break;
      case R_LOCATION: rowValue(y, IC_MAP_PIN, "Location", cfg.city, last); break;
      case R_AUTOROT: rowSwitch(y, IC_REFRESH_CW, "Auto-rotate", cfg.autoRotate, last); break;
      case R_ROTLOCK: rowSwitch(y, IC_LOCK, "Rotation lock", cfg.rotLock, last); break;
      case R_ROTATION: snprintf(b, sizeof b, "%d°", cfg.rot * 90); rowValue(y, IC_ROTATE_CW, "Rotation", b, last); break;
      case R_DARK: rowSwitch(y, IC_MOON, "Dark mode", cfg.dark, last); break;
      case R_H24: rowSwitch(y, IC_TIMER, "24-hour clock", cfg.h24, last); break;
      case R_SLEEP: snprintf(b, sizeof b, "%d min", cfg.sleepMin); rowValue(y, IC_BED, "Sleep after", b, last); break;
      case R_FULL: snprintf(b, sizeof b, "Every %d", cfg.fullEvery); rowValue(y, IC_ZAP, "Full refresh", b, last); break;
      case R_TOUCHWAKE: rowSwitch(y, IC_POINTER, "Wake on touch", cfg.touchWake, last); break;
      case R_BUZZER: rowSwitch(y, IC_BELL, "Sounds", cfg.buzzer, last); break;
      case R_BRIGHT: snprintf(b, sizeof b, "%d%%", cfg.bright * 100 / 255); rowValue(y, IC_SUN, "Brightness", b, last); break;
      case R_BATTERY: snprintf(b, sizeof b, st.external ? "%d%%, charging" : "%d%%", st.batPct); rowValue(y, batteryIcon(), "Battery", b, last); break;
      case R_STORAGE: rowValue(y, IC_HARD_DRIVE, "Storage", "", last); break;
      case R_ABOUT: rowValue(y, IC_INFO, "About", "", last); break;
    }
  }
  void draw() override {
    build(); cv.clear(); statusBar(); navHeader("Settings");
    int per = perPage(); if (page >= pages()) page = pages() - 1;
    for (int i = 0; i < per && page * per + i < n; i++) drawRow(rows[page * per + i], CONTENT_Y + i * ROW_H, i == per - 1 || page * per + i == n - 1);
    pageFooter(page, pages());
  }

  static int cycle(int v, const int *opts, int n) { for (int i = 0; i < n; i++) if (opts[i] == v) return opts[(i + 1) % n]; return opts[0]; }
  void tapRow(int id) {
    static const int SLEEP[] = {1, 2, 5, 10, 30}, FULL[] = {5, 10, 20};
    switch (id) {
      case R_AUTOROT: cfg.autoRotate = !cfg.autoRotate; break;
      case R_ROTLOCK: cfg.rotLock = !cfg.rotLock; break;
      case R_ROTATION: setRotation(cfg.rot + 1); break;   // a quarter turn by hand; the IMU takes over again unless locked
      case R_DARK: cfg.dark = !cfg.dark; refresher.forceFull = true; break;
      case R_H24: cfg.h24 = !cfg.h24; break;
      case R_SLEEP: cfg.sleepMin = cycle(cfg.sleepMin, SLEEP, 5); break;
      case R_FULL: cfg.fullEvery = cycle(cfg.fullEvery, FULL, 3); break;
      case R_TOUCHWAKE: cfg.touchWake = !cfg.touchWake; break;
      case R_BUZZER: cfg.buzzer = !cfg.buzzer; break;
      default: return;   // rows that open their own screen: not built yet
    }
    store::saveSettings(); invalidate();
  }
  void turn(int d) { int p = page + d; if (p >= 0 && p < pages()) { page = p; invalidate(); } }
  void enter() override { page = 0; }
  bool onEvent(const Event &e) override {
    build();
    if (e.type == Ev::Key && e.arg == hal::ACT_NEXT) { turn(1); return true; }
    if (e.type == Ev::Key && e.arg == hal::ACT_PREV) { turn(-1); return true; }
    if (e.type == Ev::Swipe && (e.arg == DIR_UP || e.arg == DIR_LEFT)) { turn(1); return true; }
    if (e.type == Ev::Swipe && e.arg == DIR_DOWN) { turn(-1); return true; }
    if (e.type == Ev::Tap && e.y >= CONTENT_Y) {
      int i = (e.y - CONTENT_Y) / ROW_H, per = perPage();
      if (i < per && page * per + i < n) tapRow(rows[page * per + i]);
      return true;
    }
    return false;
  }
};

}  // namespace settings
