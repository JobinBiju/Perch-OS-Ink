#pragma once
// Events, and the recogniser that turns raw touch samples and button states into them. Boards report where a finger
// is and which buttons are down; taps, long presses and swipes are worked out here, once, for every board.
#include "../gfx/canvas.h"
#include "../hal/hal.h"

namespace ui {

enum class Ev : uint8_t { Tap, LongPress, Swipe, Key, KeyLong, Tick, Rotate, Tilt };   // Tilt: arg 1 next page, 0 previous (sys/tilt.h)
enum Dir : uint8_t { DIR_LEFT, DIR_RIGHT, DIR_UP, DIR_DOWN };
struct Event {
  Ev type; int16_t x, y;   // pixels, in the current rotation (touch events)
  uint8_t arg;             // Swipe: Dir; Key, KeyLong: hal::Action; Rotate: the rotation the device is now held at
};

struct Input {
  static constexpr int SWIPE_PX = 48, LONG_MS = 600, KEY_LONG_MS = 800;

  // One touch sample (panel-native pixels). Returns true when it completes an event.
  bool touch(const Canvas &cv, bool down, int px, int py, uint32_t now, Event &e) {
    int x = 0, y = 0; if (down) cv.fromPanel(px, py, x, y);
    if (down && !tDown) { tDown = true; tFired = false; tx0 = tx = x; ty0 = ty = y; t0 = now; return false; }
    if (down) {
      tx = x; ty = y;
      if (!tFired && !moved() && now - t0 >= LONG_MS) { tFired = true; e = {Ev::LongPress, (int16_t)tx0, (int16_t)ty0, 0}; return true; }
      return false;
    }
    if (!tDown) return false;
    tDown = false; if (tFired) return false;
    if (moved()) { int dx = tx - tx0, dy = ty - ty0; bool h = abs(dx) >= abs(dy); e = {Ev::Swipe, (int16_t)tx0, (int16_t)ty0, (uint8_t)(h ? (dx < 0 ? DIR_LEFT : DIR_RIGHT) : (dy < 0 ? DIR_UP : DIR_DOWN))}; }
    else e = {Ev::Tap, (int16_t)tx0, (int16_t)ty0, 0};
    return true;
  }
  // The buttons held now. A short press reports on release, a long press once while still held.
  bool keys(uint8_t mask, uint32_t now, Event &e) {
    if (mask && !kMask) { kMask = mask; kFired = false; k0 = now; return false; }
    if (mask) { if (!kFired && now - k0 >= KEY_LONG_MS) { kFired = true; e = {Ev::KeyLong, 0, 0, lowest(kMask)}; return true; } return false; }
    if (!kMask) return false;
    uint8_t m = kMask; kMask = 0; if (kFired) return false;
    e = {Ev::Key, 0, 0, lowest(m)}; return true;
  }

private:
  bool tDown = false, tFired = false, kFired = false; int tx0 = 0, ty0 = 0, tx = 0, ty = 0; uint32_t t0 = 0, k0 = 0; uint8_t kMask = 0;
  static int abs(int v) { return v < 0 ? -v : v; }
  bool moved() const { return abs(tx - tx0) >= SWIPE_PX || abs(ty - ty0) >= SWIPE_PX; }
  static uint8_t lowest(uint8_t m) { return m & (uint8_t)-m; }
};

}  // namespace ui
