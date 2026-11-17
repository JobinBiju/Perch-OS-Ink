#pragma once
// Spotify: what is playing, transport and a volume stepper. The picture changes when the track or its state does,
// not as time passes: the position is as of the last poll.
#include "../ui/ui.h"

namespace spotify {
using namespace ui;

enum Cmd { PREV, TOGGLE, NEXT, VOL_DOWN, VOL_UP };
void (*command)(int);   // set by the Spotify service

struct Spotify : Paged {
  // five controls, in focus order
  int count() override { return 5; }
  int perPage() override { return 5; }
  Rect slot(int k) override {
    bool p = portrait(); int cx = p ? 240 : 576, ty = p ? 652 : 350, big = p ? 96 : 84, small = p ? 72 : 64, vy = p ? 748 : 432, x0 = p ? 40 : 376;
    switch (k) {
      case PREV: return {cx - big / 2 - 28 - small, ty - small / 2, small, small};
      case TOGGLE: return {cx - big / 2, ty - big / 2, big, big};
      case NEXT: return {cx + big / 2 + 28, ty - small / 2, small, small};
      case VOL_DOWN: return {x0, vy - 24, 48, 48};
      default: return {x0 + 400 - 48, vy - 24, 48, 48};
    }
  }
  Rect focusRect(int k) override { Rect r = slot(k); return {r.x - 6, r.y - 6, r.w + 12, r.h + 12}; }
  void activate(int i) override { if (command && now.valid) command(i); invalidate(); }
  static std::string clock(int s) { char b[12]; snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60); return b; }
  void draw() override {
    bool p = portrait(); Rect art = p ? Rect{108, 136, 264, 264} : Rect{24, 128, 328, 328};
    cv.clear(); statusBar(); navHeader("Spotify");
    fillRound(art.x, art.y, art.w, art.h, 16, LIGHT); outline(art.x, art.y, art.w, art.h, 16);
    fillRound(art.x + art.w / 2 - 44, art.y + art.h / 2 - 44, 88, 88, 44, WHITE); icon(IC56, art.x + art.w / 2, art.y + art.h / 2, IC_MUSIC);
    int x0 = p ? 40 : 376, w = 400, tx = p ? 240 : 376; Align al = p ? CENTER : LEFT; int tw = p ? 432 : 400;
    if (!now.valid) { text(F30B, tx, p ? 439 : 151, "Nothing playing", al); text(F24, tx, p ? 475 : 187, "Start music on a phone or computer", al); drawPaging(); return; }
    text(F30B, tx, p ? 439 : 151, fit(F30B, now.title, tw), al); text(F24, tx, p ? 475 : 187, fit(F24, now.artist, tw), al);
    std::string dev = "Playing on " + now.device; int dw = 22 + 8 + width(F22, dev), dx = p ? 240 - dw / 2 : 376, dy = p ? 510 : 222;
    icon(IC22, dx + 11, dy, IC_SMARTPHONE); text(F22, dx + 30, dy, dev);
    int by = p ? 552 : 260; bar(x0, by, w, now.durSec ? now.posSec * 100 / now.durSec : 0);
    text(F20M, x0, by + 22, clock(now.posSec)); text(F20M, x0 + w, by + 22, clock(now.durSec), RIGHT);
    Rect r = slot(PREV); outline(r.x, r.y, r.w, r.h, r.w / 2); icon(p ? IC32 : IC28, r.x + r.w / 2, r.y + r.h / 2, IC_SKIP_BACK);
    r = slot(TOGGLE); cv.fillCircle(r.x + r.w / 2, r.y + r.h / 2, r.w / 2, BLACK); icon(p ? IC42 : IC36, r.x + r.w / 2 + (now.playing ? 0 : 2), r.y + r.h / 2, now.playing ? IC_PAUSE : IC_PLAY, WHITE);
    r = slot(NEXT); outline(r.x, r.y, r.w, r.h, r.w / 2); icon(p ? IC32 : IC28, r.x + r.w / 2, r.y + r.h / 2, IC_SKIP_FORWARD);
    r = slot(VOL_DOWN); outline(r.x, r.y, 48, 48, 24); icon(IC24, r.x + 24, r.y + 24, IC_MINUS);
    r = slot(VOL_UP); outline(r.x, r.y, 48, 48, 24); icon(IC24, r.x + 24, r.y + 24, IC_PLUS);
    int bx = x0 + 60, bw = w - 120, vy = r.y + 24, lit = (now.volume + 5) / 10;   // ten level blocks, no slider to drag
    for (int i = 0; i < 10; i++) { int a = bx + (bw + 6) * i / 10, z = bx + (bw + 6) * (i + 1) / 10 - 6; if (i < lit) fillRound(a, vy - 10, z - a, 20, 4); else outline(a, vy - 10, z - a, 20, 4); }
    drawPaging();
  }
} spotifyScreen;

}  // namespace spotify
