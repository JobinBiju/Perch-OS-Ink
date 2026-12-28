// Desktop simulator: the same UI code as the device, driven by a script of commands and a "panel" that keeps the
// image the glass would hold. It starts on Home; each argument is one command, run in order:
//   tap:x,y  long:x,y        touch, in pixels of the screen as it is held
//   touch:x0,y0,x1,y1,ms     a finger down at x0,y0 for ms milliseconds, moved to x1,y1 and lifted
//   swipe:left|right|up|down   from the middle of the screen
//   swipe:back               from the left edge to the right: back, on every screen
//   swipe:home               up from the bottom edge: Home's first screenful, from every screen
//   open:photos              the Photos grid
//   open:connect             the code the Perch app scans (with -sync); invite prints what it says
//   splash                   the startup screen
//   auth:<key>               signed requests (sys/reqauth.h) with that made-up key: prints the checks tests/screens.sh reads
//   work[:n]                 the top screen's slow work (preparing photos): n pieces, or all of it
//   pull                     swipe down from the status bar: the control centre
//   key:prev|next|select     keylong:...
//   tick[:n]                 n minutes pass
//   shelf                    check the cloud shelf now, as opening the library does
//   rot:n                    the device is turned to rotation n (0..3), as the IMU would report
//   open:settings|books      jump to a screen
//   shot:file.png            save what the glass shows, as the device is held
//   expect:fast|text|full|grey|none   fail unless the previous command caused exactly that refresh
//   log                      print every refresh
//   tilt:next|prev           a deliberate flick of the wrist (right or left edge dips 28 degrees and comes back in 0.5 s)
//   tilt:slow|hold|far|small|shake|touch   motions that must not turn a page: a slow lean, a held tilt, setting it down,
//                            a small flick, walking about, a flick during a touch
//   sleep                    show the sleep screen, as the power code does before deep sleep; any touch or key wakes
//   word:x,y                 print the word under a point of the page
//   define:word              print the dictionary headword a word is found under
//   articles                 print every source and its posts (a source marked " (gone)" or " (failed)"); articlesage, articleshub, articleslatest, articlesscreen, article and
//                            last print the hub's words, the Latest list, the screen on top, the open post, Home's card
//   articlescheck|articlesrecheck   a pass over the followed sources now; articlesask:<post> articleskeep:<post>
//   widgets, widgetscheck    print what Home's widgets say; ask the service for them now
//   book                     print the open book's place: chapter, page, text size, typeface, offset, percent, and the library size
// Options, before any command:
//   -root <dir>   the internal volume (default sim-data/flash); books are read from <dir>/books
//   -card <dir>   a microSD card is inserted, with this content
//   -keep         settings and reading places are saved to <root>/perch.cfg and loaded from it
//   -cloud <dir>  cloud sync is on, with <dir> standing in for the Worker: one <book file name>.json per book holding
//                 the newest position, newer wins as in the LCD Perch's cloud/
//   -sync <url> <key>   cloud sync against a real Worker, through curl (use a throwaway key of 24+ characters)
//   -serve <png>  after the arguments, read one command per line from standard input; after each, save the glass
//                 to <png> and print "ok <refresh> <width> <height> <rotation>" or "err <why>". tools/simview.py drives this.
// Touches and keys go through the real gesture recogniser, and partial refreshes update only their area.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdexcept>
#include <string>
#include <vector>
#include <map>
#include "../../ui/ui.h"
#include "../../ui/control.h"
#include "../../apps/home.h"
#include "../../apps/settings.h"
#include "../../apps/reader.h"
#include "../../apps/info.h"
#include "../../apps/network.h"
#include "../../apps/weather.h"
#include "../../apps/spotify.h"
#include "../../apps/sleep.h"
#include "../../sys/tilt.h"
#include "../../apps/photos.h"
#include "../../apps/manga.h"
#include "../../apps/articles.h"
#include "../../apps/games.h"
#include "../../apps/games_word.h"
#include "../../apps/games_mines.h"
#include "../../apps/games_sudoku.h"
#include "../../apps/games_solitaire.h"
#include "../../apps/splash.h"
#include "../../sys/reqauth.h"
#include "../../sys/update.h"
#include "../../sys/manga.h"
#include <math.h>
#include <zlib.h>

// ---- minimal PNG writer: 8-bit greyscale, stored (uncompressed) deflate blocks ----
static uint32_t crcTable[256];
static uint32_t pngCrc(uint32_t c, const uint8_t *p, size_t n) {
  if (!crcTable[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320u ^ (k >> 1) : k >> 1; crcTable[i] = k; }
  c = ~c; while (n--) c = crcTable[(c ^ *p++) & 0xFF] ^ (c >> 8); return ~c;
}
static void chunk(FILE *f, const char *type, const std::vector<uint8_t> &d) {
  uint8_t len[4] = {(uint8_t)(d.size() >> 24), (uint8_t)(d.size() >> 16), (uint8_t)(d.size() >> 8), (uint8_t)d.size()};
  fwrite(len, 1, 4, f); fwrite(type, 1, 4, f); if (!d.empty()) fwrite(d.data(), 1, d.size(), f);
  uint32_t c = pngCrc(pngCrc(0, (const uint8_t *)type, 4), d.data(), d.size());
  uint8_t cb[4] = {(uint8_t)(c >> 24), (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c}; fwrite(cb, 1, 4, f);
}
static bool writePng(const char *path, int w, int h, const std::vector<uint8_t> &grey) {
  FILE *f = fopen(path, "wb"); if (!f) return false;
  fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
  std::vector<uint8_t> ihdr = {(uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w, (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h, 8, 0, 0, 0, 0};
  chunk(f, "IHDR", ihdr);
  std::vector<uint8_t> raw; raw.reserve((w + 1) * h);
  for (int y = 0; y < h; y++) { raw.push_back(0); raw.insert(raw.end(), grey.begin() + y * w, grey.begin() + (y + 1) * w); }
  std::vector<uint8_t> z = {0x78, 0x01}; uint32_t a = 1, b = 0;
  for (size_t i = 0; i < raw.size(); i += 65535) {
    size_t n = raw.size() - i < 65535 ? raw.size() - i : 65535;
    z.push_back(i + n == raw.size()); z.push_back(n & 0xFF); z.push_back(n >> 8); z.push_back(~n & 0xFF); z.push_back((~n >> 8) & 0xFF);
    z.insert(z.end(), raw.begin() + i, raw.begin() + i + n);
  }
  for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
  uint32_t ad = (b << 16) | a; z.push_back(ad >> 24); z.push_back(ad >> 16); z.push_back(ad >> 8); z.push_back(ad);
  chunk(f, "IDAT", z); chunk(f, "IEND", {});
  return fclose(f) == 0;
}

// ---- the simulated board: a Sticky's parts list, with only the panel doing anything yet ----
static const char *const MODE[] = {"fast", "text", "full", "grey"};
struct SimPanel : hal::Panel {
  uint8_t glass[Canvas::PW * Canvas::PH];   // level 0..3 per pixel, panel-native
  int held = 0, count = 0; const char *last = "none"; bool log = false;
  bool begin() override { memset(glass, 3, sizeof glass); return true; }
  void sleep() override {}
  // As the Sticky: a new page goes out in its one-pass text waveform, which shows letter edges (the two middle levels)
  // as its one grey, and so does a full refresh, which the Sticky follows with a text pass. A mono update shows two levels, but leaves grey alone where an edge stays an edge.
  void refresh(const uint8_t *fb, Rect a, hal::Refresh mode) override {
    for (int y = a.y; y < a.y + a.h; y++) for (int x = a.x; x < a.x + a.w; x++) {
      int v = (fb[(y * Canvas::PW + x) >> 2] >> ((3 - (x & 3)) * 2)) & 3; uint8_t &g = glass[y * Canvas::PW + x]; bool edge = v == 1 || v == 2;
      g = mode == hal::Refresh::Grey ? v : edge && (mode == hal::Refresh::Text || mode == hal::Refresh::Full || (mode == hal::Refresh::Fast && g == 2)) ? 2 : v >= 2 ? 3 : 0;   // (a full refresh is followed by a text pass on the Sticky)
    }
    last = MODE[(int)mode]; count++;
    if (log) printf("refresh %d: %s %dx%d at %d,%d\n", count, last, a.w, a.h, a.x, a.y);
  }
  bool shot(const char *path) {
    Canvas view; view.setRotation(held); std::vector<uint8_t> g(view.W * view.H);
    for (int y = 0; y < view.H; y++) for (int x = 0; x < view.W; x++) { int px, py; view.toPanel(x, y, px, py); g[y * view.W + x] = glass[py * Canvas::PW + px] * 85; }
    return writePng(path, view.W, view.H, g);
  }
};
struct SimStorage : hal::Storage {
  const char *dir = "";
  bool mount() override { return true; }
  void unmount() override {}
  const char *root() override { return dir; }
  uint64_t used = 0, total = 0;
  bool usage(uint64_t &u, uint64_t &t) override { u = used; t = total; return true; }
};
struct SimClock : hal::Clock {   // 2026-11-17, moving with the simulated milliseconds
  bool now(uint32_t &e) override; void set(uint32_t) override {}
};
static SimClock simClock;
struct SimMotion : hal::Motion {   // an IMU: the tilt command feeds the detector directly, in the screen's axes
  int orientation() override; void armWake(bool) override {}
  bool accel(float &x, float &y, float &z) override { x = 0; y = -0.87f; z = 0.5f; return true; }
};
static SimMotion simMotion;
static SimPanel panel;
static SimStorage flash, card;

// A JPEG into grey pixels for the simulator, by way of the Mac's own converter: it writes a BMP no larger than needed,
// which is read back here. It behaves as the Sticky's decoder does where that matters to the apps: a progressive JPEG
// is refused, and the pixels come back as stored, not turned (the converter turns them by the EXIF tag, so that is undone).
static bool simJpeg(const std::string &path, int need, std::vector<uint8_t> &lum, int &w, int &h) {
  FILE *f = fopen(path.c_str(), "rb"); if (!f) return false;
  std::vector<uint8_t> hd(1 << 20); size_t n = fread(hd.data(), 1, hd.size(), f); fclose(f);
  if (n < 4 || hd[0] != 0xFF || hd[1] != 0xD8) return false;
  for (size_t p = 2; p + 4 <= n && hd[p] == 0xFF;) { int m = hd[p + 1]; if (m == 0xC2) return false; if (m == 0xC0 || m == 0xDA) break; p += 2 + (hd[p + 2] << 8 | hd[p + 3]); }
  system("mkdir -p build"); std::string tmp = "build/sim-photo.bmp", q;
  for (char c : path) { if (c == '\'') q += "'\\''"; else q += c; }
  std::string cmd = "sips -s format bmp -Z " + std::to_string(need < 1200 ? 1200 : need) + " '" + q + "' --out " + tmp + " >/dev/null 2>&1";
  if (system(cmd.c_str())) return false;
  f = fopen(tmp.c_str(), "rb"); if (!f) return false;
  uint8_t b[54]; bool ok = fread(b, 1, 54, f) == 54 && b[0] == 'B' && b[1] == 'M';
  int off = b[10] | b[11] << 8 | b[12] << 16, bw = b[18] | b[19] << 8 | b[20] << 16, bh = (int32_t)(b[22] | b[23] << 8 | b[24] << 16 | (uint32_t)b[25] << 24), bpp = b[28];
  bool flip = bh > 0; if (bh < 0) bh = -bh;
  ok = ok && (bpp == 24 || bpp == 32) && bw > 0 && bh > 0 && bw <= 8192 && bh <= 8192;
  if (ok) {
    int bytes = bpp / 8, stride = (bw * bytes + 3) & ~3; std::vector<uint8_t> row(stride); lum.assign((size_t)bw * bh, 255); fseek(f, off, SEEK_SET);
    for (int y = 0; y < bh && ok; y++) {
      ok = fread(row.data(), 1, stride, f) == (size_t)stride; uint8_t *d = &lum[(size_t)(flip ? bh - 1 - y : y) * bw];
      for (int x = 0; x < bw; x++) d[x] = (row[x * bytes + 2] * 77 + row[x * bytes + 1] * 150 + row[x * bytes] * 29) >> 8;
    }
    w = bw; h = bh;
  }
  fclose(f); remove(tmp.c_str());
  if (ok) { int o = photos::orientation(path); photos::upright(lum, w, h, o == 6 ? 8 : o == 8 ? 6 : o); }   // back to how the file stores it
  return ok;
}
// the second place for firmware: 1 MB of memory, which a test can find written whole or not at all
struct SimUpdater : hal::Updater {
  std::vector<uint8_t> image; bool open = false, starts = false; uint32_t slot = 1u << 20;
  uint32_t room() override { return slot; }
  bool begin(uint32_t size) override { image.clear(); starts = false; open = size <= slot; return open; }
  bool write(const uint8_t *p, size_t n) override { if (!open || image.size() + n > slot) return false; image.insert(image.end(), p, p + n); return true; }
  bool finish(const std::string &want) override { bool ok = open && reqauth::shaHex(image.data(), image.size()) == want; open = false; starts = ok; return ok; }
  void abort() override { open = false; image.clear(); }
} simUpdater;
static hal::Board simBoard = {"reTerminal Sticky", 20, &panel, nullptr, nullptr, nullptr, &simClock, &simMotion, &flash, nullptr, nullptr, nullptr, nullptr, "sticky", &simUpdater};
static uint32_t fakeMs = 0; static bool netHeld = false;
hal::Board &hal::board() { return simBoard; }
uint32_t hal::ms() { return fakeMs; }
static tilt::Detector tiltDet;
// roll (degrees, + = left edge dips) for t ms, at 50 samples a second; the device leans back 30 degrees; g scales the force
static void tiltFeed(float from, float to, int ms, float jolt = 0) {
  for (int t = 0; t < ms; t += 20) {
    float r = (from + (to - from) * (ms > 20 ? (float)t / (ms - 20) : 1)) / 57.2958f, p = 30 / 57.2958f, g = 1 + jolt * sinf(t * 0.0126f);
    fakeMs += 20; int d = tiltDet.feed(fakeMs, g * sinf(r), -g * cosf(r) * cosf(p), g * cosf(r) * sinf(p));
    if (d && cfg.tiltTurn) ui::dispatch({ui::Ev::Tilt, 0, 0, (uint8_t)(d > 0)});
  }
}
static void tiltGesture(const char *how) {
  auto flick = [](float a) { tiltFeed(0, a, 200); tiltFeed(a, a, 100); tiltFeed(a, 0, 200); tiltFeed(0, 0, 200); };
  tiltFeed(0, 0, 800);   // held still first
  if (!strcmp(how, "next")) flick(-28);
  else if (!strcmp(how, "prev")) flick(28);
  else if (!strcmp(how, "slow")) { tiltFeed(0, -28, 2000); tiltFeed(-28, -28, 500); tiltFeed(-28, 0, 2000); }
  else if (!strcmp(how, "hold")) { tiltFeed(0, -28, 200); tiltFeed(-28, -28, 3000); tiltFeed(-28, 0, 200); }
  else if (!strcmp(how, "far")) { tiltFeed(0, -80, 300); tiltFeed(-80, 0, 300); }
  else if (!strcmp(how, "small")) flick(-12);
  else if (!strcmp(how, "shake")) for (int i = 0; i < 4; i++) { tiltFeed(0, -25, 200, 0.4f); tiltFeed(-25, 25, 400, 0.4f); tiltFeed(25, 0, 200, 0.4f); }
  else if (!strcmp(how, "touch")) { tiltFeed(0, -28, 200); tiltDet.touch(fakeMs); tiltFeed(-28, -28, 100); tiltFeed(-28, 0, 200); }
  else throw std::runtime_error(std::string("unknown tilt: ") + how);
}
int SimMotion::orientation() { return panel.held; }
bool SimClock::now(uint32_t &e) { e = 1795400000u + fakeMs / 1000; return true; }
// the stand-in Worker: PUT keeps a position only if it is newer, GET returns it or {}
static std::string cloudDir, syncUrl, syncKey;
static int curlHttp(const char *method, const std::string &url, const std::string &key, const std::string &body, std::string &out) {
  std::string cmd = std::string("curl -s -m 10 ") + (url.compare(0, 18, "https://localhost:") ? "" : "-k ") + "-w '\\n%{http_code}' -X " + method + " -H 'Authorization: Bearer " + key + "'";   // -k: a local dev Worker's own certificate
  std::string q; for (char c : body) { if (c == '\'') q += "'\\''"; else q += c; }   // the body in single quotes, its own quotes kept
  if (!body.empty()) cmd += " -H 'Content-Type: application/json' --data-raw '" + q + "'";
  FILE *p = popen((cmd + " '" + url + "'").c_str(), "r"); if (!p) return -1;
  std::string all; char b[512]; size_t n; while ((n = fread(b, 1, sizeof b, p)) > 0) all.append(b, n); pclose(p);
  size_t nl = all.find_last_of('\n'); if (nl == std::string::npos) return -1;
  out = all.substr(0, nl); return atoi(all.c_str() + nl + 1);
}
// GET into a file: through curl for a real Worker, a copy from <dir>/shelf/ for the stand-in
static int curlFetch(const std::string &url, const std::string &key, const std::string &path) {
  std::string cmd = "curl -s -m 120 " + std::string(url.compare(0, 18, "https://localhost:") ? "" : "-k ") + "-w '%{http_code}' -H 'Authorization: Bearer " + key + "' -o '" + path + "' '" + url + "'";
  FILE *p = popen(cmd.c_str(), "r"); if (!p) return -1; char b[16] = ""; if (!fgets(b, sizeof b, p)) b[0] = 0; pclose(p); return atoi(b);
}
static int simFetch(const std::string &url, const std::string &, const std::string &path) {
  std::string from = cloudDir + "/shelf/" + url.substr(url.find_last_of('/') + 1);
  size_t mp = url.find("/v1/manga/page/"), mc = url.find("/v1/manga/cover/"), ar = url.find("/v1/articles/"), rd = url.find("/v1/reading/");
  if (ar != std::string::npos || rd != std::string::npos) if (FILE *d = fopen((cloudDir + "/fetch-down").c_str(), "r")) { int code = -11; if (fscanf(d, "%d", &code) != 1) code = -11; fclose(d); return code; }   // "fetch-down" holding a code: every download of a post gets that answer
  if (rd != std::string::npos) {   // a saved post: <dir>/reading/<post>.txt, .img and .av
    std::string rest = url.substr(rd + 12); size_t b = rest.find('/');
    from = cloudDir + "/reading/" + rest.substr(0, b) + (rest.substr(b) == "/pics" ? ".img" : rest.substr(b) == "/avatar" ? ".av" : ".txt");
    if (FILE *log = fopen((cloudDir + "/reading/fetched.log").c_str(), "a")) { fprintf(log, "%s\n", url.substr(rd).c_str()); fclose(log); }
  }
  if (ar != std::string::npos) {   // a post: <dir>/articles/<source>/<post>.txt and .img
    std::string rest = url.substr(ar + 13); size_t a = rest.find("/post/"), b = rest.find_last_of('/');
    if (a != std::string::npos && b > a + 6) from = cloudDir + "/articles/" + rest.substr(0, a) + "/" + rest.substr(a + 6, b - a - 6) + (rest.substr(b) == "/pics" ? ".img" : rest.substr(b) == "/avatar" ? ".av" : ".txt");
    else if (rest.size() > 5 && rest.compare(rest.size() - 5, 5, "/logo") == 0) from = cloudDir + "/articles/" + rest.substr(0, rest.size() - 5) + "/logo.av";   // a publication's picture
    if (FILE *log = fopen((cloudDir + "/articles/fetched.log").c_str(), "a")) { fprintf(log, "%s\n", url.substr(ar).c_str()); fclose(log); }
  }
  if (size_t fp = url.find("/v1/fonts/"); fp != std::string::npos) {   // a font pack: <dir>/fonts/<id>.pfp; "fonts-down" holding a code answers every one with it
    if (FILE *d = fopen((cloudDir + "/fonts-down").c_str(), "r")) { int code = -11; if (fscanf(d, "%d", &code) != 1) code = -11; fclose(d); return code; }
    from = cloudDir + "/fonts/" + url.substr(fp + 10);
    if (FILE *log = fopen((cloudDir + "/fonts/fetched.log").c_str(), "a")) { fprintf(log, "%s\n", url.substr(fp).c_str()); fclose(log); }
  }
  if (mp != std::string::npos) {   // <dir>/manga/<chapter>/<page>.pg when the test made one, else <dir>/manga/page.pg for every page
    std::string rest = url.substr(mp + 15); rest = rest.substr(0, rest.find('?')); size_t sl = rest.find('/');
    from = cloudDir + "/manga/" + rest.substr(0, sl) + "/" + rest.substr(sl + 1) + ".pg";
    if (FILE *t = fopen(from.c_str(), "rb")) fclose(t); else from = cloudDir + "/manga/page.pg";
  } else if (mc != std::string::npos) from = cloudDir + "/manga/cover.pg";
  if (mp != std::string::npos || mc != std::string::npos) { FILE *log = fopen((cloudDir + "/manga/fetched.log").c_str(), "a"); if (log) { fprintf(log, "%s\n", url.substr(url.find("/v1/")).c_str()); fclose(log); } }
  FILE *in = fopen(from.c_str(), "rb"); if (!in) return 404;
  FILE *o = fopen(path.c_str(), "wb"); if (!o) { fclose(in); return 500; }
  char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, in)) > 0) fwrite(b, 1, n, o); fclose(in); fclose(o); return 200;
}
// an update's image, <dir>/firmware/<build>.bin, in pieces; "firmware-cut" holding "n bytes" cuts the next n answers short there
static int simStream(const std::string &url, const std::string &, const std::function<bool(const uint8_t *, size_t)> &sink) {
  if (FILE *log = fopen((cloudDir + "/firmware/fetched.log").c_str(), "a")) { fprintf(log, "%s\n", url.substr(url.find("/v1/")).c_str()); fclose(log); }
  int cuts = 0; long at = -1; std::string cut = cloudDir + "/firmware-cut";
  if (FILE *d = fopen(cut.c_str(), "r")) { if (fscanf(d, "%d %ld", &cuts, &at) != 2 || cuts < 1) at = -1; fclose(d); if (at >= 0) if (FILE *w = fopen(cut.c_str(), "w")) { fprintf(w, "%d %ld\n", cuts - 1, at); fclose(w); } }
  FILE *in = fopen((cloudDir + "/firmware/" + url.substr(url.find_last_of('/') + 1)).c_str(), "rb"); if (!in) return 404;
  uint8_t b[4096]; size_t n; long sent = 0; int code = 200;
  while (code == 200 && (n = fread(b, 1, sizeof b, in)) > 0) { if (at >= 0 && sent + (long)n > at) { code = -3; break; } if (!sink(b, n)) code = -5; sent += n; }
  fclose(in); return code;
}
static int simHttp(const char *method, const std::string &url, const std::string &, const std::string &body, std::string &out) {
  if (FILE *d = fopen((cloudDir + "/down").c_str(), "r")) { fclose(d); out.clear(); return 503; }   // a file named "down": the service refuses everything
  if (url.find("/v1/widgets") != std::string::npos) {   // what Home's widgets show: <dir>/widgets.json; without one the service does not know the route. Not counted by "drop", below
    FILE *in = fopen((cloudDir + "/widgets.json").c_str(), "r"); out.clear(); if (!in) return 404;
    char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, in)) > 0) out.append(b, n); fclose(in); return 200;
  }
  if (FILE *d = fopen((cloudDir + "/drop").c_str(), "r")) {   // a file named "drop" holding n: the next n requests get no answer at all
    int n = 0; if (fscanf(d, "%d", &n) != 1) n = 0; fclose(d);
    if (n > 0) { if (FILE *w = fopen((cloudDir + "/drop").c_str(), "w")) { fprintf(w, "%d\n", n - 1); fclose(w); } out.clear(); return -11; }
  }
  if (url.find("/v1/firmware/") != std::string::npos) {   // what the newest firmware is: <dir>/firmware/<board>.json
    FILE *in = fopen((cloudDir + "/firmware/" + url.substr(url.find_last_of('/') + 1) + ".json").c_str(), "r"); out.clear(); if (!in) return 404;
    char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, in)) > 0) out.append(b, n); fclose(in); return 200;
  }
  if (url.find("/v1/shelf") != std::string::npos) {   // the shelf's list as a test wrote it: <dir>/shelf/index.json
    FILE *in = fopen((cloudDir + "/shelf/index.json").c_str(), "r"); out = "{\"items\":[]}"; if (!in) return 200;
    out.clear(); char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, in)) > 0) out.append(b, n); fclose(in); return 200;
  }
  if (url.find("/v1/reading") != std::string::npos) {   // the reading list: <dir>/reading/index.json; a removal is logged to <dir>/reading/deleted.log
    if (!strcmp(method, "PUT")) { if (FILE *o = fopen((cloudDir + "/reading/put.log").c_str(), "a")) { fprintf(o, "%s %s\n", url.substr(url.find_last_of('/') + 1).c_str(), body.c_str()); fclose(o); } out = "{\"stored\":true}"; return 200; }
    if (!strcmp(method, "DELETE")) { if (FILE *o = fopen((cloudDir + "/reading/deleted.log").c_str(), "a")) { fprintf(o, "%s\n", url.substr(url.find_last_of('/') + 1).c_str()); fclose(o); } out = "{\"removed\":true}"; return 200; }
    FILE *in = fopen((cloudDir + "/reading/index.json").c_str(), "r"); out = "{\"items\":[]}"; if (!in) return 200;
    out.clear(); char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, in)) > 0) out.append(b, n); fclose(in); return 200;
  }
  if (url.find("/v1/articles") != std::string::npos) {   // the sources followed: <dir>/articles/index.json; a source's posts: <dir>/articles/<id>.json
    size_t c = url.find("/posts"); std::string f = cloudDir + "/articles/index.json";
    if (c != std::string::npos) {
      std::string id = url.substr(0, c); id = id.substr(id.find_last_of('/') + 1); f = cloudDir + "/articles/" + id + ".json";
      if (FILE *d = fopen((cloudDir + "/articles/" + id + ".down").c_str(), "r")) { int code = 500; if (fscanf(d, "%d", &code) != 1) code = 500; fclose(d); out = "{\"error\":\"down\"}"; return code; }   // "<id>.down" holding a code: its posts get that answer
    }
    FILE *in = fopen(f.c_str(), "r"); out = "{\"items\":[]}"; if (!in) return 200;
    out.clear(); char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, in)) > 0) out.append(b, n); fclose(in); return 200;
  }
  if (url.find("/v1/manga/") != std::string::npos && url.find("/session") != std::string::npos) {   // reading sessions, kept for tests to read
    if (FILE *o = fopen((cloudDir + "/manga/sessions.log").c_str(), "a")) { fprintf(o, "%s %s\n", url.substr(url.find("/v1/")).c_str(), body.c_str()); fclose(o); }
    out = "{}"; return 200;
  }
  if (url.find("/v1/manga") != std::string::npos) {   // the series followed: <dir>/manga/index.json; a series' chapters: <dir>/manga/<id>.json
    size_t c = url.find("/chapters"); std::string f = cloudDir + "/manga/index.json";
    if (c != std::string::npos) { std::string id = url.substr(0, c); f = cloudDir + "/manga/" + id.substr(id.find_last_of('/') + 1) + ".json"; }
    else if (FILE *d = fopen((cloudDir + "/manga/list-down").c_str(), "r")) { fclose(d); out.clear(); return -1; }   // "list-down": the list gets no answer
    FILE *in = fopen(f.c_str(), "r"); out = "{\"items\":[]}"; if (!in) return 200;
    out.clear(); char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, in)) > 0) out.append(b, n); fclose(in); return 200;
  }
  if (url.find("/v1/dev/") != std::string::npos) {   // the report is kept for tests to read; dev-answer.json, when there is one, is what the service says back
    if (FILE *o = fopen((cloudDir + "/dev.json").c_str(), "w")) { fputs(body.c_str(), o); fclose(o); }
    out = "{}"; if (FILE *a = fopen((cloudDir + "/dev-answer.json").c_str(), "r")) { char b[512]; size_t n = fread(b, 1, sizeof b - 1, a); b[n] = 0; fclose(a); out = b; }
    return 200;
  }
  std::string f = cloudDir + "/" + url.substr(url.find_last_of('/') + 1) + ".json", cur;
  if (url.find("/v1/notes/") != std::string::npos) f = cloudDir + "/" + url.substr(url.find_last_of('/') + 1) + ".notes.json";
  if (FILE *in = fopen(f.c_str(), "r")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, in)) > 0) cur.append(b, n); fclose(in); }
  if (url.find("/v1/notes/") != std::string::npos) {   // merge by id: the later t wins, a removal wins a tie;
    std::vector<std::string> items; std::map<long, size_t> at;   // an item without "q" or "n" keeps the stored one
    auto raw = [](const std::string &it, const char *k) {   // "k":"..." as it stands in the item, or ""
      size_t v = cloud::valueAt(it, k); if (v == std::string::npos) return std::string();
      size_t s = it.find('"', v), e = s + 1; while (e < it.size() && it[e] != '"') e += it[e] == '\\' ? 2 : 1;
      return std::string("\"") + k + "\":" + it.substr(s, e - s + 1);
    };
    auto take = [&](const std::string &j) {
      size_t i = j.find("\"items\""); if (i == std::string::npos) return; std::string it;
      while (cloud::nextItem(j, i, it)) {
        long id = 0, t = 0, d = 0; cloud::num(it, "id", id); cloud::num(it, "t", t);
        auto f = at.find(id);
        if (f == at.end()) { at[id] = items.size(); items.push_back(it); continue; }
        std::string &old = items[f->second];
        long t0 = 0, d0 = 0; cloud::num(old, "t", t0); cloud::num(old, "del", d0); cloud::num(it, "del", d);
        if (t > t0 || (t == t0 && d && !d0)) {
          if (!d) for (const char *k : {"q", "n"}) { std::string r = raw(old, k); if (!r.empty() && raw(it, k).empty()) it.insert(it.size() - 1, "," + r); }
          old = it;
        }
      }
    };
    take(cur); if (!strcmp(method, "POST")) take(body);
    out = "{\"items\":["; for (size_t i = 0; i < items.size(); i++) out += (i ? "," : "") + items[i]; out += "]}";
    if (FILE *o = fopen(f.c_str(), "w")) { fputs(out.c_str(), o); fclose(o); }
    return 200;
  }
  if (!strcmp(method, "GET")) { out = cur.empty() ? "{}" : cur; return 200; }
  long tc = 0, tn = 0; cloud::num(cur, "t", tc); cloud::num(body, "t", tn);
  if (cur.empty() || tn > tc) { FILE *o = fopen(f.c_str(), "w"); if (!o) return 500; fputs(body.c_str(), o); fclose(o); }
  out = "{}"; return 200;
}
// the board's decoder that runs aside, done here at once: the first question after the start hears "still running"
static struct { int state = 0, wait = 0, w = 0, h = 0; std::vector<uint8_t> lum; } simAside;
static bool simAsideStart(std::vector<uint8_t> &bytes, int need) {
  if (simAside.state == 1) return false;
  system("mkdir -p build"); FILE *f = fopen("build/sim-aside.jpg", "wb"); bool ok = f && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size(); if (f) fclose(f);
  std::vector<uint8_t>().swap(bytes); ok = ok && simJpeg("build/sim-aside.jpg", need, simAside.lum, simAside.w, simAside.h);
  simAside.state = 1; simAside.wait = 1; if (!ok) simAside.lum.clear(); return true;
}
static int simAsidePoll(std::vector<uint8_t> &lum, int &w, int &h) {
  if (simAside.state != 1) return -1;
  if (simAside.wait > 0) { simAside.wait--; return 0; }
  simAside.state = 0; if (simAside.lum.empty()) return -1;
  lum.swap(simAside.lum); w = simAside.w; h = simAside.h; simAside.lum.clear(); return 1;
}
static bool simInflate(const uint8_t *in, size_t inLen, uint8_t *out, size_t outLen) {   // raw deflate, as a board's ROM does it
  z_stream z{}; if (inflateInit2(&z, -15) != Z_OK) return false;
  z.next_in = (Bytef *)in; z.avail_in = (uInt)inLen; z.next_out = out; z.avail_out = (uInt)outLen;
  int r = inflate(&z, Z_FINISH); bool ok = r == Z_STREAM_END && z.total_out == outLen; inflateEnd(&z); return ok;
}
static uint32_t seed = 0x5EED1234;   // fixed, so pairing codes repeat from run to run
uint32_t hal::entropy() { seed = seed * 1664525u + 1013904223u; return seed ^ (seed >> 15); }

static void fakeState() {
  st.hour = 10; st.min = 24; st.wday = 2; st.day = 17; st.month = 11; st.year = 2026;
  st.wifi = true; strcpy(st.ssid, "Home"); st.batPct = 86; st.external = false;
  st.batMv = 4020; st.trendMv = -3; st.bootPct = 88; st.upMin = 41; strcpy(st.ip, "192.168.0.88"); st.rssi = -48;
  flash.used = 16 * 1024; flash.total = 24ull << 20; card.used = 544 * 1024; card.total = 14800ull << 20;
  st.envValid = true; st.inTemp = 24.6f; st.inHum = 58;
  strcpy(cfg.city, "Kochi"); places = {"Kochi"};
  networks = {{"Studio", -52, true, true}, {"Cafe Guest", -66, false, false}, {"Neighbour 5G", -71, true, false}, {"Printer-Setup", -80, false, false}, {"Upstairs", -84, true, false}, {"Mobile hotspot", -88, true, false}};
  wx.valid = true; wx.code = 2; wx.temp = 29; wx.hi = 31; wx.lo = 24; strcpy(wx.cond, "Partly cloudy");
  wx.humidity = 58; wx.wind = 4; wx.days[0] = {2, 2, 24, 31}; wx.days[1] = {3, 53, 24, 29}; wx.days[2] = {4, 63, 23, 28}; wx.days[3] = {5, 2, 24, 31}; wx.days[4] = {6, 0, 25, 33};
  now = {true, true, "Suzume (feat. Toaka)", "RADWIMPS", "iPhone", 36, 236, 70};
}

static home::Home homeScreen;
static settings::Settings settingsScreen;
static ui::Input input;

static void fail(const char *why, const char *cmd) { throw std::runtime_error(std::string(why) + ": " + cmd); }
// a finger at a point (in pixels) for `ms`, then moved by dx,dy and lifted
static void touch(int x, int y, int ms, int dx = 0, int dy = 0) {
  tiltDet.touch(fakeMs); ui::Event e; int px, py;
  auto sample = [&](int sx, int sy) { cv.toPanel(sx, sy, px, py); if (input.touch(cv, true, px, py, fakeMs, e)) ui::dispatch(e); };
  sample(x, y); fakeMs += ms; sample(x, y);
  if (dx || dy) { fakeMs += 40; sample(x + dx, y + dy); }
  fakeMs += 20; if (input.touch(cv, false, 0, 0, fakeMs, e)) ui::dispatch(e);
}
static void key(const char *name, int ms) {
  uint8_t m = !strcmp(name, "prev") ? hal::ACT_PREV : !strcmp(name, "next") ? hal::ACT_NEXT : !strcmp(name, "select") ? hal::ACT_SELECT : 0;
  if (!m) fail("unknown key", name);
  ui::Event e; if (input.keys(m, fakeMs, e)) ui::dispatch(e);
  fakeMs += ms; if (input.keys(m, fakeMs, e)) ui::dispatch(e);
  fakeMs += 20; if (input.keys(0, fakeMs, e)) ui::dispatch(e);
}

// one command; throws on anything it cannot do
static void run(const char *c, const char *prev) {
  const char *v = strchr(c, ':'); v = v ? v + 1 : ""; int x = 0, y = 0, x1 = 0, y1 = 0, ms = 0;
  auto is = [&](const char *name) { size_t n = strlen(name); return !strncmp(c, name, n) && (c[n] == ':' || !c[n]); };
  if (is("expect")) { if (strcmp(v, panel.last)) { fail((std::string("expected a ") + v + " refresh, got " + panel.last + ", after").c_str(), prev); } return; }
  if (is("log")) { panel.log = true; return; }
  if (is("invite")) { printf("invite=%s\n", cloud::invite().c_str()); return; }   // what the Connect screen's code says; the simulator's key is a made-up one
  if (is("auth")) {   // signed requests, with a key made up for the test: the published check values, one signature for the test to compute as well, and the rules
    const std::string key = v; using namespace reqauth;
    printf("selftest=%d\nmac=%s\nprint=%s\n", (int)selfTest(), macHex(key, toSign("n1", "POST", "/photo", "a.jpg", "00ff")).c_str(), fingerprint(key).c_str());
    auto sign = [&](const std::string &n, const char *name) { return n + "." + macHex(key, toSign(n, "POST", "/photos/remove", name, "")); };
    std::string n = issue(); printf("nonce=%d\n", (int)n.size());
    printf("good=%d ", (int)check(sign(n, "a.jpg"), key, "POST", "/photos/remove", "a.jpg", ""));
    printf("again=%d ", (int)check(sign(n, "a.jpg"), key, "POST", "/photos/remove", "a.jpg", ""));   // a nonce is good once
    n = issue(); printf("othername=%d ", (int)check(sign(n, "a.jpg"), key, "POST", "/photos/remove", "b.jpg", ""));   // signed for another photo
    printf("nokey=%d ", (int)check(sign(issue(), "a.jpg"), "", "POST", "/photos/remove", "a.jpg", ""));
    n = issue(); fakeMs += 31000; printf("old=%d ", (int)check(sign(n, "a.jpg"), key, "POST", "/photos/remove", "a.jpg", ""));
    for (int i = 0; i < 4; i++) check(issue() + ".00", key, "POST", "/photos/remove", "a.jpg", "");   // with the one above, five wrong in a row
    printf("locked=%d ", (int)check(sign(issue(), "a.jpg"), key, "POST", "/photos/remove", "a.jpg", ""));
    fakeMs += 61000; printf("later=%d\n", (int)check(sign(issue(), "a.jpg"), key, "POST", "/photos/remove", "a.jpg", ""));
    return;
  }
  if (is("update")) {   // update:check, update:install or update:retry do it (with net:0, only ask); then, or alone, how it stands
    if (!strcmp(v, "check")) update::check(); else if (!strcmp(v, "install")) update::install(); else if (!strcmp(v, "retry")) update::retry();
    if (!netHeld) update::service();
    static const char *const S[] = {"idle", "checking", "current", "available", "installing", "restarting", "problem"}, *const W[] = {"", ":no-wifi", ":no-answer", ":stopped", ":damaged", ":battery", ":no-room", ":went-back"};
    printf("update=%s%s build=%u offer=%u %s got=%u slot=%s updated=%d\n", S[update::state], W[update::why], update::thisBuild, update::offer.build, update::offer.version.empty() ? "-" : update::offer.version.c_str(), (unsigned)update::got, simUpdater.starts ? "starts" : "no", update::justUpdated); return;
  }
  if (is("build")) { update::thisBuild = strtoul(v, nullptr, 10); update::begin(); return; }
  if (is("trial")) { update::thisBuild = strtoul(v, nullptr, 10); update::begin(true); return; }   // the same, on its first start and not yet kept
  if (is("kept")) { update::kept(); return; }
  if (is("updategot")) { update::got = strtoul(v, nullptr, 10); if (info::updateScreen.behind()) ui::invalidate(); ui::flush(); return; }   // so much of an image, with net:0   // this is firmware <n>, just started
  if (is("battery")) { st.batPct = atoi(v); st.external = strchr(v, '+') != nullptr; return; }   // battery:20, or battery:20+ on USB
  if (is("wifi")) { st.wifi = atoi(v) != 0; return; }
  if (is("book")) {
    if (book::bk.isOpen()) {
      if (book::bk.ml) printf("shapes=%u\n", (unsigned)fontpack::shapes);   // HarfBuzz calls so far
      printf("ch=%d page=%d/%d size=%d face=%d off=%d pct=%d lib=%d\n", book::bk.ch, book::bk.page + 1, book::bk.npages(), book::bk.size, book::bk.family, (int)(book::bk.pageStart(book::bk.page) - book::bk.data.data()), book::bk.percent(), (int)book::lib.size());
      const char *base = book::bk.data.data(); int hy = 0; for (auto &L : book::bk.lines) hy += L.hyph; if (book::bk.ml) printf("hyphens=%d\n", hy);
      for (auto &L : book::bk.lines) if (L.s < L.e && L.s > base) {   // a line that starts inside a Malayalam letter: "split=<offset>"
        const char *q = L.s - 1; while (q > base && ((uint8_t)*q & 0xC0) == 0x80) q--;
        const char *n = L.s; uint32_t a = utf8Next(q, L.s), b = utf8Next(n, L.e); if (book::joins(a, b)) printf("split=%d\n", (int)(L.s - base));
      }
    }
    else printf("closed lib=%d\n", (int)book::lib.size());
    return;
  }
  if (is("bookopen")) {   // bookopen:<path>: open a book or post file as the reader does, then say its first words
    if (book::open(cv, v)) ui::push(&reader::pageScreen);
    const book::Line *L = nullptr; for (int i = 0; i < (int)book::bk.lines.size() && !L; i++) if (book::bk.lines[i].pic < 0 && book::bk.lines[i].kind != 4) L = &book::bk.lines[i];
    printf("first=%s\n", L ? book::plainWords(L->s, L->e).c_str() : ""); return;
  }
  if (is("lib")) {   // the library in its order: "folder/title" for a book in a folder, then each folder with its count
    std::string o; for (auto &e : book::lib) o += (o.empty() ? "" : "|") + (e.folder.empty() ? "" : e.folder + "/") + e.title;
    std::string f; for (auto &d : book::folders()) f += (f.empty() ? "" : "|") + d.first + ":" + std::to_string(d.second);
    reader::Library *l = dynamic_cast<reader::Library *>(ui::top()); std::string shown;
    if (l) { l->build(); for (auto &it : l->items) shown += (shown.empty() ? "" : "|") + (it.book < 0 ? "[" + it.folder + "]" : book::lib[it.book].title); }
    printf("lib=%s\nfolders=%s\nshown=%s\n", o.c_str(), f.c_str(), shown.c_str()); return;
  }
  if (is("game")) {   // the game on top, as it describes itself
    for (auto &g : games::list()) if (ui::top() == g.screen && g.dump) { printf("%s\n", g.dump().c_str()); return; }
    printf("game=none\n"); return;
  }
  if (is("heard")) { printf("heard=%s\n", sound::heard.c_str()); sound::heard.clear(); return; }   // the sounds asked for since the last time
  if (is("articles")) {   // every source and its posts: "title[*]|post:here|gate|-[:kept][:new|:percent] ..."; * marks a favourite
    if (!articles::loaded) articles::load();
    for (auto &so : articles::all) {
      printf("%s%s%s|", so.title.c_str(), so.fav ? "*" : "", so.gone ? " (gone)" : so.failed ? " (failed)" : ""); bool sp = false;   // a source whose posts last failed, or that is gone from its site
      for (auto &po : so.posts) {
        int pct = articles::readPct(so, po); printf("%s%s:%s%s", sp ? " " : "", po.id.c_str(), po.gate ? "gate" : po.here ? "here" : "-", po.flags & articles::KEEP ? ":kept" : ""); sp = true;
        if (po.here) { if (pct < 0) printf(":new"); else printf(":%d", pct); }
      }
      printf("\n");
    }
    return;
  }
  if (is("articlesorder")) {   // the hub's publications as it lists them, and the order's name
    if (!articles::loaded) articles::load(); articlesui::sourcesScreen.arrange(); std::string o;
    for (int i : articlesui::sourcesScreen.order) o += (o.empty() ? "" : "|") + articles::all[i].title;
    printf("order=%s:%s\n", articlesui::Hub::sortName(cfg.articlesSort), o.c_str()); return;
  }
  if (is("articleshub")) {   // the hub as it stands: the tab shown, its status line and its order
    if (!articles::loaded) articles::load(); auto &h = articlesui::sourcesScreen; h.settle(); articlesui::Status st = h.line();
    printf("tab=%s|status=%s%s|sort=%s\n", h.cur() == articlesui::Hub::READ ? "reading" : "following", st.icn ? "(offline) " : "", st.words.c_str(), h.canSort() ? h.sortNow() : "-"); return;
  }
  if (is("articlesage")) {   // each publication's "Updated ..." words, as its list of posts says them
    if (!articles::loaded) articles::load();
    for (auto &s : articles::all) printf("%s|%s\n", s.title.c_str(), articlesui::updated(s.checked, true).c_str()); return;
  }
  if (is("readinglist")) {   // the reading list in the hub's order: "post:publication ..."
    if (!articles::loaded) articles::load(); auto &h = articlesui::sourcesScreen; int t = h.tab; h.tab = articlesui::Hub::READ; h.collect(); bool sp = false;
    for (auto &k : h.items) { printf("%s%s:%s", sp ? " " : "", k.p->id.c_str(), articles::pubOf(k).c_str()); sp = true; }
    h.tab = t; printf("\n"); return;
  }
  if (is("articlesscreen")) {   // which of the Articles screens is on top, and the sheet's rows and outline when it is up
    ui::Screen *t = ui::top(); const char *n = t == &articlesui::sourcesScreen ? "hub" : t == &articlesui::postsScreen ? "posts"  : t == &articlesui::gatedScreen ? "gated" : t == &articlesui::settingsScreen ? "settings" : t == &reader::pageScreen ? "page" : t == &info::portalScreen ? "portal" : "other";
    printf("screen=%s", n);
    if (ui::overlay == &articlesui::sheet) { articlesui::sheet.build(); printf(" sheet=%s focus=%d rows=", articlesui::sheet.pid.c_str(), articlesui::sheet.focus); for (auto &r : articlesui::sheet.rows) printf("%s%s%s;", r.label, r.value.empty() ? "" : ":", r.value.empty() ? "" : "size"); }
    if (articlesui::Lister *l = dynamic_cast<articlesui::Lister *>(t)) printf(" page=%d/%d focus=%d", l->page + 1, l->pageCount(), l->focus);
    printf("\n"); return;
  }
  if (is("article")) {   // the open post as the reader sets its head and end card
    const book::Article &a = book::art; if (!book::bk.isOpen() || !a.on) { printf("article=none\n"); return; }
    printf("pub=%s|sub=%s|by=%s|when=%s|next=%s|kept=%d\n", a.pub.c_str(), a.sub.c_str(), a.author.c_str(), a.when.c_str(), a.nextTitle.c_str(), (int)(book::articleKeep && book::articleKeep(book::bk.path, false))); return;
  }
  if (is("last")) { printf("last=%d|%s|%s|%d\n", last.valid ? last.kind : -1, last.title.c_str(), last.detail.c_str(), last.pct); return; }   // what Home's continue card offers
  if (is("manga")) {   // every series and its chapters: "title|chapter:flags:got/ready/pages:read ..."
    if (!manga::loaded) manga::load();
    for (auto &se : manga::all) {
      printf("series=%s|%s", se.title.c_str(), se.hasCover ? "cover" : "nocover");
      for (auto &c : se.chapters) { manga::Place pl = manga::place(c.id); printf(" %s:%d:%d/%d/%d:%s", c.num.c_str(), c.flags, c.got, c.ready, c.pages, pl.done ? "read" : std::to_string(pl.page).c_str()); }
      printf("\n");
    }
    if (manga::all.empty()) printf("series=\n");
    return;
  }
  if (is("mangasleep")) { printf("mangasleep=%lu\n", (unsigned long)manga::sleepFor(cfg.mangaCheck, st.hour, st.min)); return; }   // how long a board would sleep before looking for chapters
  if (is("word")) { int wx, wy; sscanf(v, "%d,%d", &wx, &wy); book::Range r = book::wordAt(wx, wy); printf("word=%s\n", r.empty() ? "" : book::plain(r.a, r.b).c_str()); return; }
  if (is("define")) { dict::Result r = dict::lookup(v); printf("define=%s\n", !r.haveDict ? "(no dictionary)" : r.found ? r.head.c_str() : "(not found)"); return; }
  if (is("shot")) { if (!panel.shot(v)) fail("cannot write", v); return; }
  panel.last = "none"; fakeMs += 1000;
  if (is("tap") && sscanf(v, "%d,%d", &x, &y) == 2) touch(x, y, 80);
  else if (is("touch") && sscanf(v, "%d,%d,%d,%d,%d", &x, &y, &x1, &y1, &ms) == 5) touch(x, y, ms < 1 ? 1 : ms, x1 - x, y1 - y);
  else if (is("long") && sscanf(v, "%d,%d", &x, &y) == 2) touch(x, y, 700);
  else if (is("swipe") && !strcmp(v, "back")) touch(8, ui::H() / 2, 40, 160, 0);
  else if (is("swipe") && !strcmp(v, "home")) touch(ui::W() / 2, ui::H() - 8, 40, 0, -160);
  else if (is("swipe")) {
    int d = 120, dx = !strcmp(v, "left") ? -d : !strcmp(v, "right") ? d : 0, dy = !strcmp(v, "up") ? -d : !strcmp(v, "down") ? d : 0;
    if (!dx && !dy) fail("unknown direction", c);
    touch(ui::W() / 2, ui::H() / 2, 40, dx, dy);
  }
  else if (is("pull")) touch(ui::W() / 2, 20, 40, 0, 160);
  else if (is("key")) key(v, 100);
  else if (is("keylong")) key(v, 900);
  else if (is("tick")) { int n = *v ? atoi(v) : 1; st.min += n; st.hour = (st.hour + st.min / 60) % 24; st.min %= 60; ui::dispatch({ui::Ev::Tick, 0, 0, 0}); }
  else if (is("sleep")) { mangaui::sleeping(); asleep::show(); }
  else if (is("splash")) splash::show();   // the startup screen
  else if (is("tilt")) tiltGesture(v);
  else if (is("rot")) { panel.held = atoi(v) & 3; ui::dispatch({ui::Ev::Rotate, 0, 0, (uint8_t)panel.held}); }
  else if (is("shelf")) { shelf::check(); if (*v) printf("shelf err=%s\n", shelf::err.c_str()); }
  else if (is("open") && !strcmp(v, "settings")) ui::push(&settingsScreen);
  else if (is("open") && !strcmp(v, "books")) ui::push(&reader::libraryScreen);
  else if (is("search")) { reader::searchView.query = v; ui::push(&reader::searchView); }   // what the keyboard would hand the library
  else if (is("open") && !strcmp(v, "photos")) ui::push(&gallery::grid);
  else if (is("open") && !strcmp(v, "manga")) ui::push(&mangaui::libraryScreen);
  else if (is("open") && !strcmp(v, "articles")) ui::push(&articlesui::sourcesScreen);
  else if (is("open") && !strcmp(v, "games")) ui::push(&games::menuScreen);
  else if (is("open") && [&] { for (auto &g : games::list()) if (!strcmp(v, g.id)) { ui::push(g.screen); return true; } return false; }()) {}
  else if (is("said")) { ui::CheckNow *k = ui::checkSaid; printf("said=%s%s\n", k && k->showing() ? k->words().c_str() : "-", k && k->state == ui::CheckNow::RESULT && k->strong ? "*" : ""); }   // what "check now" says at the moment (* in bold)
  else if (is("net")) netHeld = !atoi(v);   // net:0 the services answer nothing until net:1, as when a request is still out
  else if (is("ms")) fakeMs += strtoul(v, nullptr, 10);   // time passing, for what waits on the clock
  else if (is("date")) { unsigned d = strtoul(v, nullptr, 10); st.year = d / 10000; st.month = d / 100 % 100; st.day = d % 100; }   // the day the games and the clock see
  else if (is("seed")) games::fixedSeed = strtoul(v, nullptr, 10);   // the games' "random" deals, the same every run
  else if (is("sounds")) { cfg.buzzer = atoi(v) > 0; if (atoi(v) > 0) cfg.sound = atoi(v); }   // 0 off, 1 to 3 how loud
  else if (is("open") && !strcmp(v, "about")) ui::push(&info::aboutScreen);
  else if (is("open") && !strcmp(v, "connect")) ui::push(&info::connectScreen);
  else if (is("mangacheck")) {}
  else if (is("widgets")) {   // what Home's widgets say: usage, the days of activity, and the event picked with how many more there are
    static const char *const WH[] = {"nothing", "now", "soon", "allday", "later"}; widgets::Next n = widgets::next();
    printf("claude=%d s=%d w=%d age=%s|github=%d end=%d days=%d|cal=%d %s:%s day=%+d more=%d after=%s\n", widgets::claude.set, widgets::claude.s, widgets::claude.w, widgets::ago(widgets::claude.at).c_str(), widgets::github.set, widgets::github.end ? widgets::github.end - widgets::today() : 0, (int)widgets::github.lv.size(),
           widgets::cal.set, WH[n.when], n.ev ? n.ev->n.c_str() : "", n.ev ? n.day - widgets::today() : 0, n.more, n.after ? n.after->n.c_str() : "");
  }
  else if (is("widgetscheck")) widgets::check(true);
  else if (is("articlescheck") || is("articlesrecheck")) {}
  else if (is("articlesask") || is("articleskeep")) {   // a post of the first source asked for, or kept for good
    if (!articles::loaded) articles::load();
    if (articles::all.empty()) fail("no source", c);
    bool found = false; for (auto &so : articles::all) for (auto &po : so.posts) if (po.id == v) { found = true; if (is("articlesask")) articles::ask(so, po); else articles::keep(so, po, true); }
    if (!found) fail("no such post", c);
  }
  else if (is("mangadone") || is("mangaask")) {   // chapter <num> of the first series read to its end, or asked for
    if (!manga::loaded) manga::load();
    if (manga::all.empty()) fail("no series", c);
    manga::Series &se = manga::all[0]; bool found = false;
    for (auto &ch : se.chapters) if (ch.num == v) { found = true; if (is("mangadone")) manga::finished(se, ch); else manga::ask(se, ch); }
    if (!found) fail("no such chapter", c);
  }   // a pass over the followed series now, as opening the app asks for
  else if (is("work")) { for (int i = 0, n = *v ? atoi(v) : 1000; i < n && ui::top() && ui::top()->busy(); i++) ui::top()->work(); }   // slow work a board does between touches: so many pieces, or all of it
  else fail("unknown command", c);
  if (cities.state == 1) {   // a city search: <cloud>/cities.json if there is one, else two made-up cities of that name (none for "Zz...")
    std::string j; if (FILE *f = fopen((cloudDir + "/cities.json").c_str(), "r")) { char b[4096]; size_t n = fread(b, 1, sizeof b, f); fclose(f); j.assign(b, n); }
    else if (cities.query.compare(0, 2, "Zz")) j = "{\"results\":[{\"id\":1,\"name\":\"" + cities.query + "\",\"latitude\":9.9399,\"longitude\":76.2602,\"country\":\"India\",\"admin1\":\"Kerala\",\"postcodes\":[\"682001\"]},"
                                                   "{\"id\":2,\"name\":\"" + cities.query + "\",\"latitude\":33.5597,\"longitude\":133.5311,\"country\":\"Japan\",\"admin1\":\"Kochi\"}]}";
    else j = "{\"generationtime_ms\":0.4}";
    geo::parse(j); cities.state = 2; ui::invalidate();
  }
  if (netHeld) { ui::flush(); return; }
  if (update::service()) ui::invalidate();   // an update being checked for or installed
  cloud::service(); for (int i = 0; i < 64 && shelf::want; i++) shelf::service();   // the shelf: a file a call on a device, all of them here
  if (is("mangacheck")) manga::check(true);
  widgets::check(); widgets::service(); if (widgets::changed) { widgets::changed = false; ui::invalidate(); }
  if (is("articlescheck") || is("articlesrecheck")) { if (!articles::loaded) articles::load(); if (is("articlesrecheck")) for (auto &so : articles::all) so.checked = 0; articles::check(true); }
  for (int i = 0; i < 4 && !fontpack::want.empty(); i++) fontpack::service();   // a font pack being waited for
  if (fontpack::changed) { fontpack::changed = false; ui::dispatch({ui::Ev::Tick, 0, 0, 0}); ui::invalidate(); }
  for (int i = 0; i < 2000 && manga::want; i++) manga::service();   // manga: a request a call on a device, all of them here
  for (int i = 0; i < 500 && articles::want; i++) articles::service();   // articles: the same
  if (articles::changed) { articles::changed = false; ui::dispatch({ui::Ev::Tick, 0, 0, 0}); ui::invalidate(); }
  while (manga::prepareOne()) {}   // and every page prepared, as the board does between touches
  if (cloud::pullDone || cloud::notesDone || shelf::changed) ui::dispatch({ui::Ev::Tick, 0, 0, 0});   // the network service, after each command
  ui::flush();
}

// As the Sticky's firmware carries Noto Serif Malayalam, the simulator reads it from build/fonts/ (made by
// tools/mlfont.py; run from the repository, as the tests are)
static const uint8_t *builtinPack(const char *file, size_t &n) {
  static std::vector<uint8_t> noto; static bool tried = false; n = 0;
  if (strcmp(file, "notoserif.v5.pfp")) return nullptr;
  if (!tried) { tried = true; if (FILE *f = fopen("build/fonts/notoserif.v5.pfp", "rb")) { fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET); noto.resize(len > 0 ? len : 0); if (fread(noto.data(), 1, noto.size(), f) != noto.size()) noto.clear(); fclose(f); } }
  n = noto.size(); return n ? noto.data() : nullptr;
}
int main(int argc, char **argv) {
  fontpack::builtin = builtinPack;
  int first = 1; bool keep = false; const char *serve = nullptr; flash.dir = "sim-data/flash";
  for (; first < argc && argv[first][0] == '-'; first++) {
    if (!strcmp(argv[first], "-keep")) keep = true;
    else if (!strcmp(argv[first], "-serve") && first + 1 < argc) serve = argv[++first];
    else if (!strcmp(argv[first], "-root") && first + 1 < argc) flash.dir = argv[++first];
    else if (!strcmp(argv[first], "-sync") && first + 2 < argc) { syncUrl = argv[++first]; syncKey = argv[++first]; }
    else if (!strcmp(argv[first], "-cloud") && first + 1 < argc) cloudDir = argv[++first];
    else if (!strcmp(argv[first], "-card") && first + 1 < argc) { card.dir = argv[++first]; simBoard.card = &card; }
    else { fprintf(stderr, "sim: unknown option %s\n", argv[first]); return 2; }
  }
  for (const char *c = flash.dir; *c; c++) seed = seed * 31 + (uint8_t)*c;   // each simulated device its own ids
  fakeState(); panel.begin();
  if (keep) { store::begin(flash.dir); store::loadSettings(); pairing::load(); cloud::load(); book::loadLast(); cv.setRotation(cfg.rot); panel.held = cfg.rot; }
  ui::statusSheet = &ui::control; ui::control.settings = &settingsScreen; ui::control.portal = &info::portalScreen;
  radiosChanged = [] { st.wifi = cfg.wifiOn; if (st.wifi) strcpy(st.ssid, "Home"); };
  home::target[0] = &reader::libraryScreen; home::target[1] = home::weatherTarget = &weather::weatherScreen; home::target[2] = &spotify::spotifyScreen; home::target[3] = &settingsScreen; home::target[4] = &gallery::grid; home::target[5] = &mangaui::libraryScreen; home::target[6] = &articlesui::sourcesScreen; home::target[7] = &games::menuScreen; photos::decode = simJpeg; manga::inflate = simInflate; manga::jpegStart = simAsideStart; manga::jpegPoll = simAsidePoll; manga::jpegCancel = [] { simAside.state = 0; };
  spotify::command = [](int c) {
    if (c == spotify::TOGGLE) now.playing = !now.playing; else if (c == spotify::VOL_UP) now.volume = now.volume > 90 ? 100 : now.volume + 10; else if (c == spotify::VOL_DOWN) now.volume = now.volume < 10 ? 0 : now.volume - 10;
    else now.posSec = 0;
  }; home::openLastBook = [] { if (last.kind == 1) mangaui::openLast(); else if (last.kind == 2) articlesui::openLast(); else reader::openLast(); };
  settings::sub[settings::R_WIFI] = &network::wifiScreen; settings::sub[settings::R_LOCATION] = &network::locationScreen;
  network::connect = [](const std::string &ssid, const std::string &) { st.wifi = true; snprintf(st.ssid, sizeof st.ssid, "%s", ssid.c_str()); };
  network::forget = [] { st.wifi = false; st.ssid[0] = 0; };
  settings::sub[settings::R_BATTERY] = &info::batteryScreen; settings::sub[settings::R_STORAGE] = &info::storageScreen; settings::sub[settings::R_ABOUT] = &info::aboutScreen; settings::sub[settings::R_PORTAL] = &info::portalScreen; settings::sub[settings::R_MANGA] = &mangaui::settingsScreen; settings::sub[settings::R_ARTICLES] = &articlesui::settingsScreen;
  book::shelfSetup(); shelf::fetch = syncUrl.empty() ? simFetch : curlFetch; update::stream = simStream;
  if (!syncUrl.empty()) { cloud::http = curlHttp; if (!cloud::configure(syncUrl, syncKey)) { fprintf(stderr, "sim: -sync needs an https address and a key of 24-128 characters\n"); return 2; } }
  else if (!cloudDir.empty()) { cloud::http = simHttp; cloud::configure("https://sim.cloud", "simulated-home-key-0123456789"); }
  widgets::check(); widgets::service(); widgets::changed = false; ui::push(&homeScreen); ui::flush();
  try { for (int i = first; i < argc; i++) run(argv[i], i > first ? argv[i - 1] : ""); }
  catch (const std::exception &e) { fprintf(stderr, "sim: %s\n", e.what()); return 1; }
  if (serve) {
    char line[256]; panel.shot(serve); printf("ok none %d %d %d\n", cv.W, cv.H, panel.held); fflush(stdout);
    while (fgets(line, sizeof line, stdin)) {
      line[strcspn(line, "\r\n")] = 0; if (!*line) continue;
      try { run(line, ""); panel.shot(serve); Canvas held; held.setRotation(panel.held); printf("ok %s %d %d %d\n", panel.last, held.W, held.H, panel.held); }
      catch (const std::exception &e) { printf("err %s\n", e.what()); }
      fflush(stdout);
    }
  }
  return 0;
}
