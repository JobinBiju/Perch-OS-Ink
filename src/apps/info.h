#pragma once
// Read-only screens under Settings: Battery, Storage and About.
#include "../ui/ui.h"
#include "book.h"
#include "../sys/pairing.h"
#include "../sys/sync.h"
#include "../gfx/qr.h"

namespace info {
using namespace ui;

inline std::string bytes(uint64_t b) {
  char s[24];
  if (b >= (1ull << 30)) snprintf(s, sizeof s, "%.1f GB", b / 1073741824.0); else if (b >= (1ull << 20)) snprintf(s, sizeof s, "%.0f MB", b / 1048576.0); else snprintf(s, sizeof s, "%u KB", (unsigned)(b / 1024));
  return s;
}
// label left, value right in semibold, 24 px, with a hairline under all but the last
inline void kv(int x, int y, int w, int h, const char *k, const std::string &v, bool last) {
  int kw = text(F24, x, y + h / 2, k); text(F24S, x + w, y + h / 2, fit(F24S, v, w - kw - 16), RIGHT);
  if (!last) rule(x, y + h - 1, w);
}
inline void paragraph(int x, int y, int w, const char *s) { std::string l[4]; int n = wrap(F22, s, w, 4, l); for (int i = 0; i < n; i++) text(F22, x, y + 15 + i * 30, l[i]); }

struct Battery : Screen {
  void draw() override {
    bool p = portrait(); int w = p ? 432 : 352, top = p ? 136 : 140; char b[40];
    cv.clear(); statusBar(); navHeader("Battery");
    snprintf(b, sizeof b, "%d%%", st.batPct); text(p && st.batPct < 100 ? F104X : F84X, 24, top + 52, b, LEFT, BLACK, -3);   // three digits in the smaller size: at the larger they ran into the state beside them
    const char *state = !st.external ? "On battery" : st.batPct >= 100 ? "Full" : st.charging ? "Charging" : "Plugged in";   // at 100 the charger is only topping up: that is full to a person
    int tw = width(F22S, state), pw = (st.external ? 12 + 22 + 6 : 16) + tw + 16, px = 24 + w - pw;
    outline(px, top + 30, pw, 44, 22); if (st.external) icon(IC22, px + 23, top + 52, IC_ZAP);
    text(F22S, px + pw - 16, top + 52, state, RIGHT);
    int by = p ? 260 : 264, lit = (st.batPct + 5) / 10;   // ten level blocks
    for (int i = 0, sw = (w - 72) / 10; i < 10; i++) { int x0 = 24 + i * (sw + 8); if (i < lit) fillRound(x0, by, sw, 36, 4); else outline(x0, by, sw, 36, 4); }
    int rx = p ? 24 : 408, ry = p ? 320 : 128, rw = p ? 432 : 368, rh = p ? 72 : 76;
    snprintf(b, sizeof b, "%d.%02d V", st.batMv / 1000, st.batMv % 1000 / 10); kv(rx, ry, rw, rh, "Voltage", b, false);
    snprintf(b, sizeof b, "%+d mV in 5 min", st.trendMv); kv(rx, ry + rh, rw, rh, "Trend", b, false);
    snprintf(b, sizeof b, "%d to %d%% in %d:%02d", st.bootPct, st.batPct, st.upMin / 60, st.upMin % 60); kv(rx, ry + 2 * rh, rw, rh, "Since boot", b, false);
    kv(rx, ry + 3 * rh, rw, rh, "Power", st.external ? "USB" : "Battery", true);
    paragraph(24, p ? 632 : 328, w, "The level comes from the battery's fuel gauge, so it stays true while charging.");
  }
} batteryScreen;

struct Storage : Screen {
  void volume(const Rect &r, const char *name, hal::Storage *v, bool active, bool internal) {
    uint64_t used = 0, total = 0; bool ok = v && v->mount() && v->usage(used, total); card(r);
    int cy = r.y + 40; icon(IC36, r.x + 40, cy, IC_HARD_DRIVE); text(F28S, r.x + 72, cy, name);
    if (active) { int tw = width(F20S, "ACTIVE", 1), pw = tw + 24; fillRound(r.x + r.w - 22 - pw, cy - 16, pw, 32, 16); text(F20S, r.x + r.w - 22 - pw / 2, cy, "ACTIVE", CENTER, WHITE, 1); }
    bar(r.x + 22, r.y + r.h / 2, r.w - 44, total ? (int)(used * 100 / total) : 0, 12);
    std::string u = !ok ? "Not available" : internal ? bytes(used) + " used · " + bytes(total) + " for books" : bytes(used) + " used of " + bytes(total);
    text(F22, r.x + 22, r.y + r.h - 36, fit(F22, u, r.w - 44));
  }
  void draw() override {
    bool p = portrait(); hal::Board &b = hal::board(); int h = p ? 164 : 200;
    cv.clear(); statusBar(); navHeader("Storage");
    Rect a = {24, 132, p ? 432 : 368, h}, c = p ? Rect{24, 312, 432, h} : Rect{408, 132, 368, h};
    if (b.card) { volume(a, "SD card", b.card, true, false); volume(c, "Internal flash", b.storage, false, true); }
    else volume(a, "Internal flash", b.storage, true, true);
    paragraph(24, p ? (b.card ? 500 : 320) : 356, W() - 48, "Books and portal uploads are saved to the active volume.");
  }
} storageScreen;

struct About : Screen {
  void draw() override {
    bool p = portrait(); hal::Board &b = hal::board(); char s[48]; uint64_t used = 0, total = 0;
    cv.clear(); statusBar(); navHeader("About");
    std::string v[10]; static const char *const K[10] = {"Name", "Board", "Display", "Wi-Fi", "IP", "Signal", "Location", "Battery", "Sensor", "Books"};
    v[0] = store::get("name", "Perch Ink"); v[1] = b.name; v[2] = "800 × 480 · 4 greys"; v[3] = st.wifi ? st.ssid : "Off"; v[4] = st.wifi ? st.ip : "-";   // the name is this device's own, given in the phone app
    snprintf(s, sizeof s, "%d dBm", st.rssi); v[5] = st.wifi ? s : "-"; v[6] = cfg.city;
    snprintf(s, sizeof s, "%d.%02d V · %d%%", st.batMv / 1000, st.batMv % 1000 / 10, st.batPct); v[7] = s;
    if (st.envValid) { snprintf(s, sizeof s, "%.1f° · %d%%", st.inTemp, (int)(st.inHum + 0.5f)); v[8] = s; } else v[8] = "None";
    hal::Storage *vol = b.card ? b.card : b.storage; if (vol && vol->usage(used, total)) v[9] = std::string(b.card ? "SD · " : "Flash · ") + bytes(total - used) + " free";
    for (int i = 0; i < 10; i++) {
      if (p) kv(24, 116 + i * 64, 432, 64, K[i], v[i], i == 9);
      else kv(i < 5 ? 24 : 416, 124 + (i % 5) * 64, 360, 64, K[i], v[i], i % 5 == 4);
    }
  }
} aboutScreen;

// Connect the Perch app: a QR code the phone app scans to join this home, in place of typing the sync address and the
// home key. The code holds the key, so it is here only, a tap away from the Portal screen, and gone when the screen is
// left. It is drawn dark on light whatever the mode (a scanner may not read it the other way round) and shown by a
// full refresh, so nothing left on the glass gets in a scanner's way.
struct Connect : Screen {
  void enter() override { refresher.forceFull = true; }
  void draw() override {
    bool p = portrait(); cv.clear(); statusBar(); navHeader("Connect the app");
    qr::Code q; std::string link = cloud::invite();
    if (link.empty() || !qr::encode(link, q)) {
      text(F28S, W() / 2, H() / 2 - 8, "Set up cloud sync first", CENTER); std::string l[3]; int n = wrap(F22, "Open the address on the Portal screen in a browser and enter your sync details there.", W() - 96, 3, l);
      for (int i = 0; i < n; i++) text(F22, W() / 2, H() / 2 + 32 + i * 30, l[i], CENTER);
      return;
    }
    int room = p ? 432 : H() - 112 - 16, px = room / (q.size + 8); if (px > 6) px = 6;   // four modules of quiet all round
    int side = (q.size + 8) * px, x0 = p ? (W() - side) / 2 : 24, y0 = p ? 128 : 112 + (H() - 112 - side) / 2;
    Ink paper = cfg.dark ? BLACK : WHITE, ink = cfg.dark ? WHITE : BLACK;   // turned over on the way out in dark mode: this keeps the code dark on light
    fill(x0, y0, side, side, paper);
    for (int y = 0; y < q.size; y++) for (int x = 0; x < q.size; x++) if (q.at(x, y)) fill(x0 + (x + 4) * px, y0 + (y + 4) * px, px, px, ink);
    int tx = p ? 24 : x0 + side + 32, tw = W() - tx - 24, ty = p ? y0 + side + 36 : 152; std::string l[4];
    text(F24S, p ? W() / 2 : tx, ty, "Scan with Perch on your iPhone", p ? CENTER : LEFT); ty += 44;
    int n = wrap(F22, "This code holds your home key. Show it only to your own phone.", tw, 4, l);
    for (int i = 0; i < n; i++) text(F22, p ? W() / 2 : tx, ty + i * 30, l[i], p ? CENTER : LEFT);
  }
} connectScreen;

// Portal: where to browse to, and the code a new browser must type to pair. Codes are only accepted while this is open.
struct Portal : Screen {
  void enter() override { pairing::showing = true; pairing::tick(); }
  // portrait: address card, the code in the middle, paired browsers at the foot. Landscape: address and paired browsers
  // on the left, the code on the right. The code changes once a minute, which is one small partial refresh.
  Rect unpair() { return portrait() ? Rect{W() - 24 - 184, H() - 104, 184, 64} : Rect{24, 376, 184, 64}; }
  Rect app() { return portrait() ? Rect{24, 560, 432, 64} : Rect{24, 248, 368, 64}; }   // to the code the phone app scans
  void draw() override {
    bool p = portrait(); char c[8], b[32];
    cv.clear(); statusBar(); navHeader("Portal");
    Rect u = {24, 132, p ? W() - 48 : 368, 96}; card(u);
    if (!st.wifi) text(F24S, u.x + 24, u.y + 48, "Connect Wi-Fi first");
    else { text(F28S, u.x + 24, u.y + 34, fit(F28S, std::string("http://") + st.host, u.w - 48)); text(F22, u.x + 24, u.y + 66, std::string("or http://") + st.ip); }
    int cx = p ? W() / 2 : 600, cy = p ? 412 : 272;
    snprintf(c, sizeof c, "%03lu %03lu", (unsigned long)(pairing::code / 1000), (unsigned long)(pairing::code % 1000));
    caption(cx, cy - 76, "PAIRING CODE", CENTER);
    text(p ? F84X : F72X, cx, cy, c, CENTER, BLACK, 2);
    text(F22, cx, cy + 68, "Type it on the portal page", CENTER); text(F22, cx, cy + 98, "A new code every minute", CENTER);
    int n = pairing::count(); snprintf(b, sizeof b, n == 1 ? "%d browser paired" : "%d browsers paired", n);
    if (p) { rule(24, H() - 128, W() - 48); text(F24, 24, H() - 72, b); }
    else text(F24, 24, 344, b);
    if (n) button(unpair(), "Unpair all", false, F22S);
    button(app(), "Connect the Perch app", false, F22S);
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick) { pairing::tick(); return false; }
    if (e.type == Ev::Tap && pairing::count() && inside(unpair(), e.x, e.y)) { pairing::forgetAll(); invalidate(); return true; }
    if (e.type == Ev::Tap && inside(app(), e.x, e.y)) { push(&connectScreen); return true; }
    return false;
  }
  void onBack() override { pairing::showing = false; }
} portalScreen;

}  // namespace info
