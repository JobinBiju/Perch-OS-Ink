#pragma once
// Games: what the four games share, and the screen that lists them. A game is one header in apps/ (games_word.h,
// games_mines.h, games_sudoku.h, games_solitaire.h) that adds itself to games::list. Each keeps its own state in a
// small file under <storage>/games, written after every move, so a game is carried through sleep and restarts and
// there is never a "leave this game?" to answer.
#include <stdio.h>
#include <sys/stat.h>
#include <string>
#include <vector>
#include <functional>
#include "../ui/ui.h"
#include "../sys/store.h"
#include "../sys/sound.h"

namespace games {
using namespace ui;

// ---- the list of games ----
struct Game {
  const char *id, *name, *icon;          // id: lower case, the name of its file and of the simulator's open:<id>
  Screen *screen;                         // what the menu opens
  std::string (*status)();                // one line for the menu: "Medium · 12 min · 53 left", "New game"
  std::string (*dump)();                  // its state as text, for tests
};
inline std::vector<Game> &list() { static std::vector<Game> l; return l; }
struct Add { Add(const Game &g) { list().push_back(g); } };   // a game declares one of these

// ---- saving: one small text file a game ----
inline std::string dir() { hal::Storage *v = hal::board().storage; return v ? std::string(v->root()) + "/games" : ""; }
inline bool load(const char *id, std::string &out) {
  out.clear(); FILE *f = fopen((dir() + "/" + id + ".sav").c_str(), "rb"); if (!f) return false;
  char b[1024]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) out.append(b, n); fclose(f); return true;
}
inline bool save(const char *id, const std::string &s) {   // beside itself first, so a cut leaves the old file or the new
  std::string d = dir(); if (d.empty()) return false; mkdir(d.c_str(), 0755);
  std::string p = d + "/" + id + ".sav", tmp = p + ".tmp"; FILE *f = fopen(tmp.c_str(), "wb"); if (!f) return false;
  bool ok = fwrite(s.data(), 1, s.size(), f) == s.size(); ok = !fclose(f) && ok;
  if (ok) { remove(p.c_str()); ok = !rename(tmp.c_str(), p.c_str()); } else remove(tmp.c_str());
  return ok;
}

// ---- chance and dates ----
struct Rng {   // xorshift32: the same numbers on every board for the same seed
  uint32_t s; explicit Rng(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
  uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
  int below(int n) { return n > 0 ? (int)(next() % (uint32_t)n) : 0; }
};
uint32_t fixedSeed = 0;   // tests set it (the simulator's seed:<n>), so a "random" deal is the same every run
inline uint32_t freshSeed() {
  if (fixedSeed) return fixedSeed++;
  uint32_t e = 0; hal::Clock *c = hal::board().clock; if (c) c->now(e);
  static uint32_t n = 0; return (e * 2654435761u) ^ (hal::ms() * 40503u) ^ (++n * 0x85EBCA6Bu) ^ 0xA5A5A5A5u;
}
inline uint32_t today() { return (uint32_t)st.year * 10000u + (uint32_t)st.month * 100u + (uint32_t)st.day; }   // 20261117, as the status bar's clock has it
inline uint32_t daySeed(uint32_t yyyymmdd, uint32_t salt) { return (yyyymmdd * 2654435761u) ^ salt; }           // a day's puzzle, the same on every board
inline std::string dateLabel(uint32_t d) {   // "17 Nov"
  static const char *const MON[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  char b[16]; snprintf(b, sizeof b, "%u %s", (unsigned)(d % 100), MON[(d / 100 % 100 + 11) % 12]); return b;
}

// ---- time played, in whole minutes on the screen: the glass is not redrawn every second ----
struct Stopwatch {
  uint32_t secs = 0, since = 0; bool running = false;
  void start() { if (!running) { running = true; since = hal::ms(); } }
  void stop() { if (running) { secs += (hal::ms() - since) / 1000; running = false; } }
  uint32_t seconds() const { return secs + (running ? (hal::ms() - since) / 1000 : 0); }
  int minutes() const { return (int)(seconds() / 60); }
  std::string label() const { int m = minutes(); return m < 1 ? std::string("under a min") : std::to_string(m) + " min"; }
};

// ---- drawing shared by the games ----
// the header: the game's name, and the list button at its end that opens the game's menu; returns the button's rect
inline Rect menuButton() { return {W() - 64, SB_H, 64, NAV_H}; }
inline Rect header(const std::string &title, int right = 0) {
  Rect m = menuButton(); navHeader(title, 64 + right); icon(IC32, m.x + m.w / 2 - 8, m.y + m.h / 2, IC_LIST); return m;
}
// a button: an outline, or filled for the one that matters most
inline void button(const Rect &r, const std::string &label, bool filled = false, const Font &f = F24S) {
  if (filled) fillRound(r.x, r.y, r.w, r.h, 16); else outline(r.x, r.y, r.w, r.h, 16);
  text(f, r.x + r.w / 2, r.y + r.h / 2, label, CENTER, filled ? WHITE : BLACK);
}
inline void focusRing(const Rect &r, int radius = 12) { outline(r.x - 4, r.y - 4, r.w + 8, r.h + 8, radius + 4, 4); }

// ---- a short list of choices over a game: "New game", "How to play", ... ----
struct Sheet : Paged {
  std::string title; std::vector<std::string> items; std::function<void(int)> pick;
  void open(const std::string &t, std::vector<std::string> its, std::function<void(int)> fn) { title = t; items = std::move(its); pick = std::move(fn); page = 0; focus = -1; push(this); }
  int count() override { return (int)items.size(); }
  int perPage() override { return (H() - CONTENT_Y - 48) / ROW_H; }
  Rect slot(int k) override { return {0, CONTENT_Y + k * ROW_H, W(), ROW_H}; }
  Rect focusRect(int k) override { return {8, CONTENT_Y + k * ROW_H + 4, W() - 16, ROW_H - 8}; }
  void draw() override {
    clamp(); cv.clear(); statusBar(); navHeader(title); int per = perPage(), n = count();
    for (int k = 0; k < per && page * per + k < n; k++) {
      Rect r = slot(k); text(F28, M, r.y + r.h / 2, items[page * per + k]); icon(IC28, W() - M - 14, r.y + r.h / 2, IC_CHEVRON_RIGHT);
      if (k < per - 1 && page * per + k < n - 1) rule(M, r.y + r.h - 1, W() - 2 * M);
    }
    drawPaging();
  }
  void activate(int i) override { if (i < 0 || i >= count()) return; auto fn = pick; pop(); if (fn) fn(i); }   // closed first: the choice may open another screen
} sheet;

// ---- a page of words: how to play ----
struct Words : Screen {
  std::string title; std::vector<std::string> paras;
  void open(const std::string &t, std::vector<std::string> p) { title = t; paras = std::move(p); push(this); }
  Rect done() { return {M, H() - 96, W() - 2 * M, 64}; }
  void draw() override {
    cv.clear(); statusBar(); navHeader(title); int y = CONTENT_Y + 16; std::string l[8];
    for (auto &p : paras) { int n = wrap(F24, p, W() - 2 * M, 8, l); for (int i = 0; i < n; i++, y += 32) text(F24, M, y, l[i]); y += 16; }
    button(done(), "Got it", true);
  }
  bool onEvent(const Event &e) override {
    if ((e.type == Ev::Tap && inside(done(), e.x, e.y)) || (e.type == Ev::Key && e.arg == hal::ACT_SELECT)) { pop(); return true; }
    return e.type == Ev::Tap;
  }
} words;

// ---- Games: the list ----
struct Menu : Paged {
  int count() override { return (int)list().size(); }
  int perPage() override { return portrait() ? 4 : 4; }
  Rect slot(int k) override { return portrait() ? Rect{M, CONTENT_Y + 8 + k * 144, W() - 2 * M, 128} : Rect{M + (k % 2) * 384, CONTENT_Y + 8 + (k / 2) * 156, 368, 140}; }
  void enter() override { page = 0; focus = -1; }
  void draw() override {
    clamp(); cv.clear(); statusBar(); navHeader("Games"); int per = perPage(), n = count();
    for (int k = 0; k < per && page * per + k < n; k++) {
      const Game &g = list()[page * per + k]; Rect r = slot(k); card(r);
      icon(IC56, r.x + 24 + 28, r.y + r.h / 2, g.icon);
      text(F28S, r.x + 24 + 56 + 20, r.y + r.h / 2 - 18, g.name);
      text(F22, r.x + 24 + 56 + 20, r.y + r.h / 2 + 20, fit(F22, g.status ? g.status() : std::string(), r.w - 24 - 56 - 20 - 24));
    }
    drawPaging();
  }
  void activate(int i) override { if (i >= 0 && i < count() && list()[i].screen) push(list()[i].screen); }
} menuScreen;

}  // namespace games
