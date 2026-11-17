// Desktop simulator: the same UI code as the device, with a "panel" that writes PNG files.
//   sim <screen> <rotation 0..3> <out.png> [page]     screen: home | settings
// The picture is written the way the device would be held for that rotation. A mono refresh is shown in pure
// black and white, a grey one in four levels, as the glass would show them.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "../../ui/ui.h"
#include "../../apps/home.h"
#include "../../apps/settings.h"

// ---- minimal PNG writer: 8-bit greyscale, stored (uncompressed) deflate blocks ----
static uint32_t crcTable[256];
static uint32_t crc32(uint32_t c, const uint8_t *p, size_t n) {
  if (!crcTable[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320u ^ (k >> 1) : k >> 1; crcTable[i] = k; }
  c = ~c; while (n--) c = crcTable[(c ^ *p++) & 0xFF] ^ (c >> 8); return ~c;
}
static void chunk(FILE *f, const char *type, const std::vector<uint8_t> &d) {
  uint8_t len[4] = {(uint8_t)(d.size() >> 24), (uint8_t)(d.size() >> 16), (uint8_t)(d.size() >> 8), (uint8_t)d.size()};
  fwrite(len, 1, 4, f); fwrite(type, 1, 4, f); if (!d.empty()) fwrite(d.data(), 1, d.size(), f);
  uint32_t c = crc32(crc32(0, (const uint8_t *)type, 4), d.data(), d.size());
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
struct SimPanel : hal::Panel {
  const char *path = "out.png"; int held = 0;   // held: rotation the viewer holds the device at
  bool begin() override { return true; }
  void sleep() override {}
  void refresh(const uint8_t *fb, Rect, hal::Refresh mode) override {
    Canvas view; memcpy(view.fb, fb, sizeof view.fb); view.setRotation(held);
    std::vector<uint8_t> g(view.W * view.H);
    for (int y = 0; y < view.H; y++) for (int x = 0; x < view.W; x++) {
      int v = view.get(x, y); if (mode != hal::Refresh::Grey) v = v >= 2 ? 3 : 0;   // a mono waveform shows two levels only
      g[y * view.W + x] = v * 85;
    }
    if (!writePng(path, view.W, view.H, g)) { fprintf(stderr, "sim: cannot write %s\n", path); exit(1); }
  }
};
static SimPanel panel;
static hal::Board simBoard = {"reTerminal Sticky (simulated)", 20, &panel, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
hal::Board &hal::board() { return simBoard; }

static void fakeState() {
  st.hour = 10; st.min = 24; st.wday = 2; st.day = 17; st.month = 11;
  st.wifi = true; strcpy(st.ssid, "Home"); st.batPct = 86; st.external = false;
  st.envValid = true; st.inTemp = 24.6f; st.inHum = 58;
  strcpy(cfg.city, "Kochi");
  wx.valid = true; wx.code = 2; wx.temp = 29; wx.hi = 31; wx.lo = 24; strcpy(wx.cond, "Partly cloudy");
}

int main(int argc, char **argv) {
  if (argc < 4) { fprintf(stderr, "usage: sim <home|settings> <rotation 0..3> <out.png> [page]\n"); return 2; }
  fakeState();
  int rot = atoi(argv[2]) & 3; panel.path = argv[3]; panel.held = rot;
  cfg.rot = rot; cv.setRotation(rot);
  home::Home homeScreen; settings::Settings settingsScreen;
  ui::Screen *s = nullptr;
  if (!strcmp(argv[1], "home")) s = &homeScreen;
  else if (!strcmp(argv[1], "settings")) { settingsScreen.page = argc > 4 ? atoi(argv[4]) : 0; s = &settingsScreen; }
  else { fprintf(stderr, "sim: unknown screen %s\n", argv[1]); return 2; }
  cv.mono = !s->grey(); s->draw();
  hal::board().panel->refresh(cv.fb, cv.dirty, s->grey() ? hal::Refresh::Grey : hal::Refresh::Full);
  return 0;
}
