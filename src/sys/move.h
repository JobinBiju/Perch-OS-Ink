#pragma once
// Moving the internal storage when the flash is divided anew. Room for updates over the air (a second place for the
// firmware) had to come out of the storage, and storage of another size and place cannot be opened as it was. The old
// one is still on the chip after the USB flash that changes the layout, so on the next start:
//   1. it is opened read-only and packed into one file on the microSD card (.prt), which is read back against it;
//   2. the file gets its real name: from then on the pack is known to be whole;
//   3. the old one is made unrecognisable: the new one lies partly over it, so from here it is not to be read again;
//   4. the new storage is made, filled from the pack and checked against it, and the pack is deleted (it holds the
//      settings, the home key among them).
// Nothing on the chip is written before step 2 is done, and a power cut at any point is taken up again from the last
// whole copy. With no card, or when a check fails, everything stays as it is.
// The pack: "PMV1", then for each folder and file  kind (1 folder, 2 file), path length (uint16), size (uint32), path,
// bytes; last  0, 0, the number of entries (uint32). Little-endian. One file, because names the flash takes ("a: b")
// are ones the card's FAT refuses.
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <functional>
#include <string>
#include <vector>

namespace move {

enum Result { NOTHING, MOVED, NO_CARD, FAILED };   // NOTHING: no move to make
struct Host {   // what the board does; each path is "" when it could not
  std::function<bool()> oldThere;            // an old storage is on the chip
  std::function<std::string()> openOld;      // opened read-only: where its files are
  std::function<void()> closeOld;
  std::function<std::string()> makeNew;      // the new storage emptied and opened
  std::function<void()> forgetOld;           // the old one no longer recognised
  std::function<bool()> pending;             // a note kept on the chip, outside both storages: the pack on the card is the only
  std::function<void(bool)> setPending;      //   whole copy. Without it a pack is a leftover, never something to restore from
  std::function<std::string()> card;         // the card, ready: called again after anything that may have put it away
  std::function<void(const char *)> say;     // for the log: steps and counts, never names or contents
  uint64_t room = 0;                         // bytes the new storage can take
};
struct Tally { uint32_t entries = 0; uint64_t bytes = 0; };
static const char *const PACK = "/perchmov.pak", *const PART = "/perchmov.prt";   // names of 8 and 3, the plainest a card takes

inline bool there(const std::string &p) { struct stat s; return !stat(p.c_str(), &s); }
inline bool put(FILE *f, const void *p, size_t n) { return fwrite(p, 1, n, f) == n; }
inline bool take(FILE *f, void *p, size_t n) { return fread(p, 1, n, f) == n; }
inline std::vector<uint8_t> &buf() { static std::vector<uint8_t> b; if (b.empty()) b.resize(16384); return b; }

inline bool head(FILE *f, uint8_t kind, uint16_t len, uint32_t size) {
  uint8_t h[7] = {kind, (uint8_t)len, (uint8_t)(len >> 8), (uint8_t)size, (uint8_t)(size >> 8), (uint8_t)(size >> 16), (uint8_t)(size >> 24)}; return put(f, h, 7);
}
// what is in `dir`, folders before what they hold; paths from the root
inline bool list(const std::string &root, const std::string &dir, std::vector<std::pair<std::string, long>> &out) {
  DIR *d = opendir((root + dir).c_str()); if (!d) return false; bool ok = true; std::vector<std::string> names;
  while (dirent *e = readdir(d)) { std::string n = e->d_name; if (n != "." && n != "..") names.push_back(n); }
  closedir(d);
  for (auto &n : names) {
    std::string p = dir + "/" + n; struct stat s; if (stat((root + p).c_str(), &s)) { ok = false; continue; }
    if (S_ISDIR(s.st_mode)) { out.push_back({p, -1}); if (!list(root, p, out)) ok = false; } else out.push_back({p, (long)s.st_size});
  }
  return ok;
}
inline bool pack(const std::string &root, const std::string &file, uint64_t room, Tally &t, std::string &why) {
  std::vector<std::pair<std::string, long>> all; if (!list(root, "", all)) { why = "the old storage could not be read"; return false; }
  uint64_t need = 0; for (auto &e : all) need += e.second < 0 ? 8192 : (uint64_t)(e.second + 8191) / 4096 * 4096;   // whole blocks, and one for its place in the tree
  if (room && need > room) { why = "more than the new storage holds"; return false; }
  errno = 0; FILE *f = fopen(file.c_str(), "wb"); if (!f) { why = "the card could not be written, error " + std::to_string(errno); return false; }
  bool ok = put(f, "PMV1", 4);
  for (auto &e : all) {
    if (!ok) break;
    ok = e.first.size() < 1024 && head(f, e.second < 0 ? 1 : 2, (uint16_t)e.first.size(), e.second < 0 ? 0 : (uint32_t)e.second) && put(f, e.first.data(), e.first.size());
    if (ok && e.second > 0) {
      FILE *in = fopen((root + e.first).c_str(), "rb"); long left = e.second; ok = in != nullptr;
      while (ok && left > 0) { size_t n = left < (long)buf().size() ? left : buf().size(); ok = take(in, buf().data(), n) && put(f, buf().data(), n); left -= n; }
      if (in) fclose(in);
    }
    if (ok) { t.entries++; t.bytes += e.second > 0 ? e.second : 0; }
  }
  ok = ok && head(f, 0, 0, t.entries); if (fflush(f)) ok = false; fsync(fileno(f)); if (fclose(f)) ok = false;
  if (!ok) why = "the copy to the card failed after " + std::to_string(t.entries) + " files and folders, error " + std::to_string(errno);
  return ok;
}
// read a pack through: put its files under root (WRITE), compare them with what is there (COMPARE), or only see that it is whole (LOOK)
enum Way { LOOK, COMPARE, WRITE };
inline bool readPack(const std::string &file, const std::string &root, Way way, Tally &t) {
  bool write = way == WRITE;
  FILE *f = fopen(file.c_str(), "rb"); if (!f) return false; char magic[4]; bool ok = take(f, magic, 4) && !memcmp(magic, "PMV1", 4), ended = false;
  static std::vector<uint8_t> other; other.resize(buf().size());
  while (ok && !ended) {
    uint8_t h[7]; if (!take(f, h, 7)) { ok = false; break; }
    uint16_t len = h[1] | h[2] << 8; uint32_t left = h[3] | h[4] << 8 | h[5] << 16 | (uint32_t)h[6] << 24;
    if (h[0] == 0) { ok = left == t.entries; ended = true; break; }
    std::string p(len, 0); if (h[0] > 2 || !len || len >= 1024 || !take(f, &p[0], len) || p[0] != '/' || p.find("/../") != std::string::npos) { ok = false; break; }
    std::string dst = root + p; struct stat s;
    if (way == LOOK) { while (ok && left) { size_t n = left < buf().size() ? left : buf().size(); ok = take(f, buf().data(), n); left -= n; } if (ok) t.entries++; continue; }
    if (h[0] == 1) ok = write ? !mkdir(dst.c_str(), 0755) || (!stat(dst.c_str(), &s) && S_ISDIR(s.st_mode)) : !stat(dst.c_str(), &s) && S_ISDIR(s.st_mode);
    else {
      if (!write && (stat(dst.c_str(), &s) || (uint32_t)s.st_size != left)) { ok = false; break; }
      t.bytes += left; FILE *o = fopen(dst.c_str(), write ? "wb" : "rb"); ok = o != nullptr;
      while (ok && left) {
        size_t n = left < buf().size() ? left : buf().size(); ok = take(f, buf().data(), n);
        if (ok) ok = write ? put(o, buf().data(), n) : take(o, other.data(), n) && !memcmp(buf().data(), other.data(), n);
        left -= n;
      }
      if (o && fclose(o)) ok = false;
    }
    if (ok) t.entries++;
  }
  fclose(f); return ok && ended;
}

inline Result run(const Host &h, std::string &why) {
  auto say = [&](const char *what, const Tally &t) { char b[96]; snprintf(b, sizeof b, "move: %s, %u files and folders, %u KB", what, (unsigned)t.entries, (unsigned)(t.bytes >> 10)); if (h.say) h.say(b); };
  std::string card = h.card(); bool resume = h.pending();
  if (resume && (card.empty() || !there(card + PACK))) { why = "the card with the copy is not in"; return NO_CARD; }
  if (!resume) {
    if (!card.empty()) { remove((card + PART).c_str()); remove((card + PACK).c_str()); }   // cut off, or left when the last step was: it holds the settings
    if (!h.oldThere()) return NOTHING;
    if (card.empty()) { why = "no card"; return NO_CARD; }
    std::string from = h.openOld(); if (from.empty()) { why = "the old storage did not open"; return FAILED; }
    std::string part = card + PART; Tally t, c; bool ok = pack(from, part, h.room, t, why);
    if (ok) say("copied to the card", t);
    if (ok && (!readPack(part, from, COMPARE, c) || c.entries != t.entries)) { ok = false; why = "the copy on the card is not the same"; }
    h.closeOld();
    if (ok && rename(part.c_str(), (card + PACK).c_str())) { ok = false; why = "the copy could not be named"; }
    if (!ok) { remove(part.c_str()); return FAILED; }
    say("checked", c);
  }
  { Tally l; if (!readPack(card + PACK, "", LOOK, l)) { why = "the copy on the card is damaged"; return FAILED; } }   // before anything is erased
  h.setPending(true); h.forgetOld();
  std::string to = h.makeNew(); if (to.empty()) { why = "the new storage could not be made"; return FAILED; }
  card = h.card(); if (card.empty()) { why = "the card went away"; return FAILED; }
  Tally w, c;
  if (!readPack(card + PACK, to, WRITE, w) || !readPack(card + PACK, to, COMPARE, c) || c.entries != w.entries) { why = "filling the new storage failed"; return FAILED; }   // the pack stays: tried again at the next start
  say("filled and checked", c);
  h.setPending(false); remove((card + PACK).c_str());
  return MOVED;
}

}  // namespace move
