#pragma once
// Weather: now, three figures, the room's own reading on boards with a sensor, and five days with range bars.
#include "home.h"

namespace weather {
using namespace ui;
using home::shownTemp; using home::weatherIcon;

struct Weather : Screen {
  // three labelled figures; the narrower landscape strip takes the values a size down
  void stats(const Rect &r) {
    char b[3][24]; static const char *const L[3] = {"High / Low", "Humidity", "Wind"}; card(r);
    snprintf(b[0], 24, "%d° / %d°", shownTemp(wx.hi), shownTemp(wx.lo)); snprintf(b[1], 24, "%d%%", wx.humidity); snprintf(b[2], 24, "%d km/h", wx.wind);
    for (int i = 0; i < 3; i++) {
      int x0 = r.x + r.w * i / 3, x1 = r.x + r.w * (i + 1) / 3, cx = (x0 + x1) / 2;
      text(r.w < 400 ? F24S : F26S, cx, r.y + r.h / 2 - 13, b[i], CENTER); text(F20M, cx, r.y + r.h / 2 + 17, L[i], CENTER);
      if (i < 2) fill(x1, r.y + 14, 1, r.h - 28);
    }
  }
  void days(const Rect &r, int rowH) {
    static const char *const WD[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"}; char b[8];
    int lo = 99, hi = -99; for (auto &d : wx.days) { if (d.lo < lo) lo = d.lo; if (d.hi > hi) hi = d.hi; }
    lo -= 2; hi += 1; card(r);   // one scale for all five bars
    for (int i = 0; i < 5; i++) {
      const Day &d = wx.days[i]; int y = r.y + 2 + i * rowH, cy = y + rowH / 2, x = r.x + 22, right = r.x + r.w - 22;
      text(i ? F24 : F24B, x, cy, i ? WD[d.wday % 7] : "Today"); icon(IC32, x + 78 + 14 + 16, cy, weatherIcon(d.code));
      int tx = x + 78 + 14 + 32 + 14; snprintf(b, sizeof b, "%d°", shownTemp(d.lo)); text(F22, tx + 40, cy, b, RIGHT);
      snprintf(b, sizeof b, "%d°", shownTemp(d.hi)); text(F22B, right - 40, cy, b);
      int bx = tx + 40 + 14, bw = right - 40 - 14 - bx, a = bx + bw * (d.lo - lo) / (hi - lo), z = bx + bw * (d.hi - lo) / (hi - lo);
      fillRound(bx, cy - 4, bw, 8, 4, LIGHT); fillRound(a, cy - 4, z - a < 8 ? 8 : z - a, 8, 4, BLACK);
      if (i < 4) rule(x, y + rowH - 1, r.w - 44);
    }
  }
  void draw() override {
    bool p = portrait(); char b[32];
    cv.clear(); statusBar(); navHeader(cfg.city[0] ? cfg.city : "Weather");
    if (!wx.valid) { text(F28S, W() / 2, H() / 2 - 8, "No forecast yet", CENTER); text(F22, W() / 2, H() / 2 + 32, "It appears once Wi-Fi is connected", CENTER); return; }
    const Font &big = p ? F112X : F104X, &gl = p ? IC112 : IC100; int gs = p ? 112 : 100, gap = p ? 20 : 18;
    snprintf(b, sizeof b, "%d°", shownTemp(wx.temp));
    int tw = width(big, b, -3), cx = p ? 240 : 200, x = cx - (gs + gap + tw) / 2, cy = p ? 192 : 184;
    icon(gl, x + gs / 2, cy, weatherIcon(wx.code)); text(big, x + gs + gap, cy, b, LEFT, BLACK, -3);
    text(p ? F30S : F28S, cx, p ? 278 : 266, wx.cond, CENTER);
    if (st.envValid) snprintf(b, sizeof b, "%.1f° · %d%%", cfg.fahrenheit ? st.inTemp * 9 / 5 + 32 : st.inTemp, (int)(st.inHum + 0.5f));
    if (p) {
      stats({24, 316, 432, 92});
      if (st.envValid) { card({24, 420, 432, 56}); icon(IC26, 24 + 22 + 13, 448, IC_HOUSE); text(F24, 24 + 22 + 36, 448, "Indoor"); text(F24S, 456 - 22, 448, b, RIGHT); }
      days({24, st.envValid ? 488 : 432, 432, 5 * 57 + 4}, 57);
    } else {
      if (st.envValid) { int w = 26 + 10 + width(F24, "Indoor") + 14 + width(F24S, b), ix = 200 - w / 2; icon(IC26, ix + 13, 324, IC_HOUSE); int lw = text(F24, ix + 36, 324, "Indoor"); text(F24S, ix + 36 + lw + 14, 324, b); }
      stats({24, 364, 352, 92}); days({400, 128, 376, 5 * 64 + 4}, 64);
    }
  }
} weatherScreen;

}  // namespace weather
