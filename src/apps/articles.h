#pragma once
// Articles: one hub (the newest posts of the favourites, the posts kept for good, then each publication followed in the
// portal), a publication's posts, a sheet of what can be done with one post, and Settings > Articles. A post on the
// device opens in the book reader: it is a small book (sys/articles.h), so the typefaces, the place, highlights and the
// dictionary all work in it as they do in one; the reader draws its head and its end card from what is filled in here.
// Every list is in pages. With the buttons: holding Up or Down brings the outline, which then goes post, that post's
// "more" button, next post; OK opens the post, or the sheet from the button.
#include <time.h>
#include "../ui/ui.h"
#include "../ui/checknow.h"
#include "../ui/chooser.h"
#include <set>
#include "../sys/articles.h"
#include "settings.h"
#include "reader.h"

namespace articlesui {
using namespace ui;

// ---- words ----
static const char *const MON[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
inline std::string dateOf(uint32_t t) {   // "4 Dec"
  if (!t) return ""; time_t tt = t; struct tm g; gmtime_r(&tt, &g); char b[16]; snprintf(b, sizeof b, "%d %s", g.tm_mday, MON[g.tm_mon % 12]); return b;
}
inline int minutesOf(const articles::Post &p) { int m = (p.words + 229) / 230; return p.words ? (m < 1 ? 1 : m) : 0; }
inline std::string join(const std::string &a, const std::string &b) { return a.empty() ? b : b.empty() ? a : a + " \xC2\xB7 " + b; }
inline std::string metaOf(const articles::Post &p) {   // "5 Dec · 8 min"
  char b[16] = ""; if (p.words) snprintf(b, sizeof b, "%d min", minutesOf(p)); return join(dateOf(p.date), b);
}
inline std::string whenOf(const articles::Post &p) {   // the reader's byline: "DEC 04, 2026 · 9 MIN"
  char d[24] = "", m[16] = "";
  if (p.date) { time_t tt = p.date; struct tm g; gmtime_r(&tt, &g); snprintf(d, sizeof d, "%s %02d, %d", MON[g.tm_mon % 12], g.tm_mday, g.tm_year + 1900); for (char *c = d; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32; }
  if (p.words) snprintf(m, sizeof m, "%d MIN", minutesOf(p));
  return join(d, m);
}
inline std::string ago(uint32_t t) {   // "10 min ago"; nothing when it never happened or the clock is not set
  uint32_t now = articles::epoch(); if (t < 1000000000u || !now || t - 3600 > now) return "";
  uint32_t d = now > t ? now - t : 0; char b[24];   // a clock set back a little since: still "just now"
  if (d < 60) return "just now";
  if (d < 3600) snprintf(b, sizeof b, "%d min ago", (int)(d / 60)); else if (d < 86400) snprintf(b, sizeof b, "%d h ago", (int)(d / 3600)); else snprintf(b, sizeof b, "%d d ago", (int)(d / 86400));
  return b;
}
inline std::string updated(uint32_t t, bool capital = false) { std::string a = ago(t); return a.empty() ? a : std::string(capital ? "Updated " : "updated ") + a; }
inline std::string sizeText(uint64_t n) {   // "84 KB", "3.4 MB"
  char b[24]; if (n < 1000 * 1024) snprintf(b, sizeof b, "%d KB", n ? (int)((n + 1023) / 1024) : 0); else snprintf(b, sizeof b, "%.1f MB", n / 1048576.0); return b;
}
inline std::string count(int n, const char *one, const char *many) { char b[40]; snprintf(b, sizeof b, "%d %s", n, n == 1 ? one : many); return b; }
inline bool offline() { return !st.wifi || !cfg.wifiOn || cfg.airplane || !cloud::on(); }

// the line under a title: an icon, or none, and words
struct Status { const char *icn; std::string words; bool bold = false; };
inline Status hubStatus() {
  if (offline()) return {IC_WIFI_OFF, join("Offline", updated(articles::listedAt))};
  return {nullptr, updated(articles::listedAt, true)};
}

// a publication's picture in its tile, when the service had one ("PG", 8 bits a pixel): the greys as a fine pattern of
// ink, as a writer's picture is in the reader, corners rounded as the tile's
inline bool logo(const Rect &r, const std::string &path) {
  FILE *f = fopen(path.c_str(), "rb"); if (!f) return false;
  uint8_t h[8]; std::vector<uint8_t> px; int pw = 0, ph = 0; bool ok = false;
  if (fread(h, 1, 8, f) == 8 && h[0] == 'P' && h[1] == 'G' && h[2] == 8 && h[3] == 0) { pw = h[4] | h[5] << 8; ph = h[6] | h[7] << 8; if (pw > 0 && ph > 0 && pw <= 256 && ph <= 256) { px.resize((size_t)pw * ph); ok = fread(px.data(), 1, px.size(), f) == px.size(); } }
  fclose(f); if (!ok) return false;
  static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  const int R = 6;
  for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) {
    int cx = x < R ? R - x : x >= r.w - R ? x - (r.w - R - 1) : 0, cy = y < R ? R - y : y >= r.h - R ? y - (r.h - R - 1) : 0;
    if (cx * cx + cy * cy > R * R) continue;   // outside the rounded corner
    int v = px[(size_t)(y * ph / r.h) * pw + x * pw / r.w]; bool ink = v < BAYER[(r.y + y) & 3][(r.x + x) & 3] * 16 + 8;
    cv.set(r.x + x, r.y + y, ink ? BLACK : WHITE);
  }
  outline(r.x, r.y, r.w, r.h, R);
  return true;
}

// ---- the parts every screen here shares ----
static constexpr int DROP = 8;                  // the title row sits this much lower than other apps', for room under the status bar
static constexpr Rect BACK = {0, 56, 56, 64};   // the chevron's touch area
// status bar, the title (after a back chevron on every screen but the hub), and the status line: under the title
// upright, beside it sideways
// `chk`: the screen has the "check now" button, at the end of the title row, and everything else ends before it
// `before`: room kept for one more control before the button (the hub's order); `drop`: the lists' roomier title row
inline void chrome(const std::string &title, bool back, const Status &s = Status{nullptr, ""}, const CheckNow *chk = nullptr, bool chkFocus = false, int before = 0, int drop = 0) {
  cv.clear(); statusBar(); bool p = portrait(); int cy = SB_H + NAV_H / 2 + drop, sy = drop ? 152 : 128, x = back ? 56 : M, end = W() - M - (chk ? CheckNow::ROOM : 0) - before, room = end - x;
  const Font &sf = s.bold ? F22S : F22;
  if (chk) chk->drawButton(chkFocus);
  if (!p && !s.words.empty()) {
    int w = text(sf, end, cy, s.words, RIGHT); if (s.icn) { icon(IC24, end - w - 24, cy, s.icn); w += 36; }
    room -= w + 24;
  }
  if (back) icon(IC28, 32, cy, IC_CHEVRON_LEFT);
  text(F32B, x, cy, fit(F32B, title, room));
  if (p && !s.words.empty()) { int tx = M; if (s.icn) { icon(IC24, M + 12, sy, s.icn); tx = 56; } text(sf, tx, sy, fit(sf, s.words, W() - M - tx)); }
}
// nothing to list: a glyph, a headline and a line or two, in the middle of the screen; a button under them when there
// is something to do about it
inline Rect messageButton() { return {W() / 2 - 216, H() / 2 + 120, 432, 64}; }
inline void message(const Font &ic, const char *icn, const char *head, const std::string &sub, const char *btn = nullptr) {
  int cy = H() / 2; icon(ic, W() / 2, cy - (ic.px > 40 ? 64 : 56), icn); text(F28S, W() / 2, cy + 4, head, CENTER);
  std::string l[2]; size_t nl = sub.find('\n'); int n = 2;   // two lines: broken where the words say when upright, else by width
  if (nl != std::string::npos && portrait()) { l[0] = sub.substr(0, nl); l[1] = sub.substr(nl + 1); }
  else { std::string one = sub; if (nl != std::string::npos) one[nl] = ' '; n = wrap(F22, one, portrait() ? 368 : 560, 2, l); }
  for (int i = 0; i < n; i++) text(F22, W() / 2, cy + 47 + i * 28, fit(F22, l[i], W() - 2 * M), CENTER);
  if (btn) button(messageButton(), btn, false);
}
inline void ring(const Rect &r) { outline(r.x, r.y, r.w, r.h, 20, 4); }
// the "more" glyph: the icon's three dots are 3 px across at this size and the design's 5, so it is struck again a
// pixel to each side
inline void dots(int cx, int cy) { static const int8_t D[5][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}}; for (auto &d : D) icon(IC32, cx + d[0], cy + d[1], IC_ELLIPSIS); }

// ---- a screen of things in pages, some pages unlike the others (the hub's cards are on its first page only) and
// some things inside others (a post's "more" button). A page is laid out as stops: places the outline can be, each
// with where a finger reaches it. Keys and touches mean what they do in ui::Paged. ----
struct Stop { Rect ring, hit; int id; };
struct Lister : Screen {
  int page = 0, focus = -1;   // focus: a stop of this page
  std::vector<Stop> stops;
  virtual int pageCount() = 0;
  virtual void layout() = 0;        // the stops of `page`, in the order the outline visits them
  virtual void act(int id) = 0;
  virtual bool back() { return true; }   // has the chevron
  // "check now": a screen that can says so and says what to ask; the button is then the last stop of every page
  static constexpr int CHECK = -100, SORT = -101;   // SORT: a control a screen draws itself, as the button is
  CheckNow chk;
  Lister() { chk.drop = DROP; }
  virtual bool canCheck() { return false; }
  virtual void checkNow() {}
  bool checkFocus() { return focus >= 0 && focus < (int)stops.size() && stops[focus].id == CHECK; }
  Status said(const Status &otherwise) { return chk.showing() ? Status{nullptr, chk.words(), chk.state == CheckNow::RESULT && chk.strong} : otherwise; }   // how a check went, for a moment, in the status line
  void go(int id) { if (id == CHECK) checkNow(); else act(id); }
  bool busy() override { return chk.busy(); }
  void work() override { chk.work(); }
  int dotsY() { return portrait() ? 755 : 447; }
  void settle() {
    int n = pageCount(); if (page >= n) page = n - 1; if (page < 0) page = 0;
    stops.clear(); layout(); if (canCheck()) stops.push_back({chk.button(), chk.button(), CHECK});
    if (focus >= (int)stops.size()) focus = (int)stops.size() - 1;
  }
  void turn(int d) { int p = page + d; if (p >= 0 && p < pageCount()) { page = p; invalidate(); } }
  void moveFocus(int d) {
    if (focus < 0) { if (stops.empty()) return; focus = d > 0 ? 0 : (int)stops.size() - 1; }
    else {
      focus += d;
      if (focus >= (int)stops.size()) { if (page + 1 < pageCount()) { page++; focus = 0; } else focus = (int)stops.size() - 1; }
      else if (focus < 0 && page > 0) { page--; settle(); focus = (int)stops.size() - 1; }   // above the very first stop the outline goes away
    }
    invalidate();
  }
  // dots and the outline: call at the end of draw()
  void paging() {
    int n = pageCount(), cy = dotsY(), x = W() / 2 - (n * 14 + (n - 1) * 10) / 2;
    if (n > 1) for (int i = 0; i < n; i++, x += 24) { if (i == page) cv.fillCircle(x + 7, cy, 7, BLACK); else outline(x, cy - 7, 14, 14, 7); }
    if (focus >= 0 && focus < (int)stops.size() && stops[focus].id >= -1) ring(stops[focus].ring);   // the button, the order and a tab draw their own
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick && articles::changed) { articles::changed = false; invalidate(); }
    settle(); bool key = e.type == Ev::Key || e.type == Ev::KeyLong;
    if (!key && e.type != Ev::Tick && e.type != Ev::Tilt && focus >= 0) { focus = -1; invalidate(); }   // touch puts the outline away
    if (key && e.arg != hal::ACT_SELECT) { int d = e.arg == hal::ACT_NEXT ? 1 : -1; if (e.type == Ev::KeyLong || focus >= 0) moveFocus(d); else turn(d); return true; }
    if (e.type == Ev::Key && e.arg == hal::ACT_SELECT && focus >= 0) { go(stops[focus].id); return true; }
    if (e.type == Ev::Swipe && e.arg == DIR_UP) { turn(1); return true; }
    if (e.type == Ev::Swipe && e.arg == DIR_DOWN) { turn(-1); return true; }
    if (e.type == Ev::Tap) {
      if (back() && inside(BACK, e.x, e.y)) { onBack(); pop(); return true; }
      if (pageCount() > 1 && inside({W() / 2 - 80, dotsY() - 23, 160, 48}, e.x, e.y)) { page = (page + 1) % pageCount(); invalidate(); return true; }
      for (int i = (int)stops.size() - 1; i >= 0; i--) if (inside(stops[i].hit, e.x, e.y)) { go(stops[i].id); return true; }   // the last first: a button inside a row is laid out after it
    }
    return false;
  }
};

// ---- a post that wants a subscription: why it is not here, and what would bring it ----
struct Gated : Screen {
  std::string sid, pid;
  Rect btn() { return portrait() ? Rect{24, 640, 432, 64} : Rect{416, 392, 360, 64}; }
  void draw() override {
    chrome("Subscribers only", true); bool p = portrait(); int w = p ? 432 : 360, sx = p ? 24 : 416, sy = p ? 348 : 112; std::string l[4];
    articles::Source *s = articles::find(sid); const articles::Post *po = nullptr; if (s) for (auto &q : s->posts) if (q.id == pid) po = &q;
    if (po) {
      int n = wrap(F28S, po->title, w, 2, l); for (int i = 0; i < n; i++) text(F28S, 24, 142 + i * 36, l[i]);
      text(F22, 24, 214, fit(F22, join(s->title, dateOf(po->date)), w));
    }
    rule(24, 243, w);
    int n = wrap(F24, "Only the opening of this post is public, so it is not on this device.", w, 3, l); for (int i = 0; i < n; i++) text(F24, 24, 275 + i * 30, l[i]);
    static const char *const STEP[3] = {"Get an inbox-feed address: a mailbox you read as a feed.", "Subscribe to this publication with that address.", "Add the feed in the Portal, under Articles."};
    text(F20M, sx, sy + 12, "TO READ IT HERE", LEFT, BLACK, 1);
    for (int i = 0; i < 3; i++) {
      int y = sy + 40 + i * 76; char d[2] = {(char)('1' + i), 0};
      cv.fillCircle(sx + 16, y + 21, 16, BLACK); text(F20B, sx + 16, y + 21, d, CENTER, WHITE);
      int m = wrap(F22, STEP[i], w - 48, 2, l); for (int k = 0; k < m; k++) text(F22, sx + 48, y + 15 + k * 28, l[k]);
    }
    button(btn(), "Back to posts", false);
  }
  bool onEvent(const Event &e) override {   // OK goes back; taken here, because on a board whose Select is its power button an unused press sleeps
    if ((e.type == Ev::Key && e.arg == hal::ACT_SELECT) || (e.type == Ev::Tap && (inside(btn(), e.x, e.y) || inside(BACK, e.x, e.y)))) { pop(); return true; }
    return e.type == Ev::Tap;
  }
} gatedScreen;

inline void openPost(articles::Source &s, articles::Post &p) {
  if (p.gate) { gatedScreen.sid = s.id; gatedScreen.pid = p.id; push(&gatedScreen); return; }
  if (p.here) { if (book::open(cv, articles::textPath(s, p))) push(&reader::pageScreen); return; }
  articles::ask(s, p); invalidate();   // not on the device: fetched, and opened with another tap once it is
}

// ---- the sheet: what can be done with one post, over the list it was opened from. It holds the post by its ids: the
// service may change the lists under it at any time ----
struct Sheet : Screen {
  enum { OPEN, FETCH, KEEP, UNKEEP, UNSAVE, REMOVE };
  struct Row { int what; const char *label; std::string value; };
  std::string sid, pid; int focus = -1; std::vector<Row> rows;
  bool find(articles::Source *&s, articles::Post *&p) { s = articles::find(sid); if (s) for (auto &q : s->posts) if (q.id == pid) { p = &q; return true; } return false; }
  void build() {
    rows.clear(); articles::Source *s; articles::Post *p; if (!find(s, p)) return;
    rows.push_back(p->here ? Row{OPEN, "Open", ""} : Row{FETCH, "Download", ""});
    if (articles::isReading(*s)) rows.push_back({UNSAVE, "Remove from Reading list", ""});
    else rows.push_back(p->flags & articles::KEEP ? Row{UNKEEP, "Remove from Reading list", ""} : Row{KEEP, "Add to Reading list", ""});
    if (p->here) rows.push_back({REMOVE, "Remove download", sizeText(articles::postBytes(*s, *p))});
  }
  void open(const articles::Source &s, const articles::Post &p, bool keys) { sid = s.id; pid = p.id; focus = keys ? 0 : -1; overlay = this; invalidate(); }
  void close() { overlay = nullptr; invalidate(); }
  int x0() { return (W() - 480) / 2; }
  int top() { return H() - 96 - 72 * (int)rows.size(); }
  Rect row(int i) { return {x0(), top() + 80 + i * 72, 480, 72}; }
  Rect closeBtn() { return {x0() + 408, top() + 8, 64, 64}; }
  void draw() override {
    build(); articles::Source *s; articles::Post *p; if (!find(s, p)) { overlay = nullptr; return; }
    int x = x0(), y = top(), pct = articles::readPct(*s, *p); char b[24] = "";
    fillRound(x, y, 480, H() - y + 24, 20, WHITE); outline(x, y, 480, H() - y + 24, 20);
    if (p->here && pct >= 97) snprintf(b, sizeof b, "read"); else if (p->here && pct >= 0) snprintf(b, sizeof b, "%d%% read", pct);
    text(F28S, x + 24, y + 30, fit(F28S, p->title, 368));
    text(F22, x + 24, y + 62, fit(F22, join(join(metaOf(*p), b), !articles::isReading(*s) && (p->flags & articles::KEEP) ? "in Reading list" : ""), 368));
    icon(IC28, x + 440, y + 40, IC_X);
    for (int i = 0; i < (int)rows.size(); i++) {
      Rect r = row(i); text(F28, r.x + 24, r.y + 36, rows[i].label); if (!rows[i].value.empty()) text(F22, r.x + 456, r.y + 36, rows[i].value, RIGHT);
      if (i + 1 < (int)rows.size()) rule(r.x + 24, r.y + 71, 432);
    }
    if (focus >= (int)rows.size()) { Rect c = closeBtn(); ring({c.x + 8, c.y + 8, 48, 48}); }
    else if (focus >= 0) { Rect r = row(focus); ring({r.x + 8, r.y + 4, 464, 64}); }
  }
  void choose(int i) {
    articles::Source *s; articles::Post *p; if (i < 0 || i >= (int)rows.size() || !find(s, p)) { close(); return; }
    switch (rows[i].what) {
      case OPEN: close(); openPost(*s, *p); break;
      case FETCH: articles::ask(*s, *p); close(); break;
      case KEEP: articles::keep(*s, *p, true); invalidate(); break;     // the sheet stays: its row now says "Stop keeping"
      case UNKEEP: articles::keep(*s, *p, false); invalidate(); break;
      case UNSAVE: articles::unsave(*s, *p); close(); break;
      case REMOVE: articles::forget(*s, *p); close(); break;
    }
  }
  bool onEvent(const Event &e) override {   // every event comes here while the sheet is up
    if (e.type == Ev::Tick) { articles::changed = false; return true; }   // the frame is drawn again anyway
    build(); int n = (int)rows.size();
    if (e.type == Ev::Tap) {
      focus = -1;
      if (inside(closeBtn(), e.x, e.y) || e.y < top() || e.x < x0() || e.x >= x0() + 480) { close(); return true; }
      for (int i = 0; i < n; i++) if (inside(row(i), e.x, e.y)) { choose(i); return true; }
      invalidate(); return true;
    }
    if (e.type == Ev::Swipe) { close(); return true; }
    if (e.type == Ev::Key && e.arg == hal::ACT_SELECT) { if (focus >= 0 && focus < n) choose(focus); else close(); return true; }
    if (e.type == Ev::Key || e.type == Ev::KeyLong) {   // Up and Down: the rows, then the close button
      if (e.arg == hal::ACT_NEXT) focus = focus < n ? focus + 1 : n; else if (e.arg == hal::ACT_PREV) focus = focus > 0 ? focus - 1 : 0;
      invalidate();
    }
    return true;
  }
} sheet;

// ---- a list of posts: five cards upright, four in two columns sideways. A stop's id is twice the post's place in the
// list, plus one for its "more" button ----
struct PostList : Lister {
  std::vector<articles::Kept> items;   // made again for every event and every frame, so never stale
  virtual void collect() = 0;
  virtual bool withSource() { return false; }   // the publication's name in place of the reading time: lists across publications
  virtual bool bookmarks() { return true; }
  virtual bool newPills() { return true; }     // an unread post on the device is marked "New"
  static constexpr int TOP = 188;   // upright: where the first card starts
  int per() { return 4; }
  int pageCount() override { collect(); int n = (int)items.size(); return n ? (n + per() - 1) / per() : 1; }
  Rect slot(int k) { return portrait() ? Rect{24, TOP + k * 132, 432, 120} : Rect{24 + (k % 2) * 384, 132 + (k / 2) * 148, 368, 136}; }   // 12 apart
  Rect more(const Rect &r) { return {r.x + r.w - 64, r.y + r.h - 52, 48, 48}; }
  void postStops() {
    for (int k = 0; k < per() && page * per() + k < (int)items.size(); k++) {
      Rect r = slot(k); int i = page * per() + k;
      stops.push_back({r, r, 2 * i});
      if (!items[i].p->gate) stops.push_back({more(r), more(r), 2 * i + 1});   // a locked post has nothing more to offer
    }
  }
  void layout() override { postStops(); }
  void actPost(int id) {
    int i = id / 2; if (i < 0 || i >= (int)items.size()) return;
    if (id & 1) sheet.open(*items[i].s, *items[i].p, focus >= 0); else openPost(*items[i].s, *items[i].p);
  }
  void act(int id) override { actPost(id); }
  // the state at the end of a row's second line, ending at `right`; returns its width. Short forms where room is short.
  int state(const articles::Source &s, const articles::Post &p, int right, int cy, bool full) {
    int pct = articles::readPct(s, p); char b[8];
    if (p.gate) { icon(IC24, right - 12, cy, IC_LOCK); return full ? 32 + text(F22, right - 32, cy, "Subscribers only", RIGHT) : 24; }
    if (p.here && pct >= 97) { icon(IC24, right - 12, cy, IC_CHECK); return 24; }
    if (p.here && pct >= 0) { snprintf(b, sizeof b, "%d%%", pct); int w = text(F22S, right, cy, b, RIGHT); if (!full) return w; bar(right - 128, cy, 64, pct); return 128; }
    if (p.here && !newPills()) return 0;   // the title in the bolder weight says it
    if (p.here) { int w = width(F16S, "New") + 16; outline(right - w, cy - 12, w, 24, 12); text(F16S, right - w / 2, cy, "New", CENTER); return w; }
    if (p.flags & articles::FAILED) { icon(IC24, right - 12, cy, IC_REFRESH_CW); return 24; }   // the row says "Couldn't download" in place of its date
    if (p.flags & articles::WANT) { if (!full) return text(F22, right, cy, "Downloading", RIGHT); icon(IC24, right - 12, cy, IC_ARROW_DOWN_TO_LINE); return 32 + text(F22, right - 32, cy, "Downloading", RIGHT); }
    icon(IC24, right - 12, cy, IC_ARROW_DOWN_TO_LINE); return 24;
  }
  void rows() {
    bool p = portrait(); int n = (int)items.size();
    for (int k = 0; k < per() && page * per() + k < n; k++) {
      const articles::Kept &it = items[page * per() + k]; const articles::Source &s = *it.s; const articles::Post &po = *it.p; Rect r = slot(k), m = more(r);
      int x = r.x + (p ? 16 : 20), tw = r.w - (p ? 32 : 40), cy = m.y + 24, right = po.gate ? m.x + 48 : m.x - 8; card(r);
      const Font &f = articles::isRead(s, po) ? F24 : F24S; std::string l[2]; int nl = wrap(f, po.title, tw, 2, l);   // a read post's title is set lighter
      for (int i = 0; i < nl; i++) text(f, x, r.y + 27 + i * 30, l[i]);
      int w = state(s, po, right, cy, p && !withSource());
      if (!po.gate) dots(m.x + 24, cy);
      if (bookmarks() && (po.flags & articles::KEEP)) { icon(IC24, x + 12, cy, IC_BOOKMARK); x += 32; }
      int room = right - w - 16 - x; std::string d = dateOf(po.date);
      if ((po.flags & articles::FAILED) && !po.here) text(F22, x, cy, fit(F22, "Couldn\xE2\x80\x99t download", room));
      else if (withSource()) { int dw = d.empty() ? 0 : width(F22, d + " \xC2\xB7 "); text(F22, x, cy, join(d, fit(F22, articles::pubOf(it), room - dw))); }   // the name is what is cut, not the date
      else text(F22, x, cy, fit(F22, metaOf(po), room));
    }
    paging();
  }
  Status hint(const Status &s) { return focus >= 0 ? Status{nullptr, "OK opens \xC2\xB7 Down, then OK: more"} : s; }   // said while the outline shows
};

// ---- a publication's posts ----
struct Posts : PostList {
  std::string sid;
  void collect() override { items.clear(); if (articles::Source *s = articles::find(sid)) for (auto &p : s->posts) items.push_back({s, &p}); }
  bool canCheck() override { return cloud::on() && articles::find(sid); }
  void checkNow() override {   // this publication's posts alone
    auto before = std::make_shared<std::set<std::string>>(); if (articles::Source *s = articles::find(sid)) for (auto &p : s->posts) before->insert(p.id);
    std::string id = sid;
    chk.start([id] { articles::refresh(articles::find(id)); }, [] { return articles::listsDone(); }, [before, id](CheckNow &c) {
      int n = 0; articles::Source *s = articles::find(id); if (s) for (auto &p : s->posts) n += !before->count(p.id);
      if (articles::listsFailed() || (s && s->failed)) c.result("Couldn't check"); else if (s && s->gone) c.result("No longer at its address"); else c.result(foundWords(n, "post", "posts"), n > 0);
    }, [] { return articles::passes; });
  }
  void enter() override { page = 0; focus = -1; chk.reset(); articles::check(true); }
  void draw() override {
    settle(); articles::Source *s = articles::find(sid);
    Status st2 = !s ? Status{nullptr, ""} : s->fav ? Status{IC_STAR, join("Favourite", updated(s->checked))} : Status{nullptr, updated(s->checked, true)};
    chrome(s ? (s->title.empty() ? s->id : s->title) : "Articles", true, said(checkFocus() ? st2 : hint(st2)), canCheck() ? &chk : nullptr, checkFocus(), 0, DROP);
    if (items.empty()) { message(IC56, IC_NEWSPAPER, "No posts yet", offline() ? "Its posts are listed here when the device is next online." : "Its posts are listed here once the service has read its feed."); return; }
    rows();
  }
} postsScreen;

// ---- Articles: two tabs. The reading list: the posts saved by their links, and those kept from the publications, as
// cards of posts. Following: each publication followed, favourites before the rest. Each tab has its own order, and
// the one last shown opens. Ids: a post's as a PostList's, PUB and up the publications, TAB the other tab, -1 the
// button of the not-connected state ----
struct Hub : PostList {
  enum { READ = 0, FOLLOW = 1 };
  static constexpr int TAB = -102, PUB = 100000;
  int tab = -1;
  bool back() override { return false; }
  bool withSource() override { return true; }
  bool bookmarks() override { return false; }   // every post here is on the reading list
  bool newPills() override { return false; }
  bool unconnected() { return !cloud::on() && articles::all.empty(); }
  int cur() {   // the tab shown: the one last shown; the first time, the reading list when it has anything
    if (tab < 0) { int t = store::getInt("arttab", -1); tab = t == READ || t == FOLLOW ? t : articles::readingList().empty() ? FOLLOW : READ; }
    return tab;
  }
  void show(int t) { tab = t; store::setInt("arttab", t); store::save(); page = 0; focus = -1; chk.reset(); invalidate(); }
  // the orders
  static constexpr int NSORTS = 3, NRSORTS = 4;
  static const char *sortName(int i) { static const char *const N[NSORTS] = {"Recent", "Unread", "Title"}; return N[i % NSORTS]; }
  static const char *readSortName(int i) { static const char *const N[NRSORTS] = {"Newest", "Oldest", "Unread", "Title"}; return N[i % NRSORTS]; }
  const char *sortNow() { return cur() == READ ? readSortName(cfg.readingSort) : sortName(cfg.articlesSort); }
  static bool lowerLess(const std::string &a, const std::string &b) {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) { return tolower((uint8_t)x) < tolower((uint8_t)y); });
  }
  void collect() override {
    items.clear(); if (cur() != READ) return;
    items = articles::readingList(); int how = cfg.readingSort % NRSORTS;   // newest added first
    if (how == 1) std::reverse(items.begin(), items.end());
    else if (how == 2) std::stable_partition(items.begin(), items.end(), [](const articles::Kept &k) { return !articles::isRead(*k.s, *k.p); });
    else if (how == 3) std::stable_sort(items.begin(), items.end(), [](const articles::Kept &a, const articles::Kept &b) { return lowerLess(a.p->title, b.p->title); });
  }
  std::vector<int> order;   // the publications, as places in articles::all, in the order chosen; favourites first in every one
  void arrange() {
    int how = cfg.articlesSort % NSORTS; order.clear();
    for (int i = 0; i < (int)articles::all.size(); i++) if (!articles::isReading(articles::all[i])) order.push_back(i);
    std::vector<uint32_t> newest(articles::all.size()); std::vector<int> unread(articles::all.size());
    for (int i : order) { const articles::Source &s = articles::all[i]; for (auto &p : s.posts) if (p.date > newest[i]) newest[i] = p.date; unread[i] = how == 1 ? articles::unread(s) : 0; }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
      const articles::Source &x = articles::all[a], &y = articles::all[b];
      if (x.fav != y.fav) return x.fav;
      if (how == 1 && unread[a] != unread[b]) return unread[a] > unread[b];
      if (how != 2 && newest[a] != newest[b]) return newest[a] > newest[b];
      return false;   // the list is kept by title
    });
  }
  const articles::Source &at(int i) { return articles::all[order[i]]; }
  static constexpr int PER_PUB = 6;
  int pageCount() override {
    if (cur() == READ) return PostList::pageCount();
    arrange(); int n = (int)order.size(); return n ? (n + PER_PUB - 1) / PER_PUB : 1;
  }
  Rect pubSlot(int k) { return portrait() ? Rect{24, TOP + k * 92, 432, 80} : Rect{24 + (k % 2) * 384, 132 + (k / 2) * 100, 368, 88}; }
  bool empty() { return cur() == READ ? items.empty() : order.empty(); }
  // the top: the tabs where a title would be, the button at the end of their row; the order and the status line under
  // them upright, beside them sideways
  Rect tabs() { return portrait() ? Rect{24, SB_H + 4 + DROP, 360, 56} : Rect{24, SB_H + 4 + DROP, 304, 56}; }
  Rect tabHalf(int i) { Rect t = tabs(); return {t.x + i * t.w / 2, t.y, t.w / 2, t.h}; }
  bool canSort() { return !unconnected() && !empty(); }
  Rect sortPill() { Rect r = portrait() ? choicePill(W() - M, sortNow()) : choicePill(W() - M - CheckNow::ROOM, sortNow()); r.y = portrait() ? 132 : 68; return r; }
  bool stopIs(int id) { return focus >= 0 && focus < (int)stops.size() && stops[focus].id == id; }
  void layout() override {
    if (unconnected()) stops.push_back({messageButton(), messageButton(), -1});
    else if (cur() == READ) postStops();
    else for (int k = 0; k < PER_PUB && page * PER_PUB + k < (int)order.size(); k++) { Rect r = pubSlot(k); stops.push_back({r, r, PUB + page * PER_PUB + k}); }
    Rect h = tabHalf(1 - cur()); stops.push_back({h, h, TAB});   // after the rows: the other tab, the order, then (added by the list) the button
    if (canSort()) { Rect o = sortPill(); stops.push_back({o, {o.x, o.y - 8, o.w, o.h + 16}, SORT}); }
  }
  bool canCheck() override { return cloud::on(); }
  void checkNow() override {   // the publications followed, every one's posts, and the reading list
    auto before = std::make_shared<std::set<std::string>>(); for (auto &s : articles::all) for (auto &p : s.posts) before->insert(p.id);
    chk.start([] { articles::refresh(); }, [] { return articles::listsDone(); }, [before](CheckNow &c) {
      int n = 0; for (auto &s : articles::all) for (auto &p : s.posts) n += !before->count(p.id);
      if (articles::listsFailed()) c.result("Couldn't check"); else c.result(foundWords(n, "post", "posts"), n > 0);
    }, [] { return articles::passes; });
  }
  void enter() override {
    page = 0; focus = -1; tab = -1; chk.reset(); if (!articles::loaded) articles::load(); articles::check(true);
    if (store::getInt("articlesnew", 0)) { store::setInt("articlesnew", 0); store::save(); }
  }
  void publication(const Rect &r, const articles::Source &s) {
    bool p = portrait(); int pad = p ? 12 : 16, tx = r.x + pad + 72, right = r.x + r.w - pad, cy1 = r.y + (p ? 24 : 28), cy2 = r.y + (p ? 57 : 60), w = 0, nx = tx; card(r);
    const std::string &name = s.title.empty() ? s.id : s.title; Rect tr{r.x + pad, r.y + (r.h - 56) / 2, 56, 56}; if (!logo(tr, articles::logoPath(s))) tile(tr, name, F24B);
    int done, total, u = articles::unread(s);
    if (articles::progress(s, done, total)) {   // posts on their way: how many have come
      char b[16]; snprintf(b, sizeof b, "%d/%d", done, total); w = text(F22, right, cy2, b, RIGHT); icon(IC24, right - w - 26, cy2, IC_ARROW_DOWN_TO_LINE); w += 38;
    } else if (u) { char b[16]; snprintf(b, sizeof b, "%d new", u); w = width(F16S, b) + 16; outline(right - w, cy2 - 12, w, 24, 12); text(F16S, right - w / 2, cy2, b, CENTER); }
    if (s.fav) { icon(IC24, tx + 12, cy1, IC_STAR); nx += 32; }
    text(F24S, nx, cy1, fit(F24S, name, right - nx));
    std::string sub = s.gone ? "No longer at its address" : s.failed ? "Couldn\xE2\x80\x99t check its posts" : s.posts.empty() ? "No posts listed yet" : s.posts[0].title;   // its posts failed while the others came: said here, not by the check
    text(F22, tx, cy2, fit(F22, sub, right - (w ? w + 16 : 0) - tx));
  }
  Status line() {
    static const char *const T[2] = {"Reading list", "Following"};
    if (stopIs(TAB)) return {nullptr, std::string("OK shows ") + T[1 - cur()]};
    if (cur() == FOLLOW) return said(articles::all.empty() ? Status{nullptr, ""} : hubStatus());
    int n = (int)items.size(), u = 0; for (auto &k : items) u += !articles::isRead(*k.s, *k.p);
    return said(n ? hint({nullptr, join(count(n, "post", "posts"), u ? std::to_string(u) + " unread" : std::string())}) : Status{nullptr, ""});
  }
  void draw() override {
    static const char *const T[2] = {"Reading list", "Following"};
    settle(); cv.clear(); statusBar(); bool p = portrait(); int t = cur();
    Rect tr = tabs(); segmented(tr, T, 2, t, p ? F24 : F22, p ? F24S : F22S);
    if (stopIs(TAB)) { Rect h = tabHalf(1 - t); outline(h.x + 4, h.y + 4, h.w - 8, h.h - 8, (h.h - 8) / 2, 4); }
    if (canCheck()) chk.drawButton(checkFocus());
    bool sorts = canSort(); Rect o = sortPill(); if (sorts) drawChoicePill(o, sortNow(), stopIs(SORT));
    Status s = line();
    if (!s.words.empty()) {
      const Font &sf = s.bold ? F22S : F22; int end = sorts ? o.x - 16 : W() - M - (canCheck() ? CheckNow::ROOM : 0);
      if (p) { int tx = M; if (s.icn) { icon(IC24, M + 12, 152, s.icn); tx = 56; } text(sf, tx, 152, fit(sf, s.words, end - tx)); }
      else { int x0 = tr.x + tr.w + 24 + (s.icn ? 36 : 0), w = text(sf, end, 88, fit(sf, s.words, end - x0), RIGHT); if (s.icn) icon(IC24, end - w - 24, 88, s.icn); }
    }
    if (unconnected()) { message(IC40, IC_GLOBE, "Connect to the Portal", t == READ ? "Posts you save from your phone\ncome here" : "Publications you follow in the Portal\ncome here", "Portal settings"); paging(); return; }
    if (empty()) {
      if (t == READ) message(IC56, IC_BOOKMARK, "Nothing saved yet", "Share a post link from your phone,\nor add it in the Portal");
      else message(IC56, IC_NEWSPAPER, "Nothing followed yet", "Follow publications in the Portal, under Articles");
      paging(); return;
    }
    if (t == READ) { rows(); return; }
    for (int k = 0; k < PER_PUB && page * PER_PUB + k < (int)order.size(); k++) publication(pubSlot(k), at(page * PER_PUB + k));
    paging();
  }
  void act(int id) override {
    if (id == -1) { if (settings::sub[settings::R_PORTAL]) push(settings::sub[settings::R_PORTAL]); }
    else if (id == TAB) show(1 - cur());
    else if (id == SORT && cur() == READ) chooser.open("Sort by", {readSortName(0), readSortName(1), readSortName(2), readSortName(3)}, cfg.readingSort % NRSORTS, [](int i) { cfg.readingSort = i; store::saveSettings(); }, focus >= 0);
    else if (id == SORT) chooser.open("Sort by", {sortName(0), sortName(1), sortName(2)}, cfg.articlesSort % NSORTS, [](int i) { cfg.articlesSort = i; store::saveSettings(); }, focus >= 0);
    else if (id >= PUB) { int i = id - PUB; if (i < (int)order.size()) { postsScreen.sid = at(i).id; push(&postsScreen); } }
    else actPost(id);
  }
} sourcesScreen;

// ---- Settings > Articles: how many of a favourite's newest posts come by themselves, whether posts are looked for
// while asleep, what the posts take on the device, and a button that takes the read ones off it. With the buttons: Up
// and Down go between the two controls and the button, OK steps a control to its next choice ----
struct SettingsScreen : Screen {
  int focus = -1; bool counted = false; uint64_t bytes = 0, freeable = 0; articles::Counts cnt;
  struct Geo { Rect newest, check, box, btn; int cap1, cap2, hint1, hint2, hint3; };
  Geo geo() {
    if (portrait()) return {{24, 160, 432, 64}, {24, 352, 432, 64}, {24, 480, 432, 164}, {24, 660, 432, 64}, 136, 328, 250, 442, 750};
    return {{24, 140, 360, 56}, {24, 300, 360, 56}, {416, 120, 360, 164}, {416, 300, 360, 64}, 124, 284, 216, 378, 384};
  }
  void enter() override { focus = -1; counted = false; if (!articles::loaded) articles::load(); }
  void tally() { bytes = articles::used(); freeable = articles::readBytes(); cnt = articles::counts(); counted = true; }   // a walk over the files, once each time the screen opens and after a change
  void draw() override {
    static const char *const N[] = {"3", "5", "10", "Off"}, *const C[] = {"Every 6 h", "Nightly", "Off"};
    if (!counted) tally();
    chrome("Articles", true); Geo g = geo(); bool p = portrait(); std::string l[2]; int w = g.newest.w;
    text(F20M, g.newest.x, g.cap1, "DOWNLOAD FAVOURITES\xE2\x80\x99 NEWEST", LEFT, BLACK, 1); segmented(g.newest, N, 4, cfg.articlesNewest & 3, p ? F24 : F22, p ? F24S : F22S);
    const Font &hf = p ? F22 : F20;   // sideways the column is narrower: the same two lines, a size down
    int n = wrap(hf, "The newest posts of each favourite come to the device by themselves.", w, 2, l); for (int i = 0; i < n; i++) text(hf, g.newest.x, g.hint1 + i * (p ? 28 : 26), l[i]);
    text(F20M, g.check.x, g.cap2, "CHECK WHILE ASLEEP", LEFT, BLACK, 1); segmented(g.check, C, 3, cfg.articlesCheck % 3, p ? F24 : F22, p ? F24S : F22S);
    text(F22, g.check.x, g.hint2, "Needs Wi-Fi and a little battery.");
    const Rect &b = g.box; card(b); uint64_t used = 0, total = 0; hal::Storage *v = articles::vol(); int pct = v && v->usage(used, total) && total ? (int)(bytes * 100 / total) : 0;
    icon(IC32, b.x + 42, b.y + 42, IC_HARD_DRIVE); text(p ? F28S : F24S, b.x + 72, b.y + 43, "On this device"); text(F22S, b.x + b.w - 24, b.y + 43, sizeText(bytes), RIGHT);
    bar(b.x + 24, b.y + 86, b.w - 48, std::max(pct, bytes ? 1 : 0));
    text(F22, b.x + 24, b.y + 130, fit(F22, join(join(count(cnt.here, "post", "posts"), std::to_string(cnt.read) + " read"), std::to_string(cnt.kept) + " kept"), b.w - 48));
    button(g.btn, "Remove read posts", false);
    n = wrap(F22, freeable ? "Frees " + sizeText(freeable) + ". Kept posts stay." : std::string("No read posts to remove. Kept posts stay."), g.btn.w, 2, l);
    for (int i = 0; i < n; i++) text(F22, g.btn.x, g.hint3 + i * 28, l[i]);
    const Rect *f = focus == 0 ? &g.newest : focus == 1 ? &g.check : focus == 2 ? &g.btn : nullptr;
    if (f) outline(f->x - 6, f->y - 6, f->w + 12, f->h + 12, focus == 2 ? 22 : f->h / 2 + 6, 4);
  }
  void setNewest(int i) { cfg.articlesNewest = i & 3; store::saveSettings(); articles::applyNewest(); invalidate(); }
  void setCheck(int i) { cfg.articlesCheck = i % 3; store::saveSettings(); invalidate(); }
  void removeRead() { articles::removeRead(); counted = false; invalidate(); }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick && articles::changed) { articles::changed = false; counted = false; }
    Geo g = geo(); int s;
    if (e.type == Ev::Tap) {
      focus = -1; invalidate();
      if (inside(BACK, e.x, e.y)) { pop(); return true; }
      if ((s = segmentAt(g.newest, 4, e.x, e.y)) >= 0) setNewest(s);
      else if ((s = segmentAt(g.check, 3, e.x, e.y)) >= 0) setCheck(s);
      else if (inside(g.btn, e.x, e.y)) removeRead();
      return true;
    }
    if ((e.type == Ev::Key || e.type == Ev::KeyLong) && e.arg != hal::ACT_SELECT) {
      if (e.arg == hal::ACT_NEXT) focus = focus < 2 ? focus + 1 : 2; else focus = focus >= 0 ? focus - 1 : 2;
      invalidate(); return true;
    }
    if (e.type == Ev::Key && e.arg == hal::ACT_SELECT && focus >= 0) {
      if (focus == 0) setNewest((cfg.articlesNewest + 1) & 3); else if (focus == 1) setCheck((cfg.articlesCheck + 1) % 3); else removeRead();
      return true;
    }
    return false;
  }
} settingsScreen;

// ---- what the reader asks of this app for a post it has open (book::Article) ----
inline void fillArticle(const std::string &path, book::Article &a) {
  articles::Source *s; articles::Post *p; if (!articles::byPath(path, s, p)) return;
  if (!s->title.empty()) a.pub = s->title; if (!p->by.empty()) a.author = p->by;
  if (articles::sizeOf(articles::facePath(*s, *p)) > 8) a.face = articles::facePath(*s, *p);
  a.sub = p->sub; a.when = whenOf(*p);
  if (articles::Post *n = articles::nextUnread(*s, *p)) { a.nextPath = articles::textPath(*s, *n); a.nextTitle = n->title; a.nextMeta = metaOf(*n); a.nextPct = articles::readPct(*s, *n); }
}
inline bool keepArticle(const std::string &path, bool toggle) {
  articles::Source *s; articles::Post *p; if (!articles::byPath(path, s, p)) return false;
  if (articles::isReading(*s)) return true;   // saved by its link: on the reading list until taken off it there
  if (toggle) articles::keep(*s, *p, !(p->flags & articles::KEEP));
  return (p->flags & articles::KEEP) != 0;
}
// "Back to list": the list the post was opened from; opened from Home's card, its publication's posts over the hub
inline void backToList() {
  articles::Source *s = nullptr; articles::Post *p; bool known = book::bk.isOpen() && articles::byPath(book::bk.path, s, p), saved = known && articles::isReading(*s); std::string sid = known ? s->id : "";
  pop(); if (depth != 1) return;
  push(&sourcesScreen); if (saved) sourcesScreen.show(Hub::READ); else if (known) { postsScreen.sid = sid; push(&postsScreen); }
}
struct Hooks { Hooks() { book::articleInfo = fillArticle; book::articleKeep = keepArticle; book::articleBack = backToList; } } hooks;

// Home's card: back to the page of the post last read; the hub when it has left the device since
inline void openLast() { if (book::open(cv, last.path)) push(&reader::pageScreen); else push(&sourcesScreen); }

}  // namespace articlesui
