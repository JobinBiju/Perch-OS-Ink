#pragma once
// Photos: the JPEGs in a "photos" folder on the card, or on the internal volume when there is no card or the card has
// none. A camera file is far too large to decode each time it is looked at (seconds, and megabytes), so each photo is
// prepared once: decoded by the board's decoder, turned the way its EXIF tag says, and kept beside the photos in
// photos/.cache as two small grey files, a view (long side up to 800) and a thumbnail (short side up to 136, the size of a tile). Both use
// the large-cover layout: "PL", width, height (two bytes each, little-endian), then 8-bit grey rows. A photo that
// cannot be decoded (a progressive JPEG, a file that is not one) gets an empty view, so it is not tried again.
// Nothing here holds a file open between calls: a card may be switched off after any of them.
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <string>
#include <vector>
#include <algorithm>
#include "../hal/hal.h"

namespace photos {

// The board's JPEG decoder: grey pixels, not yet turned, with the long side at least `need` where the file has that
// many (larger is fine, it is shrunk here). False when the file cannot be decoded.
bool (*decode)(const std::string &path, int need, std::vector<uint8_t> &lum, int &w, int &h) = nullptr;

static constexpr int VIEW = 800, THUMB = 136;
enum State : uint8_t { UNKNOWN, READY, BAD };
std::string dir; std::vector<std::string> names; std::vector<uint8_t> state;
bool changed = false;   // pictures were added from outside (the photos page): the list is read again

inline bool isPhoto(const std::string &n) {
  if (n.empty() || n[0] == '.') return false;
  size_t d = n.rfind('.'); if (d == std::string::npos) return false;
  std::string e = n.substr(d + 1); for (auto &c : e) if (c >= 'A' && c <= 'Z') c += 32;
  return e == "jpg" || e == "jpeg";
}
// the first volume with photos in it, card first; names in order, which for camera files is the order taken
inline void find(std::string &where, std::vector<std::string> &found) {
  found.clear(); where.clear();
  for (hal::Storage *v : {hal::board().card, hal::board().storage}) {
    if (!v || !v->mount()) continue;
    std::string d = std::string(v->root()) + "/photos";
    if (DIR *dp = opendir(d.c_str())) {
      while (dirent *e = readdir(dp)) if (isPhoto(e->d_name)) found.push_back(e->d_name);
      closedir(dp);
    }
    if (!found.empty()) { where = d; break; }
  }
  std::sort(found.begin(), found.end());
}
inline void scan() { changed = false; find(dir, names); state.assign(names.size(), UNKNOWN); }
// a photo and everything kept for it, by name; true when the picture itself is gone
inline bool eraseFile(const std::string &where, const std::string &name) {
  for (const char *e : {".pv", ".pt", ".vp", ".vl"}) remove((where + "/.cache/" + name + e).c_str());
  return !remove((where + "/" + name).c_str());
}
inline std::string source(int i) { return dir + "/" + names[i]; }
inline std::string cached(int i, const char *ext) { return dir + "/.cache/" + names[i] + ext; }

// EXIF orientation, 1 to 8; 1 when the file does not say
inline int orientation(const std::string &path) {
  FILE *f = fopen(path.c_str(), "rb"); if (!f) return 1;
  std::vector<uint8_t> b(65536); size_t n = fread(b.data(), 1, b.size(), f); fclose(f);
  if (n < 4 || b[0] != 0xFF || b[1] != 0xD8) return 1;
  for (size_t p = 2; p + 4 <= n && b[p] == 0xFF;) {
    int m = b[p + 1]; size_t len = b[p + 2] << 8 | b[p + 3];
    if (m == 0xDA || len < 2) break;
    if (m == 0xE1 && p + 4 + len <= n + 2 && len > 16 && !memcmp(&b[p + 4], "Exif\0\0", 6)) {
      const uint8_t *t = &b[p + 10]; size_t tl = std::min(len - 8, n - (p + 10)); bool le = t[0] == 'I';
      auto u16 = [&](size_t o) { return o + 2 <= tl ? (le ? t[o] | t[o + 1] << 8 : t[o] << 8 | t[o + 1]) : 0; };
      auto u32 = [&](size_t o) { return o + 4 <= tl ? (le ? (uint32_t)(t[o] | t[o + 1] << 8 | t[o + 2] << 16) | (uint32_t)t[o + 3] << 24 : (uint32_t)t[o] << 24 | (uint32_t)(t[o + 1] << 16 | t[o + 2] << 8 | t[o + 3])) : 0u; };
      size_t ifd = u32(4); int cnt = u16(ifd);
      for (int i = 0; i < cnt && i < 64; i++) { size_t e = ifd + 2 + i * 12; if (u16(e) == 0x0112) { int o = u16(e + 8); return o >= 1 && o <= 8 ? o : 1; } }
      return 1;
    }
    p += 2 + len;
  }
  return 1;
}
// turn the pixels so "up" is up: 3 is upside down, 6 needs a quarter turn clockwise, 8 one anticlockwise (the mirrored
// kinds, which cameras do not write, are turned like their unmirrored twins)
inline void upright(std::vector<uint8_t> &px, int &w, int &h, int o) {
  if (o == 3 || o == 4) { std::reverse(px.begin(), px.end()); return; }
  if (o < 5) return;
  std::vector<uint8_t> out((size_t)w * h); bool cw = o == 6 || o == 5;
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    int nx = cw ? h - 1 - y : y, ny = cw ? x : w - 1 - x;
    out[(size_t)ny * h + nx] = px[(size_t)y * w + x];
  }
  px.swap(out); std::swap(w, h);
}
// smaller by averaging, never larger
inline void shrink(const std::vector<uint8_t> &src, int sw, int sh, int dw, int dh, std::vector<uint8_t> &dst) {
  dst.resize((size_t)dw * dh);
  for (int y = 0; y < dh; y++) {
    int y0 = (long long)y * sh / dh, y1 = std::max(y0 + 1, (int)((long long)(y + 1) * sh / dh));
    for (int x = 0; x < dw; x++) {
      int x0 = (long long)x * sw / dw, x1 = std::max(x0 + 1, (int)((long long)(x + 1) * sw / dw)); unsigned sum = 0;
      for (int q = y0; q < y1; q++) for (int u = x0; u < x1; u++) sum += src[(size_t)q * sw + u];
      dst[(size_t)y * dw + x] = sum / ((y1 - y0) * (x1 - x0));
    }
  }
}
inline bool save(const std::string &path, const std::vector<uint8_t> &px, int w, int h) {
  FILE *f = fopen(path.c_str(), "wb"); if (!f) return false;
  uint8_t hd[6] = {'P', 'L', (uint8_t)w, (uint8_t)(w >> 8), (uint8_t)h, (uint8_t)(h >> 8)};
  bool ok = fwrite(hd, 1, 6, f) == 6 && (px.empty() || fwrite(px.data(), 1, px.size(), f) == px.size());
  fclose(f); if (!ok) remove(path.c_str()); return ok;
}
// 1 loaded, 0 an empty marker (the photo could not be decoded), -1 no such file
inline int load(const std::string &path, std::vector<uint8_t> &px, int &w, int &h) {
  FILE *f = fopen(path.c_str(), "rb"); if (!f) return -1;
  static char buf[16384]; setvbuf(f, buf, _IOFBF, sizeof buf);
  uint8_t hd[6]; bool ok = fread(hd, 1, 6, f) == 6 && hd[0] == 'P' && hd[1] == 'L'; int r = -1;
  if (ok) {
    w = hd[2] | hd[3] << 8; h = hd[4] | hd[5] << 8;
    if (!w || !h) r = 0;
    else if (w <= 2048 && h <= 2048) { px.resize((size_t)w * h); if (fread(px.data(), 1, px.size(), f) == px.size()) r = 1; }
  }
  fclose(f); return r;
}

// whether photo i has been prepared; the first question about a photo looks for its files
inline State known(int i) {
  if (i < 0 || i >= (int)names.size()) return BAD;
  if (state[i] != UNKNOWN) return (State)state[i];
  FILE *f = fopen(cached(i, ".pv").c_str(), "rb"); if (!f) return UNKNOWN;
  uint8_t hd[6] = {0}; size_t n = fread(hd, 1, 6, f); fclose(f);
  if (n == 6 && hd[0] == 'P' && hd[1] == 'L') state[i] = (hd[2] | hd[3]) && (hd[4] | hd[5]) ? READY : BAD;
  return (State)state[i];
}
// the slow step, once a photo: seconds for a camera file
inline bool prepare(int i) {
  if (i < 0 || i >= (int)names.size()) return false;
  mkdir((dir + "/.cache").c_str(), 0755);
  std::vector<uint8_t> px, out; int w = 0, h = 0; std::string src = source(i);
  bool ok = decode && decode(src, VIEW, px, w, h) && w >= 8 && h >= 8;
  if (ok) {
    upright(px, w, h, orientation(src));
    int lw = w, lh = h; if (std::max(w, h) > VIEW) { if (w >= h) { lw = VIEW; lh = std::max(1, h * VIEW / w); } else { lh = VIEW; lw = std::max(1, w * VIEW / h); } }
    if (lw != w || lh != h) { shrink(px, w, h, lw, lh, out); px.swap(out); w = lw; h = lh; }
    int tw = w, th = h; if (std::min(w, h) > THUMB) { if (w <= h) { tw = THUMB; th = h * THUMB / w; } else { th = THUMB; tw = w * THUMB / h; } }
    shrink(px, w, h, tw, th, out);
    ok = save(cached(i, ".pt"), out, tw, th) && save(cached(i, ".pv"), px, w, h);
  }
  if (!ok) save(cached(i, ".pv"), {}, 0, 0);   // remembered as one that cannot be shown
  state[i] = ok ? READY : BAD; return ok;
}
inline bool view(int i, std::vector<uint8_t> &px, int &w, int &h) { return known(i) == READY && load(cached(i, ".pv"), px, w, h) == 1; }
inline bool thumb(int i, std::vector<uint8_t> &px, int &w, int &h) { return known(i) == READY && load(cached(i, ".pt"), px, w, h) == 1; }
// photo i off the device and out of the list
inline bool erase(int i) {
  if (i < 0 || i >= (int)names.size() || !eraseFile(dir, names[i])) return false;
  names.erase(names.begin() + i); state.erase(state.begin() + i); return true;
}
// the first photo from `from` on that has not been prepared, or -1
inline int next(int from, int to) { for (int i = std::max(0, from); i < to && i < (int)names.size(); i++) if (known(i) == UNKNOWN) return i; return -1; }

}  // namespace photos
