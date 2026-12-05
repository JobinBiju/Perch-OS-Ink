#pragma once
// Sudoku: four levels and a puzzle of the day, each kept in its own file so all five can be in play at once.
// One screen with two faces, the level picker and the board (in play, being made, or solved): the simulator's
// "game" and the Games menu know a game by its one screen.
//
// Buttons, on the board: Up and Down move the ring cell by cell, held they jump a row; OK takes the outline down to
// the keys (the first press, with no ring, only brings the ring up). On the keys: Up and Down step through 1-9,
// Erase, Notes, Undo, Hint and the list button, held they jump a row of keys; Up from "1" goes back to the board
// without placing; OK on a digit, Erase or Hint acts and returns to the board, on Notes or Undo acts and stays.
// On the picker: Up and Down move an outline over the daily card, the levels and the list button; OK with no
// outline leaves the game.
//
// dump(), for tests:
//   on the picker   sudoku screen=levels daily=<s> easy=<s> medium=<s> hard=<s> expert=<s> focus=<n|-> best=<e>,<m>,<h>,<x>
//                   <s>: none, play:<cells left> or solved; best: seconds, 0 for none
//   being made      sudoku slot=<name> state=making
//   on the board    sudoku slot=<name> state=play|solved left=<n> hints=<n> notes=on|off sel=<row>,<col>|- focus=<key>|- secs=<n> best=<n> marks=<n>
//                   then three lines of 81 characters, row by row: the givens (digits and dots), the grid as it
//                   stands (digits and dots), and the solution. Rows and columns count from 0; <key> is 1..9, erase,
//                   notes, undo, hint or menu (on a solved board: level, new or menu); marks is how many note digits are on the board.
#include "games.h"
#include "games_sudoku_gen.h"

namespace games_sudoku {
using namespace ui;

enum { DAILY = 4, SLOTS = 5 };
enum { NONE, PLAY, SOLVED };
static const char *const NAME[SLOTS] = {"Easy", "Medium", "Hard", "Expert", "Daily"};
static const char *const FILE_ID[SLOTS] = {"sudoku-easy", "sudoku-medium", "sudoku-hard", "sudoku-expert", "sudoku-daily"};
static const uint32_t DAILY_SALT = 0x5D0C0D41u;
static const sudoku_gen::Level DAILY_LEVEL = sudoku_gen::MEDIUM;

// One thing done to a cell, kept so it can be undone: what the cell held before, the digit entered (0 for an
// erasure or a note), and which of the cell's 20 peers lost that digit from their notes because of it.
struct Step { uint8_t cell, oldV, newV; uint16_t oldN; uint32_t peers; };
struct Slot {
  uint8_t state = NONE, given[81], sol[81], val[81]; uint16_t notes[81];   // notes: bit d-1 for digit d
  uint32_t secs = 0, hints = 0, date = 0;                                   // date: the day a daily puzzle is for
  Step undo[128]; int nUndo = 0;
  int left() const { int n = 0; for (int i = 0; i < 81; i++) n += !val[i]; return n; }
};
Slot slots[SLOTS]; uint32_t best[4] = {0, 0, 0, 0}; int last = -1; bool loaded = false;   // last: the slot played most recently

inline std::string mins(uint32_t secs) { return secs < 60 ? std::string("under a min") : std::to_string(secs / 60) + " min"; }
inline std::string lower(const char *s) { std::string o(s); if (!o.empty()) o[0] = (char)(o[0] | 32); return o; }
inline const char *levelName(int slot) { return slot == DAILY ? NAME[DAILY_LEVEL] : NAME[slot]; }

// ---- saving: "sudoku" holds the last slot and the best times, "sudoku-<slot>" one game ----
//   v1 <state> <secs> <hints> <date>
//   81 givens (digits and dots) / 81 values / 81 solution digits / 81 note sets, three hex digits each
//   the undo steps, 15 hex digits each: cell (2), value before (1), digit entered (1), notes before (3), peers (5), filler (3)
inline void saveMeta() {
  char b[96]; snprintf(b, sizeof b, "v1 %d %u %u %u %u\n", last, (unsigned)best[0], (unsigned)best[1], (unsigned)best[2], (unsigned)best[3]);
  games::save("sudoku", b);
}
inline void saveSlot(int k) {
  const Slot &s = slots[k]; char b[64]; std::string o; o.reserve(2600);
  snprintf(b, sizeof b, "v1 %d %u %u %u\n", s.state, (unsigned)s.secs, (unsigned)s.hints, (unsigned)s.date); o += b;
  for (int i = 0; i < 81; i++) o += s.given[i] ? (char)('0' + s.sol[i]) : '.';
  o += '\n'; for (int i = 0; i < 81; i++) o += s.val[i] ? (char)('0' + s.val[i]) : '.';
  o += '\n'; for (int i = 0; i < 81; i++) o += (char)('0' + s.sol[i]);
  o += '\n'; for (int i = 0; i < 81; i++) { snprintf(b, sizeof b, "%03x", s.notes[i] & 0x1FF); o += b; }
  o += '\n'; for (int i = 0; i < s.nUndo; i++) { const Step &u = s.undo[i]; snprintf(b, sizeof b, "%02x%x%x%03x%05x000", u.cell, u.oldV, u.newV, u.oldN & 0x1FF, (unsigned)(u.peers & 0xFFFFF)); o += b; }
  o += '\n'; games::save(FILE_ID[k], o);
}
inline int hexAt(const std::string &s, size_t at, int n) {   // n hex digits, or -1
  int v = 0; if (at + n > s.size()) return -1;
  for (int i = 0; i < n; i++) { char c = s[at + i]; int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; if (d < 0) return -1; v = v * 16 + d; }
  return v;
}
inline bool validGrid(const uint8_t *g) {   // every row, column and box holds each digit once
  const sudoku_gen::Tables &t = sudoku_gen::tables();
  for (int u = 0; u < 27; u++) { unsigned m = 0; for (int k = 0; k < 9; k++) { int d = g[t.unit[u][k]]; if (d < 1 || d > 9) return false; m |= 1u << d; } if (m != 0x3FE) return false; }
  return true;
}
// A file that does not read as a whole, sound game is no game: the slot starts fresh.
inline void loadSlot(int k) {
  Slot &s = slots[k]; s.state = NONE; s.nUndo = 0; std::string t; if (!games::load(FILE_ID[k], t)) return;
  std::string ln[6]; size_t at = 0; for (int i = 0; i < 6; i++) { size_t e = t.find('\n', at); if (e == std::string::npos) return; ln[i] = t.substr(at, e - at); at = e + 1; }
  int state = 0; unsigned secs = 0, hints = 0, date = 0;
  if (sscanf(ln[0].c_str(), "v1 %d %u %u %u", &state, &secs, &hints, &date) != 4 || (state != PLAY && state != SOLVED)) return;
  if (ln[1].size() != 81 || ln[2].size() != 81 || ln[3].size() != 81 || ln[4].size() != 243 || ln[5].size() % 15) return;
  for (int i = 0; i < 81; i++) {
    char g = ln[1][i], v = ln[2][i], so = ln[3][i]; if (so < '1' || so > '9' || (v != '.' && (v < '1' || v > '9')) || (g != '.' && (g != so || v != so))) return;
    int n = hexAt(ln[4], (size_t)i * 3, 3); if (n < 0 || n > 0x1FF) return;
    s.sol[i] = (uint8_t)(so - '0'); s.given[i] = g != '.'; s.val[i] = v == '.' ? 0 : (uint8_t)(v - '0'); s.notes[i] = (uint16_t)n;
  }
  if (!validGrid(s.sol)) return;
  if (state == SOLVED && memcmp(s.val, s.sol, 81)) return;
  int n = (int)(ln[5].size() / 15); if (n > 128) return;
  for (int i = 0; i < n; i++) {
    size_t p = (size_t)i * 15; int c = hexAt(ln[5], p, 2), ov = hexAt(ln[5], p + 2, 1), nv = hexAt(ln[5], p + 3, 1), on = hexAt(ln[5], p + 4, 3), pe = hexAt(ln[5], p + 7, 5);
    if (c < 0 || c > 80 || ov < 0 || ov > 9 || nv < 0 || nv > 9 || on < 0 || on > 0x1FF || pe < 0 || s.given[c]) return;
    s.undo[i] = {(uint8_t)c, (uint8_t)ov, (uint8_t)nv, (uint16_t)on, (uint32_t)pe};
  }
  s.nUndo = n; s.secs = secs; s.hints = hints; s.date = date; s.state = (uint8_t)state;
}
inline void staleDaily() { if (slots[DAILY].state != NONE && slots[DAILY].date != games::today()) { slots[DAILY].state = NONE; if (last == DAILY) last = -1; } }   // yesterday's puzzle is gone
inline void ensure() {   // the menu asks for status() before the game was ever opened
  if (loaded) return;
  loaded = true; std::string t; int l = -1; unsigned b[4] = {0, 0, 0, 0};
  if (games::load("sudoku", t) && sscanf(t.c_str(), "v1 %d %u %u %u %u", &l, &b[0], &b[1], &b[2], &b[3]) == 5) { last = l >= 0 && l < SLOTS ? l : -1; for (int i = 0; i < 4; i++) best[i] = b[i]; }
  for (int k = 0; k < SLOTS; k++) loadSlot(k);
}

// ---- where things are (portrait, 480 x 800) ----
static constexpr int BX = 24, BY = 120, CELL = 48;   // the first cell's corner; the 4 px frame lies outside it
static constexpr int KEYS = 14;                       // 0..8 the digits, then Erase, Notes, Undo, Hint and the list button
enum { K_ERASE = 9, K_NOTES, K_UNDO, K_HINT, K_MENU };
inline Rect keyRect(int k) {
  if (k < 10) return {24 + (k % 5) * 88, 600 + (k / 5) * 64, 80, 52};
  if (k < K_MENU) return {24 + (k - 10) * 148, 728, 136, 52};
  return {W() - 64, SB_H + 8, 48, 48};   // around the header's list glyph
}
inline Rect solvedButton(int k) { return k == 0 ? Rect{24, 688, 208, 64} : k == 1 ? Rect{248, 688, 208, 64} : keyRect(K_MENU); }
inline Rect levelRect(int k) { return k == 0 ? Rect{24, 120, 432, 144} : k < 5 ? Rect{0, 320 + (k - 1) * 80, 480, 80} : keyRect(K_MENU); }   // 0 the daily card, 1..4 the levels, 5 the list button
inline void frame(int x, int y, int w, int h, int t, Ink c) { fill(x, y, w, t, c); fill(x, y + h - t, w, t, c); fill(x, y + t, t, h - 2 * t, c); fill(x + w - t, y + t, t, h - 2 * t, c); }

struct Game : Screen {
  bool levels = true;        // the picker, else the board of slot `cur`
  int cur = 0, sel = -1;     // sel: the selected cell, which is also where the buttons' ring is
  int focus = -1;            // the outline: a key on the board, a button on a solved one, an item on the picker
  bool notesOn = false, pending = false; uint32_t pendingSeed = 0;   // pending: a puzzle is to be made for `cur`
  games::Stopwatch sw;

  Slot &s() { return slots[cur]; }
  bool solved() { return !levels && !pending && s().state == SOLVED; }

  // ---- the clock: runs while the board is on the glass, and is put into the slot whenever it is saved ----
  void keep() { if (!levels && !pending && s().state != NONE) { if (s().state == PLAY) s().secs = sw.seconds(); saveSlot(cur); } }
  void pause() { sw.stop(); keep(); }
  void show(int slot) { levels = false; cur = slot; sel = -1; focus = -1; notesOn = false; pending = false; sw = games::Stopwatch(); sw.secs = s().secs; }
  void toLevels() { pause(); pending = false; levels = true; focus = -1; invalidate(); }

  // ---- starting ----
  void open(int slot) {   // from the picker: go on with the game in play, or make one
    staleDaily();
    if (slots[slot].state == PLAY || (slot == DAILY && slots[slot].state == SOLVED)) { show(slot); if (s().state == PLAY) { last = slot; saveMeta(); } }
    else fresh(slot);
    invalidate();
  }
  void fresh(int slot) {   // the seed is taken now; the puzzle is made by work(), after the frame that says so is up
    pause(); show(slot);   // the game there, if any, stays as it is until the new one exists
    pending = true; pendingSeed = slot == DAILY ? games::daySeed(games::today(), DAILY_SALT) : games::freshSeed();
    invalidate();
  }
  bool busy() override { return pending; }
  void work() override {
    if (!pending) return;
    static sudoku_gen::Result r; sudoku_gen::generate(pendingSeed, cur == DAILY ? DAILY_LEVEL : (sudoku_gen::Level)cur, r);
    Slot &t = s();
    for (int i = 0; i < 81; i++) { t.sol[i] = r.solution[i]; t.val[i] = r.puzzle[i]; t.given[i] = r.puzzle[i] != 0; t.notes[i] = 0; }
    t.state = PLAY; t.secs = 0; t.hints = 0; t.nUndo = 0; t.date = games::today();
    show(cur); last = cur; saveSlot(cur); saveMeta(); invalidate();
  }
  void enter() override {
    ensure(); staleDaily(); pending = false; levels = true; focus = -1;
    if (last >= 0 && slots[last].state == PLAY) show(last);   // straight back into the game the menu's line names
  }
  void onBack() override { pause(); pending = false; }

  // ---- the rules ----
  bool clashes(int i) {   // the same digit somewhere in the cell's row, column or box
    int d = s().val[i]; if (!d) return false;
    const uint8_t *p = sudoku_gen::tables().peer[i]; for (int k = 0; k < 20; k++) if (s().val[p[k]] == d) return true;
    return false;
  }
  const char *clashWhere(int i) {   // "row", "column" or "box", in that order of telling
    int d = s().val[i], r = i / 9, c = i % 9; if (!d) return nullptr;
    for (int k = 0; k < 9; k++) if (k != c && s().val[r * 9 + k] == d) return "row";
    for (int k = 0; k < 9; k++) if (k != r && s().val[k * 9 + c] == d) return "column";
    return clashes(i) ? "box" : nullptr;
  }
  bool unitDone(int i) {   // the entry at i finished its row, column or box, every cell of it right
    const sudoku_gen::Tables &t = sudoku_gen::tables(); int u[3] = {i / 9, 9 + i % 9, 18 + i / 27 * 3 + i % 9 / 3};
    for (int a = 0; a < 3; a++) { bool ok = true; for (int k = 0; k < 9 && ok; k++) { int j = t.unit[u[a]][k]; ok = s().val[j] == s().sol[j]; } if (ok) return true; }
    return false;
  }
  int firstEmpty() { for (int i = 0; i < 81; i++) if (!s().val[i]) return i; return -1; }
  void push(const Step &u) {
    Slot &t = s(); if (t.nUndo == 128) { memmove(t.undo, t.undo + 1, sizeof(Step) * 127); t.nUndo--; }
    t.undo[t.nUndo++] = u;
  }
  // a digit goes into a cell: the cell's notes go, and the digit leaves the notes of the cells that see it
  void put(int i, int d) {
    Slot &t = s(); Step u{(uint8_t)i, t.val[i], (uint8_t)d, t.notes[i], 0}; const uint8_t *p = sudoku_gen::tables().peer[i]; uint16_t b = (uint16_t)(1u << (d - 1));
    for (int k = 0; k < 20; k++) if (t.notes[p[k]] & b) { t.notes[p[k]] &= (uint16_t)~b; u.peers |= 1u << k; }
    t.val[i] = (uint8_t)d; t.notes[i] = 0; push(u);
  }
  // after an entry: the sound it earns, and the end of the game when the grid is the solution
  void entered(int i, bool hint) {
    Slot &t = s();
    if (!memcmp(t.val, t.sol, 81)) {
      sw.stop(); t.secs = sw.seconds(); t.state = SOLVED; t.nUndo = 0; sel = -1; focus = -1;
      if (cur < DAILY && (!best[cur] || t.secs < best[cur])) best[cur] = t.secs ? t.secs : 1;   // 0 means "none yet"
      sound::play(sound::WIN); saveSlot(cur); saveMeta(); return;
    }
    sound::play(hint ? sound::GOOD : clashes(i) ? sound::BAD : unitDone(i) ? sound::GOOD : sound::PLACE);
    keep();
  }
  void digit(int d) {
    Slot &t = s(); if (sel < 0) return;
    if (t.given[sel]) { sound::play(sound::BAD); return; }   // a given is not to be written over
    if (notesOn) {
      if (t.val[sel]) { sound::play(sound::BAD); return; }   // notes belong to empty cells
      push({(uint8_t)sel, 0, 0, t.notes[sel], 0}); t.notes[sel] ^= (uint16_t)(1u << (d - 1)); sound::play(sound::TICK); keep(); return;
    }
    if (t.val[sel] == d) return;
    put(sel, d); entered(sel, false);
  }
  void erase() {
    Slot &t = s(); if (sel < 0) return;
    if (t.given[sel]) { sound::play(sound::BAD); return; }
    if (!t.val[sel] && !t.notes[sel]) return;
    push({(uint8_t)sel, t.val[sel], 0, t.notes[sel], 0}); t.val[sel] = 0; t.notes[sel] = 0; sound::play(sound::TICK); keep();
  }
  void undo() {
    Slot &t = s(); if (!t.nUndo) return;
    Step u = t.undo[--t.nUndo]; const uint8_t *p = sudoku_gen::tables().peer[u.cell];
    t.val[u.cell] = u.oldV; t.notes[u.cell] = u.oldN;
    if (u.newV) for (int k = 0; k < 20; k++) if (u.peers >> k & 1) t.notes[p[k]] |= (uint16_t)(1u << (u.newV - 1));
    sel = u.cell; sound::play(sound::TICK); keep();   // the ring goes to what changed, so it is seen
  }
  void hint() {   // the selected cell if it can take one, else the first empty cell, else the first wrong one
    Slot &t = s(); int i = sel >= 0 && !t.given[sel] && t.val[sel] != t.sol[sel] ? sel : firstEmpty();
    if (i < 0) for (int k = 0; k < 81 && i < 0; k++) if (t.val[k] != t.sol[k]) i = k;
    if (i < 0) return;
    t.hints++; sel = i; put(i, t.sol[i]); entered(i, true);
  }
  // a key of the pad, by touch or by OK; true when the outline should go back to the board afterwards
  bool press(int k) {
    if (k < 9) digit(k + 1);
    else if (k == K_ERASE) erase();
    else if (k == K_NOTES) { notesOn = !notesOn; sound::play(sound::TICK); }
    else if (k == K_UNDO) undo();
    else if (k == K_HINT) hint();
    else menu();
    invalidate(); return k <= K_ERASE || k == K_HINT;
  }
  void howTo() {
    games::words.open("How to play", {
      "Fill the grid so that every row, every column and every 3 by 3 box holds each of the digits 1 to 9 once.",
      "Tap a cell, then a digit. The small number on a key is how many of that digit are still to place.",
      "Notes writes small digits in a cell for what it might be. Hint fills a cell for you.",
      "A digit that is already in its row, column or box is marked with a cut corner.",
      "Buttons: Up and Down move the ring, held they jump a row. OK goes down to the keys, and OK on a key places it."});
  }
  void menu() {
    if (levels) { games::sheet.open("Sudoku", {"How to play"}, [this](int) { howTo(); }); return; }
    pause();
    games::sheet.open("Sudoku", {"New game", "Change level", "How to play"}, [this](int i) {
      if (i == 0) { if (cur == DAILY && s().state == SOLVED) toLevels(); else fresh(cur); }   // a day has one puzzle: in play it starts again, solved it stays solved
      else if (i == 1) toLevels(); else howTo();
    });
  }

  // ---- drawing ----
  void drawBoard(bool live) {
    Slot &t = s(); bool have = !pending && t.state != NONE;
    int hot = live && have && sel >= 0 ? t.val[sel] : 0;   // the digit whose cells turn to ink
    fill(BX - 4, BY - 4, 9 * CELL + 8, 9 * CELL + 8, BLACK); fill(BX, BY, 9 * CELL, 9 * CELL, WHITE);
    if (have) for (int i = 0; i < 81; i++) {
      int x = BX + (i % 9) * CELL, y = BY + (i / 9) * CELL, d = t.val[i]; bool ink = hot && d == hot;
      if (ink) fill(x, y, CELL, CELL, BLACK); else if (t.given[i]) fill(x, y, CELL, CELL, LIGHT);
      if (d) text(t.given[i] ? F28B : F28, x + CELL / 2 + 1, y + CELL / 2 + 1, std::string(1, (char)('0' + d)), CENTER, ink ? WHITE : BLACK);
      else for (int n = 0; n < 9; n++) if (t.notes[i] >> n & 1) text(F14M, x + 11 + (n % 3) * 14, y + 11 + (n / 3) * 14, std::string(1, (char)('1' + n)), CENTER);
      if (live && d && clashes(i)) for (int k = 0; k < 12; k++) fill(x + CELL - 12 + k, y + 1 + k, 12 - k, 1, ink ? WHITE : BLACK);   // the cut corner
    }
    for (int k = 1; k < 9; k++) { int w = k % 3 ? 1 : 4, o = k % 3 ? 0 : 2; fill(BX + k * CELL - o, BY, w, 9 * CELL, BLACK); fill(BX, BY + k * CELL - o, 9 * CELL, w, BLACK); }
    if (live && have && sel >= 0) {
      int x = BX + (sel % 9) * CELL, y = BY + (sel / 9) * CELL;
      if (t.val[sel]) frame(x + 5, y + 5, CELL - 9, CELL - 9, 2, WHITE); else frame(x - 1, y - 1, CELL + 3, CELL + 3, 4, BLACK);   // ink cell: a paper line inside; empty: the ring
    }
  }
  void drawPad() {
    Slot &t = s(); int count[10] = {0}; for (int i = 0; i < 81; i++) count[t.val[i]]++;
    for (int k = 0; k < 9; k++) {
      Rect r = keyRect(k); outline(r.x, r.y, r.w, r.h, 16);
      text(F28B, r.x + 28, r.y + r.h / 2, std::string(1, (char)('1' + k)), CENTER);
      int n = 9 - count[k + 1]; if (n > 0) text(F16S, r.x + 58, r.y + 17, std::to_string(n), CENTER);
    }
    games::button(keyRect(K_ERASE), std::string("Erase"), false, F22S);
    games::button(keyRect(K_NOTES), std::string(notesOn ? "Notes on" : "Notes"), notesOn);
    games::button(keyRect(K_UNDO), std::string("Undo")); games::button(keyRect(K_HINT), std::string("Hint"));
  }
  void drawPlay() {
    Slot &t = s(); games::header("Sudoku");
    if (pending) { drawBoard(false); text(F22, BX, 577, "Making a puzzle\xE2\x80\xA6"); return; }
    if (t.state == SOLVED) {
      drawBoard(false);
      text(F28S, BX, 596, "Solved in " + mins(t.secs));
      std::string sub = std::string(cur == DAILY ? "Daily" : NAME[cur]) + " \xC2\xB7 " + (t.hints == 0 ? std::string("no hints") : std::to_string(t.hints) + (t.hints == 1 ? " hint" : " hints")) + " used";
      if (cur < DAILY && best[cur]) sub += " \xC2\xB7 best " + mins(best[cur]);
      text(F22, BX, 632, sub);
      games::button(solvedButton(0), std::string("Change level")); games::button(solvedButton(1), std::string("New game"), true);
      if (focus >= 0) games::focusRing(solvedButton(focus), focus == 2 ? 12 : 16);
      return;
    }
    sw.start(); drawBoard(true);
    const char *where = sel >= 0 && !t.given[sel] ? clashWhere(sel) : nullptr;
    if (where) text(F22, BX, 577, std::to_string(t.val[sel]) + " is already in this " + where);
    else text(F22, BX, 577, std::string(levelName(cur)) + " \xC2\xB7 " + mins(sw.seconds()));
    text(F22S, W() - BX, 577, std::to_string(t.left()) + " left", RIGHT);
    drawPad();
    if (focus >= 0) games::focusRing(keyRect(focus), focus == K_MENU ? 12 : 16);
  }
  std::string slotLine(int k, bool daily) {
    const Slot &t = slots[k];
    if (t.state == PLAY) return std::string(daily ? "in play" : "In play") + " \xC2\xB7 " + std::to_string(t.left()) + " left";
    if (daily) return t.state == SOLVED ? "solved in " + mins(t.secs) : std::string("not played");
    return best[k] ? "Best " + mins(best[k]) : std::string("Not played");
  }
  void drawLevels() {
    static const char *const DAY[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char *const MON[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    games::header("Sudoku"); staleDaily();
    Rect c = levelRect(0); card(c);
    text(F16S, c.x + 24, c.y + 27, "DAILY", LEFT, BLACK, 1);
    text(F28S, c.x + 24, c.y + 63, std::string(DAY[st.wday % 7]) + " " + std::to_string(st.day) + " " + MON[(st.month + 11) % 12]);
    text(F22, c.x + 24, c.y + 103, std::string(NAME[DAILY_LEVEL]) + " \xC2\xB7 " + slotLine(DAILY, true));
    icon(IC28, c.x + c.w - 30, c.y + c.h / 2, IC_CHEVRON_RIGHT);
    text(F20S, M, 301, "NEW GAME", LEFT, BLACK, 1);
    for (int k = 0; k < 4; k++) {
      Rect r = levelRect(k + 1); int cy = r.y + r.h / 2;
      text(F28, M, cy, NAME[k]); text(F22, W() - M - 40, cy, slotLine(k, false), RIGHT); icon(IC28, W() - M - 14, cy, IC_CHEVRON_RIGHT);
      if (k < 3) rule(M, r.y + r.h - 1, W() - 2 * M);
    }
    if (focus == 0) games::focusRing(c, 20);
    else if (focus > 0 && focus < 5) { Rect r = levelRect(focus); outline(8, r.y + 4, W() - 16, r.h - 8, 16, 4); }
    else if (focus == 5) games::focusRing(levelRect(5), 12);
  }
  void draw() override {
    cv.clear(); statusBar();
    if (!portrait()) {   // the board is 440 px square and the pad sits under it: there is no room lying down
      navHeader("Sudoku"); text(F24, W() / 2, CONTENT_Y + (H() - CONTENT_Y) / 2 - 16, "Turn the device upright to play Sudoku", CENTER); return;
    }
    if (levels) drawLevels(); else drawPlay();
  }

  // ---- events ----
  bool keyLevels(const Event &e) {
    if (e.arg == hal::ACT_SELECT) { if (focus < 0) return false; int f = focus; focus = -1; if (f == 5) menu(); else open(f == 0 ? DAILY : f - 1); invalidate(); return true; }
    int d = e.arg == hal::ACT_NEXT ? 1 : -1;
    if (focus < 0) focus = d > 0 ? 0 : 5; else { focus += d; if (focus > 5) focus = 5; }   // off the top: the outline is put away
    invalidate(); return true;
  }
  bool keySolved(const Event &e) {   // Change level, New game, the list button
    if (e.arg == hal::ACT_SELECT) {
      if (focus < 0) { focus = 1; invalidate(); return true; }
      int f = focus; focus = -1; if (f == 0 || (f == 1 && cur == DAILY)) toLevels(); else if (f == 1) fresh(cur); else menu();
      return true;
    }
    int d = e.arg == hal::ACT_NEXT ? 1 : -1;
    if (focus < 0) focus = 1; else { focus += d; if (focus > 2) focus = 2; if (focus < 0) focus = 0; }
    invalidate(); return true;
  }
  bool keyPlay(const Event &e) {
    bool held = e.type == Ev::KeyLong; invalidate();
    if (e.arg == hal::ACT_SELECT) {
      if (focus >= 0) { int k = focus; if (press(k)) focus = -1; return true; }
      if (sel < 0) { int f = firstEmpty(); sel = f < 0 ? 0 : f; } else focus = 0;
      return true;
    }
    int d = e.arg == hal::ACT_NEXT ? 1 : -1;
    if (focus >= 0) {   // on the keys
      static const int ROW[5] = {0, 5, 10, 13, 14};   // where each row of keys starts
      if (!held) focus += d;
      else { int r = 0; while (focus >= ROW[r + 1]) r++; focus = d > 0 ? (r < 3 ? ROW[r + 1] : focus) : (r > 0 ? ROW[r - 1] : -1); }
      if (focus >= KEYS) focus = KEYS - 1;   // above "1" is the board again
      return true;
    }
    if (sel < 0) { int f = firstEmpty(); sel = f < 0 ? 0 : f; return true; }
    int to = sel + d * (held ? 9 : 1); if (to >= 0 && to < 81) sel = to;
    return true;
  }
  bool onEvent(const Event &e) override {
    bool key = e.type == Ev::Key || e.type == Ev::KeyLong;
    if (!portrait()) return false;   // nothing to press; OK and a swipe go back
    if (pending) { if (key || e.type == Ev::Tap) { work(); return true; } return false; }   // no waiting for the idle moment if the player is quicker
    if (key) return levels ? keyLevels(e) : s().state == SOLVED ? keySolved(e) : keyPlay(e);
    if (e.type != Ev::Tap) return false;
    if (focus >= 0) { focus = -1; invalidate(); }   // a touch puts the outline away
    if (inside(games::menuButton(), e.x, e.y)) { menu(); return true; }
    if (levels) { for (int k = 0; k < 5; k++) if (inside(levelRect(k), e.x, e.y)) { open(k == 0 ? DAILY : k - 1); return true; } return true; }
    if (s().state == SOLVED) {
      if (inside(solvedButton(0), e.x, e.y) || (cur == DAILY && inside(solvedButton(1), e.x, e.y))) toLevels();   // there is one daily puzzle a day: "New game" offers the levels
      else if (inside(solvedButton(1), e.x, e.y)) fresh(cur);
      return true;
    }
    if (e.x >= BX && e.x < BX + 9 * CELL && e.y >= BY && e.y < BY + 9 * CELL) {
      int i = (e.y - BY) / CELL * 9 + (e.x - BX) / CELL; sel = sel == i ? -1 : i; invalidate(); return true;   // selecting makes no sound
    }
    for (int k = 0; k < K_MENU; k++) { Rect r = keyRect(k); if (inside({r.x - 4, r.y - 6, r.w + 8, r.h + 12}, e.x, e.y)) { press(k); return true; } }
    return true;
  }
} screen;

inline std::string status() {
  ensure(); staleDaily();
  if (last < 0 || slots[last].state != PLAY) return "New game";
  const Slot &t = slots[last]; uint32_t secs = ui::top() == &screen && !screen.levels && screen.cur == last ? screen.sw.seconds() : t.secs;
  return std::string(last == DAILY ? "Daily" : NAME[last]) + " \xC2\xB7 " + mins(secs) + " \xC2\xB7 " + std::to_string(t.left()) + " left";
}
inline std::string dump() {
  ensure(); Game &g = screen; std::string o = "sudoku ";
  auto slotState = [](int k) { const Slot &t = slots[k]; return t.state == PLAY ? "play:" + std::to_string(t.left()) : std::string(t.state == SOLVED ? "solved" : "none"); };
  if (g.levels) {
    o += "screen=levels daily=" + slotState(DAILY);
    for (int k = 0; k < 4; k++) o += " " + lower(NAME[k]) + "=" + slotState(k);
    o += " focus=" + (g.focus < 0 ? std::string("-") : std::to_string(g.focus));
    return o + " best=" + std::to_string(best[0]) + "," + std::to_string(best[1]) + "," + std::to_string(best[2]) + "," + std::to_string(best[3]);
  }
  o += "slot=" + lower(NAME[g.cur]);
  if (g.pending) return o + " state=making";
  static const char *const KEY[5] = {"erase", "notes", "undo", "hint", "menu"}; static const char *const END[3] = {"level", "new", "menu"};
  const Slot &t = slots[g.cur]; bool done = t.state == SOLVED;
  o += std::string(" state=") + (done ? "solved" : "play") + " left=" + std::to_string(t.left()) + " hints=" + std::to_string(t.hints) + " notes=" + (g.notesOn ? "on" : "off");
  o += " sel=" + (g.sel < 0 ? std::string("-") : std::to_string(g.sel / 9) + "," + std::to_string(g.sel % 9));
  o += " focus=" + (g.focus < 0 ? std::string("-") : done ? std::string(END[g.focus]) : g.focus < 9 ? std::to_string(g.focus + 1) : std::string(KEY[g.focus - 9]));
  o += " secs=" + std::to_string(done ? t.secs : g.sw.seconds()) + " best=" + std::to_string(g.cur < DAILY ? best[g.cur] : 0);
  int marks = 0; for (int i = 0; i < 81; i++) marks += sudoku_gen::bits(t.notes[i]);
  o += " marks=" + std::to_string(marks) + "\n";
  for (int i = 0; i < 81; i++) o += t.given[i] ? (char)('0' + t.sol[i]) : '.';
  o += '\n'; for (int i = 0; i < 81; i++) o += t.val[i] ? (char)('0' + t.val[i]) : '.';
  o += '\n'; for (int i = 0; i < 81; i++) o += (char)('0' + t.sol[i]);
  return o;
}
static games::Add add({"sudoku", "Sudoku", IC_CALENDAR, &screen, status, dump});

}  // namespace games_sudoku
