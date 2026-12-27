#pragma once
// Updates over the air: new firmware from the same service the books come from, put beside the one that is running.
//   GET <url>/v1/firmware/<board>             {"board":"sticky","build":142,"version":"0.10.0","size":..,"sha256":"..","n1":"what is new","n2":..,"n3":..}
//                                             404 while there is none
//   GET <url>/v1/firmware/<board>/<build>.bin the image
// Only when someone asks: Settings > About > Software update checks, and Install downloads. The image goes straight into
// the other of the two places the flash has for firmware (hal::Updater), never into memory whole. It is started only
// when it came complete, its SHA-256 is the one named, and its build is a higher number than this one. The board gives
// the new firmware one start to prove itself; if it does not, the one before is started again, and `begin` says so.
#include <functional>
#include <string>
#include <vector>
#include "../hal/hal.h"
#include "state.h"
#include "store.h"
#include "sync.h"

#ifndef PERCH_BUILD
#define PERCH_BUILD 0            // the commit's place in the history (tools/pio_build.py); 0: not built from it
#endif

namespace update {

enum State { IDLE, CHECKING, CURRENT, AVAILABLE, INSTALLING, RESTARTING, PROBLEM };
enum Why { NONE, NO_WIFI, NO_ANSWER, STOPPED, DAMAGED, BATTERY, NO_ROOM, WENT_BACK };
struct Offer { std::string version, sha; uint32_t build = 0, size = 0; std::vector<std::string> notes; };

// set by the board: GET url and hand its bytes to `sink` as they come, on another task; returns the HTTP status, or < 0
// when the answer was cut short or `sink` refused
inline std::function<int(const std::string &url, const std::string &key, const std::function<bool(const uint8_t *, size_t)> &sink)> stream;
inline State state = IDLE; inline Why why = NONE; inline Offer offer; inline bool justUpdated = false;
inline uint32_t checkedAt = 0;             // when the service last answered, epoch seconds; 0 never
inline volatile uint32_t got = 0;          // bytes of the image so far
static constexpr int MIN_BATTERY = 30, TRIES = 3;
inline uint32_t thisBuild = PERCH_BUILD;   // (a variable, for the tests)

inline bool supported() { return hal::board().updater && hal::board().updater->room() > 0; }
inline int percent() { return offer.size ? (int)((uint64_t)got * 100 / offer.size) : 0; }
inline bool busy() { return state == CHECKING || state == INSTALLING || state == RESTARTING; }
inline void set(State s, Why w = NONE) { state = s; why = w; }

inline bool hex64(const std::string &s) { if (s.size() != 64) return false; for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false; return true; }
inline bool parse(const std::string &j, Offer &o) {   // what the service said, believed only when all of it makes sense
  Offer n; n.version = cloud::str(j, "version"); n.sha = cloud::str(j, "sha256");
  if (cloud::str(j, "board") != hal::board().id || !cloud::unum(j, "build", n.build) || !cloud::unum(j, "size", n.size) || !n.build || n.size < 65536 || !hex64(n.sha)) return false;
  if (n.version.empty() || n.version.size() > 16) return false;
  for (char c : n.version) if (!isdigit((unsigned char)c) && c != '.') return false;
  for (const char *k : {"n1", "n2", "n3"}) { std::string s = cloud::str(j, k); if (!s.empty()) n.notes.push_back(s.substr(0, 120)); }
  o = n; return true;
}
// asked for from the screen; the board's network service does them
inline void check() { if (busy() || !supported()) return; if (!st.wifi || !cloud::on()) set(PROBLEM, cloud::on() ? NO_WIFI : NO_ANSWER); else set(CHECKING); }
inline void install() {
  if (busy() || !supported() || !offer.build || offer.build <= thisBuild) return;
  if (!st.wifi) set(PROBLEM, NO_WIFI);
  else if (st.batPct < MIN_BATTERY && !st.external) set(PROBLEM, BATTERY);
  else { got = 0; set(INSTALLING); }
}
inline void retry() { if (offer.build > thisBuild && why != NO_ANSWER) install(); else check(); }   // after a problem

inline void lookUp() {
  std::string out; int code = cloud::http ? cloud::http("GET", cloud::url + "/v1/firmware/" + hal::board().id, cloud::key, "", out) : -1;
  Offer o; bool none = code == 404;
  if (!none && (code != 200 || !parse(out, o))) { set(PROBLEM, NO_ANSWER); return; }
  uint32_t now = 0; if (hal::board().clock && hal::board().clock->now(now) && now) { checkedAt = now; store::set("upchecked", std::to_string(checkedAt)); store::save(); }
  if (none || o.build <= thisBuild) { offer = Offer(); set(CURRENT); return; }
  offer = o; set(AVAILABLE);
}
inline void bring() {
  hal::Updater *u = hal::board().updater;
  if (offer.size > u->room()) { set(PROBLEM, NO_ROOM); return; }
  for (int i = 0; i < TRIES; i++) {
    got = 0; if (!u->begin(offer.size)) { set(PROBLEM, DAMAGED); return; }
    int code = stream ? stream(cloud::url + "/v1/firmware/" + hal::board().id + "/" + std::to_string(offer.build) + ".bin", cloud::key, [u](const uint8_t *p, size_t n) {
      if (n > offer.size - got || !u->write(p, n)) return false; got = got + n; return true; }) : -1;
    if (code == 200 && got == offer.size) {
      if (!u->finish(offer.sha)) { set(PROBLEM, DAMAGED); return; }   // not the image named: asking again would bring the same
      store::set("upto", std::to_string(offer.build)); store::set("upfrom", std::to_string(thisBuild)); store::save();
      set(RESTARTING); return;
    }
    u->abort(); if (code > 0 && code != 200) break;   // the service said no: that will not change in a second
  }
  set(PROBLEM, STOPPED);
}
// from the board's network service, while Wi-Fi is up: true when it did something. Installing takes minutes, and the
// board keeps the screen alive meanwhile as for any download.
inline bool service() {
  if (state == CHECKING) { lookUp(); return true; }
  if (state == INSTALLING) { bring(); return true; }
  return false;
}
inline void offline() { if (state == CHECKING || state == INSTALLING) set(PROBLEM, NO_WIFI); }   // Wi-Fi went before it began
// at the start, once the settings are read: whether the last update is the one running
// The note of what was installed stays until the new firmware is kept: cleared by its first start, on trial, it was
// gone when that start failed, and the one before it came back with nothing to say (seen on a device).
inline void kept() { if (store::get("upto").empty()) return; store::set("upto", ""); store::set("upfrom", ""); store::save(); }
inline void begin(bool onTrial = false) {
  checkedAt = strtoul(store::get("upchecked", "0").c_str(), nullptr, 10);
  uint32_t to = strtoul(store::get("upto", "0").c_str(), nullptr, 10); if (!to) return;
  if (thisBuild >= to) justUpdated = true; else set(PROBLEM, WENT_BACK);
  if (!onTrial) kept();
}

}  // namespace update
