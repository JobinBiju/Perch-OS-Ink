#pragma once
// Tilt to turn pages: a quick flick of the wrist, dipping the right edge for the next page or the left edge for the
// previous one, and back. Built to miss rather than misfire: a turn happens only for the whole gesture, and anything
// that does not look exactly like it disarms the detector until the device has been still again.
//   1. Armed: the device has been still for SETTLE ms (acceleration close to 1 g, roll near its resting angle).
//   2. The roll leaves the resting angle by more than DEAD degrees, and reaches TRIGGER degrees within RISE ms, always
//      the same way. Slower than that is the reader shifting their grip: no turn.
//   3. It comes back within RETURN degrees of rest within BACK ms of reaching TRIGGER, without going past MAX degrees
//      (that is putting the device down or turning it). Only then does the page turn.
//   4. Any jolt (acceleration outside 1 g by more than JOLT), any change of the forward tilt by more than PITCH
//      degrees, or a touch in the last TOUCH ms disarms it; after a turn it waits COOLDOWN ms and must settle again.
// Roll is measured about the screen's vertical axis as the reader holds it, so it follows the rotation.
// feed() takes the specific force in g along the panel's axes, as an IMU reports it (+1 g up at rest), about 50 times
// a second; it returns +1 for the next page, -1 for the previous one, 0 otherwise.
#include <math.h>
#include <stdint.h>

namespace tilt {

constexpr float DEAD = 6, TRIGGER = 18, RETURN = 7, MAX = 55, PITCH = 15, JOLT = 0.25f;
constexpr uint32_t SETTLE = 600, RISE = 350, BACK = 900, COOLDOWN = 700, TOUCH = 800;

// the panel's axes (x right, y down, z out of the glass, as the board mounts the IMU) to the screen as it is held
inline void toScreen(int rot, float ax, float ay, float az, float &sx, float &sy, float &sz) {
  switch (rot & 3) {
    case 0: sx = ax; sy = ay; break;
    case 1: sx = -ay; sy = ax; break;
    case 2: sx = -ax; sy = -ay; break;
    default: sx = ay; sy = -ax; break;
  }
  sz = az;
}

enum State { WAIT, ARMED, RISING, PEAK };
struct Detector {
  State s = WAIT; float base = 0, pitch0 = 0, peak = 0; bool haveBase = false; int dir = 0;
  uint32_t since = 0, t0 = 0, touchAt = 0, coolUntil = 0; bool touched = false;

  void touch(uint32_t ms) { touchAt = ms; touched = true; s = WAIT; since = ms; }
  void reset(uint32_t ms) { s = WAIT; since = ms; }
  // sx, sy: force along the screen's right and down directions; sz: out of the screen
  int feed(uint32_t ms, float sx, float sy, float sz) {
    float g = sqrtf(sx * sx + sy * sy + sz * sz);
    if (g < 1 - JOLT || g > 1 + JOLT) { reset(ms); return 0; }
    float roll = asinf(fmaxf(-1, fminf(1, sx / g))) * 57.2958f;            // + when the left edge dips
    float pitch = atan2f(sy, sz) * 57.2958f;                                // how far the screen leans back
    bool recentTouch = touched && ms - touchAt < TOUCH;
    switch (s) {
      case WAIT:
        if (!haveBase || fabsf(roll - base) > DEAD) { base = roll; haveBase = true; since = ms; }   // follow until it holds still
        else base += (roll - base) * 0.05f;
        if (ms - since >= SETTLE && !recentTouch && (int32_t)(ms - coolUntil) >= 0) { s = ARMED; pitch0 = pitch; }
        return 0;
      case ARMED:
        if (recentTouch) { reset(ms); return 0; }
        if (fabsf(roll - base) <= DEAD) { base += (roll - base) * 0.02f; pitch0 += (pitch - pitch0) * 0.02f; return 0; }
        s = RISING; t0 = ms; dir = roll > base ? 1 : -1; return 0;
      case RISING: {
        float d = (roll - base) * dir;
        if (d < 0 || ms - t0 > RISE || fabsf(pitch - pitch0) > PITCH || recentTouch) { reset(ms); return 0; }
        if (d >= TRIGGER) { s = PEAK; t0 = ms; peak = d; }
        return 0;
      }
      case PEAK: {
        float d = (roll - base) * dir; if (d > peak) peak = d;
        if (d > MAX || d < -RETURN || ms - t0 > BACK || fabsf(pitch - pitch0) > PITCH || recentTouch) { reset(ms); return 0; }
        if (d <= RETURN) { s = WAIT; since = ms; coolUntil = ms + COOLDOWN; return -dir; }   // right edge dips (roll -) = next
        return 0;
      }
    }
    return 0;
  }
};

}  // namespace tilt
