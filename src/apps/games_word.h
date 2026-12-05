#pragma once
// Word: find the day's five-letter word in six guesses. One word a day, the same on every device: the answer is
// picked from our own answer list (games_word_data.h, made by tools/word_lists.py) by
// games::Rng(games::daySeed(yyyymmdd, WORD_SALT)). After a guess each letter is marked: in its place (an ink tile),
// in the word but elsewhere (a thick border and a dot), or not in the word (light grey). A repeated letter is marked
// "elsewhere" only as many times as the answer still has it unmatched. The last 30 days can be played from the date
// pill; the statistics count only a game finished on its own day.
//
// The file (games::save "word"), one line each, any line that does not parse is skipped:
//   word 1
//   stats streak=7 best=11 ended=0 last=20261117 missed=1 dist=0,2,7,10,4,1
//   day 20261117 STORE,REACH PE 0        guesses or "-", the letters typed or "-", 1 when finished on its own day
//
// dump(), one line:
//   word day=20261117 guesses=STORE,REACH typing=PE state=play answer=PERCH streak=7 best=11 played=24
//        dist=0,2,7,10,4,1 marks=--EE-,EP-PP view=board focus=- note=-
// state: play, won, lost. marks: one group a guess, P in place, E elsewhere, - not in the word. view: board, result,
// stats. focus: the key under the button outline (A..Z, ENTER, DEL, DATE, LIST, SEE, DONE) or -. note: the message
// in the strip, short (too few letters), unknown (not in the word list) or -. Empty lists print as -.
// The answer is in dump() for the tests; nothing draws it before the game has ended.
//
// Landscape is not designed and cannot hold the grid (352 px) beside the keys (480 px) in 800, so in landscape the
// game asks to be turned upright.
#include <string.h>
#include <stdlib.h>
#include "games.h"
#include "games_word_data.h"

namespace games_word {
using namespace ui;

// ---- days: yyyymmdd to a count of days and back (the civil-calendar arithmetic everyone uses), for "yesterday" ----
inline int32_t dayNumber(uint32_t d) {   // days since 1 January 1970
  int y = (int)(d / 10000), m = (int)(d / 100 % 100), dd = (int)(d % 100); if (m < 1) m = 1; if (m > 12) m = 12; if (dd < 1) dd = 1;
  y -= m <= 2; int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + dd - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}
inline uint32_t dateOf(int32_t z) {
  z += 719468; int era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9, y = yoe + era * 400 + (m <= 2);
  return (uint32_t)y * 10000u + (uint32_t)m * 100u + (uint32_t)d;
}
inline uint32_t dayBefore(uint32_t d, int n = 1) { return dateOf(dayNumber(d) - n); }
inline std::string dayLabel(uint32_t d) {   // "Tue 17 Nov"
  static const char *const WD[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  return std::string(WD[((dayNumber(d) % 7) + 11) % 7]) + " " + games::dateLabel(d);   // day 0 was a Thursday
}

// ---- the words ----
inline bool known(const std::string &w) {   // an upper-case guess, looked up in the sorted list
  if (w.size() != 5) return false; char k[5]; for (int i = 0; i < 5; i++) k[i] = (char)(w[i] | 32);
  int lo = 0, hi = WORD_GUESSES - 1;
  while (lo <= hi) { int mid = (lo + hi) / 2, c = memcmp(k, WORD_GUESS + mid * 5, 5); if (!c) return true; if (c < 0) hi = mid - 1; else lo = mid + 1; }
  return false;
}
inline std::string answerFor(uint32_t day) {
  games::Rng r(games::daySeed(day, WORD_SALT)); const char *p = WORD_GUESS + 5 * WORD_ANSWER[r.below(WORD_ANSWERS)];
  std::string a(p, 5); for (auto &c : a) c = (char)(c - 32); return a;
}
enum Mark : uint8_t { NONE, ABSENT, ELSEWHERE, PLACED };
// Letters in place are taken first; what is left of the answer is then handed out from the left, so a letter guessed
// twice is "elsewhere" twice only when the answer has two of it waiting.
inline void mark(const std::string &g, const std::string &a, Mark out[5]) {
  int left[26] = {};
  for (int i = 0; i < 5; i++) { if (g[i] == a[i]) out[i] = PLACED; else { out[i] = ABSENT; left[a[i] - 'A']++; } }
  for (int i = 0; i < 5; i++) if (out[i] != PLACED && left[g[i] - 'A'] > 0) { out[i] = ELSEWHERE; left[g[i] - 'A']--; }
}

// ---- what is kept ----
static const char *const ID = "word";
static constexpr int DAYS = 30;   // how far back a day can be played, and how long a day's guesses are kept
struct Rec {
  uint32_t day = 0; std::vector<std::string> guesses; std::string typing; bool own = false;   // own: finished on its own day, so counted
  bool won() const { return !guesses.empty() && guesses.back() == answerFor(day); }
  bool over() const { return won() || guesses.size() >= 6; }
};
struct Stats { int streak = 0, best = 0, ended = 0, missed = 0, dist[6] = {0, 0, 0, 0, 0, 0}; uint32_t last = 0; };   // last: the last day solved on its day; ended: the streak a miss ended
std::vector<Rec> recs; Stats stats; bool loaded = false;

inline Rec *find(uint32_t day) { for (auto &r : recs) if (r.day == day) return &r; return nullptr; }
inline Rec &at(uint32_t day) { if (Rec *r = find(day)) return *r; recs.emplace_back(); recs.back().day = day; return recs.back(); }
// A streak lapses by a day passing with nothing played, which no event tells us of: so it is worked out when read.
inline int streakNow() { uint32_t t = games::today(); return stats.last == t || stats.last == dayBefore(t) ? stats.streak : 0; }
inline int played() { int n = stats.missed; for (int v : stats.dist) n += v; return n; }
inline bool letters(const std::string &s) { for (char c : s) if (c < 'A' || c > 'Z') return false; return true; }
inline std::string joined(const std::vector<std::string> &v) { std::string o; for (auto &g : v) o += (o.empty() ? "" : ",") + g; return o.empty() ? "-" : o; }

inline void load() {
  loaded = true; recs.clear(); stats = Stats(); std::string s; if (!games::load(ID, s)) return;
  size_t i = 0;
  while (i < s.size()) {
    size_t e = s.find('\n', i); if (e == std::string::npos) e = s.size(); std::string line = s.substr(i, e - i); i = e + 1;
    Stats t; unsigned last = 0, day = 0; char g[64], ty[16]; int own = 0;
    if (sscanf(line.c_str(), "stats streak=%d best=%d ended=%d last=%u missed=%d dist=%d,%d,%d,%d,%d,%d", &t.streak, &t.best, &t.ended, &last, &t.missed, &t.dist[0], &t.dist[1], &t.dist[2], &t.dist[3], &t.dist[4], &t.dist[5]) == 11) {
      bool ok = t.streak >= 0 && t.best >= 0 && t.ended >= 0 && t.missed >= 0; for (int v : t.dist) ok = ok && v >= 0;
      if (ok) { t.last = last; stats = t; }
    } else if (sscanf(line.c_str(), "day %u %63s %15s %d", &day, g, ty, &own) == 4 && day > 19700101u && day < 99991231u && !find(day)) {
      Rec r; r.day = day; r.own = own == 1; std::string a = answerFor(day), gs = g; bool ok = true;
      if (gs != "-") for (size_t p = 0; ok && p < gs.size(); p += 6) {   // five letters, a comma between; none after the game ended
        std::string w = gs.substr(p, 5); ok = w.size() == 5 && letters(w) && (p + 5 == gs.size() || gs[p + 5] == ',') && !r.over(); if (ok) r.guesses.push_back(w);
      }
      if (strcmp(ty, "-")) { r.typing = ty; ok = ok && r.typing.size() <= 5 && letters(r.typing); }
      if (r.over()) r.typing.clear(); else r.own = false;
      if (ok) recs.push_back(r);
    }
  }
}
inline void store() {
  // Days too old to be opened again are dropped, and the list is never let grow past what the past-days list shows.
  uint32_t oldest = dayBefore(games::today(), DAYS - 1);
  for (size_t k = 0; k < recs.size();) { if (recs[k].day < oldest || (recs[k].guesses.empty() && recs[k].typing.empty())) recs.erase(recs.begin() + k); else k++; }
  while (recs.size() > DAYS + 10) { size_t m = 0; for (size_t k = 1; k < recs.size(); k++) if (recs[k].day < recs[m].day) m = k; recs.erase(recs.begin() + m); }
  char b[160]; snprintf(b, sizeof b, "word 1\nstats streak=%d best=%d ended=%d last=%u missed=%d dist=%d,%d,%d,%d,%d,%d\n", stats.streak, stats.best, stats.ended, (unsigned)stats.last, stats.missed,
                        stats.dist[0], stats.dist[1], stats.dist[2], stats.dist[3], stats.dist[4], stats.dist[5]);
  std::string s = b;
  for (auto &r : recs) { snprintf(b, sizeof b, "day %u ", (unsigned)r.day); s += b + joined(r.guesses) + " " + (r.typing.empty() ? "-" : r.typing) + (r.own ? " 1\n" : " 0\n"); }
  games::save(ID, s);
}
inline std::string dayStatus(uint32_t day) {   // a line of the past-days list
  Rec *r = find(day); if (!r || (r->guesses.empty() && r->typing.empty())) return "Not played";
  if (r->won()) return "Solved in " + std::to_string(r->guesses.size());
  return r->over() ? std::string("Missed") : std::to_string(r->guesses.size()) + " of 6 guesses";
}

// ---- drawing shared by the board, the result and the how-to card ----
// A letter on a tile or key. Light grey is a dither on this glass, and a letter straight on it is hard to read, so on
// grey the letter is given a 2 px rim of paper first.
inline void letter(const Font &f, int cx, int cy, char ch, Mark m) {
  char s[2] = {ch, 0};
  if (m == ABSENT) for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) if ((dx || dy) && abs(dx) + abs(dy) < 4) text(f, cx + dx, cy + dy, s, CENTER, WHITE);
  text(f, cx, cy, s, CENTER, m == PLACED ? WHITE : BLACK);
}
inline void tile(const Rect &r, char ch, Mark m, const Font &f = F32B) {   // 64 px: the grid, the answer row, the legend
  if (m == PLACED) fillRound(r.x, r.y, r.w, r.h, 10);
  else if (m == ABSENT) fillRound(r.x, r.y, r.w, r.h, 10, LIGHT);
  else if (m == ELSEWHERE) { outline(r.x, r.y, r.w, r.h, 10, 6); cv.fillCircle(r.x + r.w - 14, r.y + 14, 6, BLACK); }
  else outline(r.x, r.y, r.w, r.h, 10);
  if (ch) letter(f, r.x + r.w / 2, r.y + r.h / 2, ch, m);
}
inline bool upright() { return portrait(); }
inline void turnMessage() { cv.clear(); statusBar(); text(F24, W() / 2, H() / 2, "Turn the device upright to play Word", CENTER); }

// ---- how to play: a card of its own, since it shows the three tiles ----
struct HowTo : Screen {
  Rect done() { return {M, 696, 432, 80}; }
  Rect closeBox() { return {W() - 88, SB_H, 88, NAV_H}; }
  void draw() override {
    if (!upright()) { turnMessage(); return; }
    cv.clear(); statusBar(); navHeader("How to play", 64); icon(IC32, 424, SB_H + NAV_H / 2, IC_X);
    std::string l[3]; int n = wrap(F22, "Find the five-letter word in six guesses. Everyone gets the same word each day.", 432, 3, l);
    for (int i = 0; i < n; i++) text(F22, M, 135 + i * 28, l[i]);
    caption(M, 228, "AFTER EACH GUESS");
    static const char *const WHAT[3] = {"Right letter, right place", "In the word, but in another place", "Not in the word"};
    static const Mark MK[3] = {PLACED, ELSEWHERE, ABSENT};
    for (int i = 0; i < 3; i++) { tile({M, 256 + i * 80, 64, 64}, "ERA"[i], MK[i]); text(F22, 104, 288 + i * 80, WHAT[i]); }
    rule(M, 504, 432);
    n = wrap(F22, "The keys take the same three marks. Tap the date to play a past day.", 432, 2, l);
    for (int i = 0; i < n; i++) text(F22, M, 535 + i * 28, l[i]);
    n = wrap(F22, "Buttons: Up and Down move the outline, OK presses.", 432, 2, l);
    for (int i = 0; i < n; i++) text(F22, M, 607 + i * 28, l[i]);
    Rect d = done(); fillRound(d.x, d.y, d.w, d.h, 20); text(F28B, d.x + d.w / 2, d.y + d.h / 2, "Got it", CENTER, WHITE);
  }
  bool onEvent(const Event &e) override {
    if (!upright()) { if (e.type == Ev::Key && e.arg == hal::ACT_SELECT) { pop(); return true; } return e.type == Ev::Tap; }
    if (e.type == Ev::Tap && (inside(done(), e.x, e.y) || inside(closeBox(), e.x, e.y))) { pop(); return true; }
    if (e.type == Ev::Key && e.arg == hal::ACT_SELECT) { pop(); return true; }   // OK is "Got it"; left alone it would be the board's power key
    return e.type == Ev::Tap;
  }
} howTo;

// ---- the game ----
struct Play : Screen {
  enum View : uint8_t { BOARD, RESULT, STATS };
  enum { K_ENTER = 26, K_DEL = 27, F_DATE = 100, F_LIST, F_SEE, F_DONE };   // what can hold the outline; 0..25 are the letters A..Z
  uint32_t day = 0, wasToday = 0; View view = BOARD, before = BOARD; int focus = -1; const char *note = nullptr;

  Rec *rec() { return find(day); }
  bool over() { Rec *r = rec(); return r && r->over(); }
  void show(uint32_t d) { day = d; view = over() ? RESULT : BOARD; focus = -1; note = nullptr; invalidate(); }
  void enter() override { load(); wasToday = games::today(); show(wasToday); }   // opened afresh: today's word

  // ---- geometry (portrait, 480 x 800) ----
  static Rect cell(int row, int col) { return {64 + col * 72, 120 + row * 72, 64, 64}; }
  Rect pill() { int w = (44 + width(F20M, dayLabel(day)) + 18 + 3) & ~3; return {384 - w, 60, w, 40}; }
  Rect pillTarget() { Rect p = pill(); return {p.x - 8, SB_H, p.w + 16, NAV_H}; }
  static Rect seeBtn() { return {24, 664, 208, 64}; }
  Rect doneBtn() { return view == STATS ? Rect{24, 664, 432, 64} : Rect{248, 664, 208, 64}; }
  static Rect key(int k) {   // 44 x 56, pitched 48 x 64: three rows, Enter and Delete at the ends of the last
    static const char *const ROWS[3] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
    if (k == K_ENTER) return {2, 728, 68, 56};
    if (k == K_DEL) return {410, 728, 68, 56};
    for (int r = 0; r < 3; r++) if (const char *p = strchr(ROWS[r], 'A' + k)) return {(r == 0 ? 2 : r == 1 ? 26 : 74) + (int)(p - ROWS[r]) * 48, 600 + r * 64, 44, 56};
    return {0, 0, 0, 0};
  }
  static Rect target(const Rect &r) { return {r.x - 2, r.y - 4, r.w + 4, r.h + 8}; }
  static const int *keyOrder() {   // the keys as the outline walks them: row by row, left to right
    static const int O[28] = {16, 22, 4, 17, 19, 24, 20, 8, 14, 15,  0, 18, 3, 5, 6, 7, 9, 10, 11,  K_ENTER, 25, 23, 2, 21, 1, 13, 12, K_DEL};
    return O;
  }
  int order(int *o) {   // everything the buttons can reach in this view, in the order Down goes
    int n = 0;
    if (view == BOARD && !over()) for (int i = 0; i < 28; i++) o[n++] = keyOrder()[i];
    if (view == RESULT) o[n++] = F_SEE;
    if (view != BOARD) o[n++] = F_DONE;
    o[n++] = F_DATE; o[n++] = F_LIST; return n;
  }
  Rect focusBox(int f) {
    if (f == F_DATE) return pill();
    if (f == F_LIST) return {W() - 64, SB_H + 8, 48, 48};
    if (f == F_SEE) return seeBtn();
    if (f == F_DONE) return doneBtn();
    return key(f);
  }
  static int rowOf(int f) { return f >= F_DATE ? 3 : key(f).y < 664 ? 0 : key(f).y < 728 ? 1 : 2; }

  // ---- drawing ----
  void drawHeader() {
    games::header("Word", 176); Rect p = pill(); outline(p.x, p.y, p.w, p.h, 20);
    icon(IC22, p.x + 24, p.y + 20, IC_CALENDAR); text(F20M, p.x + 44, p.y + 20, dayLabel(day));
  }
  void drawKey(int k, Mark m) {
    Rect r = key(k); int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    if (k == K_ENTER) { outline(r.x, r.y, r.w, r.h, 8); text(F20M, cx, cy, "Enter", CENTER); return; }
    if (k == K_DEL) { outline(r.x, r.y, r.w, r.h, 8); icon(IC28, cx, cy, IC_DELETE); return; }
    if (m == PLACED) fillRound(r.x, r.y, r.w, r.h, 8);
    else if (m == ABSENT) fillRound(r.x, r.y, r.w, r.h, 8, LIGHT);
    else if (m == ELSEWHERE) { outline(r.x, r.y, r.w, r.h, 8, 4); cv.fillCircle(r.x + r.w - 12, r.y + 12, 4, BLACK); }
    else outline(r.x, r.y, r.w, r.h, 8, 1);
    letter(F24S, cx, cy, (char)('A' + k), m);
  }
  void drawBoard() {
    Rec *r = rec(); std::string a = answerFor(day); Mark best[26] = {}; int ng = r ? (int)r->guesses.size() : 0;
    for (int row = 0; row < 6; row++) {
      Mark m[5] = {NONE, NONE, NONE, NONE, NONE}; std::string w = row < ng ? r->guesses[row] : row == ng && r ? r->typing : std::string();
      if (row < ng) { mark(w, a, m); for (int i = 0; i < 5; i++) if (m[i] > best[w[i] - 'A']) best[w[i] - 'A'] = m[i]; }   // a key takes the best its letter has had
      for (int c = 0; c < 5; c++) tile(cell(row, c), c < (int)w.size() ? w[c] : 0, m[c]);
    }
    // the strip between the grid and the keys: the one place a message shows, so only it refreshes
    if (note) { fillRound(96, 550, 288, 40, 20); text(F22M, 240, 570, note, CENTER, WHITE); }
    else if (r && r->over()) text(F22, 240, 570, r->won() ? "Solved in " + std::to_string(ng) : "The word was " + a, CENTER);
    for (int k = 0; k < 28; k++) drawKey(k, k < 26 ? best[k] : NONE);
  }
  void drawResult() {
    Rec *r = view == RESULT ? rec() : nullptr; bool won = r && r->won(); int n = r ? (int)r->guesses.size() : 0, now = streakNow();
    std::string a = answerFor(day), title, sub = "Streak " + std::to_string(now) + (now == 1 ? " day" : " days");
    if (r) { for (int c = 0; c < 5; c++) tile({cell(0, c).x, 128, 64, 64}, a[c], won ? PLACED : NONE); title = won ? "Solved in " + std::to_string(n) + (n == 1 ? " guess" : " guesses") : "The word was " + a; }
    else title = "Statistics";
    if (r && !r->own) sub = "Played late \xC2\xB7 not counted";
    else { if (r && !won && day == games::today() && stats.ended > 0) sub = "Streak ended at " + std::to_string(stats.ended); sub += " \xC2\xB7 best " + std::to_string(stats.best); }
    text(F28S, 240, 228, title, CENTER); text(F22, 240, 264, sub, CENTER);
    card({24, 296, 432, 304}); caption(44, 325, "GUESSES");
    text(F20, 436, 325, std::to_string(played()) + " played" + (stats.missed ? " \xC2\xB7 " + std::to_string(stats.missed) + " missed" : std::string()), RIGHT);
    int top = 1; for (int v : stats.dist) if (v > top) top = v;
    for (int i = 0; i < 6; i++) {   // a bar a number of guesses; this game's own bar in ink when it was counted
      int cy = 360 + i * 40, v = stats.dist[i], w = 280 * v / top; if (w < 8) w = 8; bool mine = won && r->own && i == n - 1;
      char d[2] = {(char)('1' + i), 0}; text(F22B, 44, cy, d);
      fillRound(76, cy - 12, w, 24, 4, mine ? BLACK : LIGHT); text(mine ? F22B : F22, 76 + w + 16, cy, std::to_string(v));
    }
    if (r && day == games::today()) text(F22, 240, 631, "Next word tomorrow", CENTER);
    if (view == RESULT) games::button(seeBtn(), "See board", false, F24B);
    games::button(doneBtn(), "Done", true, F24B);
  }
  void draw() override {
    if (!upright()) { turnMessage(); return; }
    cv.clear(); statusBar(); drawHeader();
    if (view == BOARD) drawBoard(); else drawResult();
    if (focus >= 0) games::focusRing(focusBox(focus), focus == F_DATE ? 20 : focus < 28 ? 8 : 16);
  }

  // ---- playing ----
  void finish(Rec &r) {   // the last guess is in: count it if this is the day's own day, and show the result
    bool won = r.won(); uint32_t t = games::today(); r.own = r.day == t;
    if (r.own && won) { stats.streak = stats.last == dayBefore(t) ? stats.streak + 1 : 1; stats.last = t; stats.ended = 0; if (stats.streak > stats.best) stats.best = stats.streak; stats.dist[r.guesses.size() - 1]++; }
    if (r.own && !won) { stats.ended = streakNow(); stats.streak = 0; stats.missed++; }
    sound::play(won ? sound::WIN : sound::LOSE); view = RESULT; focus = -1;
  }
  void press(int k) {   // one key, from a tap or from OK: one sound each
    if (over()) return;
    Rec &r = at(day); note = nullptr;
    if (k < 26) { if (r.typing.size() < 5) { r.typing += (char)('A' + k); sound::play(sound::TICK); } else sound::play(sound::BAD); }
    else if (k == K_DEL) { if (!r.typing.empty()) { r.typing.pop_back(); sound::play(sound::TICK); } }
    else if (r.typing.size() < 5) { note = "Not enough letters"; sound::play(sound::BAD); }
    else if (!known(r.typing)) { note = "Not in the word list"; sound::play(sound::BAD); }   // the guess stays in its row to be corrected
    else { r.guesses.push_back(r.typing); r.typing.clear(); if (r.over()) finish(r); else sound::play(sound::PLACE); }
    store(); invalidate();
  }
  void menu() {
    std::vector<std::string> items; if (view == BOARD && over()) items.push_back("Result");
    items.push_back("How to play"); items.push_back("Past days"); if (view != STATS) items.push_back("Statistics");
    std::vector<std::string> names = items;
    games::sheet.open("Word", items, [this, names](int i) {
      const std::string &s = names[i];
      if (s == "Result") view = RESULT; else if (s == "Statistics") { before = view; view = STATS; } else if (s == "How to play") push(&howTo); else pastDays();
      focus = -1; note = nullptr; invalidate();
    });
  }
  void pastDays();
  void activate(int f) {
    if (f == F_DATE) pastDays();
    else if (f == F_LIST) menu();
    else if (f == F_SEE) { view = BOARD; focus = -1; invalidate(); }
    else if (f == F_DONE) { if (view == STATS) { view = before; focus = -1; invalidate(); } else pop(); }
    else press(f);
  }
  void moveFocus(int d, bool jump) {
    int o[32], n = order(o), at = -1; for (int i = 0; i < n; i++) if (o[i] == focus) at = i;
    if (at < 0) at = d > 0 ? 0 : n - 1;
    else if (!jump || view != BOARD || over()) { at += d; if (at >= n) at = 0; }   // above the first the outline is put away
    else {   // a long press: the key nearest above or below, a row away; the header is the row past the last
      int row = (rowOf(focus) + d + 4) % 4, cx = focusBox(focus).x + focusBox(focus).w / 2, bestD = 1 << 30;
      for (int i = 0; i < n; i++) { Rect b = focusBox(o[i]); int dx = abs(b.x + b.w / 2 - cx); if (rowOf(o[i]) == row && dx < bestD) { bestD = dx; at = i; } }
    }
    focus = at < 0 ? -1 : o[at]; invalidate();
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick) {   // midnight with today's word open: the new day's word takes its place
      uint32_t t = games::today(); if (t != wasToday) { if (day == wasToday) show(t); wasToday = t; }
      return false;
    }
    if (!upright()) return e.type == Ev::Tap;
    if (e.type == Ev::Key || e.type == Ev::KeyLong) {
      if (e.arg == hal::ACT_SELECT) { if (e.type != Ev::Key || focus < 0) return false; activate(focus); return true; }   // with no outline OK is the system's: back, or sleep on a board whose OK is its power key
      moveFocus(e.arg == hal::ACT_NEXT ? 1 : -1, e.type == Ev::KeyLong); return true;
    }
    if (e.type != Ev::Tap && e.type != Ev::LongPress && e.type != Ev::Swipe) return false;
    if (focus >= 0) { focus = -1; invalidate(); }   // any touch puts the outline away
    if (e.type == Ev::Swipe) return view == BOARD;   // a finger sliding over the keys is not "back"
    if (e.type != Ev::Tap) return true;
    if (inside(games::menuButton(), e.x, e.y)) { menu(); return true; }
    if (inside(pillTarget(), e.x, e.y)) { pastDays(); return true; }
    if (view == BOARD) { if (!over()) for (int k = 0; k < 28; k++) if (inside(target(key(k)), e.x, e.y)) { press(k); break; } }
    else if (view == RESULT && inside(seeBtn(), e.x, e.y)) activate(F_SEE);
    else if (inside(doneBtn(), e.x, e.y)) activate(F_DONE);
    return true;
  }
} screen;

// ---- past days: the last 30, newest first; choosing one plays or shows that day's word ----
struct Past : Paged {
  int count() override { return DAYS; }
  int perPage() override { return (H() - CONTENT_Y - 48) / ROW_H; }
  Rect slot(int k) override { return {0, CONTENT_Y + k * ROW_H, W(), ROW_H}; }
  Rect focusRect(int k) override { return {8, CONTENT_Y + k * ROW_H + 4, W() - 16, ROW_H - 8}; }
  void enter() override { page = 0; focus = -1; }
  void draw() override {
    clamp(); cv.clear(); statusBar(); navHeader("Past days"); int per = perPage(); uint32_t t = games::today();
    for (int k = 0; k < per && page * per + k < DAYS; k++) {
      int i = page * per + k; Rect r = slot(k); uint32_t d = dayBefore(t, i); int cy = r.y + r.h / 2;
      text(F28, M, cy, i ? dayLabel(d) : std::string("Today")); icon(IC28, W() - M - 14, cy, IC_CHEVRON_RIGHT); text(F22, W() - M - 28 - 12, cy, dayStatus(d), RIGHT);
      if (k < per - 1 && i < DAYS - 1) rule(M, r.y + r.h - 1, W() - 2 * M);
    }
    drawPaging();
  }
  void activate(int i) override { if (i < 0 || i >= DAYS) return; pop(); screen.show(dayBefore(games::today(), i)); }
} past;
inline void Play::pastDays() { push(&past); }

// ---- for the Games menu and the tests ----
inline std::string status() {
  if (!loaded) load();
  Rec *r = find(games::today());
  if (!r || r->guesses.empty()) return "Today's word not played";
  if (r->won()) return "Solved in " + std::to_string(r->guesses.size()) + " \xC2\xB7 streak " + std::to_string(streakNow());
  if (r->over()) return "Missed today \xC2\xB7 streak " + std::to_string(streakNow());
  return "Today: " + std::to_string(r->guesses.size()) + " of 6 guesses";
}
inline std::string dump() {
  if (!loaded) load();
  uint32_t day = screen.day ? screen.day : games::today(); Rec *r = find(day); std::string a = answerFor(day), marks; char b[96];
  if (r) for (auto &g : r->guesses) { Mark m[5]; mark(g, a, m); if (!marks.empty()) marks += ','; for (int i = 0; i < 5; i++) marks += m[i] == PLACED ? 'P' : m[i] == ELSEWHERE ? 'E' : '-'; }
  int f = screen.focus; std::string fs = f < 0 ? "-" : f < 26 ? std::string(1, (char)('A' + f)) : f == Play::K_ENTER ? "ENTER" : f == Play::K_DEL ? "DEL" : f == Play::F_DATE ? "DATE" : f == Play::F_LIST ? "LIST" : f == Play::F_SEE ? "SEE" : "DONE";
  std::string o = "word day=" + std::to_string(day) + " guesses=" + (r ? joined(r->guesses) : "-") + " typing=" + (r && !r->typing.empty() ? r->typing : "-");
  o += std::string(" state=") + (!r || !r->over() ? "play" : r->won() ? "won" : "lost") + " answer=" + a;
  snprintf(b, sizeof b, " streak=%d best=%d played=%d dist=%d,%d,%d,%d,%d,%d", streakNow(), stats.best, played(), stats.dist[0], stats.dist[1], stats.dist[2], stats.dist[3], stats.dist[4], stats.dist[5]); o += b;
  o += " marks=" + (marks.empty() ? "-" : marks) + " view=" + (screen.view == Play::BOARD ? "board" : screen.view == Play::RESULT ? "result" : "stats") + " focus=" + fs;
  o += std::string(" note=") + (!screen.note ? "-" : screen.note[4] == 'e' ? "short" : "unknown");
  return o;
}
static games::Add add({ID, "Word", IC_BOOK_A, &screen, status, dump});

}  // namespace games_word
