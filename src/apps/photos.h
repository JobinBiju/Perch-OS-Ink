#pragma once
// Photos: a grid of the pictures in the photos folder, and one picture at a time filling the screen.
// The grid is ink and paper only, so it turns and fills in by fast refresh; a tile shows the image glyph until its
// picture has been prepared (see sys/photos.h), which the board does between touches, the visible page first.
// The viewer shows the whole picture, never cropped, in the panel's four greys. A tap brings up a strip with its
// number and name (the picture stays in greys: going to ink and paper and back would cost two slower refreshes);
// left and right turn to the next picture.
#include "../ui/ui.h"
#include "../sys/photos.h"

namespace gallery {
using namespace ui;

struct Viewer : Screen {
  int at = 0; bool controls = false, fresh = true, sure = false;   // sure: Delete has been tapped once and asks to be tapped again
  std::vector<uint8_t> px; int pw = 0, ph = 0, held = -1;   // the picture last read, so a tap does not read it again
  void open(int i) { at = i; controls = sure = false; fresh = true; push(this); }
  Rect del() const { return {W() - 24 - 136, H() - 56, 136, 48}; }
  int n() const { return (int)photos::names.size(); }
  bool ready() { return photos::known(at) == photos::READY; }
  bool grey() const override { return at < (int)photos::state.size() && photos::state[at] == photos::READY; }
  bool busy() override { return n() && photos::known(at) == photos::UNKNOWN; }
  void work() override { photos::prepare(at); fresh = true; invalidate(); }
  void message(const char *icn, const char *head, const std::string &sub) {
    int cy = H() / 2 + 18; icon(IC56, W() / 2, cy - 62, icn); text(F28S, W() / 2, cy, head, CENTER); text(F22, W() / 2, cy + 40, fit(F22, sub, W() - 48), CENTER);
  }
  void draw() override {
    char b[24]; cv.clear();
    if (!n()) { message(IC_IMAGE, "No photos yet", ""); return; }
    snprintf(b, sizeof b, "%d of %d", at + 1, n());
    photos::State s = photos::known(at);
    if (s == photos::UNKNOWN) { message(IC_IMAGE, "Preparing photo", b); return; }
    if (s == photos::READY && !blit()) {   // the first time this way up: fitted and dithered, which takes a second or two, then kept
      if (held != at) held = photos::view(at, px, pw, ph) ? at : -1;
      if (held == at) {   // the whole picture, centred, with paper either side
        int w = W(), h = (int)((long long)ph * W() / pw); if (h > H()) { h = H(); w = (int)((long long)pw * H() / ph); }
        greyImage({(W() - w) / 2, (H() - h) / 2, w, h}, px, pw, ph, 4, 0, false); keep();
      } else s = photos::BAD;
    }
    if (s != photos::READY) message(IC_IMAGE, "This photo can't be shown", photos::names[at]);
    else { if (fresh) refresher.clearFirst = true; fresh = false; }   // each picture on a cleared screen; its strip coming and going does not need that
    if (controls) {
      fill(0, 0, W(), SB_H, WHITE); statusBar(); rule(0, SB_H, W());
      int y = H() - 64; fill(0, y, W(), 64, WHITE); rule(0, y - 1, W());
      int cw = text(F24S, 24, y + 32, b); Rect d = del();
      text(F22, 24 + cw + 16, y + 32, fit(F22, photos::names[at], d.x - 16 - (24 + cw + 16)));
      if (sure) { fillRound(d.x, d.y, d.w, d.h, 24); text(F22S, d.x + d.w / 2, d.y + 24, "Tap again", CENTER, WHITE); }   // the second tap deletes
      else { outline(d.x, d.y, d.w, d.h, 24); text(F22S, d.x + d.w / 2, d.y + 24, "Delete", CENTER); }
    }
  }
  // The screen as it was drawn for this picture, two bits a pixel, kept beside it for each way up: showing a picture
  // again is then one small read instead of fitting and dithering it. Dark mode's turning-over is not kept in it.
  std::string frame() const { return photos::cached(at, portrait() ? ".vp" : ".vl"); }
  bool blit() {
    FILE *f = fopen(frame().c_str(), "rb"); if (!f) return false;
    int w = W(), h = H(), flip = cfg.dark ? 3 : 0; std::vector<uint8_t> b((size_t)w * h / 4); bool ok = fread(b.data(), 1, b.size(), f) == b.size(); fclose(f);
    if (ok) for (int y = 0, i = 0; y < h; y++) for (int x = 0; x < w; x++, i++) cv.set(x, y, (Ink)(((b[i >> 2] >> ((3 - (i & 3)) * 2)) & 3) ^ flip));
    return ok;
  }
  void keep() {
    int w = W(), h = H(), flip = cfg.dark ? 3 : 0; std::vector<uint8_t> b((size_t)w * h / 4, 0);
    for (int y = 0, i = 0; y < h; y++) for (int x = 0; x < w; x++, i++) b[i >> 2] |= ((cv.get(x, y) ^ flip) & 3) << ((3 - (i & 3)) * 2);
    if (FILE *f = fopen(frame().c_str(), "wb")) { bool ok = fwrite(b.data(), 1, b.size(), f) == b.size(); fclose(f); if (!ok) remove(frame().c_str()); }
  }
  void go(int d) { int i = at + d; if (i < 0 || i >= n()) return; at = i; fresh = true; sure = false; invalidate(); }
  void discard() {   // off the device; the next picture takes its place, or the grid when that was the last
    if (!photos::erase(at)) { sure = false; invalidate(); return; }
    photos::changed = true; held = -1; sure = controls = false; fresh = true;
    if (!n()) { onBack(); pop(); return; }
    if (at >= n()) at = n() - 1;
    invalidate();
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Swipe && (e.arg == DIR_LEFT || e.arg == DIR_RIGHT)) { go(e.arg == DIR_LEFT ? 1 : -1); return true; }
    if (e.type == Ev::Swipe) return true;   // up and down do nothing here
    if (e.type == Ev::Key && e.arg != hal::ACT_SELECT) { go(e.arg == hal::ACT_NEXT ? 1 : -1); return true; }
    if (e.type == Ev::Tap && controls && n() && inside(del(), e.x, e.y)) { if (sure) discard(); else { sure = true; invalidate(); } return true; }
    if (e.type == Ev::Tap) { controls = !controls; sure = false; invalidate(); return true; }
    return false;   // Select: back to the grid
  }
  void onBack() override { px.clear(); px.shrink_to_fit(); held = -1; }
} viewer;

struct Grid : Paged {
  struct Tile { int i = -1, w = 0, h = 0; std::vector<uint8_t> px; };
  std::vector<Tile> tiles;   // the thumbnails of the page showing, so the minute passing does not read them all again
  int count() override { return (int)photos::names.size(); }
  int perPage() override { return portrait() ? 12 : 10; }
  int dotsY() override { return portrait() ? 755 : 463; }
  Rect slot(int k) override { return portrait() ? Rect{24 + k % 3 * 148, 116 + k / 3 * 148, 136, 136} : Rect{28 + k % 5 * 152, 128 + k / 5 * 152, 136, 136}; }
  Rect focusRect(int k) override { Rect r = slot(k); return {r.x - 6, r.y - 6, r.w + 12, r.h + 12}; }
  void activate(int i) override { viewer.open(i); }
  void enter() override { photos::scan(); tiles.clear(); focus = -1; clamp(); }
  // the page showing comes first, then the rest, so opening any picture later is quick
  int todo() { int per = perPage(), i = photos::next(page * per, page * per + per); return i >= 0 ? i : photos::next(0, count()); }
  bool busy() override { return photos::changed || todo() >= 0; }
  void work() override {
    if (photos::changed) { photos::scan(); tiles.clear(); invalidate(); return; }   // pictures arrived from the photos page
    int i = todo(); if (i >= 0) { photos::prepare(i); invalidate(); }
  }
  Tile *tile(int i) {
    for (auto &t : tiles) if (t.i == i) return &t;
    Tile t; t.i = i; if (!photos::thumb(i, t.px, t.w, t.h)) return nullptr;
    tiles.push_back(std::move(t)); return &tiles.back();
  }
  void draw() override {
    clamp(); cv.clear(); statusBar(); navHeader("Photos");
    int n = count(), per = perPage(); char b[32];
    if (!n) {
      bool p = portrait(); int cy = p ? 400 : 240; icon(IC56, W() / 2, cy - 62, IC_IMAGE); text(F28S, W() / 2, cy, "No photos yet", CENTER);
      if (st.wifi && st.host[0]) {   // a board with a photos page says where it is
        std::string a = std::string(st.host) + "/photos";
        if (p) { text(F22, W() / 2, cy + 44, "Send pictures from a browser at", CENTER); text(F22S, W() / 2, cy + 72, a, CENTER); }
        else { int w1 = width(F22, "Send pictures from a browser at "), w2 = width(F22S, a), x = (W() - w1 - w2) / 2; text(F22, x, cy + 44, "Send pictures from a browser at "); text(F22S, x + w1, cy + 44, a); }
      }
      else if (p) { text(F22, W() / 2, cy + 44, "Put pictures in the photos folder", CENTER); text(F22, W() / 2, cy + 72, "on the SD card", CENTER); }
      else text(F22, W() / 2, cy + 44, "Put pictures in the photos folder on the SD card", CENTER);
      return;
    }
    int done = 0; for (int i = 0; i < n; i++) if (photos::known(i) != photos::UNKNOWN) done++;
    if (done < n) snprintf(b, sizeof b, "Preparing %d of %d", done + 1, n); else snprintf(b, sizeof b, n == 1 ? "%d photo" : "%d photos", n);
    text(F22, W() - 24, 84, b, RIGHT);
    for (auto it = tiles.begin(); it != tiles.end();) { if (it->i / per != page) it = tiles.erase(it); else ++it; }   // another page, or the screen turned
    for (int k = 0; k < per && page * per + k < n; k++) {
      int i = page * per + k; Rect r = slot(k); Tile *t = photos::known(i) == photos::READY ? tile(i) : nullptr;
      if (t) greyImage(r, t->px, t->w, t->h, 2, 6, true);
      else { outline(r.x, r.y, r.w, r.h, 6); icon(IC40, r.x + r.w / 2, r.y + r.h / 2, IC_IMAGE); }   // not prepared yet, or one that cannot be shown
    }
    drawPaging();
  }
  void onBack() override { tiles.clear(); tiles.shrink_to_fit(); }
} grid;

}  // namespace gallery
