#pragma once
// Solitaire: Klondike. Seven columns built down in alternating colour, four foundations built up by suit from the
// ace, a stock that is drawn one or three cards at a time and turned over as often as wanted. Nothing is dragged on
// e-paper: a tap takes a pile's cards and a second tap says where they go.
//
// Touch
//   the stock            draws (Draw 1: one card, Draw 3: three, of which only the top one plays); empty, it takes
//                        the waste back
//   the waste, a foundation   takes its top card
//   a column             takes its whole face-up run; the same column again takes one card fewer, and after the
//                        single last card nothing is taken
//   another pile         with cards taken: they go there if the rules allow (any foundation slot stands for the
//                        card's own), else the move is refused and the cards stay taken
//   the waste again      its taken card goes to its foundation if it fits (else it is put back). This shortcut is
//                        for the waste alone: on a column the second tap already means "one card fewer".
//   anywhere else        puts the taken cards back
// Buttons
//   Up, Down             move the outline: stock, waste, foundations, columns 1 to 7, Undo, New, the list button;
//                        held, they jump to the next of those groups
//   OK                   on the stock draws; on a pile picks up its cards, and then Up and Down stop only at the
//                        piles that take them (a column that takes a shorter part of the run is a stop too, and the
//                        border shows the part that would go) and at the pile itself; OK there puts them down
//
// The saved game, <storage>/games/solitaire.sav (a test may write one):
//   solitaire 1 draw=1 state=play moves=12 secs=340 counted=1
//   stock: 3H KD 10C          bottom to top: the last one is drawn next
//   waste: 5S 2D              bottom to top: the last one plays
//   found: 2 1 0 1            how many cards lie on the spades, hearts, diamonds and clubs foundations
//   c1: #KS #3D 4H            columns 1 to 7, bottom to top; # marks a card that is face down
//   ...
//   c7:
//   hist: d1 mgk1! r          what Undo takes back, oldest first: d<n> n cards drawn, r the waste turned over,
//                             m<from><to><n>[!] n cards moved between piles (a stock, b waste, c..f foundations,
//                             g..m columns), ! when that turned the card under them face up
// state is new (no deal yet), play or won; counted says the deal is already in the statistics. A file that does not
// hold each of the 52 cards exactly once is thrown away. The statistics are in solitaire-stats.sav:
//   1 <played> <won> <best seconds> <fewest moves>  (Draw 1)  then the same four for Draw 3
//
// dump(), for tests:
//   solitaire draw=1 state=play moves=0 secs=0 stock=24 sel=none focus=none view=game finish=0
//   stock: 3H KD 10C          as in the saved game
//   waste: 5S 2D
//   fS: 2S                    the top card of each foundation (fS fH fD fC), or -
//   c1: #KS #3D 4H            - when empty
// sel is none, waste, fS..fC, or c<column>:<cards taken>; focus is none or the name of the pile or button outlined;
// view is game, options (the new-game choices) or won; finish=1 when Finish is offered.
#include <stdlib.h>
#include <string.h>
#include "games.h"

namespace games_solitaire {
using namespace ui;

static const char *const ID = "solitaire";
static const char *const STATS_ID = "solitaire-stats";
#define SOL_DOT " \xC2\xB7 "   // the middle dot between the parts of a line; undefined again at the end of this file

typedef uint8_t Card;                       // suit * 13 + rank (rank 0 is the ace), and UP when it lies face up in a column
static constexpr Card UP = 0x40;
inline int rankOf(Card c) { return (c & 0x3F) % 13; }
inline int suitOf(Card c) { return (c & 0x3F) / 13; }   // 0 spades, 1 hearts, 2 diamonds, 3 clubs
inline bool redSuit(int s) { return s == 1 || s == 2; }
static const char *const RANKS[13] = {"A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K"};
static const char SUITS[] = "SHDC";
inline std::string cardName(Card c, bool hash = false) { return std::string(hash && !(c & UP) ? "#" : "") + RANKS[rankOf(c)] + SUITS[suitOf(c)]; }
inline bool parseCard(const char *t, Card &c) {
  bool down = *t == '#'; if (down) t++;
  int r = -1; for (int i = 0; i < 13; i++) { size_t n = strlen(RANKS[i]); if (!strncmp(t, RANKS[i], n)) { r = i; t += n; break; } }
  const char *s = (r >= 0 && *t) ? strchr(SUITS, *t) : nullptr; if (!s || t[1]) return false;
  c = (Card)((s - SUITS) * 13 + r) | (down ? 0 : UP); return true;
}

// ---- the suits: there are no glyphs for them, so each is a small bitmap made once from circles, triangles and
// rectangles. Spades and clubs are solid; hearts and diamonds are outlines with paper inside, so red reads without
// colour. A shape is described in a box from -0.5 to 0.5 with y downwards. ----
inline bool heartIn(float x, float y) {   // two circles, and under them the wedge between their tangents from the point
  static const float R = 0.26f, CX = 0.24f, CY = -0.24f, TY = 0.5f;
  static float ux = 0, uy = 0, px = 0, py = 0;
  if (ux == 0) {
    float vx = CX, vy = CY - TY, d = sqrtf(vx * vx + vy * vy), a = atan2f(vy, vx), b = asinf(R / d), aa = cosf(a + b) > cosf(a - b) ? a + b : a - b;
    float l = sqrtf(d * d - R * R); ux = cosf(aa); uy = sinf(aa); px = ux * l; py = TY + uy * l;   // (px, py): where the tangent touches
  }
  x = fabsf(x); float dx = x - CX, dy = y - CY; if (dx * dx + dy * dy <= R * R) return true;
  if (y > TY) return false;
  if ((ux * (y - TY) - uy * x) * (ux * (CY - TY) - uy * CX) < 0) return false;                      // outside the tangent
  float ex = px - CX, ey = py - CY;                                                                  // and under the radius to the touching point
  return (ex * (y - CY) - ey * (x - CX)) * (ex * (TY - CY) - ey * (0 - CX)) >= 0;
}
inline bool suitIn(int s, float x, float y) {
  float ax = fabsf(x);
  auto circle = [&](float cx, float cy, float r) { return (ax - cx) * (ax - cx) + (y - cy) * (y - cy) <= r * r; };
  auto foot = [&](float top) { return y >= top && y <= 0.5f && ax <= (y < 0.34f ? 0.045f : 0.045f + 0.15f * (y - 0.34f) / 0.16f); };   // a thin stem that spreads at the bottom
  switch (s) {
    case 0: return heartIn(x / 0.96f, -(y + 0.12f) / 0.76f) || foot(0.0f);   // a heart upside down on a foot
    case 1: return heartIn(x, y);
    case 2: return ax / 0.38f + fabsf(y) / 0.5f <= 1.0f;
    default: return circle(0, -0.29f, 0.21f) || circle(0.28f, 0.05f, 0.21f) || circle(0, -0.05f, 0.12f) || foot(-0.05f);
  }
}
struct Mask { int n = 0; std::vector<uint8_t> px; };
// the bitmap of a suit named by its size on the design boards (16, 20, 32, 44): the ink fills four fifths of that box
inline const Mask &suitMask(int s, int size) {
  static Mask cache[4][4]; Mask &m = cache[s & 3][size <= 16 ? 0 : size <= 20 ? 1 : size <= 32 ? 2 : 3];
  if (m.n) return m;
  int n = (size * 4 + 2) / 5; float t = n >= 30 ? 3.5f : n >= 22 ? 3.0f : 2.0f;   // the stroke of an outlined suit
  m.n = n; m.px.assign((size_t)n * n, 0);
  for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
    float x = (i + 0.5f) / n - 0.5f, y = (j + 0.5f) / n - 0.5f; if (!suitIn(s, x, y)) continue;
    bool ink = !redSuit(s);
    for (int k = 0; k < 16 && !ink; k++) { float a = k * 0.3926991f; ink = !suitIn(s, x + cosf(a) * t / n, y + sinf(a) * t / n); }   // within a stroke of the edge
    m.px[(size_t)j * n + i] = ink;
  }
  return m;
}
inline void suit(int s, int size, int cx, int cy) {
  const Mask &m = suitMask(s, size); int x0 = cx - m.n / 2, y0 = cy - m.n / 2;
  for (int j = 0; j < m.n; j++) for (int i = 0; i < m.n; i++) if (m.px[(size_t)j * m.n + i]) cv.set(x0 + i, y0 + j, BLACK);
}

// ---- a card, at the two sizes ----
struct Look { int w, h; const Font *rank; int rx, rcy, ss, sx, sy, bs, bx, by; };   // rank at rx, centred on rcy; small suit ss at (sx, sy); big suit bs at (bx, by)
static const Look BIG = {76, 108, &F24B, 8, 12, 20, 62, 14, 44, 38, 70};            // landscape
static const Look SMALL = {56, 80, &F22B, 6, 12, 16, 44, 12, 32, 28, 52};           // portrait, and the pictures on the new-game screen
inline void face(const Look &L, int x, int y, Card c) {
  fillRound(x, y, L.w, L.h, 8, WHITE); outline(x, y, L.w, L.h, 8);
  text(*L.rank, x + L.rx, y + L.rcy, RANKS[rankOf(c)], LEFT, BLACK, rankOf(c) == 9 ? -1 : 0);
  suit(suitOf(c), L.ss, x + L.sx, y + L.sy); suit(suitOf(c), L.bs, x + L.bx, y + L.by);
}
inline void back(const Look &L, int x, int y) {
  fillRound(x, y, L.w, L.h, 8, LIGHT); outline(x, y, L.w, L.h, 8); outline(x + 6, y + 6, L.w - 12, L.h - 12, 4, 2, WHITE);
}
// an empty place: a dashed outline (6 px on, 6 off along the straight sides), with a small suit for a foundation
inline void slot(const Look &L, int x, int y, int su = -1) {
  outline(x, y, L.w, L.h, 8);
  auto gaps = [&](int len, bool across) {
    int n = len / 12, off = (len - (n * 12 - 6)) / 2;
    for (int k = 0; k < n; k++) {
      int o = 8 + off + 12 * k;
      if (across) { fill(x + o, y, 6, 2, WHITE); fill(x + o, y + L.h - 2, 6, 2, WHITE); } else { fill(x, y + o, 2, 6, WHITE); fill(x + L.w - 2, y + o, 2, 6, WHITE); }
    }
  };
  gaps(L.w - 16, true); gaps(L.h - 16, false);
  if (su >= 0) suit(su, L.ss, x + L.w / 2, y + L.h / 2);
}

// ---- the game ----
enum { STOCK = 0, WASTE = 1, FOUND = 2, COL = 6, PILES = 13, UNDO = 13, NEWB = 14, MENU = 15, FINISH = 16 };   // piles, then the other things the outline stops at
enum State { NEW, PLAY, WON };
enum View { GAME, OPTIONS };
struct Move { char kind; uint8_t src, dst, n, flip; };
struct Stat { int played = 0, won = 0, secs = 0, moves = 0; };   // secs, moves: the best of the wins, 0 before the first

struct Solitaire : Screen {
  std::vector<Card> stock, waste, col[7]; int found[4] = {0, 0, 0, 0};
  int drawN = 1, moves = 0; State state = NEW; bool counted = false, loaded = false;
  games::Stopwatch watch; std::vector<Move> hist; Stat stats[2];
  static constexpr size_t HIST_MAX = 600;   // Undo reaches this far back; older moves are forgotten
  // what is on the screen besides the game
  View view = GAME; int optDraw = 1;
  int selPile = -1, selN = 0;               // the cards taken: the top selN of selPile
  int focus = -1; bool carry = false;       // the outline, and whether OK has picked the cards up

  // ---- rules ----
  static bool isCol(int p) { return p >= COL && p < PILES; }
  static bool isFound(int p) { return p >= FOUND && p < COL; }
  std::vector<Card> &vec(int p) { return p == STOCK ? stock : p == WASTE ? waste : col[p - COL]; }
  int sizeOf(int p) { return isFound(p) ? found[p - FOUND] : (int)vec(p).size(); }
  int runLen(int c) const {   // the face-up cards at the end of a column that follow each other
    const std::vector<Card> &v = col[c]; int n = (int)v.size(), k = 0;
    while (k < n && (v[n - 1 - k] & UP)) {
      if (k && !(rankOf(v[n - 1 - k]) == rankOf(v[n - k]) + 1 && redSuit(suitOf(v[n - 1 - k])) != redSuit(suitOf(v[n - k])))) break;
      k++;
    }
    return k;
  }
  bool fitsCol(Card c, int k) const {
    const std::vector<Card> &v = col[k]; if (v.empty()) return rankOf(c) == 12;   // only a king goes to an empty column
    Card t = v.back(); return (t & UP) && rankOf(t) == rankOf(c) + 1 && redSuit(suitOf(t)) != redSuit(suitOf(c));
  }
  bool fitsFound(Card c) const { return found[suitOf(c)] == rankOf(c); }
  int fullRun(int p) { return isCol(p) ? runLen(p - COL) : sizeOf(p) > 0 ? 1 : 0; }
  Card cardAt(int p, int k) {   // the k-th card from the top of a pile, 1 being the top one
    if (isFound(p)) return (Card)((p - FOUND) * 13 + found[p - FOUND] - 1);
    std::vector<Card> &v = vec(p); return v[v.size() - k];
  }
  // how many of the top cards of src (at most its run) may go to dst; 0 when none. One length at most fits a column.
  int fitLen(int src, int dst) {
    int n = fullRun(src); if (!n || src == dst) return 0;
    if (isFound(dst)) { Card c = cardAt(src, 1); return !isFound(src) && dst == FOUND + suitOf(c) && fitsFound(c) ? 1 : 0; }
    if (!isCol(dst)) return 0;
    for (int k = n; k >= 1; k--) if (fitsCol(cardAt(src, k), dst - COL)) return k;
    return 0;
  }
  bool canDrop(int dst) {   // the taken cards, as they are, onto dst
    if (selPile < 0 || dst == selPile) return false;
    Card head = cardAt(selPile, selN);
    if (isFound(dst)) return selN == 1 && !isFound(selPile) && fitsFound(head);
    return isCol(dst) && fitsCol(head, dst - COL);
  }
  bool finishOffered() {   // every card can be seen and none is left to draw: the rest is only work
    if (state != PLAY || !stock.empty() || !waste.empty()) return false;
    for (auto &v : col) for (Card c : v) if (!(c & UP)) return false;
    return true;
  }
  bool complete() const { return found[0] == 13 && found[1] == 13 && found[2] == 13 && found[3] == 13; }

  // the top n cards of src onto dst, in their order and face up
  void shift(int src, int dst, int n) {
    Card buf[13]; if (n > sizeOf(src)) n = sizeOf(src); if (n > 13) n = 13; if (n <= 0) return;
    if (isFound(src)) { n = 1; buf[0] = (Card)((src - FOUND) * 13 + --found[src - FOUND]); }
    else { std::vector<Card> &v = vec(src); for (int i = 0; i < n; i++) buf[i] = v[v.size() - n + i]; v.resize(v.size() - n); }
    if (isFound(dst)) found[dst - FOUND] += n; else for (int i = 0; i < n; i++) vec(dst).push_back(buf[i] | UP);
  }
  void deal(int d) {
    games::Rng rng(games::freshSeed()); Card deck[52]; for (int i = 0; i < 52; i++) deck[i] = (Card)i;
    for (int i = 51; i > 0; i--) { int j = rng.below(i + 1); Card t = deck[i]; deck[i] = deck[j]; deck[j] = t; }
    clearTable(); int k = 0;
    for (int c = 0; c < 7; c++) for (int j = 0; j <= c; j++, k++) col[c].push_back(deck[k] | (j == c ? UP : 0));
    for (; k < 52; k++) stock.push_back(deck[k]);
    drawN = d == 3 ? 3 : 1; state = PLAY; view = GAME; store();
  }
  void clearTable() {
    stock.clear(); waste.clear(); for (auto &v : col) v.clear(); for (int &f : found) f = 0;
    moves = 0; counted = false; hist.clear(); watch = games::Stopwatch(); selPile = -1; selN = 0; carry = false; state = NEW;
  }
  Stat &stat() { return stats[drawN == 3]; }
  // a move was made: the deal counts as played from its first one, and the clock starts with it
  void made(const Move &m) {
    hist.push_back(m); if (hist.size() > HIST_MAX) hist.erase(hist.begin(), hist.begin() + (hist.size() - HIST_MAX));
    moves++; if (!counted) { counted = true; stat().played++; storeStats(); }
    watch.start(); selPile = -1; selN = 0;
  }
  void won() {
    state = WON; watch.stop(); hist.clear(); if (focus >= 0) focus = 1; Stat &s = stat(); if (!counted) { counted = true; s.played++; } s.won++; int secs = (int)watch.seconds();
    if (s.won == 1 || secs < s.secs) s.secs = secs;
    if (s.won == 1 || moves < s.moves) s.moves = moves;
    storeStats(); sound::play(sound::WIN);
  }
  void drawStock() {
    selPile = -1; selN = 0;
    if (stock.empty()) {
      if (waste.empty()) { sound::play(sound::BAD); return; }
      while (!waste.empty()) { stock.push_back(waste.back()); waste.pop_back(); }   // turned over: the first card drawn is drawn first again
      made({'r', 0, 0, 0, 0});
    } else {
      int n = 0; for (; n < drawN && !stock.empty(); n++) { waste.push_back(stock.back()); stock.pop_back(); }
      made({'d', 0, 0, (uint8_t)n, 0});
    }
    sound::play(sound::TICK); store();
  }
  void move(int src, int dst, int n) {
    if (isFound(dst)) dst = FOUND + suitOf(cardAt(src, 1));   // any foundation slot stands for the card's own
    shift(src, dst, n); bool flip = false;
    if (isCol(src) && !col[src - COL].empty() && !(col[src - COL].back() & UP)) { col[src - COL].back() |= UP; flip = true; }
    made({'m', (uint8_t)src, (uint8_t)dst, (uint8_t)n, (uint8_t)flip});
    if (complete()) won(); else sound::play(isFound(dst) ? sound::GOOD : sound::PLACE);
    store();
  }
  void undo() {
    selPile = -1; selN = 0; carry = false;
    if (state != PLAY || hist.empty()) { sound::play(sound::BAD); return; }
    Move m = hist.back(); hist.pop_back(); bool ok = true;
    if (m.kind == 'd') { for (int i = 0; i < m.n && !waste.empty(); i++) { stock.push_back(waste.back()); waste.pop_back(); } }
    else if (m.kind == 'r') { while (!stock.empty()) { waste.push_back(stock.back()); stock.pop_back(); } }
    else {
      // a history that does not fit the table (a damaged file) is dropped instead of followed
      ok = m.src < PILES && m.dst < PILES && m.src != m.dst && m.src != STOCK && m.dst != STOCK && m.n >= 1 && sizeOf(m.dst) >= m.n && (!isFound(m.dst) || m.n == 1) &&
           (!isFound(m.src) || (m.n == 1 && !isFound(m.dst) && (cardAt(m.dst, 1) & 0x3F) == (m.src - FOUND) * 13 + found[m.src - FOUND]));
      if (ok) {
        if (m.flip && isCol(m.src) && !col[m.src - COL].empty()) col[m.src - COL].back() &= (Card)~UP;
        shift(m.dst, m.src, m.n);
      }
    }
    if (!ok) { hist.clear(); sound::play(sound::BAD); store(); return; }
    if (moves > 0) moves--;
    sound::play(sound::TICK); store();
  }
  void finish() {   // the remaining cards go up in one step, each counted as the move it would have been
    int left = 0; for (auto &v : col) { left += (int)v.size(); v.clear(); }
    for (int &f : found) f = 13;
    moves += left; selPile = -1; selN = 0; carry = false; won(); store();
  }

  // ---- saving ----
  std::string pileText(const std::vector<Card> &v, bool hash) const { std::string s; for (Card c : v) { if (!s.empty()) s += ' '; s += cardName(c, hash); } return s; }
  void store() {
    char b[96]; snprintf(b, sizeof b, "solitaire 1 draw=%d state=%s moves=%d secs=%u counted=%d\n", drawN, state == NEW ? "new" : state == PLAY ? "play" : "won", moves, (unsigned)watch.seconds(), counted ? 1 : 0);
    std::string s = b; s += "stock: " + pileText(stock, false) + "\nwaste: " + pileText(waste, false) + "\n";
    snprintf(b, sizeof b, "found: %d %d %d %d\n", found[0], found[1], found[2], found[3]); s += b;
    for (int c = 0; c < 7; c++) { snprintf(b, sizeof b, "c%d: ", c + 1); s += b + pileText(col[c], true) + "\n"; }
    s += "hist:";
    for (const Move &m : hist) {
      if (m.kind == 'r') snprintf(b, sizeof b, " r"); else if (m.kind == 'd') snprintf(b, sizeof b, " d%d", m.n);
      else snprintf(b, sizeof b, " m%c%c%d%s", 'a' + m.src, 'a' + m.dst, m.n, m.flip ? "!" : "");
      s += b;
    }
    s += "\n"; games::save(ID, s);
  }
  void storeStats() {
    char b[96]; snprintf(b, sizeof b, "1 %d %d %d %d %d %d %d %d\n", stats[0].played, stats[0].won, stats[0].secs, stats[0].moves, stats[1].played, stats[1].won, stats[1].secs, stats[1].moves);
    games::save(STATS_ID, b);
  }
  // the words of one line after its "name:"; false when the line is not there
  static bool lineOf(const std::string &s, const char *name, std::vector<std::string> &out) {
    out.clear(); std::string key = std::string("\n") + name + ":"; size_t p = s.find(key); if (p == std::string::npos) return false;
    p += key.size(); size_t e = s.find('\n', p); if (e == std::string::npos) e = s.size();
    while (p < e) { while (p < e && (s[p] == ' ' || s[p] == '\r')) p++; size_t q = p; while (q < e && s[q] != ' ' && s[q] != '\r') q++; if (q > p) out.push_back(s.substr(p, q - p)); p = q; }
    return true;
  }
  bool parse(const std::string &s) {
    char st[16] = ""; int d = 0, mv = 0, secs = 0, cnt = 0;
    if (sscanf(s.c_str(), "solitaire 1 draw=%d state=%15s moves=%d secs=%d counted=%d", &d, st, &mv, &secs, &cnt) != 5) return false;
    if ((d != 1 && d != 3) || mv < 0 || secs < 0) return false;
    drawN = d; if (!strcmp(st, "new")) { state = NEW; return true; }
    if (strcmp(st, "play") && strcmp(st, "won")) return false;
    std::vector<std::string> w; bool seen[52] = {false}; int total = 0;
    auto cards = [&](const char *name, std::vector<Card> &v) {
      if (!lineOf(s, name, w)) return false;
      for (auto &t : w) { Card c; if (!parseCard(t.c_str(), c) || seen[c & 0x3F]) return false; seen[c & 0x3F] = true; total++; v.push_back(c); }
      return true;
    };
    if (!cards("stock", stock) || !cards("waste", waste)) return false;
    for (int c = 0; c < 7; c++) { char name[4] = {'c', (char)('1' + c), 0, 0}; if (!cards(name, col[c])) return false; if (!col[c].empty()) col[c].back() |= UP; }
    if (!lineOf(s, "found", w) || w.size() != 4) return false;
    for (int f = 0; f < 4; f++) {
      int n = (int)strtol(w[f].c_str(), nullptr, 10); if (n < 0 || n > 13) return false;
      for (int r = 0; r < n; r++) { if (seen[f * 13 + r]) return false; seen[f * 13 + r] = true; total++; }
      found[f] = n;
    }
    if (total != 52) return false;
    for (Card &c : stock) c &= 0x3F;
    for (Card &c : waste) c &= 0x3F;
    moves = mv; counted = cnt != 0; watch.secs = (uint32_t)secs; state = complete() ? WON : PLAY;
    if (state == PLAY && lineOf(s, "hist", w)) for (auto &t : w) {
      Move m = {t[0], 0, 0, 0, 0}; const char *p = t.c_str() + 1;
      if (m.kind == 'd') m.n = (uint8_t)strtol(p, nullptr, 10);
      else if (m.kind == 'm' && t.size() >= 4) { m.src = (uint8_t)(p[0] - 'a'); m.dst = (uint8_t)(p[1] - 'a'); char *e; m.n = (uint8_t)strtol(p + 2, &e, 10); m.flip = *e == '!'; }
      else if (m.kind != 'r') { hist.clear(); break; }
      hist.push_back(m);
    }
    if (hist.size() > HIST_MAX) hist.erase(hist.begin(), hist.begin() + (hist.size() - HIST_MAX));
    return true;
  }
  void load() {
    loaded = true; std::string s; clearTable(); drawN = 1;
    if (games::load(ID, s) && !parse(s)) { clearTable(); drawN = drawN == 3 ? 3 : 1; }
    for (Stat &t : stats) t = Stat();
    if (games::load(STATS_ID, s)) {
      int v[8]; if (sscanf(s.c_str(), "1 %d %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) == 8) {
        bool ok = true; for (int x : v) ok = ok && x >= 0;
        if (ok) for (int i = 0; i < 2; i++) stats[i] = {v[i * 4], v[i * 4 + 1], v[i * 4 + 2], v[i * 4 + 3]};
      }
    }
  }

  // ---- where things are ----
  const Look &look() const { return portrait() ? SMALL : BIG; }
  int colTop() const { return portrait() ? 216 : 120; }
  Rect place(int p) const {   // a pile's slot
    const Look &L = look();
    if (portrait()) { int x = p == STOCK ? 20 : p == WASTE ? 84 : p < COL ? 212 + 64 * (p - FOUND) : 20 + 64 * (p - COL); return {x, p < COL ? 120 : 216, L.w, L.h}; }
    if (p == STOCK || p == WASTE) return {24 + 84 * p, 120, L.w, L.h};
    if (p < COL) return {24 + 84 * ((p - FOUND) % 2), 236 + 116 * ((p - FOUND) / 2), L.w, L.h};
    return {196 + 84 * (p - COL), 120, L.w, L.h};
  }
  // How far apart a column's cards lie. In landscape a column has 352 px: face-up cards step 32 px and close to 28
  // and 24 as the column grows, then the face-down edges close from 12 px to 8 and 4 and at last to a single edge,
  // and only a run of 12 or 13 closes the face-up step to 20. Portrait has room for the fullest column as it is.
  void steps(int c, int &down, int &up, bool &oneEdge) const {
    oneEdge = false; if (portrait()) { down = 12; up = 28; return; }
    int nd = 0, n = (int)col[c].size(); while (nd < n && !(col[c][nd] & UP)) nd++;
    static const int8_t TRY[10][2] = {{32, 12}, {28, 12}, {24, 12}, {24, 8}, {24, 4}, {24, 0}, {20, 12}, {20, 8}, {20, 4}, {20, 0}};   // {face up, face down}; 0: one edge
    for (auto &t : TRY) {
      up = t[0]; down = t[1] ? t[1] : 4; oneEdge = !t[1];
      int nu = n - nd, h = (oneEdge ? (nd ? 4 : 0) : nd * down) + (nu > 0 ? (nu - 1) * up + BIG.h : BIG.h - (oneEdge ? 4 : down));
      if (h <= 352) return;
    }
  }
  int cardY(int c, int i) const {
    int down, up; bool one; steps(c, down, up, one);
    int nd = 0, n = (int)col[c].size(); while (nd < n && !(col[c][nd] & UP)) nd++;
    return colTop() + (i < nd ? (one ? 0 : i * down) : (one ? (nd ? 4 : 0) : nd * down) + (i - nd) * up);
  }
  Rect colExtent(int c) const {   // from its first card to the end of its last
    Rect r = place(COL + c); int n = (int)col[c].size(); if (n) r.h = cardY(c, n - 1) + look().h - r.y; return r;
  }
  int wasteFan() const { return drawN == 3 ? (portrait() ? 24 : 4) : 0; }   // Draw 3 shows the last three sideways: portrait has room to show their ranks, landscape only their edges
  int wasteShown() const { int n = (int)waste.size(); return drawN == 3 ? (n < 3 ? n : 3) : (n ? 1 : 0); }
  Rect wasteTop() const { Rect r = place(WASTE); int k = wasteShown(); if (k > 1) r.x += (k - 1) * wasteFan(); return r; }
  Rect finishRect() const { Rect a = place(STOCK), b = place(WASTE); return {a.x, a.y, b.x + b.w - a.x, a.h}; }
  Rect pill(int id) const { return portrait() ? (id == UNDO ? Rect{200, 60, 88, 40} : Rect{304, 60, 80, 40}) : (id == UNDO ? Rect{508, 60, 96, 40} : Rect{612, 60, 96, 40}); }
  Rect menuSpot() const { Rect m = games::menuButton(); return {m.x + m.w / 2 - 8 - 24, m.y + m.h / 2 - 24, 48, 48}; }
  Rect panel() const { return portrait() ? Rect{20, 216, 440, 320} : Rect{196, 120, 580, 352}; }                 // the won card
  Rect wonButton(int i) const { Rect p = panel(); int bw = (p.w - 64 - 12) / 2; return {p.x + 32 + i * (bw + 12), p.y + p.h - 96, bw, 64}; }
  Rect optCard(int i) const { return portrait() ? Rect{M, 120 + i * 176, W() - 2 * M, 160} : Rect{M + i * 384, 120, 368, 192}; }
  Rect optDeal() const { return portrait() ? Rect{M, 480, W() - 2 * M, 80} : Rect{M, 360, W() - 2 * M, 80}; }
  Rect stopRect(int id) {   // what the outline goes round
    if (id == FINISH) return finishRect();
    if (id == UNDO || id == NEWB) return pill(id);
    if (id == MENU) return menuSpot();
    if (id == WASTE) { Rect r = place(WASTE), t = wasteTop(); r.w = t.x + t.w - r.x; return r; }
    if (isCol(id)) return colExtent(id - COL);
    return place(id);
  }
  static const char *stopName(int id) {
    static const char *const N[] = {"stock", "waste", "fS", "fH", "fD", "fC", "c1", "c2", "c3", "c4", "c5", "c6", "c7", "undo", "new", "menu", "finish"};
    return id >= 0 && id <= FINISH ? N[id] : "none";
  }

  // ---- drawing ----
  static std::string minutes(int secs) { int m = secs / 60; return m < 1 ? std::string("under a min") : std::to_string(m) + " min"; }
  std::string info() { return "Draw " + std::to_string(drawN) + SOL_DOT + (state == WON ? std::to_string(moves) + " moves" : std::to_string(stock.size()) + " in stock"); }
  void drawPiles() {
    const Look &L = look(); bool fin = finishOffered();
    if (fin) games::button(finishRect(), "Finish", true);
    else {
      Rect s = place(STOCK), w = place(WASTE);
      if (!stock.empty()) back(L, s.x, s.y); else { slot(L, s.x, s.y); if (!waste.empty()) icon(IC28, s.x + s.w / 2, s.y + s.h / 2, IC_REFRESH_CCW); }
      int k = wasteShown(); if (!k) slot(L, w.x, w.y);
      for (int i = 0; i < k; i++) face(L, w.x + i * wasteFan(), w.y, waste[waste.size() - k + i]);
      if (selPile == WASTE && k) { Rect t = wasteTop(); outline(t.x, t.y, t.w, t.h, 8, 4); }
    }
    for (int f = 0; f < 4; f++) {
      Rect r = place(FOUND + f);
      if (found[f]) face(L, r.x, r.y, (Card)(f * 13 + found[f] - 1)); else slot(L, r.x, r.y, f);
      if (selPile == FOUND + f) outline(r.x, r.y, r.w, r.h, 8, 4);
    }
  }
  void drawColumns() {
    const Look &L = look();
    for (int c = 0; c < 7; c++) {
      Rect r = place(COL + c); int n = (int)col[c].size(); if (!n) { slot(L, r.x, r.y); continue; }
      for (int i = 0; i < n; i++) { int y = cardY(c, i); if (col[c][i] & UP) face(L, r.x, y, col[c][i]); else back(L, r.x, y); }
      if (selPile == COL + c && selN > 0 && selN <= n) { int y0 = cardY(c, n - selN); outline(r.x, y0, L.w, cardY(c, n - 1) + L.h - y0, 8, 4); }   // one border round the whole run
    }
  }
  void drawGame() {
    Rect m = games::header("Solitaire"); (void)m;
    if (portrait()) text(F22, M, H() - 40, info()); else text(F22, 216, SB_H + NAV_H / 2, info());
    if (state == WON) {
      const Look &L = look(); Rect s = place(STOCK), w = place(WASTE); slot(L, s.x, s.y); slot(L, w.x, w.y); drawPiles_foundations();
      Rect p = panel(); card(p); Stat &t = stat();
      text(F32B, p.x + 32, p.y + 52, "Solved");
      text(F28, p.x + 32, p.y + 102, std::to_string(moves) + " moves" SOL_DOT + minutes((int)watch.seconds()));
      if (t.won) text(F22, p.x + 32, p.y + 144, "Best with Draw " + std::to_string(drawN) + " is " + minutes(t.secs));
      games::button(wonButton(0), "Change draw"); games::button(wonButton(1), "New game", true);
      if (focus >= 0) { if (focus == 2) games::focusRing(menuSpot(), 12); else games::focusRing(wonButton(focus), 16); }
      return;
    }
    for (int id : {UNDO, NEWB}) { Rect r = pill(id); outline(r.x, r.y, r.w, r.h, 20); text(F22S, r.x + r.w / 2, r.y + r.h / 2, id == UNDO ? "Undo" : "New", CENTER); }
    drawPiles(); drawColumns();
    if (focus >= 0) { Rect r = stopRect(focus); games::focusRing(r, focus == UNDO || focus == NEWB ? 20 : focus == FINISH ? 16 : focus == MENU ? 12 : 8); }
  }
  void drawPiles_foundations() { const Look &L = look(); for (int f = 0; f < 4; f++) { Rect r = place(FOUND + f); if (found[f]) face(L, r.x, r.y, (Card)(f * 13 + found[f] - 1)); else slot(L, r.x, r.y, f); } }
  void drawOptions() {
    navHeader("New game", 64); Rect m = games::menuButton(); icon(IC32, m.x + m.w / 2 - 8, m.y + m.h / 2, IC_X);
    static const char *const TITLE[2] = {"Draw 1", "Draw 3"};
    static const char *const SAYS[2] = {"One card at a time. The easier game.", "Three at a time; only the top one plays."};
    for (int i = 0; i < 2; i++) {
      Rect r = optCard(i); bool on = (optDraw == 3) == (i == 1); outline(r.x, r.y, r.w, r.h, 20, on ? 4 : 2);
      int mx = i ? r.x + r.w - 24 - 112 : r.x + r.w - 108, my = r.y + (r.h - SMALL.h) / 2 - (portrait() ? 0 : 8);
      text(F28S, r.x + 24, r.y + 38, TITLE[i]);
      std::string l[3]; int n = wrap(F22, SAYS[i], mx - r.x - 24 - 12, 3, l); for (int k = 0; k < n; k++) text(F22, r.x + 24, r.y + 78 + k * 28, l[k]);
      if (i) { face(SMALL, mx, my, 3 * 13 + 6); face(SMALL, mx + 28, my, 1 * 13 + 11); face(SMALL, mx + 56, my, 0 * 13 + 3); } else face(SMALL, mx, my, 3 * 13 + 6);
      if (on) icon(IC28, r.x + r.w - 38, r.y + 30, IC_CHECK);
    }
    Rect d = optDeal(); games::button(d, "Deal", true, F28S);
    if (focus >= 0) { if (focus < 2) games::focusRing(optCard(focus), 20); else if (focus == 2) games::focusRing(d, 16); else games::focusRing(menuSpot(), 12); }
  }
  void draw() override { if (!loaded) load(); cv.clear(); statusBar(); if (view == OPTIONS) drawOptions(); else drawGame(); }

  // ---- the menu behind the list button ----
  void openOptions() { view = OPTIONS; optDraw = drawN; focus = focus >= 0 ? 0 : -1; selPile = -1; selN = 0; carry = false; invalidate(); }
  void openMenu() {
    games::sheet.open("Solitaire", {"New game", "How to play", "Statistics"}, [this](int i) {
      if (i == 0) openOptions();
      else if (i == 1) games::words.open("How to play", {
        "Build the four foundations up by suit from the ace. Build the columns down in alternating colour. Only a king goes to an empty column.",
        "Tap the stock to draw. Tap a pile, then where it goes. Tap a column again to take one card fewer.",
        "Buttons: Up and Down move the outline, OK picks up and places."});
      else {
        std::vector<std::string> p;
        for (int k = 0; k < 2; k++) {
          const Stat &t = stats[k]; std::string d = k ? "Draw 3: " : "Draw 1: ";
          p.push_back(d + std::to_string(t.played) + " played, " + std::to_string(t.won) + " won.");
          p.push_back(t.won ? "Best time " + minutes(t.secs) + ", fewest moves " + std::to_string(t.moves) + "." : std::string("No game solved yet."));
        }
        games::words.open("Statistics", p);
      }
    });
  }

  // ---- touch ----
  int hit(int x, int y) {   // the pile or button at a point, or -1
    if (inside(games::menuButton(), x, y)) return MENU;
    if (state == WON) return -1;
    for (int id : {UNDO, NEWB}) { Rect r = pill(id); if (inside({r.x - 4, SB_H, r.w + 8, NAV_H}, x, y)) return id; }
    auto grown = [&](Rect r) { return inside({r.x - 4, r.y - 4, r.w + 8, r.h + 8}, x, y); };
    if (finishOffered()) { if (grown(finishRect())) return FINISH; }
    else { if (grown(place(STOCK))) return STOCK; if (grown(stopRect(WASTE))) return WASTE; }
    for (int f = 0; f < 4; f++) if (grown(place(FOUND + f))) return FOUND + f;
    int bottom = portrait() ? H() - 72 : H();   // a column is touched anywhere along its height, cards or not
    for (int c = 0; c < 7; c++) { Rect r = place(COL + c); if (inside({r.x - 4, r.y - 4, r.w + 8, bottom - r.y + 4}, x, y)) return COL + c; }
    return -1;
  }
  void tapPile(int p) {
    if (p == STOCK) { drawStock(); return; }
    if (selPile < 0) { int n = fullRun(p); if (n) { selPile = p; selN = n; } return; }
    if (p == selPile) {
      if (isCol(p)) { if (--selN <= 0) selPile = -1; }                                   // one card fewer; after the last, none
      else if (p == WASTE && fitsFound(waste.back())) move(WASTE, FOUND, 1);              // the shortcut home
      else { selPile = -1; selN = 0; }
      return;
    }
    if (canDrop(p)) move(selPile, p, selN); else sound::play(sound::BAD);
  }
  void press(int id) {   // a tap on it, or OK with the outline on it and nothing picked up
    if (id == MENU) { openMenu(); return; }
    if (id == UNDO) { undo(); return; }
    if (id == NEWB) { openOptions(); return; }
    if (id == FINISH) { finish(); return; }
    tapPile(id);
  }

  // ---- buttons ----
  std::vector<int> stops() {   // where the outline stops, in order
    std::vector<int> s;
    if (carry) { for (int p = WASTE; p < PILES; p++) if (p == selPile || carryLen(p)) s.push_back(p); return s; }
    if (finishOffered()) s.push_back(FINISH); else { s.push_back(STOCK); s.push_back(WASTE); }
    for (int p = FOUND; p < PILES; p++) s.push_back(p);
    s.push_back(UNDO); s.push_back(NEWB); s.push_back(MENU); return s;
  }
  // a stop while cards are carried: the part of the run that p takes. A king's run that already starts its column is
  // not offered another empty column: that move changes nothing.
  int carryLen(int p) {
    int k = fitLen(selPile, p);
    if (k && isCol(p) && col[p - COL].empty() && isCol(selPile) && (int)col[selPile - COL].size() == k) return 0;
    return k;
  }
  static int group(int id) { return id == FINISH || id < FOUND ? 0 : id < COL ? 1 : id < PILES ? 2 : 3; }
  void step(int d, bool jump) {
    std::vector<int> s = stops(); int n = (int)s.size(), i = -1; if (!n) return;
    for (int k = 0; k < n; k++) if (s[k] == focus) i = k;
    if (i < 0) i = d > 0 ? 0 : n - 1;
    else if (!jump || carry) i = (i + d + n) % n;
    else { int g = group(s[i]); for (int k = 0; k < n && group(s[i]) == g; k++) i = (i + d + n) % n; g = group(s[i]); while (d < 0 && group(s[(i + n - 1) % n]) == g && i > 0) i--; }   // held: to the first of the next group
    focus = s[i];
    if (carry) selN = focus == selPile ? fullRun(selPile) : carryLen(focus);   // the border shows the part that would go there
  }
  void ok() {
    if (carry) {
      carry = false;
      if (focus == selPile) { selPile = -1; selN = 0; return; }   // put back where they were
      move(selPile, focus, selN); return;
    }
    if (focus >= PILES || focus == STOCK) { press(focus); return; }
    selPile = -1; selN = fullRun(focus); if (!selN) return;
    selPile = focus; carry = true;
    if (stops().size() < 2) { carry = false; selPile = -1; selN = 0; sound::play(sound::BAD); }   // nowhere to go
  }
  void normalise() {   // the outline is on something that is still there
    if (focus < 0 || view != GAME || state != PLAY) return;
    std::vector<int> s = stops(); for (int id : s) if (id == focus) return;
    focus = s.empty() ? -1 : s[0];
  }

  // ---- events ----
  void enter() override {
    load(); view = state == NEW ? OPTIONS : GAME; optDraw = drawN; focus = -1; carry = false; selPile = -1; selN = 0;
    if (state == PLAY && counted) watch.start();
  }
  void onBack() override { if (state == PLAY && watch.running) { watch.stop(); store(); } }
  bool onEvent(const Event &e) override {
    if (!loaded) load();
    bool key = e.type == Ev::Key || e.type == Ev::KeyLong;
    if (e.type == Ev::Tick || e.type == Ev::Tilt || e.type == Ev::Rotate) return false;
    if (!key) {   // any touch puts the outline away
      if (focus >= 0 || carry) { focus = -1; carry = false; invalidate(); }
      if (e.type != Ev::Tap) return false;
      invalidate();
      if (view == OPTIONS) {
        if (inside(games::menuButton(), e.x, e.y)) closeOptions();
        else if (inside(optDeal(), e.x, e.y)) deal(optDraw);
        else for (int i = 0; i < 2; i++) if (inside(optCard(i), e.x, e.y)) optDraw = i ? 3 : 1;
        return true;
      }
      if (state == WON) {
        if (inside(games::menuButton(), e.x, e.y)) openMenu();
        else if (inside(wonButton(0), e.x, e.y)) openOptions();
        else if (inside(wonButton(1), e.x, e.y)) deal(drawN);
        return true;
      }
      int id = hit(e.x, e.y); if (id < 0) { selPile = -1; selN = 0; } else press(id);
      return true;
    }
    int n = view == OPTIONS ? 4 : state == WON ? 3 : 0;   // the two small screens have a short row of stops
    if (e.arg == hal::ACT_SELECT) {
      if (e.type == Ev::KeyLong || focus < 0) return false;   // nothing outlined: OK is "back", as everywhere
      invalidate();
      if (view == OPTIONS) { if (focus < 2) optDraw = focus ? 3 : 1; else if (focus == 2) { deal(optDraw); focus = STOCK; } else closeOptions(); return true; }
      if (state == WON) { if (focus == 0) openOptions(); else if (focus == 1) { deal(drawN); focus = STOCK; } else openMenu(); return true; }
      if (carry) ok(); else if (focus >= PILES || focus == STOCK) press(focus); else ok();
      normalise(); return true;
    }
    int d = e.arg == hal::ACT_NEXT ? 1 : -1; invalidate();
    if (n) { focus = focus < 0 ? (d > 0 ? 0 : n - 1) : (focus + d + n) % n; return true; }
    if (!carry) { selPile = -1; selN = 0; }   // cards taken by a tap go back when the buttons take over
    step(d, e.type == Ev::KeyLong); return true;
  }
  void closeOptions() { if (state == NEW) { pop(); return; } view = GAME; focus = focus >= 0 ? (state == WON ? 0 : STOCK) : -1; normalise(); }

  // ---- for the menu and for tests ----
  std::string status() {
    if (!loaded) load();
    if (state == WON) return "Solved in " + std::to_string(moves) + " moves";
    if (state == NEW || !moves) return "New game";
    return "Draw " + std::to_string(drawN) + SOL_DOT + std::to_string(moves) + " moves" SOL_DOT + watch.label();
  }
  std::string dump() {
    if (!loaded) load();
    std::string sel = selPile < 0 ? "none" : isCol(selPile) ? std::string(stopName(selPile)) + ":" + std::to_string(selN) : stopName(selPile);
    std::string fo = focus < 0 ? "none" : view == OPTIONS ? (focus == 0 ? "draw1" : focus == 1 ? "draw3" : focus == 2 ? "deal" : "close") : state == WON ? (focus == 0 ? "change" : focus == 1 ? "newgame" : "menu") : stopName(focus);
    char b[160]; snprintf(b, sizeof b, "solitaire draw=%d state=%s moves=%d secs=%u stock=%d sel=%s focus=%s view=%s finish=%d", drawN, state == NEW ? "new" : state == PLAY ? "play" : "won", moves,
                          (unsigned)watch.seconds(), (int)stock.size(), sel.c_str(), fo.c_str(), view == OPTIONS ? "options" : state == WON ? "won" : "game", finishOffered() ? 1 : 0);
    std::string s = b; s += "\nstock: " + pileText(stock, false) + "\nwaste: " + pileText(waste, false);
    for (int f = 0; f < 4; f++) s += std::string("\nf") + SUITS[f] + ": " + (found[f] ? cardName((Card)(f * 13 + found[f] - 1)) : std::string("-"));
    for (int c = 0; c < 7; c++) s += "\nc" + std::to_string(c + 1) + ": " + (col[c].empty() ? std::string("-") : pileText(col[c], true));
    return s;
  }
} screen;

inline std::string status() { return screen.status(); }
inline std::string dump() { return screen.dump(); }
static games::Add add({ID, "Solitaire", IC_DICE_5, &screen, status, dump});

}  // namespace games_solitaire
#undef SOL_DOT
