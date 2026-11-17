#pragma once
// Control centre: swipe down from the status bar, or hold Select. A paper panel over the top of whatever screen is
// showing, so only that region refreshes. Six toggles (filled ink = on) and three actions (outlined pills).
// Close it with a swipe up, a tap below the panel or on its handle, or Select.
#include "ui.h"
#include "../sys/store.h"

namespace ui {

struct Control : Paged {
  enum { WIFI, BLUETOOTH, AIRPLANE, DARK, AUTOROT, SOUNDS, PORTAL, SLEEP, SETTINGS, N };
  Screen *settings = nullptr, *portal = nullptr;   // where the Settings and Portal pills go

  int panelH() { return portrait() ? 392 : 264; }
  int count() override { return N; }
  int perPage() override { return N; }
  Rect slot(int k) override {
    bool p = portrait();
    if (k < PORTAL) return p ? Rect{24 + (k % 3) * 148, 60 + (k / 3) * 108, 136, 96} : Rect{24 + k * 127, 60, 115, 96};
    int i = k - PORTAL; return p ? Rect{24 + i * 148, 280, 136, 64} : Rect{24 + i * 254, 172, 242, 56};
  }
  Rect focusRect(int k) override { Rect r = slot(k); return {r.x - 5, r.y - 5, r.w + 10, r.h + 10}; }
  void enter() override { focus = -1; }
  void close() { overlay = nullptr; invalidate(); }

  bool on(int k) {
    switch (k) { case WIFI: return cfg.wifiOn; case BLUETOOTH: return cfg.bluetooth; case AIRPLANE: return cfg.airplane; case DARK: return cfg.dark; case AUTOROT: return cfg.autoRotate; default: return cfg.buzzer; }
  }
  void draw() override {
    bool p = portrait(); int h = panelH();
    static const char *const IC[N] = {IC_WIFI, IC_BLUETOOTH, IC_PLANE, IC_MOON, IC_REFRESH_CCW, IC_VOLUME_2, IC_GLOBE, IC_POWER, IC_SETTINGS};
    static const char *const TALL[N] = {"Wi-Fi", "Bluetooth", "Airplane", "Dark mode", "Auto-rotate", "Sounds", "Portal", "Sleep", "Settings"};
    static const char *const WIDE[N] = {"Wi-Fi", "Bluetooth", "Airplane", "Dark", "Rotate", "Sounds", "Portal", "Sleep", "Settings"};
    fill(0, 0, W(), h, WHITE); fill(0, h - 2, W(), 2); statusBar();
    for (int k = 0; k < N; k++) {
      Rect r = slot(k); const char *label = p ? TALL[k] : WIDE[k];
      if (k < PORTAL) {
        bool lit = on(k); Ink ink = lit ? WHITE : BLACK;
        if (lit) fillRound(r.x, r.y, r.w, r.h, 20); else outline(r.x, r.y, r.w, r.h, 20);
        icon(IC36, r.x + r.w / 2, r.y + 32, IC[k], ink); text(F20S, r.x + r.w / 2, r.y + 70, label, CENTER, ink);
      } else {
        outline(r.x, r.y, r.w, r.h, r.h / 2); int tw = width(F20S, label), x = r.x + (r.w - 24 - 8 - tw) / 2;
        icon(IC24, x + 12, r.y + r.h / 2, IC[k]); text(F20S, x + 32, r.y + r.h / 2, label);
      }
    }
    fillRound(W() / 2 - 30, h - 22, 60, 6, 3);
    drawPaging();
  }
  void activate(int k) override {
    switch (k) {
      case WIFI: cfg.wifiOn = !cfg.wifiOn; if (cfg.wifiOn) cfg.airplane = false; break;
      case BLUETOOTH: cfg.bluetooth = !cfg.bluetooth; if (cfg.bluetooth) cfg.airplane = false; break;
      case AIRPLANE: cfg.airplane = !cfg.airplane; cfg.wifiOn = cfg.bluetooth = !cfg.airplane; break;   // airplane mode is both radios off
      case DARK: cfg.dark = !cfg.dark; refresher.forceFull = true; break;
      case AUTOROT: cfg.autoRotate = !cfg.autoRotate; break;
      case SOUNDS: cfg.buzzer = !cfg.buzzer; break;
      case PORTAL: close(); if (portal && top() != portal) push(portal); return;   // the pairing code, without going through Settings
      case SLEEP: close(); if (sleepNow) sleepNow(); return;
      case SETTINGS: close(); if (settings && top() != settings) push(settings); return;
    }
    if (k <= AIRPLANE && radiosChanged) radiosChanged();
    store::saveSettings(); invalidate();
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Swipe) { if (e.arg == DIR_UP) close(); return true; }
    if (e.type == Ev::Tap && (e.y >= panelH() || (e.y >= panelH() - 40 && e.x >= W() / 2 - 60 && e.x < W() / 2 + 60))) { close(); return true; }
    if (e.type == Ev::Key && e.arg != hal::ACT_SELECT) { moveFocus(e.arg == hal::ACT_NEXT ? 1 : -1); return true; }   // no pages here: the buttons move the outline at once
    if (e.type == Ev::Key && focus < 0) { close(); return true; }
    Paged::onEvent(e); return true;
  }
} control;

}  // namespace ui
