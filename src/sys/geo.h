#pragma once
// City search for Settings > Location: the request for a typed name, and its answer read into `cities`.
// The service is Open-Meteo's geocoder, which answers {"results":[{"name":..,"latitude":..,"longitude":..,"admin1":..,"country":..},..]}.
#include <stdlib.h>
#include "state.h"
#include "sync.h"

namespace geo {
inline std::string url(const std::string &name, int count) {
  std::string q; char h[4];
  for (unsigned char c : name) { if (isalnum(c)) q += c; else { snprintf(h, sizeof h, "%%%02X", c); q += h; } }
  return "https://geocoding-api.open-meteo.com/v1/search?count=" + std::to_string(count) + "&language=en&name=" + q;
}
inline bool real(const std::string &j, const char *name, float &v) {
  size_t i = cloud::valueAt(j, name); if (i == std::string::npos) return false;
  char *e; const char *s = j.c_str() + i; v = strtof(s, &e); return e != s;
}
// each object of "results", whole, so one city's fields are never read from the next
inline void parse(const std::string &j) {
  cities.found.clear();
  size_t r = j.find("\"results\""), a = r == std::string::npos ? r : j.find('{', r);
  while (a != std::string::npos && cities.found.size() < 6) {
    size_t b = a + 1; int depth = 1;
    for (; b < j.size() && depth; b++) {
      if (j[b] == '"') { for (b++; b < j.size() && j[b] != '"'; b++) if (j[b] == '\\') b++; }
      else if (j[b] == '{') depth++; else if (j[b] == '}') depth--;
    }
    std::string it = j.substr(a, b - a), region = cloud::str(it, "admin1"), country = cloud::str(it, "country");
    City c; c.name = cloud::str(it, "name"); c.region = region.empty() || region == c.name ? country : country.empty() ? region : region + ", " + country;
    if (!c.name.empty() && real(it, "latitude", c.lat) && real(it, "longitude", c.lon)) cities.found.push_back(c);
    a = j.find('{', b);
  }
}
}  // namespace geo
