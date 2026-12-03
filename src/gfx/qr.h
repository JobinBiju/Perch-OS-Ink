#pragma once
// A QR code from a string: bytes, error correction level M, versions 1 to 20 (up to 666 bytes), the mask chosen by
// the usual penalty count (runs, 2 x 2 blocks and the dark share; the finder-lookalike rule is left out, which only
// affects which of eight valid masks is picked). Small on purpose: no tables beyond the two the standard needs.
#include <stdint.h>
#include <stdlib.h>
#include <string>
#include <vector>

namespace qr {

struct Code {
  int size = 0; std::vector<uint8_t> dark;   // size x size, row by row: 1 is a dark module
  bool at(int x, int y) const { return x >= 0 && y >= 0 && x < size && y < size && dark[y * size + x]; }
};

namespace detail {
static const int8_t EC_PER_BLOCK[21] = {0, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26};   // level M, by version
static const int8_t BLOCKS[21] = {0, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14, 16};
inline int rawModules(int v) { int r = (16 * v + 128) * v + 64; if (v >= 2) { int n = v / 7 + 2; r -= (25 * n - 10) * n - 55; if (v >= 7) r -= 36; } return r; }
inline int dataBytes(int v) { return rawModules(v) / 8 - EC_PER_BLOCK[v] * BLOCKS[v]; }
inline uint8_t mul(uint8_t x, uint8_t y) { int z = 0; for (int i = 7; i >= 0; i--) { z = (z << 1) ^ ((z >> 7) * 0x11D); z ^= ((y >> i) & 1) * x; } return (uint8_t)z; }
inline std::vector<uint8_t> divisor(int deg) {
  std::vector<uint8_t> r(deg, 0); r[deg - 1] = 1; uint8_t root = 1;
  for (int i = 0; i < deg; i++) { for (int j = 0; j < deg; j++) { r[j] = mul(r[j], root); if (j + 1 < deg) r[j] ^= r[j + 1]; } root = mul(root, 2); }
  return r;
}
inline std::vector<uint8_t> remainder(const uint8_t *d, int n, const std::vector<uint8_t> &g) {
  std::vector<uint8_t> r(g.size(), 0);
  for (int k = 0; k < n; k++) { uint8_t f = d[k] ^ r[0]; r.erase(r.begin()); r.push_back(0); for (size_t i = 0; i < r.size(); i++) r[i] ^= mul(g[i], f); }
  return r;
}
}  // namespace detail

// false when the text is too long for version 20
inline bool encode(const std::string &text, Code &out) {
  using namespace detail;
  int ver = 0; for (int v = 1; v <= 20 && !ver; v++) if ((int)text.size() + (v < 10 ? 2 : 3) <= dataBytes(v)) ver = v;
  if (!ver) return false;
  // the data: mode, length, bytes, terminator, padding
  int cap = dataBytes(ver); std::vector<uint8_t> data; data.reserve(cap); uint32_t acc = 0; int nb = 0;
  auto put = [&](uint32_t v, int bits) { for (int i = bits - 1; i >= 0; i--) { acc = acc << 1 | ((v >> i) & 1); if (++nb == 8) { data.push_back((uint8_t)acc); acc = 0; nb = 0; } } };
  put(4, 4); put((uint32_t)text.size(), ver < 10 ? 8 : 16); for (unsigned char c : text) put(c, 8);
  for (int i = 0; i < 4 && (int)data.size() < cap; i++) put(0, 1);
  while (nb) put(0, 1);
  for (uint8_t pad = 0xEC; (int)data.size() < cap; pad ^= 0xEC ^ 0x11) data.push_back(pad);
  // split into blocks, each with its error correction, and interleave
  int nblk = BLOCKS[ver], ecl = EC_PER_BLOCK[ver], raw = rawModules(ver) / 8, shortLen = raw / nblk, nshort = nblk - raw % nblk;
  std::vector<std::vector<uint8_t>> blk(nblk), ec(nblk); std::vector<uint8_t> g = divisor(ecl);
  for (int i = 0, k = 0; i < nblk; i++) { int len = shortLen - ecl + (i < nshort ? 0 : 1); blk[i].assign(data.begin() + k, data.begin() + k + len); ec[i] = remainder(blk[i].data(), len, g); k += len; }
  std::vector<uint8_t> all;
  for (int i = 0; i <= shortLen - ecl; i++) for (int b = 0; b < nblk; b++) if (i < (int)blk[b].size()) all.push_back(blk[b][i]);
  for (int i = 0; i < ecl; i++) for (int b = 0; b < nblk; b++) all.push_back(ec[b][i]);
  // the fixed patterns
  int n = ver * 4 + 17; std::vector<uint8_t> m(n * n, 0), fn(n * n, 0);
  auto set = [&](int x, int y, bool d) { if (x < 0 || y < 0 || x >= n || y >= n) return; m[y * n + x] = d; fn[y * n + x] = 1; };
  for (int i = 0; i < n; i++) { set(6, i, i % 2 == 0); set(i, 6, i % 2 == 0); }
  auto finder = [&](int cx, int cy) { for (int dy = -4; dy <= 4; dy++) for (int dx = -4; dx <= 4; dx++) { int d = abs(dx) > abs(dy) ? abs(dx) : abs(dy); set(cx + dx, cy + dy, d != 2 && d != 4); } };
  finder(3, 3); finder(n - 4, 3); finder(3, n - 4);
  if (ver >= 2) {
    int na = ver / 7 + 2, step = (ver * 8 + na * 3 + 5) / (na * 4 - 4) * 2; std::vector<int> pos(na); pos[0] = 6; for (int i = na - 1, p = n - 7; i >= 1; i--, p -= step) pos[i] = p;
    for (int i = 0; i < na; i++) for (int j = 0; j < na; j++) {
      if ((i == 0 && j == 0) || (i == 0 && j == na - 1) || (i == na - 1 && j == 0)) continue;
      for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) set(pos[i] + dx, pos[j] + dy, (abs(dx) > abs(dy) ? abs(dx) : abs(dy)) != 1);
    }
  }
  auto format = [&](int mask) {   // level M is 0 in the two level bits
    int d = mask, rem = d; for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    int bits = (d << 10 | rem) ^ 0x5412; auto bit = [&](int i) { return (bits >> i) & 1; };
    for (int i = 0; i <= 5; i++) set(8, i, bit(i));
    set(8, 7, bit(6)); set(8, 8, bit(7)); set(7, 8, bit(8));
    for (int i = 9; i < 15; i++) set(14 - i, 8, bit(i));
    for (int i = 0; i < 8; i++) set(n - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; i++) set(8, n - 15 + i, bit(i));
    set(8, n - 8, true);
  };
  format(0);   // reserves the cells; drawn again once the mask is known
  if (ver >= 7) {
    int rem = ver; for (int i = 0; i < 12; i++) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    long bits = (long)ver << 12 | rem;
    for (int i = 0; i < 18; i++) { bool b = (bits >> i) & 1; int a = n - 11 + i % 3, c = i / 3; set(a, c, b); set(c, a, b); }
  }
  // the codewords, zigzagging up and down in pairs of columns from the right
  size_t k = 0;
  for (int right = n - 1; right >= 1; right -= 2) {
    if (right == 6) right = 5;
    for (int vert = 0; vert < n; vert++) for (int j = 0; j < 2; j++) {
      int x = right - j; bool up = ((right + 1) & 2) == 0; int y = up ? n - 1 - vert : vert;
      if (!fn[y * n + x] && k < all.size() * 8) { m[y * n + x] = (all[k >> 3] >> (7 - (k & 7))) & 1; k++; }
    }
  }
  // the mask that scores best
  auto masked = [&](int mask, int x, int y) {
    switch (mask) { case 0: return (x + y) % 2 == 0; case 1: return y % 2 == 0; case 2: return x % 3 == 0; case 3: return (x + y) % 3 == 0; case 4: return (x / 3 + y / 2) % 2 == 0;
                    case 5: return x * y % 2 + x * y % 3 == 0; case 6: return (x * y % 2 + x * y % 3) % 2 == 0; default: return ((x + y) % 2 + x * y % 3) % 2 == 0; }
  };
  auto apply = [&](int mask) { for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) if (!fn[y * n + x] && masked(mask, x, y)) m[y * n + x] ^= 1; };
  int best = 0; long bestScore = -1;
  for (int mask = 0; mask < 8; mask++) {
    apply(mask); format(mask); long score = 0, darkCount = 0;
    for (int y = 0; y < n; y++) { int run = 0; for (int x = 0; x < n; x++) { run = x && m[y * n + x] == m[y * n + x - 1] ? run + 1 : 1; if (run == 5) score += 3; else if (run > 5) score++; darkCount += m[y * n + x]; } }
    for (int x = 0; x < n; x++) { int run = 0; for (int y = 0; y < n; y++) { run = y && m[y * n + x] == m[(y - 1) * n + x] ? run + 1 : 1; if (run == 5) score += 3; else if (run > 5) score++; } }
    for (int y = 0; y + 1 < n; y++) for (int x = 0; x + 1 < n; x++) { uint8_t c = m[y * n + x]; if (c == m[y * n + x + 1] && c == m[(y + 1) * n + x] && c == m[(y + 1) * n + x + 1]) score += 3; }
    long off = labs(darkCount * 20 - (long)n * n * 10) / ((long)n * n); score += off * 10;
    if (bestScore < 0 || score < bestScore) { bestScore = score; best = mask; }
    apply(mask);   // the same mask again takes it off
  }
  apply(best); format(best);
  out.size = n; out.dark = m; return true;
}

}  // namespace qr
