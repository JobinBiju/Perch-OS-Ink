#pragma once
// The Sticky's network service: Wi-Fi from the Settings screen, the time from NTP into the clock chip, and the HTTPS
// behind cloud sync and the cloud shelf. Everything runs from the main loop, so a request holds the screen while it
// lasts (a second or two); a download is one file a pass. The network's name and password are kept with the settings.
#include <esp32s3/rom/tjpgd.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_heap_caps.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include "../../apps/spotify.h"
#include "../../sys/pairing.h"
#include "../../sys/manga.h"
#include "../../sys/articles.h"
#include <time.h>
#include <esp_sntp.h>
#include "../../apps/network.h"
#include "../../sys/shelf.h"
#include "../../sys/photos.h"
#include "../../sys/reqauth.h"
#include "../../sys/update.h"
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>

namespace net {

bool wanted = false, wasUp = false, timeSet = false; volatile bool timeSynced = false; uint32_t beganAt = 0, scanAt = 0, statAt = 0; bool scanning = false;
hal::Clock *rtc = nullptr;

inline bool up() { return ::WiFi.status() == WL_CONNECTED; }
// Up to five networks are remembered, the most recently joined first ("wssid0".."wssid4" and their passwords). The
// device scans, then joins the strongest one it knows: at home or at the office without being told which.
static constexpr int KNOWN = 5; uint32_t triedAt = 0;
inline std::string kSsid(int i) { return store::get("wssid" + std::to_string(i)); }
inline std::string kPass(int i) { return store::get("wpass" + std::to_string(i)); }
inline int known(const std::string &ssid) { for (int i = 0; i < KNOWN; i++) if (!ssid.empty() && kSsid(i) == ssid) return i; return -1; }
inline void migrate() { std::string o = store::get("wssid"); if (!o.empty() && kSsid(0).empty()) { store::set("wssid0", o); store::set("wpass0", store::get("wpass")); } if (!o.empty()) { store::set("wssid", ""); store::set("wpass", ""); store::save(); } }
inline void remember(const std::string &ssid, const std::string &pass) {   // to the front
  std::string s[KNOWN], p[KNOWN]; int n = 0; s[n] = ssid; p[n++] = pass;
  for (int i = 0; i < KNOWN && n < KNOWN; i++) { std::string k = kSsid(i); if (!k.empty() && k != ssid) { s[n] = k; p[n++] = kPass(i); } }
  for (int i = 0; i < KNOWN; i++) { store::set("wssid" + std::to_string(i), i < n ? s[i] : ""); store::set("wpass" + std::to_string(i), i < n ? p[i] : ""); }
  store::save();
}
inline void join(const std::string &ssid, const std::string &pass) { ::WiFi.mode(WIFI_STA); ::WiFi.setAutoReconnect(true); ::WiFi.begin(ssid.c_str(), pass.c_str()); beganAt = triedAt = millis(); Serial.printf("wifi: joining %s\n", ssid.c_str()); }
inline void rescan() {   // a scan cannot run while the radio is trying to join, so that stops first
  if (cfg.airplane || !cfg.wifiOn) return;
  ::WiFi.mode(WIFI_STA); if (!up()) { ::WiFi.setAutoReconnect(false); ::WiFi.disconnect(false); delay(50); }
  ::WiFi.scanDelete(); ::WiFi.scanNetworks(true); scanning = true; scanAt = triedAt = millis();
}
inline void begin() {   // the radio on and looking, if it is allowed
  migrate(); wanted = cfg.wifiOn && !cfg.airplane;
  if (!wanted) { ::WiFi.disconnect(true); ::WiFi.mode(WIFI_OFF); scanning = false; return; }
  if (!up()) rescan();
}
inline void connect(const std::string &ssid, const std::string &pass) {
  int k = known(ssid); std::string pw = pass.empty() && k >= 0 ? kPass(k) : pass;   // an empty password for a known network means the remembered one
  remember(ssid, pw); cfg.wifiOn = true; wanted = true; scanning = false; ::WiFi.scanDelete(); join(ssid, pw);
}
inline void forget() {   // the network in use
  int k = known(st.ssid); if (k >= 0) { store::set("wssid" + std::to_string(k), ""); store::set("wpass" + std::to_string(k), ""); store::save(); }
  ::WiFi.disconnect(true); st.wifi = false; st.ssid[0] = 0; st.ip[0] = 0;
}
inline void takeScan() {
  int n = ::WiFi.scanComplete(); if (n == WIFI_SCAN_RUNNING && millis() - scanAt < 15000) return;
  scanning = false; if (n < 0) { Serial.printf("wifi: scan failed (%d)\n", n); return; }
  networks.clear(); int best = -1, bestRssi = -200;
  for (int i = 0; i < n && networks.size() < 20; i++) {
    std::string s = ::WiFi.SSID(i).c_str(); if (s.empty()) continue;
    bool dup = false; for (auto &x : networks) if (x.ssid == s) dup = true; if (dup) continue;   // one row a name, the strongest first
    struct Network w; w.ssid = s; w.rssi = ::WiFi.RSSI(i); w.secured = ::WiFi.encryptionType(i) != WIFI_AUTH_OPEN; w.saved = known(s) >= 0; networks.push_back(w);
    if (w.saved && w.rssi > bestRssi) { bestRssi = w.rssi; best = known(s); }
  }
  ::WiFi.scanDelete(); Serial.printf("wifi: %d networks in range%s\n", (int)networks.size(), best >= 0 ? "" : ", none of them known"); ui::invalidate();
  if (!up() && wanted && best >= 0) join(kSsid(best), kPass(best));
}

// ---- requests. A request takes one to ten seconds, and the screen must not wait for it: a worker task makes the
// transfer while the caller keeps calling `pump` (the board's touch-and-redraw step) until the answer is in. One
// request at a time; asking for another from inside the pump is refused (-9), since the first is still in flight.
// A download goes to memory first, so the worker never touches the file system or the card: the caller writes the
// file when the bytes are all there. The server's certificate is checked against the public authorities built into
// the core (Mozilla's list), so the home key and the Spotify tokens only ever go to the server that was named.
struct Job { const char *method = "GET"; std::string url, key, body, out, ctype = "application/json"; bool toMemory = false; std::function<bool(const uint8_t *, size_t)> sink; uint8_t *data = nullptr; size_t len = 0; int code = -1; uint32_t tlsMs = 0; volatile bool done = true; };
Job job; TaskHandle_t worker = nullptr; void (*pump)() = nullptr; void (*fullSpeed)() = nullptr; void (*filesReady)() = nullptr;
static constexpr size_t MAX_DOWNLOAD = 6u << 20;
// While the body of an answer is awaited, the HTTP library asks for bytes again at once, and for as long as the
// connection is open: "nothing yet" reads as an error to its own pause and its own timeout. The worker shares its core
// with the idle task, which the watchdog wants to see run every 5 s, so a server that paused in the middle of an answer
// restarted the device. Here a read that brings nothing rests for a moment, and 15 s of nothing ends the connection.
struct RestingClient : WiFiClientSecure {
  uint32_t heard = 0;   // when the last byte came; set as the request goes out
  int rested(bool some) { if (some) heard = millis(); else { delay(1); if (heard && millis() - heard > 15000) { heard = 0; stop(); } } return 0; }
  int available() override { int n = WiFiClientSecure::available(); rested(n > 0); return n; }
  int read(uint8_t *b, size_t n) override { int r = WiFiClientSecure::read(b, n); rested(r > 0); return r; }
  int read() override { int c = WiFiClientSecure::read(); rested(c >= 0); return c; }
  // Some routes lose every packet of one connection and carry the next (one of the service's two addresses did so to a
  // third of them, on the user's line). Waiting longer for one that is lost is no use, so each gets time for its first
  // packet and one repeat of it (after 3 s), and then another is opened.
  int tries = 0;
  bool open(const char *host) {
    setHandshakeTimeout(15);
    for (tries = 1; tries <= 4; tries++) { if (connect(host, 443, 3500)) { sslclient->socket_timeout = 15000; return true; } if (::WiFi.status() != WL_CONNECTED) break; }
    return false;
  }
};
inline void transfer() {   // on the worker
  // the handshake (with the certificate check) is most of a short request: the radio's power saving is off for it, as
  // dozing between its round trips multiplies them; the board keeps the full clock while a job is out (fullSpeed)
  bool dozed = ::WiFi.getSleep(); ::WiFi.setSleep(false);
  RestingClient c; c.useBuiltinCACertBundle(); HTTPClient h; h.setTimeout(15000); h.setConnectTimeout(8000);
  job.tlsMs = 0;
  // begin() comes first: it closes a connection made before it knew the host, and each request then paid for two handshakes
  if (!h.begin(c, job.url.c_str())) { job.code = -1; ::WiFi.setSleep(dozed); return; }
  size_t hs = job.url.find("://"), he = hs == std::string::npos ? hs : job.url.find_first_of("/:?", hs + 3);
  if (hs != std::string::npos && !job.url.compare(0, 8, "https://")) {   // connected here, so the log can say what the handshake took; HTTPClient goes on with this connection
    uint32_t t = millis(); std::string host = job.url.substr(hs + 3, he == std::string::npos ? std::string::npos : he - hs - 3);
    if (!c.open(host.c_str())) {   // why, in the log: out of memory for the handshake, no address for the name, or the server
      char why[96] = ""; int e = c.lastError(why, sizeof why);
      Serial.printf("net: connect to %s failed %d times: %d %s (heap %u, largest %u)\n", host.c_str(), c.tries > 4 ? 4 : c.tries, e, why, (unsigned)ESP.getFreeHeap(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
      job.code = -2; ::WiFi.setSleep(dozed); return;
    }
    job.tlsMs = millis() - t; if (c.tries > 1) Serial.printf("net: connected at try %d\n", c.tries);
  }
  if (!job.key.empty()) h.addHeader("Authorization", ("Bearer " + job.key).c_str());
  if (!job.body.empty()) h.addHeader("Content-Type", job.ctype.c_str());
  else if (strcmp(job.method, "GET")) h.addHeader("Content-Length", "0");   // Spotify answers 411 to a bodiless PUT or POST without it
  c.heard = millis(); int code = h.sendRequest(job.method, (uint8_t *)job.body.data(), job.body.size());
  if (code == 200 && job.sink) {   // firmware: handed on as it comes, on this task, never held whole
    int size = h.getSize(); WiFiClient *st = h.getStreamPtr(); uint32_t idle = millis(); static uint8_t b[4096]; size_t got = 0;
    if (size <= 0) code = -4;
    while (code == 200 && got < (size_t)size) {
      size_t n = st->available();
      if (!n) { if (!h.connected() || millis() - idle > 15000) code = -3; else delay(1); continue; }
      int r = st->read(b, n > sizeof b ? sizeof b : n); if (r <= 0) continue;
      idle = millis(); got += r; if (!job.sink(b, r)) code = -5;
    }
  }
  else if (code > 0 && !job.toMemory) { job.out = h.getString().c_str(); if (h.getSize() > 0 && job.out.size() < (size_t)h.getSize()) code = -3; }   // cut short: not the answer
  else if (code == 200) {
    int size = h.getSize(); WiFiClient *st = h.getStreamPtr(); uint32_t idle = millis();
    if (size <= 0 || (size_t)size > MAX_DOWNLOAD || !(job.data = (uint8_t *)ps_malloc(size))) code = -4;
    else {
      while (h.connected() && job.len < (size_t)size && millis() - idle < 15000) {
        size_t n = st->available(); if (!n) { delay(1); continue; }
        int r = st->read(job.data + job.len, n > (size_t)size - job.len ? (size_t)size - job.len : n); if (r > 0) { job.len += r; idle = millis(); shelf::progress = (int)(job.len * 100 / size); }
      }
      if (job.len != (size_t)size) code = -3;
    }
  }
  h.end(); job.code = code;
  ::WiFi.setSleep(dozed);
}
inline void workerTask(void *) { for (;;) { ulTaskNotifyTake(pdTRUE, portMAX_DELAY); transfer(); job.done = true; } }
inline int run(const char *what) {   // hand the job over and keep the screen alive until it is done
  if (!up()) return -1;
  if (!worker) xTaskCreatePinnedToCore(workerTask, "net", 12288, nullptr, 1, &worker, 0);
  if (fullSpeed) fullSpeed();
  uint32_t t0 = millis(); job.code = -1; job.out.clear(); job.data = nullptr; job.len = 0; job.done = false; xTaskNotifyGive(worker);
  while (!job.done) { if (pump) pump(); delay(5); }
  Serial.printf("net: %s %s -> %d in %lu ms (tls %lu, heap %u, largest %u)\n", what, job.url.substr(8, job.url.find('?') == std::string::npos ? 60 : job.url.find('?') - 8).c_str(), job.code, (unsigned long)(millis() - t0), (unsigned long)job.tlsMs, (unsigned)ESP.getFreeHeap(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  return job.code;
}
inline int http(const char *method, const std::string &url, const std::string &key, const std::string &body, std::string &out) {
  if (!job.done) return -9;
  job.method = method; job.url = url; job.key = key; job.body = body; job.toMemory = false; job.ctype = "application/json";
  int code = run(method); if (code > 0) out = job.out; return code;
}
inline int form(const std::string &url, const std::string &body, std::string &out) {   // a form POST with no sign-in header
  if (!job.done) return -9;
  job.method = "POST"; job.url = url; job.key.clear(); job.body = body; job.toMemory = false; job.ctype = "application/x-www-form-urlencoded";
  int code = run("POST"); if (code > 0) out = job.out; return code;
}
// GET into a file: downloaded to memory by the worker, then written here in one go
inline int fetch(const std::string &url, const std::string &key, const std::string &path) {
  if (!job.done) return -9;
  job.method = "GET"; job.url = url; job.key = key; job.body.clear(); job.toMemory = true;
  int code = run("fetch");
  if (code == 200) {
    if (filesReady) filesReady();   // the screen may have been redrawn meanwhile, which takes the card off the bus
    uint32_t t = millis(); FILE *f = fopen(path.c_str(), "wb"); if (!f || fwrite(job.data, 1, job.len, f) != job.len) code = -2; if (f) fclose(f);
    if (millis() - t > 250) Serial.printf("slow: writing %u bytes took %lu ms\n", (unsigned)job.len, (unsigned long)(millis() - t));
  }
  free(job.data); job.data = nullptr; return code;
}

// GET handed to `sink` piece by piece as it arrives (an update's image)
inline int stream(const std::string &url, const std::string &key, const std::function<bool(const uint8_t *, size_t)> &sink) {
  if (!job.done) return -9;
  job.method = "GET"; job.url = url; job.key = key; job.body.clear(); job.toMemory = false; job.sink = sink;
  int code = run("update"); job.sink = nullptr; return code;
}

// ---- weather: Open-Meteo, the forecast source the LCD Perch uses. A known place carries its coordinates; any other
// city is looked up once. Asked for when Wi-Fi comes up, when the city changes, and every half hour.
inline int get(const std::string &url, std::string &out) { return http("GET", url, "", "", out); }
inline const char *condition(int c) {   // WMO weather codes
  return c == 0 ? "Clear" : c == 1 ? "Mostly clear" : c == 2 ? "Partly cloudy" : c == 3 ? "Overcast" : c == 45 || c == 48 ? "Fog" : c >= 51 && c <= 57 ? "Drizzle"
       : c >= 61 && c <= 67 ? "Rain" : c >= 71 && c <= 77 ? "Snow" : c >= 80 && c <= 82 ? "Showers" : c == 85 || c == 86 ? "Snow showers" : c >= 95 ? "Thunderstorm" : "Cloudy";
}
// the number after "key": at or after position `from`; false when it is not there
inline bool numAfter(const std::string &j, size_t from, const char *key, double &v) {
  size_t i = j.find(std::string("\"") + key + "\":", from); if (i == std::string::npos) return false;
  i += strlen(key) + 3; char *e; const char *s = j.c_str() + i; v = strtod(s, &e); return e != s;
}
// up to n numbers of the array "key":[...] at or after `from`
inline int arrayAfter(const std::string &j, size_t from, const char *key, double *v, int n) {
  size_t i = j.find(std::string("\"") + key + "\":[", from); if (i == std::string::npos) return 0;
  i += strlen(key) + 4; int k = 0;
  while (k < n && i < j.size() && j[i] != ']') { char *e; const char *s = j.c_str() + i; v[k] = strtod(s, &e); if (e == s) break; k++; i = e - j.c_str(); if (j[i] == ',') i++; }
  return k;
}
std::string wxCity; float wxLat = 0, wxLon = 0; uint32_t wxAt = 0; bool wxTried = false; std::string wxErr;
inline bool locate() {   // coordinates for cfg.city
  if (wxCity == cfg.city && (wxLat || wxLon) && !wxStale) return true;
  wxStale = false;
  wxCity = cfg.city; wxLat = wxLon = 0;
  auto at = placeAt.find(wxCity); if (at != placeAt.end()) { wxLat = at->second.lat; wxLon = at->second.lon; return true; }   // as it was chosen from a search
  for (const KnownPlace &k : KNOWN_PLACES) if (wxCity == k.name) { wxLat = k.lat; wxLon = k.lon; return true; }
  if (wxCity.empty()) { wxErr = "no city chosen"; return false; }
  std::string out;
  if (get(geo::url(wxCity, 1), out) != 200) { wxErr = "city lookup failed"; return false; }
  double la, lo; size_t r = out.find("\"results\""); if (r == std::string::npos || !numAfter(out, r, "latitude", la) || !numAfter(out, r, "longitude", lo)) { wxErr = "city not found"; return false; }
  wxLat = la; wxLon = lo; return true;
}
// The last forecast is kept with the settings, so Home has weather to show from the moment the device starts or
// wakes; a fresh one replaces it once Wi-Fi is up. It is shown only for the city it was fetched for.
inline void keepWeather() {
  char b[200]; int n = snprintf(b, sizeof b, "%d %d %d %d %d %d", wx.code, wx.temp, wx.hi, wx.lo, wx.humidity, wx.wind);
  for (auto &d : wx.days) n += snprintf(b + n, sizeof b - n, " %d %d %d %d", d.wday, d.code, d.lo, d.hi);
  store::set("wx", b); store::set("wxcity", cfg.city); store::save();
}
inline void recallWeather() {
  std::string v = store::get("wx"); if (v.empty() || store::get("wxcity") != cfg.city) return;
  int a[26] = {0}, n = 0; const char *p = v.c_str(); char *e;
  while (n < 26) { long x = strtol(p, &e, 10); if (e == p) break; a[n++] = (int)x; p = e; }
  if (n < 6) return;
  wx.code = a[0]; wx.temp = a[1]; wx.hi = a[2]; wx.lo = a[3]; wx.humidity = a[4]; wx.wind = a[5]; snprintf(wx.cond, sizeof wx.cond, "%s", condition(wx.code));
  for (int i = 0; i < 5 && 6 + i * 4 + 3 < n; i++) wx.days[i] = {a[6 + i * 4], a[7 + i * 4], a[8 + i * 4], a[9 + i * 4]};
  wx.valid = true;
}
inline bool weather() {
  wxAt = millis(); wxTried = true; if (!locate()) { Serial.printf("weather: %s\n", wxErr.c_str()); return false; }
  char url[320]; snprintf(url, sizeof url, "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m"
                          "&daily=weather_code,temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=5", wxLat, wxLon);
  std::string out; if (get(url, out) != 200) { wxErr = "forecast failed"; return false; }
  size_t cur = out.find("\"current\":{"), day = out.find("\"daily\":{"); double t, hum, code, wind, wc[5], hi[5], lo[5];
  if (cur == std::string::npos || day == std::string::npos || !numAfter(out, cur, "temperature_2m", t) || !numAfter(out, cur, "weather_code", code)) { wxErr = "forecast unreadable"; return false; }
  numAfter(out, cur, "relative_humidity_2m", hum = 0); numAfter(out, cur, "wind_speed_10m", wind = 0);
  int n = arrayAfter(out, day, "weather_code", wc, 5); if (arrayAfter(out, day, "temperature_2m_max", hi, 5) < n || arrayAfter(out, day, "temperature_2m_min", lo, 5) < n || n < 1) { wxErr = "forecast unreadable"; return false; }
  auto r = [](double v) { return (int)(v < 0 ? v - 0.5 : v + 0.5); };
  wx.temp = r(t); wx.code = (int)code; wx.humidity = r(hum); wx.wind = r(wind); wx.hi = r(hi[0]); wx.lo = r(lo[0]); snprintf(wx.cond, sizeof wx.cond, "%s", condition(wx.code));
  for (int i = 0; i < 5; i++) { int k = i < n ? i : n - 1; wx.days[i] = {(st.wday + i) % 7, (int)wc[k], r(lo[k]), r(hi[k])}; }
  wx.valid = true; wxErr.clear(); keepWeather(); Serial.printf("weather: %s %d C, %s, %d to %d\n", wxCity.c_str(), wx.temp, wx.cond, wx.lo, wx.hi); return true;
}

// ---- Spotify: a remote for whatever device is playing, as on the LCD Perch. The sign-in is made once on a computer
// (tools/spotify_link.py, the PKCE flow, no secret) and arrives over USB as a client id and a refresh token, kept with
// the settings; Spotify hands back a new refresh token at each refresh, which replaces it. While the Spotify screen
// is showing, the player is asked every four seconds and after each command. A press shows at once: the screen is
// changed first and the answer corrects it. Neither token is ever printed.
namespace sp {
std::string clientId, refresh, access, deviceId, err, artUrl, artLoaded; uint32_t accessUntil = 0, polledAt = 0; int cmd = -1; bool polled = false;
inline bool linked() { return !clientId.empty() && !refresh.empty(); }
inline void load() { clientId = store::get("spcid"); refresh = store::get("sprt"); now.linked = linked(); }
inline void save() { store::set("spcid", clientId); store::set("sprt", refresh); store::save(); now.linked = linked(); access.clear(); }
inline bool token() {
  if (!access.empty() && (int32_t)(millis() - accessUntil) < 0) return true;
  std::string out; int code = form("https://accounts.spotify.com/api/token", "grant_type=refresh_token&refresh_token=" + refresh + "&client_id=" + clientId, out);
  JsonDocument d; if (code != 200 || deserializeJson(d, out) || !d["access_token"].is<const char *>()) { err = code == 400 ? "sign in again" : "token " + std::to_string(code); Serial.printf("spotify: no token (%d)\n", code); return false; }
  access = (const char *)d["access_token"]; accessUntil = millis() + ((int)(d["expires_in"] | 3600) - 60) * 1000UL;
  if (d["refresh_token"].is<const char *>()) { refresh = (const char *)d["refresh_token"]; store::set("sprt", refresh); store::save(); }
  return true;
}
inline int api(const char *method, const std::string &path, std::string &out, const std::string &body = "") {
  if (!token()) return -1;
  int code = http(method, "https://api.spotify.com/v1/me/player" + path, access, body, out); if (code == 401) access.clear(); return code;
}
// ask the player; true when what the screen shows has changed
inline bool poll() {
  std::string out; int code = api("GET", "", out); polledAt = millis(); polled = true;
  Playing was = now;
  if (code == 204 || (code == 200 && out.size() < 10)) now.valid = false;
  else if (code == 200) {
    JsonDocument f; f["is_playing"] = true; f["progress_ms"] = true; f["device"]["name"] = true; f["device"]["id"] = true; f["device"]["volume_percent"] = true;
    f["item"]["name"] = true; f["item"]["album"]["images"][0]["url"] = true; f["item"]["album"]["images"][0]["width"] = true; f["item"]["duration_ms"] = true; f["item"]["artists"][0]["name"] = true;
    JsonDocument d; if (deserializeJson(d, out, DeserializationOption::Filter(f))) { err = "player answer unreadable"; return false; }
    deviceId = (const char *)(d["device"]["id"] | "");
    now.valid = !d["item"].isNull(); now.playing = d["is_playing"] | false; now.posSec = (int)(d["progress_ms"] | 0) / 1000;
    now.title = (const char *)(d["item"]["name"] | ""); now.artist = (const char *)(d["item"]["artists"][0]["name"] | ""); now.durSec = (int)(d["item"]["duration_ms"] | 0) / 1000;
    artUrl.clear(); for (JsonObject im : d["item"]["album"]["images"].as<JsonArray>()) { if (artUrl.empty() || (im["width"] | 0) >= 300) artUrl = (const char *)(im["url"] | ""); }   // widest first: this ends on the 300 px one
    now.device = (const char *)(d["device"]["name"] | ""); now.volume = d["device"]["volume_percent"] | 0; err.clear();
    Serial.printf("spotify: %s %d:%02d of %d:%02d, volume %d\n", !now.valid ? "nothing" : now.playing ? "playing" : "paused", now.posSec / 60, now.posSec % 60, now.durSec / 60, now.durSec % 60, now.volume);
  } else { err = code == 403 ? "Spotify Premium needed" : "player " + std::to_string(code); return false; }
  // a change is drawn at once; time passing alone moves the bar every ten seconds, not at every answer
  static int drawnPos = -100; bool moved = abs(now.posSec - drawnPos) >= 10;
  bool news = was.valid != now.valid || was.playing != now.playing || was.title != now.title || was.device != now.device || was.volume != now.volume || moved;
  if (news) drawnPos = now.posSec;
  return news;
}
inline void command(int c) {   // from the screen: shown at once, sent at the next pass
  if (!linked()) return; cmd = c;
  if (c == spotify::TOGGLE) now.playing = !now.playing;
  else if (c == spotify::VOL_UP) now.volume = now.volume > 90 ? 100 : now.volume + 10;
  else if (c == spotify::VOL_DOWN) now.volume = now.volume < 10 ? 0 : now.volume - 10;
}
inline void send(int c) {
  std::string out, dev = deviceId.empty() ? "" : "device_id=" + deviceId; int code = 0;   // the device last seen, so an idle phone wakes
  if (c == spotify::TOGGLE) code = now.playing ? api("PUT", "/play?" + dev, out, "{}") : api("PUT", "/pause?" + dev, out);   // now.playing already holds what was asked for
  else if (c == spotify::NEXT) code = api("POST", "/next?" + dev, out);
  else if (c == spotify::PREV) code = api("POST", "/previous?" + dev, out);
  else code = api("PUT", "/volume?volume_percent=" + std::to_string(now.volume) + (dev.empty() ? "" : "&" + dev), out);
  if (code == 403 || code == 404) err = "no active device";
}
// The album cover: Spotify's 300 px JPEG, fetched when the track's cover changes and decoded by the chip's built-in
// decoder into grey pixels for the screen to dither. A cover that cannot be had leaves the placeholder.
struct ArtIn { const uint8_t *p; size_t n, at; } artIn;
inline UINT artRead(JDEC *, BYTE *buf, UINT n) { size_t left = artIn.n - artIn.at; if (n > left) n = left; if (buf) memcpy(buf, artIn.p + artIn.at, n); artIn.at += n; return n; }
inline UINT artWrite(JDEC *, void *bitmap, JRECT *r) {
  const uint8_t *s = (const uint8_t *)bitmap; int w = spotify::artW, h = spotify::artH;
  for (int y = r->top; y <= r->bottom; y++) for (int x = r->left; x <= r->right; x++, s += 3) if (x < w && y < h) spotify::art[y * w + x] = (s[0] * 77 + s[1] * 150 + s[2] * 29) >> 8;
  return 1;
}
inline void loadArt() {
  artLoaded = artUrl; spotify::art.clear(); spotify::artW = spotify::artH = 0;
  if (artUrl.empty() || !job.done) return;
  job.method = "GET"; job.url = artUrl; job.key.clear(); job.body.clear(); job.toMemory = true;
  if (run("cover") == 200) {
    static uint8_t pool[4096]; JDEC jd; artIn = {job.data, job.len, 0};
    JRESULT res = jd_prepare(&jd, artRead, pool, sizeof pool, nullptr);
    if (res == JDR_OK) {
      int scale = 0; while (scale < 3 && (jd.width >> scale) > 400) scale++;
      spotify::artW = jd.width >> scale; spotify::artH = jd.height >> scale; spotify::art.assign((size_t)spotify::artW * spotify::artH, 255);
      res = jd_decomp(&jd, artWrite, scale);
    }
    if (res != JDR_OK) { spotify::art.clear(); spotify::artW = spotify::artH = 0; }
    Serial.printf("spotify: cover %u bytes, %d x %d, %s\n", (unsigned)job.len, spotify::artW, spotify::artH, res == JDR_OK ? "decoded" : "could not be decoded");
  }
  free(job.data); job.data = nullptr;
}
// from the network service; true when the Spotify screen should be drawn again
inline bool service() {
  if (!linked()) return false;
  bool showing = ui::top() == &spotify::spotifyScreen;
  static bool awake = false; if (showing != awake) { awake = showing; ::WiFi.setSleep(!showing); }   // the radio's power saving makes a one-second request take ten: off while the remote is open
  if (cmd >= 0) { int c = cmd; cmd = -1; send(c); delay(300); poll(); return true; }   // a moment for Spotify to act on it, then what it says now
  if (showing && (!polled || millis() - polledAt > 4000)) return poll();
  if (showing && now.valid && artUrl != artLoaded) { loadArt(); return true; }   // after the words are on the screen
  if (!showing) polled = false;   // asked afresh when the screen is next opened
  return false;
}
}  // namespace sp

// ---- the setup page. While Settings > Portal is open the device answers at its address with one small form: the
// code on its screen, the sync service's address and the home key. That is all it does: books come from the shelf.
// The code is the same one-minute pairing code, with the same lock after five wrong tries. Plain HTTP on the local
// network, as the LCD Perch's portal is. The key is never sent back or logged.
WebServer web(80); bool serving = false, named = false; uint32_t servedAt = 0;   // servedAt: when a request was last let in (0: never)
static const char SETUP_PAGE[] = R"HTML(<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Perch setup</title>
<style>*{box-sizing:border-box}::placeholder{color:#6b665e}body{font:16px/1.5 system-ui,sans-serif;background:#f4f2ee;color:#1d1b18;margin:0;padding:32px 16px}form{max-width:480px;margin:auto;background:#fff;border:1px solid #d9d5cc;border-radius:20px;padding:28px;display:flex;flex-direction:column;gap:16px}
h1{font-size:24px;margin:0}p{margin:0;color:#6b665e}label{display:flex;flex-direction:column;gap:6px;font-size:13px;letter-spacing:.04em;text-transform:uppercase;color:#6b665e}
input{font:inherit;height:44px;border:1px solid #c9c6bf;border-radius:12px;padding:0 14px;color:#1d1b18;text-transform:none;letter-spacing:0}button{font:inherit;font-weight:600;height:48px;border:0;border-radius:12px;background:#1d1b18;color:#fff}
#msg{min-height:24px;font-weight:600}#msg a{color:inherit}nav{max-width:480px;margin:0 auto 16px;display:flex;gap:8px}nav a{font-weight:600;font-size:14px;text-decoration:none;color:#6b665e;padding:8px 14px;border-radius:999px}nav a.on{background:#1d1b18;color:#fff}</style>
<nav><a class="on" href="/">Sync set-up</a><a href="/photos">Photos</a></nav>
<form id="f"><h1>Set up this Perch</h1><p>Enter the code shown on the device under Settings, then Portal, and your sync details. Every Perch you own uses the same address and home key.</p>
<label>Code on the device<input name="code" inputmode="numeric" autocomplete="off" maxlength="7" required></label>
<label>Service address<input name="url" type="url" placeholder="https://perch-sync.example.workers.dev" required></label>
<label>Home key<input name="key" type="password" autocomplete="off" spellcheck="false" minlength="24" maxlength="128" required></label>
<button>Save to this Perch</button><div id="msg"></div></form>
<script>f.onsubmit=async e=>{e.preventDefault();msg.textContent="Saving...";try{const r=await fetch("/setup",{method:"POST",body:new URLSearchParams(new FormData(f))});msg.textContent=await r.text();if(r.ok){f.key.value="";msg.append(" Nothing else is needed here. To add pictures, go to ",Object.assign(document.createElement("a"),{href:"/photos",textContent:"Photos"}),".")}}catch(x){msg.textContent="Could not reach the device. Is its Portal screen still open?"}}</script></html>)HTML";
// The photos page: pictures dropped on it are made small in the browser (long side 800, a plain JPEG, turned upright)
// and sent here one at a time, straight over the local network; nothing goes through the sync service. They are taken
// only while the device is showing Photos or the Portal screen, so somebody holding it has asked for them.
static const char PHOTOS_PAGE[] = R"HTML(<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Perch photos</title>
<style>*{box-sizing:border-box}#msg:empty,#list:empty{display:none}body{font:16px/1.5 system-ui,sans-serif;background:#f4f2ee;color:#1d1b18;margin:0;padding:32px 16px}main{max-width:580px;margin:auto;background:#fff;border:1px solid #d9d5cc;border-radius:20px;padding:28px;display:flex;flex-direction:column;gap:16px}
h1{font-size:24px;margin:0}p{margin:0;color:#6b665e}#drop{border:2px dashed #c9c6bf;border-radius:16px;padding:40px 16px;text-align:center;color:#6b665e;cursor:pointer}#drop.over{border-color:#1d1b18;color:#1d1b18;background:#f4f2ee}
#drop b{display:block;color:#1d1b18;font-size:18px}ul{list-style:none;margin:0;padding:0;display:flex;flex-direction:column;gap:8px}li{display:flex;justify-content:space-between;gap:16px;font-size:14px}li span:first-child{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
li .ok{color:#1d1b18;font-weight:600}li .bad{color:#b42318;font-weight:600}h2{font-size:16px;margin:8px 0 0}#have{display:grid;grid-template-columns:repeat(auto-fill,minmax(112px,1fr));gap:12px}#have:empty,#have:empty+p{display:none}figure{margin:0;display:flex;flex-direction:column;gap:6px}figure img,figure i{width:100%;aspect-ratio:1;object-fit:cover;border:1px solid #c9c6bf;border-radius:8px;background:#f4f2ee;display:block}figcaption{font-size:12px;color:#6b665e;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}figure button{font:inherit;font-size:13px;font-weight:600;height:32px;border:1px solid #c9c6bf;border-radius:999px;background:#fff;color:#1d1b18;cursor:pointer}figure button.sure{background:#b42318;border-color:#b42318;color:#fff}#msg{min-height:24px;font-weight:600}nav{max-width:580px;margin:0 auto 16px;display:flex;gap:8px}nav a{font-weight:600;font-size:14px;text-decoration:none;color:#6b665e;padding:8px 14px;border-radius:999px}nav a.on{background:#1d1b18;color:#fff}</style>
<nav><a href="/">Sync set-up</a><a class="on" href="/photos">Photos</a></nav>
<main><h1>Photos for this Perch</h1><p>Open Photos on the device, then drop pictures here. They are made screen-sized in this browser and sent straight to the device over your Wi-Fi.</p>
<div id="drop" tabindex="0" role="button"><b>Drop photos here</b>or choose them</div><input id="pick" type="file" accept="image/*" multiple hidden><div id="msg"></div><ul id="list"></ul><h2 id="haveh" hidden>On this Perch</h2><div id="have"></div></main>
<script>
const drop=document.getElementById("drop"),pick=document.getElementById("pick"),list=document.getElementById("list"),msg=document.getElementById("msg");let queue=[],busy=false,sent=0;const have=document.getElementById("have"),haveh=document.getElementById("haveh");
async function show(){let names=[];try{const r=await fetch("/photos/list");if(r.ok)names=await r.json()}catch(x){}haveh.hidden=!names.length;haveh.textContent="On this Perch ("+names.length+")";have.textContent="";for(const n of names){const f=document.createElement("figure"),im=new Image(),c=document.createElement("figcaption"),b=document.createElement("button");im.loading="lazy";im.alt="";im.src="/photos/thumb?name="+encodeURIComponent(n);im.onerror=()=>im.replaceWith(document.createElement("i"));c.textContent=n;c.title=n;b.textContent="Remove";b.onclick=async()=>{if(!b.classList.contains("sure")){b.classList.add("sure");b.textContent="Remove?";setTimeout(()=>{b.classList.remove("sure");b.textContent="Remove"},4000);return}b.disabled=true;try{const r=await fetch("/photos/remove",{method:"POST",body:new URLSearchParams({name:n})});if(!r.ok)throw new Error(await r.text());f.remove();show()}catch(x){b.disabled=false;b.classList.remove("sure");b.textContent=x.message=="Failed to fetch"?"Not reached":"Open Photos first"}};f.append(im,c,b);have.append(f)}}show();
drop.onclick=()=>pick.click();drop.onkeydown=e=>{if(e.key=="Enter"||e.key==" ")pick.click()};pick.onchange=()=>{add(pick.files);pick.value=""};
drop.ondragover=e=>{e.preventDefault();drop.classList.add("over")};drop.ondragleave=()=>drop.classList.remove("over");drop.ondrop=e=>{e.preventDefault();drop.classList.remove("over");add(e.dataTransfer.files)};
function add(files){for(const f of files){const li=document.createElement("li"),a=document.createElement("span"),b=document.createElement("span");a.textContent=f.name;b.textContent="Waiting";li.append(a,b);list.append(li);queue.push({f,b})}run()}
async function small(f){let im;try{im=await createImageBitmap(f,{imageOrientation:"from-image"})}catch(x){throw new Error("This browser cannot read it")}
const k=Math.min(1,800/Math.max(im.width,im.height)),c=document.createElement("canvas");c.width=Math.max(1,Math.round(im.width*k));c.height=Math.max(1,Math.round(im.height*k));
const g=c.getContext("2d");g.fillStyle="#fff";g.fillRect(0,0,c.width,c.height);g.imageSmoothingQuality="high";g.drawImage(im,0,0,c.width,c.height);
return new Promise((ok,no)=>c.toBlob(b=>b?ok(b):no(new Error("Could not be converted")),"image/jpeg",.88))}
async function run(){if(busy)return;busy=true;while(queue.length){const {f,b}=queue.shift();b.textContent="Sending";try{const blob=await small(f),name=f.name.replace(/\.[^.]*$/,"").replace(/[^A-Za-z0-9._-]+/g,"-").slice(0,36)||"photo";
const d=new FormData();d.append("photo",blob,name+".jpg");const r=await fetch("/photo",{method:"POST",body:d}),t=await r.text();if(!r.ok)throw new Error(t);b.textContent="Sent";b.className="ok";sent++}
catch(x){b.textContent=x.message=="Failed to fetch"?"Device not reached":x.message;b.className="bad"}msg.textContent=sent+(sent==1?" photo":" photos")+" sent"}busy=false;setTimeout(show,2500)}
</script></html>)HTML";
struct Upload { uint8_t *buf = nullptr; size_t len = 0; std::string name, raw, err; } up_;   // raw: the file name as sent
bool (*receiving)() = nullptr;   // set by the board: true while the device is showing a screen that takes photos
static constexpr size_t MAX_PHOTO = 1u << 20;
// ---- who may ask. The server is up whenever Wi-Fi is, so every route answers one question first: a request signed
// with the home key (sys/reqauth.h) is taken at any time; an unsigned one only while the Portal screen or Photos is
// open on the device, as before. Only /info and /auth/nonce answer anybody, and they say nothing private. A request
// that gets through keeps the device awake a few minutes; one that is turned away does not.
inline const char *methodName() { return web.method() == HTTP_POST ? "POST" : web.method() == HTTP_GET ? "GET" : "OTHER"; }
inline bool isSigned() { return web.header("X-Perch-Auth").length() > 0; }
inline bool openNow() { return pairing::showing || (receiving && receiving()); }
// 1: signed, and the signature is good. 0: not signed. -1: signed and refused, and the answer has been sent.
inline int signedBy(const std::string &name, const std::string &bodySha) {
  if (!isSigned()) return 0;
  switch (reqauth::check(web.header("X-Perch-Auth").c_str(), cloud::key, methodName(), web.uri().c_str(), name, bodySha)) {
    case reqauth::OK: servedAt = millis(); return 1;
    case reqauth::NO_KEY: web.send(401, "text/plain", "no-key: no home key is set on this Perch"); break;
    case reqauth::LOCKED: web.send(429, "text/plain", "locked: too many wrong signatures, wait a minute"); break;
    case reqauth::STALE: web.send(401, "text/plain", "nonce: that nonce is used or too old, ask for another"); break;
    default: web.send(401, "text/plain", "signature: the signature does not match"); Serial.println("web: a signed request was refused"); break;
  }
  return -1;
}
inline bool allowed(const std::string &name = "", const std::string &bodySha = "") {
  int by = signedBy(name, bodySha); if (by) return by > 0;
  if (openNow()) { servedAt = millis(); return true; }
  web.send(409, "text/plain", "closed: open Photos or the Portal on the device, or sign the request"); return false;
}
inline void photoChunk() {
  HTTPUpload &u = web.upload();
  if (u.status == UPLOAD_FILE_START) {
    free(up_.buf); up_.buf = nullptr; up_.len = 0; up_.err.clear(); up_.name.clear(); up_.raw = u.filename.c_str();
    for (char c : std::string(u.filename.c_str())) if (isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_') up_.name += c;
    if (up_.name.size() > 44) up_.name = up_.name.substr(up_.name.size() - 44);
    if (!photos::isPhoto(up_.name)) up_.err = "Only JPEG pictures are taken.";
    else if (!isSigned() && !openNow()) up_.err = "Open Photos on the device first.";   // a signed one is judged when all of it is here
    else if (!(up_.buf = (uint8_t *)ps_malloc(MAX_PHOTO))) up_.err = "The device is out of memory.";
  } else if (u.status == UPLOAD_FILE_WRITE && up_.err.empty()) {
    if (up_.len + u.currentSize > MAX_PHOTO) up_.err = "That picture is too large."; else { memcpy(up_.buf + up_.len, u.buf, u.currentSize); up_.len += u.currentSize; }
  } else if (u.status == UPLOAD_FILE_ABORTED) up_.err = "The upload was cut off.";
}
inline void photoDone() {
  if (up_.err.empty() && (up_.len < 100 || up_.buf[0] != 0xFF || up_.buf[1] != 0xD8)) up_.err = "That is not a JPEG picture.";
  if (isSigned()) {   // signed for this name and exactly these bytes, checked before anything is written
    if (up_.err.empty() && up_.raw != up_.name) up_.err = "That file name cannot be used: letters, digits, dot, dash and underscore, 44 at most.";
    if (signedBy(up_.raw, up_.buf ? reqauth::shaHex(up_.buf, up_.len) : "") < 0) { free(up_.buf); up_.buf = nullptr; return; }
  } else if (up_.err.empty()) servedAt = millis();
  if (up_.err.empty()) {
    if (filesReady) filesReady();
    hal::Storage *v = hal::board().card && hal::board().card->mount() ? hal::board().card : hal::board().storage;
    std::string dir = std::string(v->root()) + "/photos", path = dir + "/" + up_.name; mkdir(dir.c_str(), 0755);
    FILE *f = fopen((path + ".part").c_str(), "wb"); bool ok = f && fwrite(up_.buf, 1, up_.len, f) == up_.len; if (f) fclose(f);
    if (ok) { remove(path.c_str()); ok = !rename((path + ".part").c_str(), path.c_str()); } else remove((path + ".part").c_str());
    if (ok) { for (const char *e : {".pv", ".pt", ".vp", ".vl"}) remove((dir + "/.cache/" + up_.name + e).c_str()); photos::changed = true; }   // a picture of the same name is prepared afresh
    else up_.err = "The device could not save it. Is its storage full?";
    Serial.printf("photos: %s, %u bytes, %s\n", up_.name.c_str(), (unsigned)up_.len, ok ? "saved" : "NOT saved");
  }
  free(up_.buf); up_.buf = nullptr;
  if (up_.err.empty()) web.send(200, "text/plain", "saved"); else web.send(up_.err.compare(0, 4, "Open") ? 400 : 409, "text/plain", up_.err.c_str());
}
// what is on the device, for the photos page: the names, a thumbnail as a small grey BMP, and taking one off
inline void photoList() {
  if (!allowed()) return;
  if (filesReady) filesReady();
  std::string where, out = "["; std::vector<std::string> found; photos::find(where, found);
  for (auto &n : found) {
    if (out.size() > 1) out += ','; out += '"';
    for (unsigned char c : n) { if (c == '"' || c == '\\') { out += '\\'; out += (char)c; } else if (c >= 32) out += (char)c; }
    out += '"';
  }
  out += ']'; web.sendHeader("Cache-Control", "no-store"); web.send(200, "application/json", out.c_str());
}
inline bool photoName(std::string &name) { name = web.arg("name").c_str(); return photos::isPhoto(name) && name.find('/') == std::string::npos && name.find('\\') == std::string::npos && name.size() < 120; }
inline void photoThumb() {
  std::string name; bool good = photoName(name);
  if (!allowed(web.arg("name").c_str())) return;
  if (!good) { web.send(400, "text/plain", "no such photo"); return; }
  if (filesReady) filesReady();
  std::string where; std::vector<std::string> found; photos::find(where, found); std::vector<uint8_t> px; int w = 0, h = 0;
  if (where.empty() || photos::load(where + "/.cache/" + name + ".pt", px, w, h) != 1) { web.send(404, "text/plain", "not prepared yet"); return; }
  int stride = (w + 3) & ~3, off = 54 + 1024, size = off + stride * h; std::vector<uint8_t> b(size, 0);
  auto u32 = [&](int at, uint32_t v) { b[at] = v; b[at + 1] = v >> 8; b[at + 2] = v >> 16; b[at + 3] = v >> 24; };
  b[0] = 'B'; b[1] = 'M'; u32(2, size); u32(10, off); u32(14, 40); u32(18, w); u32(22, h); b[26] = 1; b[28] = 8; u32(34, stride * h); u32(46, 256);
  for (int i = 0; i < 256; i++) b[54 + i * 4] = b[55 + i * 4] = b[56 + i * 4] = i;
  for (int y = 0; y < h; y++) memcpy(&b[off + (size_t)(h - 1 - y) * stride], &px[(size_t)y * w], w);   // rows run bottom to top
  web.sendHeader("Cache-Control", "max-age=600"); web.send_P(200, "image/bmp", (const char *)b.data(), b.size());
}
inline void photoRemove() {
  std::string name; bool good = photoName(name);
  if (!allowed(web.arg("name").c_str())) return;
  if (!good) { web.send(400, "text/plain", "no such photo"); return; }
  if (filesReady) filesReady();
  std::string where; std::vector<std::string> found; photos::find(where, found);
  bool ok = !where.empty() && photos::eraseFile(where, name); if (ok) photos::changed = true;
  Serial.printf("photos: %s %s\n", name.c_str(), ok ? "removed" : "NOT removed");
  if (ok) web.send(200, "text/plain", "removed"); else web.send(404, "text/plain", "no such photo");
}
inline void portalStart() {
  if (!named) { named = MDNS.begin("perch-ink"); if (named) MDNS.addService("http", "tcp", 80); }
  if (named) { static bool told = false; if (!told) { told = true; MDNS.addService("perch", "tcp", 80); MDNS.addServiceTxt("perch", "tcp", "type", "epaper"); } }   // what an app looks for
  static bool routed = false; if (routed) { web.begin(); serving = true; Serial.println("web: up"); return; } routed = true;
  static const char *keep[] = {"X-Perch-Auth"}; web.collectHeaders(keep, 1);
  // the two that answer anybody: which Perch this is, and a nonce to sign with
  web.on("/info", HTTP_GET, [] {
    std::string j = std::string("{\"name\":") + cloud::jsonStr(store::get("name", "Perch Ink")) + ",\"type\":\"epaper\",\"firmware\":\"" + PERCH_VERSION + "\",\"host\":\"" + st.host + "\",\"auth\":\"perch-hmac-1\",\"key\":" + (cloud::key.empty() ? "false" : "true")
                  + ",\"fingerprint\":\"" + reqauth::fingerprint(cloud::key) + "\",\"open\":" + (openNow() ? "true" : "false") + "}";
    web.sendHeader("Cache-Control", "no-store"); web.send(200, "application/json", j.c_str());
  });
  web.on("/auth/nonce", HTTP_GET, [] { web.sendHeader("Cache-Control", "no-store"); if (reqauth::locked()) web.send(429, "text/plain", "locked: too many wrong signatures, wait a minute"); else web.send(200, "text/plain", reqauth::issue().c_str()); });
  web.on("/", HTTP_GET, [] { if (!allowed()) return; web.sendHeader("Cache-Control", "no-store"); web.send_P(200, "text/html", SETUP_PAGE); });
  web.on("/setup", HTTP_POST, [] {
    if (pairing::showing) servedAt = millis();
    std::string code; for (char c : web.arg("code")) if (isdigit((unsigned char)c)) code += c;
    std::string url = web.arg("url").c_str(), key = web.arg("key").c_str(), token; while (!url.empty() && (url.back() == '/' || url.back() == ' ')) url.pop_back();
    if (url.compare(0, 8, "https://") != 0 || key.size() < 24 || key.size() > 128) { web.send(400, "text/plain", "Enter an https address and a key of 24 to 128 characters."); return; }
    switch (pairing::tryPair(code, false, token)) {
      case pairing::CLOSED: web.send(409, "text/plain", "Open Settings, then Portal on the device first."); return;
      case pairing::LOCKED: web.send(429, "text/plain", "Too many wrong codes. Wait a minute."); return;
      case pairing::WRONG: web.send(403, "text/plain", "That is not the code on the device."); return;
      default: break;
    }
    pairing::forget(token);   // the code was only a check that the person holds the device: no browser stays paired
    if (!cloud::configure(url, key)) { web.send(400, "text/plain", "The device did not accept those values."); return; }
    Serial.println("setup: sync address and key saved from the setup page"); shelf::check(); ui::invalidate();
    web.send(200, "text/plain", "Saved. This Perch syncs your place and notes and collects books from your shelf.");
  });
  web.on("/photos", HTTP_GET, [] { if (!allowed()) return; web.sendHeader("Cache-Control", "no-store"); web.send_P(200, "text/html", PHOTOS_PAGE); });
  web.on("/photo", HTTP_POST, photoDone, photoChunk);
  web.on("/photos/list", HTTP_GET, photoList); web.on("/photos/thumb", HTTP_GET, photoThumb); web.on("/photos/remove", HTTP_POST, photoRemove);
  web.onNotFound([] { web.send(404, "text/plain", "not found"); });
  web.begin(); serving = true; Serial.println("web: up");
}
// from the main loop: true while the page was used lately, so the device stays awake for it
inline bool portal() {
  // Up whenever Wi-Fi is: listening costs nothing the radio is not already spending. What costs battery is staying
  // awake, so only a request that was let in, or the Portal screen being opened, holds sleep off, for five minutes.
  bool want = up();
  if (want && !serving) portalStart(); else if (!want && serving) { web.stop(); serving = false; Serial.println("web: down"); }
  static bool shown = false; if (pairing::showing != shown) { shown = pairing::showing; if (shown) servedAt = millis(); }
  if (serving) web.handleClient();
  return serving && servedAt && millis() - servedAt < 300000;
}

inline void setup(hal::Clock *clock) {
  // signatures are made with the chip's own library; `auth-test` over serial checks it against the published values
  reqauth::sha256 = [](const uint8_t *p, size_t n, uint8_t out[32]) { mbedtls_sha256(p, n, out, 0); };
  reqauth::hmac = [](const std::string &key, const std::string &msg, uint8_t out[32]) { mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const uint8_t *)key.data(), key.size(), (const uint8_t *)msg.data(), msg.size(), out); };
  snprintf(st.host, sizeof st.host, "perch-ink.local"); rtc = clock; network::connect = connect; network::forget = forget; network::rescan = rescan;
  radiosChanged = [] { begin(); if (!wanted) { st.wifi = false; ui::invalidate(); } };
  cloud::http = http; shelf::fetch = fetch; update::stream = stream; sp::load(); spotify::command = sp::command; begin();
}
// from the main loop; true when something the screens show has changed. A request holds the loop for a second or two,
// so they are made only while `quiet`: when nobody has touched the device for a moment.
inline bool service(bool quiet) {
  bool news = false, now = up();
  if (scanning) takeScan();
  if (now != wasUp) {
    wasUp = now; st.wifi = now; news = true;
    if (now) {
      snprintf(st.ssid, sizeof st.ssid, "%s", ::WiFi.SSID().c_str()); snprintf(st.ip, sizeof st.ip, "%s", ::WiFi.localIP().toString().c_str());
      Serial.printf("wifi: connected to %s, %s\n", st.ssid, st.ip); timeSynced = false; sntp_set_time_sync_notification_cb([](struct timeval *) { timeSynced = true; }); configTime(0, 0, "pool.ntp.org", "time.cloudflare.com"); timeSet = false; shelf::check(); manga::check(); articles::check(); widgets::check();
    } else Serial.println("wifi: disconnected");
  }
  if (!now && wanted && !scanning && millis() - triedAt > 30000) rescan();   // nothing joined: look again every half minute
  if (now && cities.state == 1) {   // a city search: someone is looking at "Searching", so it does not wait for a pause
    std::string out; int code = get(geo::url(cities.query, 6), out);
    if (code == 200) { geo::parse(out); cities.state = 2; } else cities.state = 3;
    Serial.printf("city search: \"%s\" -> %d, %d found\n", cities.query.c_str(), code, (int)cities.found.size()); ui::invalidate(); return news;
  }
  if (!now) update::offline();
  if (now && update::service()) { ui::invalidate(); return news; }   // someone is looking at Software update
  if (now && sp::service()) { ui::invalidate(); return news; }   // the remote does not wait for a pause in use: it is the use
  if (!now || !quiet) return news;
  if (millis() - statAt > 10000) { statAt = millis(); int r = ::WiFi.RSSI(); if (r != st.rssi) st.rssi = r; shelf::check(false); manga::check(); articles::check(); widgets::check(); }
  // The clock chip is set only once a time server has answered. The system clock alone is no proof of that: it
  // carries on through deep sleep on the chip's own rough oscillator, a percent or so out, and looks just as set.
  if (!timeSet && timeSynced) { time_t t = time(nullptr); if (t > 1700000000) { timeSet = true; if (rtc) rtc->set((uint32_t)t); Serial.printf("time: set from the network (%lu)\n", (unsigned long)t); news = true; } }
  // one request a pass, so the loop can look for a touch before the next: the book's place and notes first, then
  // the shelf, then manga, the weather last
  if (cloud::service(true)) {}
  else if (!fontpack::want.empty()) { fontpack::service(); news = true; }   // a font pack someone is waiting for, before the shelf
  else if (widgets::want) { widgets::service(); if (!widgets::err.empty()) Serial.printf("widgets: %s\n", widgets::err.c_str()); if (widgets::changed) { widgets::changed = false; news = true; } }   // small, and Home may be showing them
  else if (shelf::want) shelf::service();
  else if (manga::want) { manga::service(); if (manga::changed) { manga::changed = false; news = true; } }   // what is shown of it is drawn again
  else if (articles::want) { articles::service(); if (articles::changed) news = true; }   // the screen showing them clears the mark when it draws again
  else if (!wxTried || wxStale || wxCity != cfg.city || millis() - wxAt > (wx.valid ? 30 * 60000UL : 60000UL)) { if (weather()) news = true; }
  if (cloud::pullDone || cloud::notesDone || shelf::changed) news = true;
  return news;
}

}  // namespace net
