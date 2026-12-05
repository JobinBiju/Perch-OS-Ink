#pragma once
// Sudoku: making a puzzle. Nothing here knows about the screen, so it can be run and timed by itself.
//
// A puzzle is built towards its level instead of being made and then judged:
//   1. a full grid is filled by backtracking, the digits tried in an order the seed decides;
//   2. cells are taken away in pairs that mirror each other through the centre, each pair only if the puzzle still
//      passes the level's test without it:
//        Easy, Medium  naked and hidden singles finish it (Easy stops at 37 or 38 givens, Medium goes on to 28);
//        Hard          singles, locked candidates (pointing, claiming) and naked pairs finish it;
//        Expert        a solution counter still finds exactly one solution;
//      a puzzle the techniques finish has one solution, so only Expert needs the counter;
//   3. Hard is kept only if singles alone no longer finish it, Expert only if all the techniques together do not.
//      A try that misses is thrown away and another grid is tried, a fixed number of times; the nearest miss is
//      kept in case none hits (about one seed in a few thousand, which then plays one level easier).
// Everything is a fixed amount of work for a seed: a fixed number of tries, node budgets instead of clocks, one
// generator of chance called once per statement, and no sorting. The same seed gives the same puzzle on every board.
// The searches keep their grids in fixed storage of their own (about 8 KB), so they need little stack.
#include <stdint.h>
#include <string.h>

namespace sudoku_gen {
static const long BUDGET = 200;   // steps one count may take; with singles followed at every step it rarely needs 20

enum Level { EASY, MEDIUM, HARD, EXPERT };

struct Tables {   // who sees whom: the 20 cells sharing a row, column or box with each cell, and the 27 units
  uint8_t peer[81][20], unit[27][9];
  Tables() {
    for (int i = 0; i < 81; i++) {
      int r = i / 9, c = i % 9, n = 0;
      for (int j = 0; j < 81; j++) { int r2 = j / 9, c2 = j % 9; if (j != i && (r2 == r || c2 == c || (r2 / 3 == r / 3 && c2 / 3 == c / 3))) peer[i][n++] = (uint8_t)j; }
    }
    for (int u = 0; u < 9; u++) for (int k = 0; k < 9; k++) {
      unit[u][k] = (uint8_t)(u * 9 + k); unit[9 + u][k] = (uint8_t)(k * 9 + u);
      unit[18 + u][k] = (uint8_t)((u / 3 * 3 + k / 3) * 9 + u % 3 * 3 + k % 3);
    }
  }
};
inline const Tables &tables() { static const Tables t; return t; }
inline int bits(unsigned m) { int n = 0; while (m) { m &= m - 1; n++; } return n; }
inline int lowBit(unsigned m) { int n = 0; while (!(m & 1)) { m >>= 1; n++; } return n; }   // m is not 0

struct Rng {   // xorshift32, as games::Rng
  uint32_t s; explicit Rng(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
  uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
  int below(int n) { return (int)(next() % (uint32_t)n); }
};

// A grid being worked on: the digit in each cell (0: empty) and, for an empty cell, the digits still possible there
// as bits 0..8.
struct Grid {
  uint8_t v[81]; uint16_t cand[81]; int empty;
  void clear() { memset(v, 0, sizeof v); for (int i = 0; i < 81; i++) cand[i] = 0x1FF; empty = 81; }
  void place(int i, int d) {   // d: 1..9
    const uint8_t *p = tables().peer[i]; uint16_t b = (uint16_t)(1u << (d - 1));
    v[i] = (uint8_t)d; cand[i] = 0; empty--; for (int k = 0; k < 20; k++) cand[p[k]] &= (uint16_t)~b;
  }
  void set(const uint8_t *givens) { clear(); for (int i = 0; i < 81; i++) if (givens[i]) place(i, givens[i]); }
};

// ---- the techniques a person uses ----
// Solves as far as singles go (level 0) and, with maxLevel 1, locked candidates and naked pairs. Returns the hardest
// level it needed (0 or 1) when it finished the grid, or -1 when it could not.
inline bool singles(Grid &g) {   // one sweep; true when it placed anything
  const Tables &t = tables(); bool any = false;
  for (int i = 0; i < 81; i++) if (!g.v[i] && g.cand[i] && !(g.cand[i] & (g.cand[i] - 1))) { g.place(i, lowBit(g.cand[i]) + 1); any = true; }   // naked: one digit left in the cell
  for (int u = 0; u < 27; u++) {   // hidden: one cell left for a digit in a row, column or box
    const uint8_t *c = t.unit[u]; unsigned once = 0, twice = 0;
    for (int k = 0; k < 9; k++) { unsigned m = g.cand[c[k]]; twice |= once & m; once |= m; }
    unsigned one = once & ~twice; if (!one) continue;
    for (int k = 0; k < 9; k++) { unsigned m = g.cand[c[k]] & one; if (m) { g.place(c[k], lowBit(m) + 1); any = true; } }
  }
  return any;
}
inline bool locked(Grid &g) {   // pointing and claiming; true when it crossed anything out
  const Tables &t = tables(); bool any = false;
  for (int b = 0; b < 9; b++) {
    int r0 = b / 3 * 3, c0 = b % 3 * 3; unsigned row[3] = {0, 0, 0}, col[3] = {0, 0, 0};   // the candidates in each of the box's rows and columns
    for (int k = 0; k < 9; k++) { unsigned m = g.cand[(r0 + k / 3) * 9 + c0 + k % 3]; row[k / 3] |= m; col[k % 3] |= m; }
    for (int k = 0; k < 3; k++) {
      // pointing: a digit that in this box sits in one row only leaves the rest of that row; and the same for columns
      unsigned pr = row[k] & ~(row[(k + 1) % 3] | row[(k + 2) % 3]), pc = col[k] & ~(col[(k + 1) % 3] | col[(k + 2) % 3]);
      if (pr) for (int c = 0; c < 9; c++) if (c / 3 != b % 3) { uint16_t &m = g.cand[(r0 + k) * 9 + c]; if (m & pr) { m &= (uint16_t)~pr; any = true; } }
      if (pc) for (int r = 0; r < 9; r++) if (r / 3 != b / 3) { uint16_t &m = g.cand[r * 9 + c0 + k]; if (m & pc) { m &= (uint16_t)~pc; any = true; } }
    }
  }
  for (int u = 0; u < 18; u++) {   // claiming: a digit that in this row or column sits in one box only leaves the rest of that box
    const uint8_t *c = t.unit[u]; unsigned seg[3] = {0, 0, 0};
    for (int k = 0; k < 9; k++) seg[k / 3] |= g.cand[c[k]];
    for (int s = 0; s < 3; s++) {
      unsigned m = seg[s] & ~(seg[(s + 1) % 3] | seg[(s + 2) % 3]); if (!m) continue;
      int first = c[s * 3], b = first / 27 * 3 + first % 9 / 3; const uint8_t *bc = t.unit[18 + b];
      for (int k = 0; k < 9; k++) {
        int j = bc[k]; bool mine = u < 9 ? j / 9 == u : j % 9 == u - 9;
        if (!mine && (g.cand[j] & m)) { g.cand[j] &= (uint16_t)~m; any = true; }
      }
    }
  }
  return any;
}
inline bool pairs(Grid &g) {   // naked pairs: two cells of a unit holding the same two digits take them from the rest
  const Tables &t = tables(); bool any = false;
  for (int u = 0; u < 27; u++) {
    const uint8_t *c = t.unit[u];
    for (int a = 0; a < 8; a++) {
      unsigned m = g.cand[c[a]]; if (bits(m) != 2) continue;
      for (int b = a + 1; b < 9; b++) if (g.cand[c[b]] == m)
        for (int k = 0; k < 9; k++) if (k != a && k != b && (g.cand[c[k]] & m)) { g.cand[c[k]] &= (uint16_t)~m; any = true; }
    }
  }
  return any;
}
inline int techniques(Grid &g, int maxLevel) {
  int used = 0;
  while (g.empty) {
    if (singles(g)) continue;
    if (maxLevel < 1) return -1;
    bool a = locked(g), b = pairs(g);
    if (!a && !b) return -1;
    used = 1;
  }
  return used;
}
inline int grade(const uint8_t *givens, int maxLevel) { Grid g; g.set(givens); return techniques(g, maxLevel); }

// ---- the search that fills a grid ----
// Depth-first, the cell with the fewest digits left first, its digits tried in an order the seed decides. Up to 81
// cells deep, so it keeps its own list of moves and unmakes them, instead of calling itself: a board's stack is small.
struct Filler {
  struct Move { uint8_t cell, n, k, ds[9]; uint16_t was; uint32_t hit; };   // hit: which of the cell's peers lost the digit
  Grid g; Move mv[81];
  bool run(Rng &rng, long budget) {
    g.clear(); int d = 0; bool down = true;
    for (long nodes = 0; nodes < budget; nodes++) {
      Move &m = mv[d < 81 ? d : 80];
      if (down) {
        if (!g.empty) return true;
        int best = -1, bn = 10;
        for (int i = 0; i < 81; i++) if (!g.v[i]) { int n = bits(g.cand[i]); if (n < bn) { bn = n; best = i; if (n <= 1) break; } }
        if (bn == 0) { if (--d < 0) return false; down = false; continue; }   // a cell with nothing left: the move before was wrong
        m.cell = (uint8_t)best; m.n = 0; m.k = 0; m.was = g.cand[best];
        for (unsigned c = g.cand[best]; c; c &= c - 1) m.ds[m.n++] = (uint8_t)(lowBit(c) + 1);
        for (int k = m.n - 1; k > 0; k--) { int j = rng.below(k + 1); uint8_t x = m.ds[k]; m.ds[k] = m.ds[j]; m.ds[j] = x; }
      } else {   // back at this cell: take its digit out again and try the next
        const uint8_t *p = tables().peer[m.cell]; uint16_t b = (uint16_t)(1u << (m.ds[m.k] - 1));
        g.v[m.cell] = 0; g.cand[m.cell] = m.was; g.empty++;
        for (int q = 0; q < 20; q++) if (m.hit >> q & 1) g.cand[p[q]] |= b;
        m.k++;
      }
      if (m.k >= m.n) { if (--d < 0) return false; down = false; continue; }
      const uint8_t *p = tables().peer[m.cell]; uint16_t b = (uint16_t)(1u << (m.ds[m.k] - 1)); m.hit = 0;
      for (int q = 0; q < 20; q++) if (g.cand[p[q]] & b) { g.cand[p[q]] &= (uint16_t)~b; m.hit |= 1u << q; }
      g.v[m.cell] = m.ds[m.k]; g.cand[m.cell] = 0; g.empty--;
      d++; down = true;
    }
    return false;
  }
};
inline bool fill(Rng &rng, uint8_t *sol) {
  static Filler f; if (!f.run(rng, 20000)) return false;
  memcpy(sol, f.g.v, 81); return true;
}

// How many solutions a puzzle has: 0, 1 or 2 (meaning two or more). 2 also when the budget ran out: "not known to
// be one" is treated as "more than one". Singles are followed at every step before a cell is guessed, which keeps
// the tree to a handful of guesses; each depth works on its own grid from a fixed pool, not on the stack.
struct Counter {
  static const int DEPTH = 24;
  Grid pool[DEPTH + 1]; int found = 0; long nodes = 0, budget = 0; bool spent = false;
  void run(int d) {
    Grid &g = pool[d];
    if (++nodes > budget) { spent = true; return; }
    while (singles(g)) {}
    if (!g.empty) { found++; return; }
    int best = -1, bn = 10;
    for (int i = 0; i < 81; i++) if (!g.v[i]) { int n = bits(g.cand[i]); if (n < bn) { bn = n; best = i; } }
    if (bn == 0) return;                       // a cell with nothing left: this branch is wrong
    if (d == DEPTH) { spent = true; return; }
    for (unsigned m = g.cand[best]; m && found < 2 && !spent; m &= m - 1) { pool[d + 1] = g; pool[d + 1].place(best, lowBit(m) + 1); run(d + 1); }
  }
};
inline int countSolutions(const uint8_t *givens, long budget, long *nodes = nullptr) {
  static Counter c; c.pool[0].set(givens); c.found = 0; c.nodes = 0; c.budget = budget; c.spent = false;
  c.run(0); if (nodes) *nodes = c.nodes;
  return c.spent ? 2 : c.found;
}
// ---- digging ----
struct Result {
  uint8_t puzzle[81], solution[81];   // puzzle: 0 for an empty cell
  int givens = 0, grade = 0;          // grade: 0 singles, 1 locked candidates or pairs, 2 beyond those
  int tries = 0; bool exact = false;  // exact: the grade is the one the level asks for
  long nodes = 0;                     // search steps spent, for measuring
};

// One pass over the 41 mirrored pairs in a shuffled order: a pair goes when `keep` still accepts the puzzle
// without it. Stops when `floor` givens would be passed, or after `most` pairs. Returns how many pairs went.
template <class Keep> inline int dig(uint8_t *pz, int &givens, Rng &rng, int floor, int most, Keep keep) {
  uint8_t order[41]; for (int i = 0; i < 41; i++) order[i] = (uint8_t)i;
  for (int k = 40; k > 0; k--) { int j = rng.below(k + 1); uint8_t x = order[k]; order[k] = order[j]; order[j] = x; }
  int gone = 0;
  for (int k = 0; k < 41 && gone < most; k++) {
    int a = order[k], b = 80 - a, n = a == b ? 1 : 2; if (!pz[a] || givens - n < floor) continue;
    uint8_t va = pz[a], vb = pz[b]; pz[a] = 0; pz[b] = 0;
    if (keep(pz)) { givens -= n; gone++; } else { pz[a] = va; pz[b] = vb; }
  }
  return gone;
}

inline void generate(uint32_t seed, Level level, Result &out) {
  static const int TRIES[4] = {4, 8, 100, 64};
  // Easy stops while it is still well filled; Medium is dug as far as 28; the others have no floor of their own.
  static const int FLOOR[4] = {36, 28, 17, 17};
  Rng rng(seed ^ (0x51ED270Bu * (uint32_t)(level + 1)));
  long nodes = 0; out.exact = false; out.tries = 0; int bestScore = -1;
  for (int t = 0; t < TRIES[level] && !out.exact; t++) {
    Result r; if (!fill(rng, r.solution)) continue;
    memcpy(r.puzzle, r.solution, 81); r.givens = 81; r.grade = 0;
    auto bySingles = [](const uint8_t *p) { return grade(p, 0) == 0; };
    auto byTechniques = [](const uint8_t *p) { return grade(p, 1) >= 0; };
    if (level <= MEDIUM) dig(r.puzzle, r.givens, rng, FLOOR[level], level == EASY ? 22 : 41, bySingles);   // Easy: 22 pairs at most leaves 37 or more
    else if (level == HARD) {
      dig(r.puzzle, r.givens, rng, FLOOR[level], 41, byTechniques);
      r.grade = grade(r.puzzle, 0) == 0 ? 0 : 1;
    } else {
      // Expert: the cheap test takes the first cells, then pairs go for as long as a count still finds one solution
      dig(r.puzzle, r.givens, rng, 34, 41, bySingles);
      dig(r.puzzle, r.givens, rng, FLOOR[level], 41, [&nodes](const uint8_t *p) { long n = 0; int c = countSolutions(p, BUDGET, &n); nodes += n; return c == 1; });
      r.grade = grade(r.puzzle, 1) >= 0 ? 1 : 2;
    }
    bool exact = level == EASY ? r.givens >= 36 : level == MEDIUM ? r.givens <= 34 : level == HARD ? r.grade == 1 : r.grade == 2;
    int score = (exact ? 1000 : 0) + r.grade * 100 + (81 - r.givens);   // the nearest miss is kept in case no try is exact
    if (score > bestScore) { bestScore = score; int tr = out.tries; out = r; out.tries = tr; out.exact = exact; }
    out.tries = t + 1;
  }
  out.nodes = nodes;
}

}  // namespace sudoku_gen
