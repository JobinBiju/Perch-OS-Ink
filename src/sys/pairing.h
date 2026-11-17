#pragma once
// Pairing a browser with the device, the same scheme as Perch on the LCD board so one portal page works with both.
// There are no accounts. While Settings > Portal is open the device shows a 6-digit code that changes every minute; a
// browser that sends it back gets a token, which every other portal API call must carry. A token asked to be kept
// lasts 30 days and is stored; the others last until the device restarts. Five wrong codes lock pairing for a minute.
// The web server that calls tryPair() and ok() arrives with the board's network service.
#include <string.h>
#include <string>
#include "../hal/hal.h"
#include "store.h"

namespace pairing {

struct Token { char t[17]; uint32_t exp; };   // exp: epoch seconds, 0 = until restart, 0xFFFFFFFF = no clock when issued
Token toks[8]; int ntoks = 0;
bool showing = false;   // codes are only accepted while the Portal screen is open
uint32_t code = 0, prev = 1000000, at = 0, lockUntil = 0; int fails = 0; bool started = false;

inline uint32_t epoch() { uint32_t e = 0; hal::Clock *c = hal::board().clock; return c && c->now(e) ? e : 0; }
inline void fresh() { code = hal::entropy() % 1000000; at = hal::ms(); started = true; }
// call often while the code is on screen: a new one every minute
inline void tick() { if (!started || hal::ms() - at >= 60000) { prev = started ? code : 1000000; fresh(); } }
inline int left() { return started ? (hal::ms() - at >= 60000 ? 0 : 60 - (int)((hal::ms() - at) / 1000)) : 0; }   // seconds this code has left
inline int count() { return ntoks; }

inline void save() {
  std::string v;
  for (int i = 0; i < ntoks; i++) if (toks[i].exp) { if (!v.empty()) v += ','; v += toks[i].t; v += ':'; v += std::to_string(toks[i].exp); }
  store::set("ptok", v); store::save();
}
inline void load() {
  std::string v = store::get("ptok"); ntoks = 0;
  while (!v.empty() && ntoks < 8) {
    size_t c = v.find(','); std::string one = v.substr(0, c); v = c == std::string::npos ? "" : v.substr(c + 1);
    if (one.size() < 18 || one[16] != ':') continue;
    memcpy(toks[ntoks].t, one.data(), 16); toks[ntoks].t[16] = 0; toks[ntoks].exp = strtoul(one.c_str() + 17, nullptr, 10); ntoks++;
  }
}
inline void forgetAll() { ntoks = 0; save(); }
inline void forget(const std::string &t) { for (int i = 0; i < ntoks; i++) if (t == toks[i].t) { toks[i] = toks[--ntoks]; save(); return; } }
// is this a token we issued, and still in date?
inline bool ok(const std::string &t) {
  if (t.size() != 16) return false;
  for (int i = 0; i < ntoks; i++) if (t == toks[i].t) {
    uint32_t e = epoch();
    if (toks[i].exp && toks[i].exp != 0xFFFFFFFF && e && e > toks[i].exp) { toks[i] = toks[--ntoks]; save(); return false; }   // the 30 days are up
    return true;
  }
  return false;
}

enum Result { PAIRED, CLOSED, LOCKED, WRONG };   // CLOSED: the Portal screen is not open
inline Result tryPair(const std::string &typed, bool keep, std::string &token) {
  if (!showing) return CLOSED;
  if (lockUntil && (int32_t)(hal::ms() - lockUntil) < 0) return LOCKED;
  tick(); uint32_t c = strtoul(typed.c_str(), nullptr, 10);
  bool good = typed.size() == 6 && (c == code || (c == prev && hal::ms() - at < 10000));   // the code just replaced still counts for 10 s
  if (!good) { if (++fails >= 5) { fails = 0; lockUntil = hal::ms() + 60000; if (!lockUntil) lockUntil = 1; } return WRONG; }
  fails = 0;
  if (ntoks == 8) { for (int i = 1; i < 8; i++) toks[i - 1] = toks[i]; ntoks = 7; }   // drop the oldest
  Token &k = toks[ntoks++]; snprintf(k.t, sizeof k.t, "%08lx%08lx", (unsigned long)hal::entropy(), (unsigned long)hal::entropy());
  uint32_t e = epoch(); k.exp = !keep ? 0 : e ? e + 30 * 86400UL : 0xFFFFFFFF;
  save(); prev = 1000000; fresh();   // a used code is spent
  token = k.t; return PAIRED;
}

}  // namespace pairing
