#pragma once
// Minesweeper. Three sizes; the first dig is always safe and always opens a space, because the mines are laid after
// it and never on that cell or its eight neighbours. A Dig/Flag switch says what a tap does; a long press on a covered
// cell always flags; a tap on an opened number whose flags are all placed opens its other neighbours.
// One screen shows both the size picker and the board, so the simulator's `game` finds it on top in either.
//
// The file (games/mines.sav), written after every move:
//   mines1 <size> <state> <mode> <seconds> <hit cell or -1>
//   <one letter a cell, row by row: 'a' + (1 mine | 2 opened | 4 flag)>
//   best <seconds> <seconds> <seconds>          the best time of each size, 0 = not played yet
// The best times are read by themselves, so a damaged board never loses them.
//
// dump(), for tests:
//   mines size=0 state=play mode=dig flags=7 open=23 secs=0
//   then one line per row: '#' covered, 'F' flag, '.' opened with no mine near, '1'..'8' opened counts, and once the
//   game is lost '*' a mine that was not flagged, '!' the mine that was dug, 'x' a flag on a safe cell
//   mines=<row>,<col> <row>,<col> ...           where the mines are (rows and columns from 0), or mines=- before the first dig
// state is new (nothing dug yet, no mines laid), play, won or lost; "state=none" alone when no game was ever started.
// " view=sizes" is added to the first line while the size picker shows, and " focus=<switch|menu|row,col|change|again|
// choices|size0..2>" while the buttons' outline is up.
#include <string.h>
#include "games.h"

namespace games_mines {
using namespace ui;

struct Size { const char *name; int cols, rows, mines, cell, y0; };
static const Size SIZES[3] = {{"Small", 9, 9, 10, 48, 128}, {"Medium", 9, 13, 20, 40, 128}, {"Large", 12, 18, 40, 36, 120}};
static constexpr int MAXC = 12 * 18;
enum : uint8_t { MINE = 1, OPEN = 2, FLAG = 4 };
enum State { NEW, PLAY, WON, LOST };
static const char *const ID = "mines";
#define MINES_TIMES "\xC3\x97"   // the multiplication sign
#define MINES_DOT " \xC2\xB7 "    // a middle dot between two facts

inline std::string minutes(uint32_t secs) { return secs < 60 ? std::string("under a min") : std::to_string(secs / 60) + " min"; }

struct Mines : Screen {
  uint8_t cell[MAXC] = {};
  int size = 0, state = NEW, mode = 0, hit = -1;   // mode 0 Dig, 1 Flag; hit: the mine that was dug
  bool have = false, picking = true, loaded = false;
  uint32_t best[3] = {0, 0, 0};
  games::Stopwatch sw;
  int focus = -1, last = 2;   // on the board: 0 the switch, 1 the list button, 2.. the cells; `last` is where the outline was, so it comes back there
  int pfocus = -1;            // on the picker: 0 the list button, 1..3 the sizes

  const Size &sz() const { return SIZES[size]; }
  int cells() const { return sz().cols * sz().rows; }
  int x0() const { return (W() - sz().cols * sz().cell) / 2; }
  bool over() const { return state == WON || state == LOST; }
  bool roomBelow() const { return size != 2; }   // the Large board fills the screen: its result takes the control row's place
  template <class F> void around(int i, F f) const {
    int c = i % sz().cols, r = i / sz().cols;
    for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
      int rr = r + dr, cc = c + dc; if ((dr || dc) && rr >= 0 && cc >= 0 && rr < sz().rows && cc < sz().cols) f(rr * sz().cols + cc);
    }
  }
  int near(int i, uint8_t bit) const { int n = 0; around(i, [&](int j) { if (cell[j] & bit) n++; }); return n; }
  int count(uint8_t bit) const { int n = 0; for (int i = 0; i < cells(); i++) if (cell[i] & bit) n++; return n; }
  int flagsLeft() const { return sz().mines - count(FLAG); }

  // ---- the file ----
  void store() {
    std::string s;
    if (have) {
      char b[64]; snprintf(b, sizeof b, "mines1 %d %d %d %u %d\n", size, state, mode, (unsigned)sw.seconds(), hit); s = b;
      for (int i = 0; i < cells(); i++) s += (char)('a' + cell[i]);
      s += '\n';
    }
    char b[64]; snprintf(b, sizeof b, "best %u %u %u\n", (unsigned)best[0], (unsigned)best[1], (unsigned)best[2]); s += b;
    games::save(ID, s);
  }
  void restore() {
    if (loaded) return;
    loaded = true; have = false; std::string s; if (!games::load(ID, s)) return;
    size_t bp = s.find("best "); unsigned b0, b1, b2;
    if (bp != std::string::npos && (bp == 0 || s[bp - 1] == '\n') && sscanf(s.c_str() + bp, "best %u %u %u", &b0, &b1, &b2) == 3) { best[0] = b0; best[1] = b1; best[2] = b2; }
    int z, stt, md, h; unsigned secs; size_t nl = s.find('\n');
    if (nl == std::string::npos || sscanf(s.c_str(), "mines1 %d %d %d %u %d", &z, &stt, &md, &secs, &h) != 5) return;
    if (z < 0 || z > 2 || stt < NEW || stt > LOST || md < 0 || md > 1) return;
    int n = SIZES[z].cols * SIZES[z].rows; if (s.size() < nl + 1 + (size_t)n || (s.size() > nl + 1 + n && s[nl + 1 + n] != '\n')) return;
    int mines = 0, opened = 0, bad = 0;
    for (int i = 0; i < n; i++) {
      int v = s[nl + 1 + i] - 'a'; if (v < 0 || v > 7 || (v & OPEN && v & FLAG)) return;
      if (v & MINE) mines++; if (v & OPEN) { opened++; if (v & MINE) bad++; }
    }
    // a board that could not have been played is no board: the wrong number of mines, or a state it does not show
    if (stt == NEW ? (mines || opened) : mines != SIZES[z].mines) return;
    if (stt == PLAY && (bad || opened >= n - mines)) return;
    if (stt == WON && (bad || opened != n - mines)) return;
    if (stt == LOST && (h < 0 || h >= n || !(s[nl + 1 + h] - 'a' & MINE))) return;
    size = z; state = stt; mode = md; hit = stt == LOST ? h : -1; sw = games::Stopwatch(); sw.secs = secs;
    for (int i = 0; i < n; i++) cell[i] = (uint8_t)(s[nl + 1 + i] - 'a');
    have = true;
  }

  // ---- the rules ----
  void fresh(int z) {
    size = z; memset(cell, 0, sizeof cell); state = NEW; hit = -1; sw = games::Stopwatch(); have = true; picking = false; last = 2; store(); invalidate();
  }
  void lay(int first) {   // the mines, anywhere but the first cell dug and the cells around it
    int16_t pool[MAXC]; int n = 0, fc = first % sz().cols, fr = first / sz().cols;
    for (int i = 0; i < cells(); i++) { int dc = i % sz().cols - fc, dr = i / sz().cols - fr; if (dc < -1 || dc > 1 || dr < -1 || dr > 1) pool[n++] = (int16_t)i; }
    games::Rng rng(games::freshSeed() * 2654435761u ^ 0x5BD1E995u); for (int k = 0; k < 8; k++) rng.next();   // stirred first: a small seed's first numbers are small too
    for (int k = 0; k < sz().mines && k < n; k++) { int j = k + rng.below(n - k); int16_t t = pool[k]; pool[k] = pool[j]; pool[j] = t; cell[pool[k]] |= MINE; }
  }
  // opens a safe covered cell, and from a cell with no mine near, everything around it: a list of cells still to
  // look at, not a function calling itself, because the device's stack is small
  void open(int i) {
    if (cell[i] & (OPEN | FLAG | MINE)) return;
    int16_t todo[MAXC]; int n = 0; cell[i] |= OPEN; todo[n++] = (int16_t)i;   // a cell is listed once, when it is opened, so the list cannot overflow
    while (n) {
      int j = todo[--n]; if (near(j, MINE)) continue;
      around(j, [&](int k) { if (!(cell[k] & (OPEN | FLAG | MINE))) { cell[k] |= OPEN; todo[n++] = (int16_t)k; } });
    }
  }
  void lose(int i) { hit = i; state = LOST; sw.stop(); sound::play(sound::LOSE); }
  void opened() {   // after a dig that opened something: one sound, however many cells
    if (count(OPEN) < cells() - sz().mines) { sound::play(sound::TICK); return; }
    state = WON; sw.stop();
    for (int i = 0; i < cells(); i++) if (cell[i] & MINE) cell[i] |= FLAG;   // what is left covered is all mines
    uint32_t t = sw.seconds(); if (!best[size] || t < best[size]) best[size] = t ? t : 1;   // 0 means "not played yet"
    sound::play(sound::WIN);
  }
  void dig(int i) {
    if (cell[i] & (OPEN | FLAG)) return;   // a flag guards its cell
    if (state == NEW) { lay(i); state = PLAY; sw.start(); }
    if (cell[i] & MINE) lose(i); else { open(i); opened(); }
  }
  void chord(int i) {   // an opened number with all its flags placed: open the rest around it
    int n = near(i, MINE); if (!n || near(i, FLAG) != n) return;
    int boom = -1, before = count(OPEN);
    around(i, [&](int k) { if (boom < 0 && !(cell[k] & (OPEN | FLAG)) && (cell[k] & MINE)) boom = k; });
    if (boom >= 0) { lose(boom); return; }   // a flag was on the wrong cell
    around(i, [&](int k) { open(k); });
    if (count(OPEN) != before) opened();
  }
  void flag(int i) {
    if (cell[i] & OPEN) return;
    if (cell[i] & FLAG) cell[i] &= ~FLAG; else if (flagsLeft() <= 0) { sound::play(sound::BAD); return; } else cell[i] |= FLAG;
    sound::play(sound::PLACE);
  }
  void press(int i, bool flagIt) {   // a tap or OK on a cell
    if (over() || i < 0 || i >= cells()) return;
    bool keys = focus >= 0;
    if (flagIt) flag(i); else if (cell[i] & OPEN) chord(i); else if (mode) flag(i); else dig(i);
    if (over()) focus = keys ? (roomBelow() ? 2 : 1) : -1;   // the outline goes to New game, or to the board's two choices
    store(); invalidate();
  }
  void setMode(int m) { if (m == mode || m < 0 || m > 1) return; mode = m; sound::play(sound::TICK); store(); invalidate(); }

  // ---- menus ----
  void changeSize(bool keys = false) { picking = true; pfocus = keys ? 1 + size : -1; focus = -1; invalidate(); }
  void howTo() {
    games::words.open("How to play", {
      "Some cells hide mines. Open every cell that does not, and never dig a mine.",
      "A number says how many of the cells around it hide a mine. The first cell you open is always safe.",
      "Dig opens the cell you tap. Flag marks a cell as a mine; so does a long press, in either mode.",
      "Tap a number that has all its flags around it to open the rest of its neighbours.",
      "Buttons: Up and Down move the outline, held they jump a row, and OK does what the switch says."});
  }
  void menu() {
    if (picking) { games::sheet.open("Minesweeper", {"How to play"}, [this](int) { howTo(); }); return; }
    games::sheet.open("Minesweeper", {"New game", "Change size", "How to play"}, [this](int k) {
      focus = -1; if (k == 0) fresh(size); else if (k == 1) changeSize(); else howTo();
    });
  }
  std::string resultTitle() const { return state == WON ? "Cleared in " + sw.label() : std::string("You hit a mine"); }
  std::string resultDetail() const {
    char d[24]; snprintf(d, sizeof d, "%d " MINES_TIMES " %d", sz().cols, sz().rows);
    if (state == WON) return std::string("Best on ") + d + " is " + minutes(best[size]);
    int found = 0; for (int i = 0; i < cells(); i++) if ((cell[i] & (MINE | FLAG)) == (MINE | FLAG)) found++;
    return std::to_string(found) + " of " + std::to_string(sz().mines) + " mines found" MINES_DOT + sw.label();
  }
  void choices() {   // the Large board's end: the two buttons there is no room for
    games::sheet.open(resultTitle(), {"Change size", "New game"}, [this](int k) { focus = -1; if (k == 0) changeSize(); else fresh(size); });
  }

  // ---- where things are ----
  Rect switchRect() const { return {M, SB_H + 4, 184, 56}; }
  Rect boardRect() const { return {x0(), sz().y0, sz().cols * sz().cell, sz().rows * sz().cell}; }
  Rect cellRect(int i) const { return {x0() + (i % sz().cols) * sz().cell, sz().y0 + (i / sz().cols) * sz().cell, sz().cell, sz().cell}; }
  int cellAt(int x, int y) const { Rect b = boardRect(); return inside(b, x, y) ? (y - b.y) / sz().cell * sz().cols + (x - b.x) / sz().cell : -1; }
  int belowY() const { Rect b = boardRect(); return b.y + b.h + 2; }   // under the frame
  Rect endButton(int k) const { int y = size == 0 ? belowY() + 126 : belowY() + 82, h = size == 0 ? 64 : 56; return {M + k * 224, y, 208, h}; }
  Rect sizeCard(int k) const { return {M, 120 + k * 168, W() - 2 * M, 152}; }
  Rect listRing() const { Rect m = games::menuButton(); return {m.x + m.w / 2 - 8 - 24, m.y + m.h / 2 - 24, 48, 48}; }

  // ---- drawing ----
  static void mine(int cx, int cy, int c, Ink ink) {   // a ball with eight short spikes
    int r = c / 6, len = r / 2 + 1, d0 = r * 7 / 10 - 1, d1 = (r + len) * 7 / 10;
    cv.fillCircle(cx, cy, r, ink);
    cv.fillRect(cx - 1, cy - r - len, 2, len, ink); cv.fillRect(cx - 1, cy + r, 2, len, ink);
    cv.fillRect(cx - r - len, cy - 1, len, 2, ink); cv.fillRect(cx + r, cy - 1, len, 2, ink);
    for (int d = d0; d <= d1; d++) for (int t = 0; t < 2; t++) {   // the centre lies between pixels, so each side mirrors the other
      cv.set(cx + d - t, cy + d, ink); cv.set(cx - 1 - d + t, cy + d, ink); cv.set(cx + d - t, cy - 1 - d, ink); cv.set(cx - 1 - d + t, cy - 1 - d, ink);
    }
    cv.fillRect(cx - r / 2, cy - r / 2, 2, 2, ink == BLACK ? WHITE : BLACK);   // a glint
  }
  void drawCell(int i) const {
    Rect r = cellRect(i); int c = sz().cell, cx = r.x + c / 2, cy = r.y + c / 2; uint8_t v = cell[i]; bool big = c >= 48;
    const Font &fl = big ? IC28 : c >= 40 ? IC24 : IC22;
    if (state == LOST && i == hit) { fill(r.x, r.y, c, c); mine(cx, cy, c, WHITE); return; }   // the one ink cell
    if (state == LOST && (v & MINE) && !(v & FLAG)) { mine(cx, cy, c, BLACK); return; }
    if (state == LOST && (v & FLAG) && !(v & MINE)) {   // a flag on a safe cell, crossed out
      icon(fl, cx, cy, IC_FLAG); int a = c / 5, n = c - 2 * a;
      for (int k = 0; k < n; k++) for (int t = -1; t <= 1; t++) { cv.set(r.x + a + k + t, r.y + a + k, BLACK); cv.set(r.x + c - a - k + t, r.y + a + k, BLACK); }
      return;
    }
    if (!(v & OPEN)) {   // the flag is a thin outline, lost on the grey: it stands on a patch of paper
      fill(r.x, r.y, c, c, LIGHT); if (v & FLAG) { int h = fl.px / 2 + 1; fillRound(cx - h, cy - h, 2 * h, 2 * h, 6, WHITE); icon(fl, cx, cy, IC_FLAG); }
      return;
    }
    int n = near(i, MINE); if (!n) return;
    // told apart without colour: a 1 is light and small, a 4 heavy and large
    const Font &f = n == 1 ? (big ? F24 : F22) : n == 2 ? (big ? F24S : F22S) : n == 3 ? (big ? F28B : F26B) : (big ? F32B : F30B);
    char s[2] = {(char)('0' + n), 0}; text(f, cx, cy, s, CENTER);
  }
  void drawBoard() const {
    Rect b = boardRect(); int c = sz().cell;
    for (int i = 0; i < cells(); i++) drawCell(i);
    for (int k = 1; k < sz().cols; k++) fill(b.x + k * c, b.y, 1, b.h);
    for (int k = 1; k < sz().rows; k++) fill(b.x, b.y + k * c, b.w, 1);
    fill(b.x - 2, b.y - 2, b.w + 4, 2); fill(b.x - 2, b.y + b.h, b.w + 4, 2); fill(b.x - 2, b.y, 2, b.h); fill(b.x + b.w, b.y, 2, b.h);
  }
  void drawList() const { Rect m = games::menuButton(); icon(IC32, m.x + m.w / 2 - 8, m.y + m.h / 2, IC_LIST); }
  void drawControls() const {
    static const char *const MODES[2] = {"Dig", "Flag"}; int cy = SB_H + NAV_H / 2;
    if (over() && !roomBelow()) { text(F24S, M, cy - 14, resultTitle()); text(F20, M, cy + 14, resultDetail()); drawList(); return; }
    segmented(switchRect(), MODES, 2, mode);
    icon(IC24, 236, cy, IC_FLAG); text(F24S, 254, cy, std::to_string(flagsLeft()));
    text(F22, W() - 92, cy, std::to_string(sw.minutes()) + " min", RIGHT);
    drawList();
  }
  void drawPicker() const {
    games::header("Minesweeper");
    for (int k = 0; k < 3; k++) {
      const Size &s = SIZES[k]; Rect r = sizeCard(k); card(r);
      int u = k == 2 ? 6 : 8, pw = s.cols * u, ph = s.rows * u, px = r.x + 32 + (72 - pw) / 2, py = r.y + (r.h - ph) / 2;   // a small picture of the board, part of it opened
      fill(px, py, pw, ph, LIGHT); fill(px, py, s.cols * 4 / 9 * u, s.rows * 4 / 9 * u, WHITE);
      for (int c = 0; c <= s.cols; c++) fill(px + c * u, py, 1, ph + 1);
      for (int w = 0; w <= s.rows; w++) fill(px, py + w * u, pw + 1, 1);
      char b[48]; snprintf(b, sizeof b, "%d " MINES_TIMES " %d" MINES_DOT "%d mines", s.cols, s.rows, s.mines);
      text(F28S, r.x + 136, r.y + 44, s.name); text(F22, r.x + 136, r.y + 80, b);
      text(F22, r.x + 136, r.y + 112, best[k] ? "Best " + minutes(best[k]) : std::string("Not played yet"));
      icon(IC28, r.x + r.w - 30, r.y + r.h / 2, IC_CHEVRON_RIGHT);
    }
    std::string l[2]; int n = wrap(F24, "Larger boards have smaller cells: 48, 40 and 36 px.", W() - 2 * M, 2, l);
    for (int i = 0; i < n; i++) text(F24, M, 648 + i * 30, l[i]);
    if (pfocus == 0) games::focusRing(listRing());
    else if (pfocus > 0) { Rect r = sizeCard(pfocus - 1); outline(r.x - 4, r.y - 4, r.w + 8, r.h + 8, 24, 4); }
  }
  void draw() override {
    restore(); cv.clear(); statusBar();
    if (!portrait()) {   // the boards are taller than wide
      text(F28S, W() / 2, H() / 2 - 20, "Turn the device upright", CENTER); text(F28S, W() / 2, H() / 2 + 20, "to play Minesweeper", CENTER); return;
    }
    if (picking || !have) { drawPicker(); return; }
    drawControls(); drawBoard();
    int y = belowY();
    if (over() && roomBelow()) {
      int t = size == 0 ? 42 : 24;
      text(F28S, M, y + t, resultTitle()); text(F22, M, y + t + (size == 0 ? 34 : 30), resultDetail());
      games::button(endButton(0), "Change size"); games::button(endButton(1), "New game", true);
    } else if (!over() && roomBelow()) {
      std::string l[2]; int n = wrap(F24, "Tap a cell to open it. In Flag mode a tap marks a mine.", W() - 2 * M, 2, l);
      for (int i = 0; i < n; i++) text(F24, M, y + 38 + i * 30, l[i]);
    }
    if (focus < 0) return;
    if (over()) {
      if (focus == 0) games::focusRing(listRing());
      else if (roomBelow()) games::focusRing(endButton(focus - 1), 16);
      else { Rect b = boardRect(); outline(b.x - 6, b.y - 6, b.w + 12, b.h + 12, 6, 4); }
    } else if (focus == 0) games::focusRing(switchRect(), 28);
    else if (focus == 1) games::focusRing(listRing());
    else { Rect r = cellRect(focus - 2); outline(r.x - 2, r.y - 2, r.w + 5, r.h + 5, 6, 4); }   // astride the grid lines on every side
  }

  // ---- events ----
  void enter() override {
    restore(); picking = !have; focus = pfocus = -1;
    if (have && state == PLAY) sw.start();
  }
  void onBack() override { if (have && state == PLAY) { sw.stop(); store(); } }
  bool pickerEvent(const Event &e) {
    bool key = e.type == Ev::Key || e.type == Ev::KeyLong;
    if (!key) {
      if (pfocus >= 0) { pfocus = -1; invalidate(); }
      if (e.type != Ev::Tap) return false;
      if (inside(games::menuButton(), e.x, e.y)) { menu(); return true; }
      for (int k = 0; k < 3; k++) if (inside(sizeCard(k), e.x, e.y)) { fresh(k); return true; }
      return true;
    }
    if (e.arg == hal::ACT_SELECT) {
      if (e.type != Ev::Key || pfocus < 0) return false;
      if (pfocus == 0) menu(); else { fresh(pfocus - 1); focus = 2; }
      return true;
    }
    if (pfocus < 0) pfocus = 1; else if (e.arg == hal::ACT_NEXT) { if (pfocus < 3) pfocus++; } else pfocus--;
    invalidate(); return true;
  }
  bool overEvent(const Event &e) {
    bool key = e.type == Ev::Key || e.type == Ev::KeyLong; int stops = roomBelow() ? 3 : 2;
    if (!key) {
      if (focus >= 0) { focus = -1; invalidate(); }
      if (e.type != Ev::Tap) return false;
      if (inside(games::menuButton(), e.x, e.y)) menu();
      else if (roomBelow()) { if (inside(endButton(0), e.x, e.y)) changeSize(); else if (inside(endButton(1), e.x, e.y)) fresh(size); }
      else if (e.y >= SB_H) choices();   // anywhere on the board or on the result
      return true;
    }
    if (e.arg == hal::ACT_SELECT) {
      if (e.type != Ev::Key || focus < 0) return false;
      if (focus == 0) menu(); else if (!roomBelow()) choices(); else if (focus == 1) changeSize(true); else { fresh(size); focus = 2; }
      return true;
    }
    if (focus < 0) focus = stops - 1; else if (e.arg == hal::ACT_NEXT) { if (focus < stops - 1) focus++; } else focus--;
    invalidate(); return true;
  }
  bool onEvent(const Event &e) override {
    restore();
    if (e.type == Ev::Tick) { if (have && state == PLAY && portrait()) store(); return false; }   // the minutes played survive a restart
    if (e.type == Ev::Tilt) return false;
    if (!portrait()) return e.type == Ev::Tap || e.type == Ev::LongPress;
    if (picking || !have) return pickerEvent(e);
    if (over()) return overEvent(e);
    bool key = e.type == Ev::Key || e.type == Ev::KeyLong; int stops = 2 + cells(), cols = sz().cols;
    if (!key) {
      if (focus >= 0) { last = focus; focus = -1; invalidate(); }   // a touch puts the outline away
      if (e.type == Ev::LongPress) { int i = cellAt(e.x, e.y); if (i >= 0) press(i, true); return true; }
      if (e.type != Ev::Tap) return false;
      int m = segmentAt(switchRect(), 2, e.x, e.y), i = cellAt(e.x, e.y);
      if (m >= 0) setMode(m); else if (inside(games::menuButton(), e.x, e.y)) menu(); else if (i >= 0) press(i, false);
      return true;
    }
    if (e.arg == hal::ACT_SELECT) {
      if (e.type != Ev::Key || focus < 0) return false;   // with no outline, OK keeps its meaning: back
      if (focus == 0) setMode(!mode); else if (focus == 1) menu(); else press(focus - 2, false);
      return true;
    }
    bool down = e.arg == hal::ACT_NEXT, row = e.type == Ev::KeyLong;
    if (focus < 0) focus = last < stops ? last : 2;
    else if (!row) { if (down) { if (focus < stops - 1) focus++; } else focus--; }
    else if (down) focus = focus < 2 ? 2 : focus + cols < stops ? focus + cols : focus;
    else focus = focus < 2 ? -1 : focus - 2 < cols ? 0 : focus - cols;   // from the top row a jump lands on the switch
    if (focus >= 0) last = focus;
    invalidate(); return true;
  }

  // ---- for the menu and the tests ----
  std::string statusLine() {
    restore(); if (!have) return "New game";
    if (state == WON) return std::string("Cleared ") + sz().name + " in " + sw.label();
    if (state != PLAY) return "New game";
    int f = flagsLeft();
    return std::string(sz().name) + MINES_DOT + std::to_string(sw.minutes()) + " min" MINES_DOT + std::to_string(f) + (f == 1 ? " flag left" : " flags left");
  }
  std::string dumpText() {
    restore(); if (!have) return "mines state=none view=sizes";
    static const char *const ST[4] = {"new", "play", "won", "lost"};
    char b[96]; snprintf(b, sizeof b, "mines size=%d state=%s mode=%s flags=%d open=%d secs=%u", size, ST[state], mode ? "flag" : "dig", flagsLeft(), count(OPEN), (unsigned)sw.seconds());
    std::string s = b, where;
    if (picking) { s += " view=sizes"; if (pfocus == 0) s += " focus=menu"; else if (pfocus > 0) s += " focus=size" + std::to_string(pfocus - 1); }
    else if (focus >= 0) {
      if (over()) s += focus == 0 ? " focus=menu" : !roomBelow() ? " focus=choices" : focus == 1 ? " focus=change" : " focus=again";
      else if (focus < 2) s += focus ? " focus=menu" : " focus=switch";
      else s += " focus=" + std::to_string((focus - 2) / sz().cols) + "," + std::to_string((focus - 2) % sz().cols);
    }
    for (int i = 0; i < cells(); i++) {
      uint8_t v = cell[i]; int n = near(i, MINE); if (i % sz().cols == 0) s += '\n';
      if (state == LOST && i == hit) s += '!';
      else if (state == LOST && (v & MINE) && !(v & FLAG)) s += '*';
      else if (state == LOST && (v & FLAG) && !(v & MINE)) s += 'x';
      else s += v & FLAG ? 'F' : !(v & OPEN) ? '#' : n ? (char)('0' + n) : '.';
      if (v & MINE) where += (where.empty() ? "" : " ") + std::to_string(i / sz().cols) + "," + std::to_string(i % sz().cols);
    }
    return s + "\nmines=" + (where.empty() ? "-" : where);
  }
} screen;

inline std::string status() { return screen.statusLine(); }
inline std::string dump() { return screen.dumpText(); }
static games::Add add({ID, "Minesweeper", IC_FLAG, &screen, status, dump});

#undef MINES_TIMES
#undef MINES_DOT
}  // namespace games_mines
