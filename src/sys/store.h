#pragma once
// Small key-value store kept as one text file ("key value" per line) on the internal volume. It holds the settings
// and each book's place. Writes go to a temporary file that is renamed over the old one, so a power cut cannot
// leave half a file. Without begin() it lives in memory only.
#include <stdio.h>
#include <stdlib.h>
#include <map>
#include <string>
#include "state.h"

namespace store {

std::map<std::string, std::string> kv; std::string path;

inline void save() {
  if (path.empty()) return;
  std::string tmp = path + ".tmp"; FILE *f = fopen(tmp.c_str(), "w"); if (!f) return;
  for (auto &e : kv) if (!e.second.empty()) fprintf(f, "%s %s\n", e.first.c_str(), e.second.c_str());
  if (fclose(f) == 0) { remove(path.c_str()); rename(tmp.c_str(), path.c_str()); }
}
inline void begin(const char *root) {
  path = std::string(root) + "/perch.cfg"; kv.clear();
  FILE *f = fopen(path.c_str(), "r");
  if (!f) { std::string tmp = path + ".tmp"; if (!rename(tmp.c_str(), path.c_str())) f = fopen(path.c_str(), "r"); }   // a save cut off between removing the old file and renaming the new one: the new one is whole
  if (!f) return;
  char buf[256]; std::string s;   // lines may be longer than the buffer: bookmarks and highlights of a book are one line
  while (fgets(buf, sizeof buf, f)) {
    s += buf; if (s.back() != '\n' && !feof(f)) continue;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    size_t sp = s.find(' '); if (sp != std::string::npos && sp) kv[s.substr(0, sp)] = s.substr(sp + 1);
    s.clear();
  }
  if (!s.empty()) { size_t sp = s.find(' '); if (sp != std::string::npos && sp) kv[s.substr(0, sp)] = s.substr(sp + 1); }
  fclose(f);
}
inline std::string get(const std::string &k, const char *def = "") { auto it = kv.find(k); return it == kv.end() ? def : it->second; }
inline int getInt(const std::string &k, int def) { auto it = kv.find(k); return it == kv.end() ? def : atoi(it->second.c_str()); }
inline void set(const std::string &k, const std::string &v) { kv[k] = v; }
inline void setInt(const std::string &k, int v) { kv[k] = std::to_string(v); }

// ---- the settings ----
inline bool has(const std::string &k) { return kv.count(k) != 0; }
// The reader's typeface, kept under "bookface" while there were eight: Lora (2) and Roboto (7) are gone, their readers
// moved to Literata and Atkinson Hyperlegible, and the ones after Lora one place up. Kept since under "face".
inline int faceFrom8(int i) { static const int to[8] = {0, 1, 0, 2, 3, 4, 5, 4}; return i >= 0 && i < 8 ? to[i] : 0; }
inline void loadSettings() {
  cfg.h24 = getInt("h24", cfg.h24); cfg.dark = getInt("dark", cfg.dark); cfg.autoRotate = getInt("autorot", cfg.autoRotate);
  cfg.touchWake = getInt("touchwake", cfg.touchWake); cfg.buzzer = getInt("buzzer", cfg.buzzer); cfg.sound = getInt("sound", cfg.sound);
  cfg.rot = getInt("rot", cfg.rot) & 3; cfg.sleepMin = getInt("sleep", cfg.sleepMin); cfg.fullEvery = getInt("full", cfg.fullEvery);
  cfg.bright = getInt("bright", cfg.bright); cfg.fahrenheit = getInt("fahrenheit", cfg.fahrenheit);
  cfg.wifiOn = getInt("wifion", cfg.wifiOn); cfg.bluetooth = getInt("bt", cfg.bluetooth); cfg.airplane = getInt("airplane", cfg.airplane); cfg.tiltTurn = getInt("tilt", cfg.tiltTurn);
  cfg.bookFont = has("tsize") ? getInt("tsize", cfg.bookFont) : (getInt("bookfont", 1) == 2 ? 3 : getInt("bookfont", 1) == 0 ? 0 : 1);   // 22, 26, 32 were 0..2: 26 is now 24
  cfg.bookSpacing = has("lineh") ? getInt("lineh", cfg.bookSpacing) : getInt("booksp", 1) * 2;   // Tight, Normal, Loose were 0..2; now three of five line heights
  cfg.bookWeight = getInt("weight", cfg.bookWeight); cfg.bookGap = getInt("pgap", cfg.bookGap); cfg.bookFace = has("face") ? getInt("face", cfg.bookFace) : faceFrom8(getInt("bookface", cfg.bookFace)); cfg.mlFace = getInt("mlface", cfg.mlFace); cfg.librarySort = getInt("libsort", cfg.librarySort) & 3; cfg.mangaCheck = getInt("mangachk", cfg.mangaCheck) % 3;
  cfg.articlesNewest = getInt("artnew", cfg.articlesNewest) & 3; cfg.articlesSort = getInt("artsort", cfg.articlesSort) % 3; cfg.readingSort = getInt("rlsort", cfg.readingSort) % 4; cfg.articlesCheck = getInt("artchk", cfg.articlesCheck) % 3;
  std::string c = get("city", cfg.city); snprintf(cfg.city, sizeof cfg.city, "%s", c.c_str());
  cfg.autoLocation = getInt("autoloc", cfg.autoLocation); places.clear();
  placeAt.clear();
  for (int i = 0; i < 4; i++) {
    std::string p = get("place" + std::to_string(i)), at = get("pll" + std::to_string(i)); if (p.empty()) continue;
    places.push_back(p); LatLon l; if (sscanf(at.c_str(), "%f %f", &l.lat, &l.lon) == 2) placeAt[p] = l;
  }
  if (places.empty() && cfg.city[0]) places.push_back(cfg.city);   // the current city is always one of the choices
  for (const KnownPlace &k : KNOWN_PLACES) {   // the known places fill whatever room the chosen ones leave
    bool have = false; for (auto &p : places) if (p == k.name) have = true;
    if (!have && places.size() < 4) places.push_back(k.name);
  }
}
inline void saveSettings() {
  setInt("h24", cfg.h24); setInt("dark", cfg.dark); setInt("autorot", cfg.autoRotate);
  setInt("touchwake", cfg.touchWake); setInt("buzzer", cfg.buzzer); setInt("sound", cfg.sound); setInt("rot", cfg.rot); setInt("sleep", cfg.sleepMin);
  setInt("full", cfg.fullEvery); setInt("bright", cfg.bright); setInt("fahrenheit", cfg.fahrenheit);
  setInt("wifion", cfg.wifiOn); setInt("bt", cfg.bluetooth); setInt("airplane", cfg.airplane); setInt("tilt", cfg.tiltTurn);
  setInt("tsize", cfg.bookFont); setInt("lineh", cfg.bookSpacing); setInt("weight", cfg.bookWeight); setInt("pgap", cfg.bookGap); setInt("face", cfg.bookFace); setInt("mlface", cfg.mlFace); setInt("libsort", cfg.librarySort); setInt("artsort", cfg.articlesSort); setInt("rlsort", cfg.readingSort); setInt("mangachk", cfg.mangaCheck); setInt("artnew", cfg.articlesNewest); setInt("artchk", cfg.articlesCheck); set("city", cfg.city);
  setInt("autoloc", cfg.autoLocation); for (int i = 0; i < 4; i++) {
    set("place" + std::to_string(i), i < (int)places.size() ? places[i] : ""); char b[40] = "";
    if (i < (int)places.size() && placeAt.count(places[i])) snprintf(b, sizeof b, "%.4f %.4f", placeAt[places[i]].lat, placeAt[places[i]].lon);
    set("pll" + std::to_string(i), b);
  }
  save();
}

}  // namespace store
