#pragma once
// Spotify: what is playing, transport and a volume stepper. The picture changes when the track or its state does,
// not as time passes: the position is as of the last poll. No header: the album art goes to the top, and a swipe
// from the left (or Select) goes back.
#include "../ui/ui.h"

namespace spotify {
using namespace ui;

enum Cmd { PREV, TOGGLE, NEXT, VOL_DOWN, VOL_UP };
void (*command)(int);   // set by the Spotify service
std::vector<uint8_t> art; int artW = 0, artH = 0;   // the album cover as grey pixels, filled in by the service; empty until it has one

struct Spotify : Paged {
  // five controls, in focus order
  int count() override { return 5; }
  int perPage() override { return 5; }
  Rect slot(int k) override {
    bool p = portrait(); int cx = p ? 240 : 604, ty = p ? 656 : 318, big = p ? 96 : 84, small = p ? 72 : 64, gap = p ? 28 : 24, vy = p ? 752 : 408, x0 = p ? 40 : 432, w = p ? 400 : 344;
    switch (k) {
      case PREV: return {cx - big / 2 - gap - small, ty - small / 2, small, small};
      case TOGGLE: return {cx - big / 2, ty - big / 2, big, big};
      case NEXT: return {cx + big / 2 + gap, ty - small / 2, small, small};
      case VOL_DOWN: return {x0, vy - 24, 48, 48};
      default: return {x0 + w - 48, vy - 24, 48, 48};
    }
  }
  Rect focusRect(int k) override { Rect r = slot(k); return {r.x - 6, r.y - 6, r.w + 12, r.h + 12}; }
  void activate(int i) override { if (command && now.valid) command(i); invalidate(); }
  static std::string clock(int s) { char b[12]; snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60); return b; }
  void draw() override {
    bool p = portrait(); Rect art = p ? Rect{72, 72, 336, 336} : Rect{24, 72, 384, 384};
    cv.clear(); statusBar();
    if (now.valid && !spotify::art.empty()) greyImage(art, spotify::art, artW, artH, 2, 16, true);   // dithered to ink and paper, so the screen still refreshes fast
    else {
      fillRound(art.x, art.y, art.w, art.h, 16, LIGHT); outline(art.x, art.y, art.w, art.h, 16);
      fillRound(art.x + art.w / 2 - 44, art.y + art.h / 2 - 44, 88, 88, 44, WHITE); icon(IC56, art.x + art.w / 2, art.y + art.h / 2, IC_MUSIC);
    }
    int x0 = p ? 40 : 432, w = p ? 400 : 344, tx = p ? 240 : 432; Align al = p ? CENTER : LEFT; int tw = p ? 432 : 344;
    if (!now.valid) {
      text(F28B, tx, p ? 451 : 111, now.linked ? "Nothing playing" : "Not linked yet", al);
      text(F24, tx, p ? 487 : 147, fit(F24, now.linked ? "Start music on a phone or computer" : "Sign in from a computer over USB", tw), al); drawPaging(); return;
    }
    text(F28B, tx, p ? 451 : 111, fit(F28B, now.title, tw), al); text(F24, tx, p ? 487 : 147, fit(F24, now.artist, tw), al);
    std::string dev = "Playing on " + now.device; int dw = 22 + 8 + width(F22, dev), dx = p ? 240 - dw / 2 : 432, dy = p ? 522 : 182;
    icon(IC22, dx + 11, dy, IC_SMARTPHONE); text(F22, dx + 30, dy, dev);
    int by = p ? 560 : 224; bar(x0, by, w, now.durSec ? now.posSec * 100 / now.durSec : 0);
    text(F20, x0, by + 22, clock(now.posSec)); text(F20, x0 + w, by + 22, clock(now.durSec), RIGHT);
    Rect r = slot(PREV); outline(r.x, r.y, r.w, r.h, r.w / 2); icon(p ? IC32 : IC28, r.x + r.w / 2, r.y + r.h / 2, IC_SKIP_BACK);
    r = slot(TOGGLE); cv.fillCircle(r.x + r.w / 2, r.y + r.h / 2, r.w / 2, BLACK); icon(p ? IC42 : IC36, r.x + r.w / 2 + (now.playing ? 0 : 2), r.y + r.h / 2, now.playing ? IC_PAUSE : IC_PLAY, WHITE);
    r = slot(NEXT); outline(r.x, r.y, r.w, r.h, r.w / 2); icon(p ? IC32 : IC28, r.x + r.w / 2, r.y + r.h / 2, IC_SKIP_FORWARD);
    r = slot(VOL_DOWN); outline(r.x, r.y, 48, 48, 24); icon(IC24, r.x + 24, r.y + 24, IC_MINUS);
    r = slot(VOL_UP); outline(r.x, r.y, 48, 48, 24); icon(IC24, r.x + 24, r.y + 24, IC_PLUS);
    int sw = p ? 20 : 16, bx = p ? 104 : 488, vy = r.y + 24, lit = (now.volume + 5) / 10;   // ten level blocks 8 apart, no slider to drag
    for (int i = 0; i < 10; i++) { int a = bx + i * (sw + 8); if (i < lit) fillRound(a, vy - 10, sw, 20, 4); else outline(a, vy - 10, sw, 20, 4); }
    drawPaging();
  }
  bool onEvent(const Event &e) override {
    return Paged::onEvent(e);
  }
} spotifyScreen;

}  // namespace spotify
