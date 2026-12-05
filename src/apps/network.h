#pragma once
// Wi-Fi and Location, opened from Settings. The scan, the connection and the city lookup arrive with the network
// service; here are the screens and what they change.
#include "../ui/keyboard.h"
#include "../sys/store.h"
#include "../sys/geo.h"

namespace network {
using namespace ui;

void (*rescan)();                                              // set by the board's Wi-Fi service
void (*connect)(const std::string &ssid, const std::string &password);
void (*forget)();

// ---- Wi-Fi: the connected network, then the scan in pages of 80 px rows ----
struct WiFi : Paged {
  int count() override { return (int)networks.size(); }
  int perPage() override { return portrait() ? 5 : 3; }
  int dotsX() override { return portrait() ? W() / 2 : 588; }
  Rect slot(int k) override { return portrait() ? Rect{0, 304 + k * ROW_H, W(), ROW_H} : Rect{376, 164 + k * ROW_H, 424, ROW_H}; }
  Rect focusRect(int k) override { Rect r = slot(k); return {r.x + 8, r.y + 4, r.w - 16, r.h - 8}; }
  Rect rescanBtn() { return {W() - 24 - 56, SB_H + 4, 56, 56}; }
  Rect cardRect() { return portrait() ? Rect{24, 132, 432, 112} : Rect{24, 132, 336, 300}; }
  Rect forgetBtn() { Rect c = cardRect(); int w = width(F22S, "Forget") + 40; return portrait() ? Rect{c.x + c.w - 22 - w, c.y + 32, w, 48} : Rect{c.x + 26, c.y + c.h - 26 - 48, w, 48}; }
  void enter() override { page = 0; focus = -1; if (rescan) rescan(); }   // look for networks on the way in
  void draw() override {
    clamp(); bool p = portrait(); int per = perPage(), n = count();
    cv.clear(); statusBar();
    navHeader("Wi-Fi", 56 + 12);
    Rect rb = rescanBtn(); outline(rb.x, rb.y, 56, 56, 28); icon(IC26, rb.x + 28, rb.y + 28, IC_REFRESH_CW);
    Rect c = cardRect(); card(c); bool off = !cfg.wifiOn || cfg.airplane;   // switched off in the control centre: said here, and a tap on the card switches it back on
    std::string state = st.wifi ? (p ? "Connected" : std::string("Connected · ") + st.ip) : off ? "Off · tap to turn on" : "Not connected";
    if (p) { icon(IC40, c.x + 42, c.y + 56, st.wifi ? IC_WIFI : IC_WIFI_OFF); text(F28S, c.x + 80, c.y + 40, fit(F28S, st.wifi ? st.ssid : "Wi-Fi", 200)); text(F22, c.x + 80, c.y + 72, state); }
    else { icon(IC56, c.x + 26 + 28, c.y + 26 + 28, st.wifi ? IC_WIFI : IC_WIFI_OFF); text(F32S, c.x + 26, c.y + 152, fit(F32S, st.wifi ? st.ssid : "Wi-Fi", c.w - 52)); text(F22, c.x + 26, c.y + 186, fit(F22, state, c.w - 52)); }
    if (st.wifi) { Rect f = forgetBtn(); outline(f.x, f.y, f.w, f.h, 24); text(F22S, f.x + f.w / 2, f.y + 24, "Forget", CENTER); }
    caption(p ? 24 : 400, p ? 284 : 144, "NETWORKS");
    if (!n) text(F22, p ? 24 : 400, p ? 344 : 204, off ? "Wi-Fi is off" : "No networks found");
    for (int k = 0; k < per && page * per + k < n; k++) {
      const Network &nw = networks[page * per + k]; Rect r = slot(k); int cy = r.y + ROW_H / 2, x = r.x + r.w - 24;
      icon(IC28, x - 14, cy, IC_CHEVRON_RIGHT); x -= 28 + 12;
      if (nw.secured) { icon(IC22, x - 11, cy, IC_LOCK); x -= 22 + 12; }
      icon(IC28, x - 14, cy, nw.rssi > -60 ? IC_WIFI : nw.rssi > -75 ? IC_WIFI_HIGH : IC_WIFI_LOW); x -= 28 + 12;
      if (nw.saved) x -= text(F22, x, cy, "Saved", RIGHT) + 12;
      text(F28, r.x + 24, cy, fit(F28, nw.ssid, x - r.x - 24));
      if (k < per - 1 && page * per + k < n - 1) rule(r.x + 24, r.y + ROW_H - 1, r.w - 48);
    }
    drawPaging();
  }
  void activate(int i) override {
    std::string ssid = networks[i].ssid;
    if (!networks[i].secured || networks[i].saved) { if (connect) connect(ssid, ""); invalidate(); return; }
    textEntry.secret = false;
    textEntry.open(ssid.c_str(), "Password for this network.", IC_LOCK, "", [ssid](const std::string &pw) { if (connect && !pw.empty()) connect(ssid, pw); });
    textEntry.shift = false;   // a password does not start with a capital
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tap && inside(rescanBtn(), e.x, e.y)) { if (rescan) rescan(); page = 0; invalidate(); return true; }
    if (e.type == Ev::Tap && (!cfg.wifiOn || cfg.airplane) && inside(cardRect(), e.x, e.y)) { cfg.wifiOn = true; cfg.airplane = false; if (radiosChanged) radiosChanged(); store::saveSettings(); if (rescan) rescan(); invalidate(); return true; }
    if (e.type == Ev::Tap && st.wifi && inside(forgetBtn(), e.x, e.y)) { if (forget) forget(); invalidate(); return true; }
    return Paged::onEvent(e);
  }
} wifiScreen;

// ---- Location: one choice. Automatic, the places chosen before, or another city: its name is typed, the matching
// cities are looked up, and one of them is chosen ----
void findCity(const std::string &name);   // below
struct Location : Paged {
  int count() override { return 2 + (int)places.size(); }
  int perPage() override { return 6; }
  Rect slot(int k) override { return portrait() ? Rect{0, CONTENT_Y + k * ROW_H, W(), ROW_H} : Rect{(k / 3) * 400, CONTENT_Y + (k % 3) * ROW_H, 400, ROW_H}; }
  Rect focusRect(int k) override { Rect r = slot(k); return {r.x + 8, r.y + 4, r.w - 16, r.h - 8}; }
  void enter() override { focus = -1; }
  static void choose(const std::string &city, const City *at = nullptr) {
    if (city.empty()) cfg.autoLocation = true;
    else {
      cfg.autoLocation = false; snprintf(cfg.city, sizeof cfg.city, "%s", city.c_str());
      for (size_t n = strlen(cfg.city); n && (cfg.city[n] & 0xC0) == 0x80 && ((uint8_t)city[n] & 0xC0) == 0x80; ) cfg.city[--n] = 0;   // a letter cut in half by the length goes whole
      std::string name = cfg.city;
      if (at) { auto was = placeAt.find(name); if (was != placeAt.end() && (was->second.lat != at->lat || was->second.lon != at->lon)) wxStale = true; placeAt[name] = {at->lat, at->lon}; }
      for (size_t i = 0; i < places.size(); i++) if (places[i] == name) { places.erase(places.begin() + i); break; }
      places.insert(places.begin(), name);
      while (places.size() > 4) { placeAt.erase(places.back()); places.pop_back(); }
    }
    store::saveSettings();
  }
  void draw() override {
    bool p = portrait(); int n = count();
    cv.clear(); statusBar(); navHeader("Location");
    for (int k = 0; k < n; k++) {
      Rect r = slot(k); int cy = r.y + ROW_H / 2, cx = r.x + 40; bool other = k == n - 1, lastRow = p ? k == n - 1 : (k % 3 == 2 || k == n - 1);
      if (other) {
        icon(IC28, cx, cy, IC_PENCIL); icon(IC28, r.x + r.w - 24 - 14, cy, IC_CHEVRON_RIGHT);
        if (p) text(F22, r.x + r.w - 24 - 28 - 12, cy, "Search by name", RIGHT);   // the narrow landscape column keeps the label whole instead
        text(F28, r.x + 80, cy, "Other city");
      } else {
        bool sel = k == 0 ? cfg.autoLocation : (!cfg.autoLocation && places[k - 1] == cfg.city);
        outline(cx - 14, cy - 14, 28, 28, 14); if (sel) cv.fillCircle(cx, cy, 7, BLACK);
        if (k == 0) { if (p) text(F22, r.x + r.w - 24, cy, "from IP address", RIGHT); text(sel ? F28S : F28, r.x + 80, cy, "Automatic"); }
        else text(sel ? F28S : F28, r.x + 80, cy, fit(F28S, places[k - 1], r.w - 80 - 24));
      }
      if (!lastRow) rule(r.x + 80, r.y + ROW_H - 1, r.w - 80 - 24);
    }
    if (!p) { fill(400, CONTENT_Y, 1, 3 * ROW_H); rule(0, 352, W()); }
    std::string l[2]; int nl = wrap(F22, "Sets the forecast and the clock's time zone.", W() - 48, 2, l);
    for (int i = 0; i < nl; i++) text(F22, 24, (p ? CONTENT_Y + n * ROW_H + 24 : 392) + 15 + i * 30, l[i]);
  }
  void activate(int i) override {
    if (i == count() - 1) { textEntry.secret = false; textEntry.open("Other city", "Type a name, then choose from the cities found. Blank uses your IP address.", IC_MAP_PIN, "", [](const std::string &v) { if (v.empty()) choose(v); else findCity(v); }); return; }
    choose(i == 0 ? "" : places[i - 1]); invalidate();
  }
} locationScreen;

// the cities found for the name typed: a tap makes one the place
struct Cities : Paged {
  int count() override { return cities.state == 2 ? (int)cities.found.size() : 0; }
  int perPage() override { return 6; }
  Rect slot(int k) override { return locationScreen.slot(k); }
  Rect focusRect(int k) override { return locationScreen.focusRect(k); }
  void enter() override { focus = -1; page = 0; }
  void draw() override {
    bool p = portrait(); int n = count();
    cv.clear(); statusBar(); navHeader("Choose a city");
    if (!n) {
      std::string q = "\"" + cities.query + "\"", m = cities.state == 3 ? "The search could not be reached. Go back and try again."
                    : cities.state == 2 ? "No city found for " + q + ". Go back and try another spelling."
                    : !st.wifi ? "Wi-Fi is needed to search for a city." : "Searching for " + q + "...";
      std::string l[3]; int nl = wrap(F24S, m, W() - 96, 3, l);
      for (int i = 0; i < nl; i++) text(F24S, W() / 2, (CONTENT_Y + H()) / 2 + (2 * i - nl + 1) * 17, l[i], CENTER);
      return;
    }
    for (int k = 0; k < n; k++) {
      Rect r = slot(k); const City &c = cities.found[k]; int cy = r.y + ROW_H / 2; bool lastRow = p ? k == n - 1 : (k % 3 == 2 || k == n - 1);
      icon(IC28, r.x + 40, cy, IC_MAP_PIN);
      if (c.region.empty()) text(F28, r.x + 80, cy, fit(F28, c.name, r.w - 80 - 24));
      else { text(F28, r.x + 80, cy - 14, fit(F28, c.name, r.w - 80 - 24)); text(F22, r.x + 80, cy + 17, fit(F22, c.region, r.w - 80 - 24)); }
      if (!lastRow) rule(r.x + 80, r.y + ROW_H - 1, r.w - 80 - 24);
    }
    if (!p) fill(400, CONTENT_Y, 1, 3 * ROW_H);
  }
  void activate(int i) override { if (i < count()) { Location::choose(cities.found[i].name, &cities.found[i]); pop(); } }
} citiesScreen;
inline void findCity(const std::string &name) { cities.query = name; cities.found.clear(); cities.state = 1; push(&citiesScreen); }

}  // namespace network
