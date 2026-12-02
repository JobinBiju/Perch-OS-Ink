#pragma once
// Dictionary lookup from StarDict files, the common offline format (as KOReader and CrossPoint use): name.ifo, name.idx
// and name.dict in a "dict" folder on the card or the internal volume. A compressed name.dict.dz must be unpacked first
// (gunzip, after renaming it to .gz). The .idx is a sorted list of "word\0, offset (4 bytes, big-endian), size (4)";
// at open it is read once to keep every 32nd entry's place, so a lookup is a binary search over those and a short scan.
// A word not found as written is tried in its base forms: "running" -> "run", "studies" -> "study", "walked" -> "walk".
#include <ctype.h>
#include <dirent.h>
#include <strings.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "../hal/hal.h"

namespace dict {

struct Dict {
  std::string base, name; char types[8] = ""; FILE *idx = nullptr, *dat = nullptr;
  std::vector<uint32_t> marks;   // file offset of every 32nd .idx entry
  bool ok() const { return idx && dat; }
} d;

inline bool readEntry(FILE *f, std::string &w, uint32_t &off, uint32_t &size) {
  w.clear(); int c; while ((c = fgetc(f)) > 0) w += (char)c; if (c < 0) return false;
  uint8_t b[8]; if (fread(b, 1, 8, f) != 8) return false;
  off = b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]; size = b[4] << 24 | b[5] << 16 | b[6] << 8 | b[7]; return true;
}
// open the first dictionary found in <volume>/dict; false when there is none
// A volume that is switched off between uses (a card on some boards) takes the open files with it: the board calls
// release() first, and open() takes them up again by name. The index marks, which cost a pass over the whole .idx,
// are kept.
inline void release() { if (d.idx) fclose(d.idx); if (d.dat) fclose(d.dat); d.idx = d.dat = nullptr; }
inline bool open() {
  if (d.ok()) return true;
  if (!d.base.empty()) {
    d.idx = fopen((d.base + ".idx").c_str(), "rb"); d.dat = fopen((d.base + ".dict").c_str(), "rb");
    if (d.ok()) return true;
    release(); d = Dict();   // gone: look for one afresh
  }
  for (hal::Storage *v : {hal::board().card, hal::board().storage}) {
    if (!v) continue;
    std::string dir = std::string(v->root()) + "/dict", ifo;
    if (DIR *dp = opendir(dir.c_str())) {   // the first .ifo, by name
      while (dirent *e = readdir(dp)) { std::string n = e->d_name; if (n.size() > 4 && !n.compare(n.size() - 4, 4, ".ifo") && n[0] != '.' && (ifo.empty() || n < ifo)) ifo = n; }
      closedir(dp);
    }
    if (ifo.empty()) continue;
    std::string base = dir + "/" + ifo.substr(0, ifo.size() - 4);
    FILE *f = fopen((base + ".ifo").c_str(), "r"); if (!f) continue;
    char line[256]; d.types[0] = 0; d.name.clear();
    while (fgets(line, sizeof line, f)) {
      std::string s = line; s.erase(s.find_last_not_of("\r\n") + 1);
      if (!s.compare(0, 9, "bookname=")) d.name = s.substr(9);
      else if (!s.compare(0, 17, "sametypesequence=")) snprintf(d.types, sizeof d.types, "%s", s.c_str() + 17);
    }
    fclose(f);
    d.idx = fopen((base + ".idx").c_str(), "rb"); d.dat = fopen((base + ".dict").c_str(), "rb");
    if (!d.ok()) { if (d.idx) fclose(d.idx); if (d.dat) fclose(d.dat); d.idx = d.dat = nullptr; continue; }
    d.base = base; d.marks.clear();
    // the marks are kept beside the dictionary once worked out, stamped with the size of the index they belong to
    fseek(d.idx, 0, SEEK_END); uint32_t stamp = (uint32_t)ftell(d.idx), head[2] = {0, 0}; rewind(d.idx);
    if (FILE *m = fopen((base + ".mrk").c_str(), "rb")) {
      if (fread(head, 4, 2, m) == 2 && head[0] == stamp && head[1] && head[1] < 4000000) { d.marks.resize(head[1]); if (fread(d.marks.data(), 4, head[1], m) != head[1]) d.marks.clear(); }
      fclose(m);
    }
    if (d.marks.empty()) {   // one pass over the index in large pieces: an entry is a word, a zero, then eight bytes. Reading it a byte at a time takes half a minute from a card.
      std::vector<uint8_t> buf(65536); long at = 0, start = 0; int n = 0, skip = 0; bool inWord = true; size_t got;
      while ((got = fread(buf.data(), 1, buf.size(), d.idx)) > 0) {
        for (size_t i = 0; i < got; i++, at++) {
          if (skip) { if (--skip == 0) { start = at + 1; inWord = true; } continue; }
          if (inWord && buf[i] == 0) { if (n++ % 32 == 0) d.marks.push_back(start); skip = 8; inWord = false; }
        }
      }
      clearerr(d.idx);
      if (FILE *m = fopen((base + ".mrk").c_str(), "wb")) { head[0] = stamp; head[1] = (uint32_t)d.marks.size(); fwrite(head, 4, 2, m); fwrite(d.marks.data(), 4, head[1], m); fclose(m); }
    }
    return true;
  }
  return false;
}
inline void close() { if (d.idx) fclose(d.idx); if (d.dat) fclose(d.dat); d = Dict(); }

// the raw entry for exactly this word (case-insensitive), or false
inline bool find(const std::string &word, std::string &raw, std::string &head) {
  if (!open() || d.marks.empty()) return false;
  int lo = 0, hi = (int)d.marks.size() - 1; std::string w; uint32_t off, size;
  while (lo < hi) {   // the last block whose first word is not after `word`
    int mid = (lo + hi + 1) / 2; fseek(d.idx, d.marks[mid], SEEK_SET); readEntry(d.idx, w, off, size);
    if (strcasecmp(w.c_str(), word.c_str()) < 0) lo = mid; else hi = mid - 1;
  }
  fseek(d.idx, d.marks[lo], SEEK_SET);
  for (int i = 0; i < 64 && readEntry(d.idx, w, off, size); i++) {   // this block and the next: equal words may straddle
    int c = strcasecmp(w.c_str(), word.c_str());
    if (c > 0) break;
    if (c == 0) {
      raw.resize(size); fseek(d.dat, off, SEEK_SET);
      if (fread(&raw[0], 1, size, d.dat) != size) return false;
      head = w; return true;
    }
  }
  return false;
}

// a definition as plain text: HTML and XDXF tags dropped, line breaks kept, common entities decoded
inline std::string plainText(const std::string &raw, char type) {
  if (type != 'h' && type != 'g' && type != 'x') return raw;
  std::string o; bool bol = true;
  for (size_t i = 0; i < raw.size(); i++) {
    char c = raw[i];
    if (c == '<') {
      size_t e = raw.find('>', i); if (e == std::string::npos) break;
      std::string tag = raw.substr(i + 1, e - i - 1); for (auto &ch : tag) ch = tolower(ch);
      if (!tag.compare(0, 2, "br") || tag == "p" || tag == "/p" || !tag.compare(0, 3, "div") || tag == "/div" || tag == "li" || !tag.compare(0, 2, "k>") || tag == "/k" || tag == "/li")
        { if (!bol) { o += '\n'; bol = true; } }
      i = e; continue;
    }
    if (c == '&') {
      static const char *const E[][2] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&#39;", "'"}, {"&nbsp;", " "}};
      bool hit = false; for (auto &e : E) if (!raw.compare(i, strlen(e[0]), e[0])) { o += e[1]; i += strlen(e[0]) - 1; hit = true; break; }
      if (hit) { bol = false; continue; }
    }
    if (c == '\n') { if (!bol) { o += '\n'; bol = true; } continue; }
    if (bol && c == ' ') continue;
    o += c; bol = false;
  }
  while (!o.empty() && (o.back() == '\n' || o.back() == ' ')) o.pop_back();
  return o;
}

// the forms of a word to try, as written first, then base forms by the common English endings
inline std::vector<std::string> forms(std::string w) {
  std::vector<std::string> out;
  // drop what a selection carries round a word: punctuation, quotes, a possessive
  auto strip = [](std::string &s) {
    while (!s.empty() && (ispunct((unsigned char)s.back()) || (unsigned char)s.back() >= 0x80)) {
      if ((unsigned char)s.back() >= 0x80) { size_t k = s.size() - 1; while (k > 0 && ((unsigned char)s[k] & 0xC0) == 0x80) k--; s.erase(k); }
      else s.pop_back();
    }
    while (!s.empty() && (ispunct((unsigned char)s[0]) || (unsigned char)s[0] >= 0x80)) {
      size_t k = 1; if ((unsigned char)s[0] >= 0x80) while (k < s.size() && ((unsigned char)s[k] & 0xC0) == 0x80) k++;
      s.erase(0, k);
    }
  };
  strip(w);
  for (const char *pos : {"'s", "\xe2\x80\x99s"}) { size_t n = strlen(pos); if (w.size() > n && !w.compare(w.size() - n, n, pos)) w.erase(w.size() - n); }
  if (w.empty()) return out;
  std::string l = w; for (auto &c : l) c = tolower(c);
  auto add = [&](const std::string &s) { if (s.size() >= 2) for (auto &o : out) if (o == s) return; if (s.size() >= 1) out.push_back(s); };
  auto ends = [&](const char *e) { size_t n = strlen(e); return l.size() > n + 1 && !l.compare(l.size() - n, n, e); };
  auto cut = [&](size_t n) { return l.substr(0, l.size() - n); };
  auto vowel = [](char c) { return strchr("aeiou", c) != nullptr; };
  add(w); add(l);
  if (ends("ies")) add(cut(3) + "y");
  if (ends("es")) add(cut(2));
  if (ends("s") && !ends("ss")) add(cut(1));
  if (ends("ied")) add(cut(3) + "y");
  if (ends("ed")) { std::string s = cut(2); add(s); add(s + "e"); if (s.size() > 2 && s[s.size() - 1] == s[s.size() - 2] && !vowel(s.back())) add(s.substr(0, s.size() - 1)); }
  if (ends("ing")) { std::string s = cut(3); add(s); add(s + "e"); if (s.size() > 2 && s[s.size() - 1] == s[s.size() - 2] && !vowel(s.back())) add(s.substr(0, s.size() - 1)); }
  if (ends("ier")) add(cut(3) + "y");
  if (ends("iest")) add(cut(4) + "y");
  if (ends("er")) { add(cut(2)); add(cut(1)); }
  if (ends("est")) { add(cut(3)); add(cut(2)); }
  if (ends("ily")) add(cut(3) + "y");
  if (ends("ly")) add(cut(2));
  return out;
}

struct Result { bool found = false, haveDict = false; std::string head, text; };
// look a word up as written, then in its base forms
inline Result lookup(const std::string &word) {
  Result r; r.haveDict = open(); if (!r.haveDict) return r;
  for (auto &f : forms(word)) {
    std::string raw, head;
    if (find(f, raw, head)) { r.found = true; r.head = head; r.text = plainText(raw, d.types[0] ? d.types[0] : 'm'); return r; }
  }
  r.head = word; return r;
}

}  // namespace dict
