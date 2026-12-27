#pragma once
// Screens under Settings: Battery, Storage, About and, from About, Software update.
#include "../ui/ui.h"
#include "book.h"
#include "../sys/pairing.h"
#include "../sys/sync.h"
#include "../sys/update.h"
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

inline std::string shortVersion(std::string v) { while (v.size() > 2 && v.compare(v.size() - 2, 2, ".0") == 0 && v.find('.') != v.size() - 2) v.resize(v.size() - 2); return v; }   // 0.10.0 is 0.10

// Software update, as designed on Design v2: one set of places whose words change with update::state. Opening it asks
// the service; Install does the rest (sys/update.h). Progress is ten blocks, so the glass is redrawn once every tenth.
struct Update : Screen {
  int tenths = -1;   // blocks inked when last drawn
  Rect act() const { return portrait() ? Rect{24, 696, 432, 64} : Rect{24, 376, 352, 64}; }
  void enter() override { if (update::state != update::AVAILABLE && update::why != update::WENT_BACK) update::check(); }
  void onBack() override { if (update::state == update::PROBLEM) update::set(update::offer.build > update::thisBuild ? update::AVAILABLE : update::IDLE); }   // said; not again when it is next opened
  static std::string checkedWords() {
    uint32_t now = 0; hal::Clock *c = hal::board().clock; if (!update::checkedAt || !c || !c->now(now)) return "Never";
    int64_t off = atoi(store::get("tz", "330").c_str()) * 60; time_t t = update::checkedAt + off, n = now + off; struct tm g; gmtime_r(&t, &g); char b[32];
    int days = (int)(n / 86400 - t / 86400); static const char *const M[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (days > 1 || days < 0) { snprintf(b, sizeof b, "%d %s", g.tm_mday, M[g.tm_mon]); return b; }
    if (cfg.h24) snprintf(b, sizeof b, "%s, %02d:%02d", days ? "Yesterday" : "Today", g.tm_hour, g.tm_min);
    else snprintf(b, sizeof b, "%s, %d:%02d %s", days ? "Yesterday" : "Today", g.tm_hour % 12 ? g.tm_hour % 12 : 12, g.tm_min, g.tm_hour < 12 ? "am" : "pm");
    return b;
  }
  bool behind() const { return update::state == update::INSTALLING && update::percent() / 10 != tenths; }   // another tenth has arrived
  void draw() override {
    using namespace update; bool p = portrait(); const Offer &o = offer; char b[40];
    cv.clear(); statusBar(); navHeader("Software update");
    bool fresh = o.build > thisBuild, going = state == INSTALLING || state == RESTARTING; int x = p ? 24 : 408, w = p ? 432 : 368;
    std::string ver = shortVersion(fresh ? o.version : std::string(PERCH_VERSION));
    caption(24, 136, going ? ("INSTALLING " + ver).c_str() : fresh ? "NEW VERSION" : "INSTALLED");
    if (going) {
      tenths = state == RESTARTING ? 10 : percent() / 10; snprintf(b, sizeof b, "%d%%", tenths * 10); text(F84X, 24, 196, b, LEFT, BLACK, -3);
      int bw = p ? 36 : 28, step = p ? 44 : 36; for (int i = 0; i < 10; i++) { if (i < tenths) fillRound(24 + i * step, 254, bw, 36, 4); else outline(24 + i * step, 254, bw, 36, 4); }
    } else {
      text(F84X, 24, 196, ver, LEFT, BLACK, -3);
      if (fresh) { snprintf(b, sizeof b, "%.1f MB", o.size / 1048576.0); icon(IC24, 36, 272, IC_DOWNLOAD); text(F24S, 56, 272, b); }
      else if (state == CURRENT) { icon(IC24, 36, 272, IC_CHECK); text(F24S, 56, 272, justUpdated ? "Updated" : "Up to date"); }
    }
    const char *said = nullptr;
    if (going) said = "Keep Perch on.\nIt restarts by itself.";
    else if (state == PROBLEM) switch (why) {
      case NO_WIFI: said = "No Wi-Fi"; break;
      case BATTERY: said = "Charge to 30% or plug in first."; break;
      case WENT_BACK: said = "The update didn\xE2\x80\x99t start, so the previous version is back."; break;
      case NO_ANSWER: said = "Couldn\xE2\x80\x99t check.\nTry again later."; break;
      default: said = "The download stopped."; break;
    }
    if (said) {   // each sentence from the start of a line
      int y = p ? 343 : 139; std::string s = said, l[3];
      for (size_t i = 0; i <= s.size();) { size_t e = s.find('\n', i); if (e == std::string::npos) e = s.size(); int n = wrap(F24S, s.substr(i, e - i), w, 3, l); for (int k = 0; k < n; k++, y += 30) text(F24S, x, y, l[k]); i = e + 1; }
    } else if (fresh) {
      if (!o.notes.empty()) caption(x, p ? 340 : 136, "WHAT\xE2\x80\x99S NEW");
      int y = p ? 384 : 180; for (auto &n : o.notes) { cv.fillCircle(x + 3, y, 3, BLACK); text(F24, x + 16, y, fit(F24, n, w - 16)); y += 36; }
      text(F22, x, p ? 627 : 393, "Takes about 3 minutes."); text(F22, x, p ? 657 : 423, "Your books and settings stay.");
    } else {
      kv(x, p ? 328 : 124, w, 64, "Last checked", checkedWords(), false); snprintf(b, sizeof b, "%u", (unsigned)thisBuild); kv(x, p ? 392 : 188, w, 64, "Build", b, true);
    }
    if (going) return;
    if (state == CHECKING) button(act(), "Checking\xE2\x80\xA6", false); else if (state == PROBLEM) button(act(), "Try again", true);
    else if (fresh) button(act(), "Install", true); else button(act(), "Check now", false);
  }
  bool onEvent(const Event &e) override {
    if (e.type != Ev::Tap || !inside(act(), e.x, e.y) || update::busy()) return false;
    if (update::state == update::PROBLEM) update::retry(); else if (update::offer.build > update::thisBuild) update::install(); else update::check();
    invalidate(); return true;
  }
} updateScreen;

struct About : Screen {
  static Rect row(int i) { return portrait() ? Rect{24, 116 + i * 64, 432, 64} : Rect{i < 5 ? 24 : 416, 124 + (i % 5) * 64, 360, 64}; }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tap && update::supported() && inside(row(1), e.x, e.y)) { push(&updateScreen); return true; }
    return false;
  }
  void draw() override {
    bool p = portrait(); hal::Board &b = hal::board(); char s[48]; uint64_t used = 0, total = 0;
    cv.clear(); statusBar(); navHeader("About");
    std::string v[10]; static const char *const K[10] = {"Name", "Version", "Board", "Wi-Fi", "IP", "Signal", "Location", "Battery", "Sensor", "Books"};
    v[0] = store::get("name", "Perch Ink"); v[1] = shortVersion(PERCH_VERSION) + " (" + std::to_string(update::thisBuild) + ")"; v[2] = b.name; v[3] = st.wifi ? st.ssid : "Off"; v[4] = st.wifi ? st.ip : "-";   // the name is this device's own, given in the phone app
    snprintf(s, sizeof s, "%d dBm", st.rssi); v[5] = st.wifi ? s : "-"; v[6] = cfg.city;
    snprintf(s, sizeof s, "%d.%02d V · %d%%", st.batMv / 1000, st.batMv % 1000 / 10, st.batPct); v[7] = s;
    if (st.envValid) { snprintf(s, sizeof s, "%.1f° · %d%%", st.inTemp, (int)(st.inHum + 0.5f)); v[8] = s; } else v[8] = "None";
    hal::Storage *vol = b.card ? b.card : b.storage; if (vol && vol->usage(used, total)) v[9] = std::string(b.card ? "SD · " : "Flash · ") + bytes(total - used) + " free";
    for (int i = 0; i < 10; i++) {
      Rect r = row(i); bool last = p ? i == 9 : i % 5 == 4, opens = i == 1 && update::supported();   // Version leads to Software update
      kv(r.x, r.y, r.w - (opens ? 32 : 0), r.h, K[i], v[i], true); if (opens) icon(IC24, r.x + r.w - 12, r.y + 32, IC_CHEVRON_RIGHT);
      if (!last) rule(r.x, r.y + r.h - 1, r.w);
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
