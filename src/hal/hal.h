#pragma once
// What the OS needs from a board. Apps and the UI see only these interfaces; a file in boards/ wires real drivers
// (or the desktop simulator) into them. An optional part is a null pointer, and the UI asks before showing its controls.
#include <stdint.h>
#include <string>
#include "../gfx/canvas.h"

namespace hal {

// How the panel should show a frame. Fast and Text are partial mono updates, Full clears ghosting, Grey shows all four levels.
enum class Refresh : uint8_t { Fast, Text, Full, Grey };
struct Panel {
  virtual bool begin() = 0;
  virtual void refresh(const uint8_t *fb, Rect area, Refresh mode) = 0;   // fb: Canvas::fb, panel-native; blocks until done
  virtual void sleep() = 0;                                               // controller off, image stays
  virtual ~Panel() {}
};

struct Touch {
  virtual bool begin() = 0;
  virtual bool read(int &px, int &py) = 0;        // true while a finger is down; panel-native pixels
  virtual void power(bool on) = 0;
  virtual ~Touch() {}
};

// Buttons are reported by meaning, so a board with different keys needs no change above this layer.
enum Action : uint8_t { ACT_PREV = 1, ACT_NEXT = 2, ACT_SELECT = 4 };
struct Keys {
  virtual uint8_t held() = 0;                     // mask of Actions pressed now
  virtual ~Keys() {}
};

enum Wake : uint8_t { WAKE_KEY = 1, WAKE_TIMER = 2, WAKE_MOTION = 4, WAKE_TOUCH = 8 };
struct Power {
  virtual void begin() = 0;                       // latch the supply on
  virtual int percent() = 0;
  virtual int millivolts() = 0;
  virtual bool external() = 0;                    // USB power present
  virtual uint8_t wakeSources() = 0;              // mask of Wake this board can sleep on
  virtual void deepSleep(uint8_t wake, uint32_t seconds) = 0;   // does not return
  virtual uint8_t wokeBy() = 0;
  virtual ~Power() {}
};

struct Clock {
  virtual bool now(uint32_t &epoch) = 0;          // false when the RTC lost its time
  virtual void set(uint32_t epoch) = 0;
  virtual ~Clock() {}
};

struct Motion {
  virtual int orientation() = 0;                  // rotation 0..3 that puts "up" at the top, or -1 lying flat
  virtual void armWake(bool on) = 0;              // interrupt on an orientation change
  virtual bool accel(float &x, float &y, float &z) = 0;   // specific force in g along the panel's x (right), y (down), z (out of the glass)
  virtual ~Motion() {}
};

// A volume of files. Every board has one on its internal flash, where books go by default (about 24 MB of the
// Sticky's 32 MB); a microSD card is a second, optional volume that may be absent.
struct Storage {
  virtual bool mount() = 0;                       // files appear under root(); false when there is no card
  virtual void unmount() = 0;
  virtual const char *root() = 0;
  virtual bool usage(uint64_t &used, uint64_t &total) = 0;   // bytes
  virtual ~Storage() {}
};

// tone: a note added to those waiting to be played, without waiting for it (hz 0: a rest). volume: 1 quiet .. 3 loud, for the notes after it.
struct Buzzer { virtual void tone(int hz, int ms) = 0; virtual void volume(int) {} virtual ~Buzzer() {} };
struct Env { virtual bool read(float &celsius, float &humidity) = 0; virtual ~Env() {} };   // optional
struct Light { virtual void set(uint8_t level) = 0; virtual ~Light() {} };                  // optional frontlight

// A second place for firmware beside the running one (sys/update.h). write() may be called from another task than the rest.
struct Updater {
  virtual uint32_t room() = 0;                    // the largest image it takes; 0 when there is no second place
  virtual bool begin(uint32_t size) = 0;          // empty the other place
  virtual bool write(const uint8_t *p, size_t n) = 0;
  virtual bool finish(const std::string &sha256) = 0;   // the bytes written have this SHA-256 (hex): start them next time
  virtual void abort() = 0;
  virtual ~Updater() {}
};

struct Board {
  const char *name;
  int partialBudget;        // partial refreshes allowed before a full one
  Panel *panel; Touch *touch; Keys *keys; Power *power; Clock *clock; Motion *motion; Storage *storage; Buzzer *buzzer;   // storage: the internal flash volume
  Storage *card; Env *env; Light *light;   // null when the board has none
  const char *id = "";                     // which firmware it takes, in the service's addresses
  Updater *updater = nullptr;
};
Board &board();             // defined once by the board being built
uint32_t ms();              // milliseconds since boot, likewise
uint32_t entropy();         // 32 random bits, from the hardware generator where there is one

}  // namespace hal
