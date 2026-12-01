#pragma once
// The Sticky's network service: Wi-Fi from the Settings screen, the time from NTP into the clock chip, and the HTTPS
// behind cloud sync and the cloud shelf. Everything runs from the main loop, so a request holds the screen while it
// lasts (a second or two); a download is one file a pass. The network's name and password are kept with the settings.
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>
#include "../../apps/network.h"
#include "../../sys/shelf.h"

namespace net {

bool wanted = false, wasUp = false, timeSet = false; uint32_t beganAt = 0, scanAt = 0, statAt = 0; bool scanning = false;
hal::Clock *rtc = nullptr;

inline bool up() { return ::WiFi.status() == WL_CONNECTED; }
inline void begin() {   // connect to the remembered network, if the radio is allowed
  std::string ssid = store::get("wssid"), pass = store::get("wpass");
  wanted = cfg.wifiOn && !cfg.airplane && !ssid.empty();
  if (!wanted) { ::WiFi.disconnect(true); ::WiFi.mode(WIFI_OFF); return; }
  ::WiFi.mode(WIFI_STA); ::WiFi.setAutoReconnect(true); ::WiFi.begin(ssid.c_str(), pass.c_str()); beganAt = millis();
  Serial.printf("wifi: joining %s\n", ssid.c_str());
}
inline void connect(const std::string &ssid, const std::string &pass) {
  if (!pass.empty() || ssid != store::get("wssid")) { store::set("wssid", ssid); store::set("wpass", pass); store::save(); }   // an empty password for the saved network keeps the saved one
  cfg.wifiOn = true; begin();
}
inline void forget() { store::set("wssid", ""); store::set("wpass", ""); store::save(); ::WiFi.disconnect(true); st.wifi = false; st.ssid[0] = 0; st.ip[0] = 0; wanted = false; }
inline void rescan() { if (cfg.airplane || !cfg.wifiOn) return; ::WiFi.mode(WIFI_STA); ::WiFi.scanNetworks(true); scanning = true; scanAt = millis(); }
inline void takeScan() {
  int n = ::WiFi.scanComplete(); if (n == WIFI_SCAN_RUNNING && millis() - scanAt < 15000) return;
  scanning = false; if (n < 0) return;
  std::string saved = store::get("wssid"); networks.clear();
  for (int i = 0; i < n && networks.size() < 20; i++) {
    std::string s = ::WiFi.SSID(i).c_str(); if (s.empty()) continue;
    bool dup = false; for (auto &x : networks) if (x.ssid == s) dup = true; if (dup) continue;   // one row a name, the strongest first
    struct Network w; w.ssid = s; w.rssi = ::WiFi.RSSI(i); w.secured = ::WiFi.encryptionType(i) != WIFI_AUTH_OPEN; w.saved = s == saved; networks.push_back(w);
  }
  ::WiFi.scanDelete(); ui::invalidate();
}

// one HTTPS request with the home key; the certificate is not checked, as on the LCD Perch
inline int http(const char *method, const std::string &url, const std::string &key, const std::string &body, std::string &out) {
  if (!up()) return -1;
  WiFiClientSecure c; c.setInsecure(); HTTPClient h; h.setTimeout(8000); h.setConnectTimeout(8000);
  if (!h.begin(c, url.c_str())) return -1;
  h.addHeader("Authorization", ("Bearer " + key).c_str()); if (!body.empty()) h.addHeader("Content-Type", "application/json");
  uint32_t t0 = millis(); int code = h.sendRequest(method, (uint8_t *)body.data(), body.size()); if (code > 0) out = h.getString().c_str();
  h.end(); Serial.printf("net: %s %s -> %d in %lu ms\n", method, url.substr(url.find("/v1/")).c_str(), code, (unsigned long)(millis() - t0)); return code;
}
// GET into a file, a block at a time
inline int fetch(const std::string &url, const std::string &key, const std::string &path) {
  if (!up()) return -1;
  WiFiClientSecure c; c.setInsecure(); HTTPClient h; h.setTimeout(15000); h.setConnectTimeout(8000);
  if (!h.begin(c, url.c_str())) return -1;
  h.addHeader("Authorization", ("Bearer " + key).c_str());
  uint32_t t0 = millis(); int code = h.GET(); size_t got = 0;
  if (code == 200) {
    FILE *f = fopen(path.c_str(), "wb"); if (!f) { h.end(); return -2; }
    WiFiClient *s = h.getStreamPtr(); int left = h.getSize(); const size_t BUF = 16384; uint8_t *buf = (uint8_t *)ps_malloc(BUF); uint32_t idle = millis();
    if (!buf) { fclose(f); h.end(); return -4; }
    ::WiFi.setSleep(false);   // the radio's power saving costs most of the speed; off for the length of the download
    while (h.connected() && (left > 0 || left == -1) && millis() - idle < 15000) {
      size_t n = s->available(); if (!n) { delay(1); continue; }
      n = s->read(buf, n > BUF ? BUF : n); if ((int)n <= 0) continue;
      if (fwrite(buf, 1, n, f) != n) { code = -3; break; }
      got += n; if (left > 0) left -= n; idle = millis();
    }
    fclose(f); free(buf); ::WiFi.setSleep(true);
  }
  h.end(); Serial.printf("net: fetch %s -> %d, %u bytes in %lu ms\n", url.substr(url.find("/v1/")).c_str(), code, (unsigned)got, (unsigned long)(millis() - t0)); return code;
}

inline void setup(hal::Clock *clock) {
  rtc = clock; network::connect = connect; network::forget = forget; network::rescan = rescan;
  radiosChanged = [] { begin(); if (!wanted) { st.wifi = false; ui::invalidate(); } };
  cloud::http = http; shelf::fetch = fetch; begin();
}
// from the main loop; true when something the screens show has changed
inline bool service() {
  bool news = false, now = up();
  if (scanning) takeScan();
  if (now != wasUp) {
    wasUp = now; st.wifi = now; news = true;
    if (now) {
      snprintf(st.ssid, sizeof st.ssid, "%s", ::WiFi.SSID().c_str()); snprintf(st.ip, sizeof st.ip, "%s", ::WiFi.localIP().toString().c_str());
      Serial.printf("wifi: connected to %s, %s\n", st.ssid, st.ip); configTime(0, 0, "pool.ntp.org", "time.cloudflare.com"); timeSet = false; shelf::check();
    } else Serial.println("wifi: disconnected");
  }
  if (!now) return news;
  if (millis() - statAt > 10000) { statAt = millis(); int r = ::WiFi.RSSI(); if (r != st.rssi) st.rssi = r; shelf::check(false); }
  if (!timeSet) { time_t t = time(nullptr); if (t > 1700000000) { timeSet = true; if (rtc) rtc->set((uint32_t)t); Serial.printf("time: set from the network (%lu)\n", (unsigned long)t); news = true; } }
  cloud::service(); shelf::service();
  if (cloud::pullDone || cloud::notesDone || shelf::changed) news = true;
  return news;
}

}  // namespace net
