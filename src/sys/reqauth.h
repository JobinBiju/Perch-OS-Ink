#pragma once
// Signed requests to a board's own web server, for an app that holds the home key (the README has the contract).
// The key never travels. The app asks for a nonce, then sends
//   X-Perch-Auth: <nonce>.<hex HMAC-SHA256(home key, string to sign)>
// where the string to sign is five lines joined by "\n": the nonce, the method, the path (no query), the request's
// `name` (the photo's file name; empty when it has none) and the SHA-256 of the uploaded bytes in hex (empty when
// nothing is uploaded). The parts are the ones both sides can state exactly: the board's server does not hand over
// the query string as it was sent.
// A nonce is good once and for half a minute; any attempt uses it up. Five wrong signatures in a row lock signed
// requests for a minute. Nothing here is ever logged, and nothing here reads or prints the key.
#include <stdint.h>
#include <string.h>
#include <string>
#include "../hal/hal.h"

namespace reqauth {

// ---- SHA-256 and HMAC, plain C++: what the simulator uses, and what a board's own library is checked against ----
namespace soft {
struct Sha { uint32_t h[8]; uint8_t buf[64]; uint64_t len = 0; size_t n = 0; };
inline uint32_t rotr(uint32_t x, int k) { return x >> k | x << (32 - k); }
inline void block(Sha &s, const uint8_t *p) {
  static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t w[64], a[8];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
  for (int i = 16; i < 64; i++) w[i] = w[i - 16] + (rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ w[i - 2] >> 10);
  memcpy(a, s.h, sizeof a);
  for (int i = 0; i < 64; i++) {
    uint32_t t1 = a[7] + (rotr(a[4], 6) ^ rotr(a[4], 11) ^ rotr(a[4], 25)) + ((a[4] & a[5]) ^ (~a[4] & a[6])) + K[i] + w[i];
    uint32_t t2 = (rotr(a[0], 2) ^ rotr(a[0], 13) ^ rotr(a[0], 22)) + ((a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]));
    a[7] = a[6]; a[6] = a[5]; a[5] = a[4]; a[4] = a[3] + t1; a[3] = a[2]; a[2] = a[1]; a[1] = a[0]; a[0] = t1 + t2;
  }
  for (int i = 0; i < 8; i++) s.h[i] += a[i];
}
inline void begin(Sha &s) { static const uint32_t H[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}; memcpy(s.h, H, sizeof H); s.len = 0; s.n = 0; }
inline void add(Sha &s, const uint8_t *p, size_t n) { s.len += n; while (n--) { s.buf[s.n++] = *p++; if (s.n == 64) { block(s, s.buf); s.n = 0; } } }
inline void end(Sha &s, uint8_t out[32]) {
  uint64_t bits = s.len * 8; uint8_t pad = 0x80; add(s, &pad, 1); pad = 0; while (s.n != 56) add(s, &pad, 1);
  uint8_t l[8]; for (int i = 0; i < 8; i++) l[i] = bits >> (56 - 8 * i); add(s, l, 8);
  for (int i = 0; i < 8; i++) { out[i * 4] = s.h[i] >> 24; out[i * 4 + 1] = s.h[i] >> 16; out[i * 4 + 2] = s.h[i] >> 8; out[i * 4 + 3] = s.h[i]; }
}
inline void sha256(const uint8_t *p, size_t n, uint8_t out[32]) { Sha s; begin(s); add(s, p, n); end(s, out); }
inline void hmac(const std::string &key, const std::string &msg, uint8_t out[32]) {
  uint8_t k[64] = {0}, pad[64], inner[32];
  if (key.size() > 64) sha256((const uint8_t *)key.data(), key.size(), k); else memcpy(k, key.data(), key.size());
  Sha s; begin(s); for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36; add(s, pad, 64); add(s, (const uint8_t *)msg.data(), msg.size()); end(s, inner);
  begin(s); for (int i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c; add(s, pad, 64); add(s, inner, 32); end(s, out);
}
}  // namespace soft

// what is used; a board may put its own library's here (the Sticky uses mbedtls)
void (*sha256)(const uint8_t *, size_t, uint8_t[32]) = soft::sha256;
void (*hmac)(const std::string &key, const std::string &msg, uint8_t[32]) = soft::hmac;

inline std::string hex(const uint8_t *p, size_t n) { static const char *D = "0123456789abcdef"; std::string s; for (size_t i = 0; i < n; i++) { s += D[p[i] >> 4]; s += D[p[i] & 15]; } return s; }
inline std::string shaHex(const uint8_t *p, size_t n) { uint8_t d[32]; sha256(p, n, d); return hex(d, 32); }
inline std::string macHex(const std::string &key, const std::string &msg) { uint8_t d[32]; hmac(key, msg, d); return hex(d, 32); }
// the two published values every implementation must reproduce (FIPS 180 "abc"; RFC 4231 test case 2)
inline bool selfTest() {
  return shaHex((const uint8_t *)"abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
      && macHex("Jefe", "what do ya want for nothing?") == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843";
}

static constexpr uint32_t NONCE_MS = 30000, LOCK_MS = 60000; static constexpr int NONCES = 4, STRIKES = 5;
struct Nonce { std::string hex; uint32_t at = 0; };
Nonce nonces[NONCES]; int strikes = 0; uint32_t lockUntil = 0;

inline bool locked() { if (lockUntil && (int32_t)(hal::ms() - lockUntil) >= 0) { lockUntil = 0; strikes = 0; } return lockUntil != 0; }
// a new nonce, 32 hex digits, taking the place of the oldest
inline std::string issue() {
  uint8_t r[16]; for (int i = 0; i < 16; i += 4) { uint32_t v = hal::entropy(); memcpy(r + i, &v, 4); }
  int slot = -1; for (int i = 0; i < NONCES && slot < 0; i++) if (nonces[i].hex.empty()) slot = i;
  if (slot < 0) { slot = 0; for (int i = 1; i < NONCES; i++) if ((int32_t)(nonces[i].at - nonces[slot].at) < 0) slot = i; }
  nonces[slot].hex = hex(r, 16); nonces[slot].at = hal::ms(); return nonces[slot].hex;
}
inline std::string toSign(const std::string &nonce, const std::string &method, const std::string &path, const std::string &name, const std::string &bodySha) {
  return nonce + "\n" + method + "\n" + path + "\n" + name + "\n" + bodySha;
}
// a short mark of which home a board belongs to, safe to show to anyone: the same on every device with the same key
inline std::string fingerprint(const std::string &key) { return key.empty() ? "" : macHex(key, "perch-fingerprint").substr(0, 8); }

enum Result { OK, NO_KEY, LOCKED, STALE, BAD };   // STALE: no such nonce, or it is too old: ask for another, nothing is held against the caller
// `header` is the X-Perch-Auth value. The nonce it names is used up whatever the outcome.
inline Result check(const std::string &header, const std::string &key, const std::string &method, const std::string &path, const std::string &name, const std::string &bodySha) {
  if (key.empty()) return NO_KEY;
  if (locked()) return LOCKED;
  size_t dot = header.find('.'); if (dot == std::string::npos) return BAD;
  std::string nonce = header.substr(0, dot), given = header.substr(dot + 1); bool live = false;
  for (auto &n : nonces) if (!n.hex.empty() && n.hex == nonce) { live = hal::ms() - n.at < NONCE_MS; n.hex.clear(); }
  if (!live) return STALE;
  for (auto &c : given) if (c >= 'A' && c <= 'F') c += 32;
  std::string want = macHex(key, toSign(nonce, method, path, name, bodySha));
  uint8_t diff = given.size() == want.size() ? 0 : 1; for (size_t i = 0; i < want.size(); i++) diff |= want[i] ^ (i < given.size() ? given[i] : 0);   // every digit is looked at, whichever is wrong
  if (!diff) { strikes = 0; return OK; }
  if (++strikes >= STRIKES) lockUntil = hal::ms() + LOCK_MS ? hal::ms() + LOCK_MS : 1;
  return BAD;
}

}  // namespace reqauth
