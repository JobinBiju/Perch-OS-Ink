#pragma once
// Sounds: short patterns on the buzzer, for the games. Silent unless Sounds is on in Settings, at the loudness
// chosen there (Low, Medium, High). A board queues the notes and plays them by itself, so nothing here waits.
#include <string>
#include "../hal/hal.h"
#include "state.h"

namespace sound {

enum Snd { TICK, PLACE, GOOD, BAD, WIN, LOSE };
static const char *const NAMES[] = {"tick", "place", "good", "bad", "win", "lose"};
struct Note { int hz, ms; };   // hz 0: a rest
std::string heard;   // the sounds asked for since it was last cleared, by name (for tests; kept short)

inline int level() { return cfg.buzzer ? (cfg.sound < 1 ? 1 : cfg.sound > 3 ? 3 : cfg.sound) : 0; }
inline void play(Snd s) {
  static const Note TICK_N[] = {{2000, 12}}, PLACE_N[] = {{1600, 24}}, GOOD_N[] = {{1800, 40}, {0, 20}, {2400, 70}}, BAD_N[] = {{420, 90}, {0, 40}, {310, 140}},
                    WIN_N[] = {{1568, 80}, {1976, 80}, {2349, 80}, {0, 30}, {3136, 180}}, LOSE_N[] = {{880, 120}, {660, 120}, {440, 240}};
  static const struct { const Note *n; int count; } P[] = {{TICK_N, 1}, {PLACE_N, 1}, {GOOD_N, 3}, {BAD_N, 3}, {WIN_N, 5}, {LOSE_N, 3}};
  int lv = level(); if (!lv) return;
  if (heard.size() < 200) { if (!heard.empty()) heard += ' '; heard += NAMES[s]; }
  hal::Buzzer *b = hal::board().buzzer; if (!b) return;
  b->volume(lv); for (int i = 0; i < P[s].count; i++) b->tone(P[s].n[i].hz, P[s].n[i].ms);
}

}  // namespace sound
