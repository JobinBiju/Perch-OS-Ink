#pragma once
// Articles: the publications followed in the portal, a publication's posts, and the posts kept for good. A post on
// the device opens in the book reader: it is a small book (sys/articles.h), so the typefaces, the place, highlights
// and the dictionary all work in it as they do in one.
#include <time.h>
#include "../ui/ui.h"
#include "../sys/articles.h"
#include "reader.h"

namespace articlesui {
using namespace ui;

inline void message(const char *icn, const char *head, const std::string &sub) {
  int cy = H() / 2 + 18; icon(IC56, W() / 2, cy - 62, icn); text(F28S, W() / 2, cy, head, CENTER);
  std::string l[2]; int n = wrap(F22, sub, W() - 64, 2, l); for (int i = 0; i < n; i++) text(F22, W() / 2, cy + 40 + i * 30, l[i], CENTER);
}
inline std::string dateOf(uint32_t t) {
  if (!t) return ""; static const char *const MON[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  time_t tt = t; struct tm g; gmtime_r(&tt, &g); char b[16]; snprintf(b, sizeof b, "%d %s", g.tm_mday, MON[g.tm_mon % 12]); return b;
}
inline std::string metaOf(const articles::Post &p) {   // "5 Dec · 8 min"
  std::string m = dateOf(p.date); int min = (p.words + 229) / 230;
  if (p.words) { char b[16]; snprintf(b, sizeof b, "%d min", min < 1 ? 1 : min); if (!m.empty()) m += " \xC2\xB7 "; m += b; }
  return m;
}
// a post is only an opening without a subscription: what to do about it
struct Gated : Screen {
  std::string title;
  void draw() override {
    cv.clear(); statusBar(); navHeader("Subscribers only"); int cy = H() / 2 - 40;
    icon(IC56, W() / 2, cy - 62, IC_LOCK); std::string l[4];
    int n = wrap(F28S, title, W() - 64, 2, l); for (int i = 0; i < n; i++) text(F28S, W() / 2, cy + i * 36, l[i], CENTER);
    int y = cy + n * 36 + 16;
    n = wrap(F22, "Only its opening is public. To read all of it here, subscribe with an inbox feed's address and add that feed in the Portal, under Articles.", W() - 64, 4, l);
    for (int i = 0; i < n; i++) text(F22, W() / 2, y + i * 30, l[i], CENTER);
  }
  bool onEvent(const Event &e) override { if (e.type == Ev::Tap || (e.type == Ev::Key && e.arg == hal::ACT_SELECT)) { pop(); return true; } return false; }
} gatedScreen;

// one post's row: two lines of title, then its date and length, and its state at the end
inline void postRow(const Rect &r, const articles::Source &s, const articles::Post &p, bool withSource, bool ruleUnder) {
  int right = r.x + r.w - M, w = 0, top = r.y + 12, cy = r.y + r.h - 28;
  int pct = articles::readPct(s, p); char b[24];
  if (p.gate) { icon(IC24, right - 12, cy, IC_LOCK); w = 24; }
  else if (p.here && pct >= 97) { icon(IC24, right - 12, cy, IC_CHECK); w = 24; }
  else if (p.here && pct >= 0) { snprintf(b, sizeof b, "%d%%", pct); w = text(F22S, right, cy, b, RIGHT); }
  else if (p.here) { w = width(F20S, "New") + 20; outline(right - w, cy - 15, w, 30, 15); text(F20S, right - w / 2, cy, "New", CENTER); }
  else if (p.flags & articles::FAILED) { icon(IC24, right - 12, cy, IC_REFRESH_CW); w = 24 + 10 + text(F22, right - 34, cy, "Failed", RIGHT); }
  else if (p.flags & articles::WANT) { icon(IC24, right - 12, cy, IC_ARROW_DOWN_TO_LINE); w = 24 + 10 + text(F22, right - 34, cy, "Fetching", RIGHT); }
  else { icon(IC24, right - 12, cy, IC_ARROW_DOWN_TO_LINE); w = 24; }
  std::string l[2]; int n = wrap(F24S, p.title, r.w - 2 * M, 2, l);
  for (int i = 0; i < n; i++) text(F24S, r.x + M, top + 14 + i * 30, l[i]);
  int x = r.x + M;
  if (p.flags & articles::KEEP) { icon(IC22, x + 11, cy, IC_BOOKMARK); x += 22 + 8; }
  std::string m = withSource ? s.title : metaOf(p); if (withSource && p.date) m += " \xC2\xB7 " + dateOf(p.date);
  text(F22, x, cy, fit(F22, m, right - w - 16 - x));
  if (ruleUnder) rule(r.x + M, r.y + r.h - 1, r.w - 2 * M);
}
inline void openPost(articles::Source &s, articles::Post &p) {
  if (p.gate) { gatedScreen.title = p.title; push(&gatedScreen); return; }
  if (p.here) { if (book::open(cv, articles::textPath(s, p))) push(&reader::pageScreen); return; }
  articles::ask(s, p); invalidate();
}
// lists of posts share their shape: rows the full width upright, two columns sideways
struct PostList : Paged {
  int perPage() override { return portrait() ? 5 : 4; }
  int dotsY() override { return portrait() ? H() - 45 : H() - 17; }
  virtual int head() { return 0; }
  Rect slot(int k) override { return portrait() ? Rect{0, CONTENT_Y + head() + k * 120, W(), 120} : Rect{8 + (k % 2) * 392, CONTENT_Y + 8 + (k / 2) * 164, 392, 148}; }
  Rect focusRect(int k) override { Rect r = slot(k); return portrait() ? Rect{8, r.y + 4, r.w - 16, r.h - 8} : r; }
  virtual bool at(int i, articles::Source *&s, articles::Post *&p) = 0;
  void rows() {
    int n = count(), per = perPage();
    for (int k = 0; k < per && page * per + k < n; k++) { articles::Source *s; articles::Post *p; if (at(page * per + k, s, p)) postRow(slot(k), *s, *p, withSource(), portrait() && k < per - 1 && page * per + k < n - 1); }
    drawPaging();
  }
  virtual bool withSource() { return false; }
  void activate(int i) override { articles::Source *s; articles::Post *p; if (at(i, s, p)) openPost(*s, *p); }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick && articles::changed) { articles::changed = false; invalidate(); }
    if (e.type == Ev::LongPress) {   // hold a post: kept for good, or no longer
      int per = perPage();
      for (int k = 0; k < per && page * per + k < count(); k++) if (inside(slot(k), e.x, e.y)) {
        articles::Source *s; articles::Post *p; if (at(page * per + k, s, p) && !p->gate) { articles::keep(*s, *p, !(p->flags & articles::KEEP)); invalidate(); }
        return true;
      }
    }
    return Paged::onEvent(e);
  }
};

// ---- a publication's posts ----
struct Posts : PostList {
  std::string sid;
  articles::Source *source() { return articles::find(sid); }
  int count() override { articles::Source *s = source(); return s ? (int)s->posts.size() : 0; }
  bool at(int i, articles::Source *&s, articles::Post *&p) override { s = source(); if (!s || i < 0 || i >= (int)s->posts.size()) return false; p = &s->posts[i]; return true; }
  void enter() override { page = 0; focus = -1; articles::check(true); }
  void draw() override {
    int n = count(); clamp(); cv.clear(); statusBar(); articles::Source *s = source();
    navHeader(s ? s->title : "Articles");
    if (!s || !n) { message(IC_LIST, "No posts yet", cloud::on() ? "Its posts are listed here once the service has read its feed." : "Connect to the Portal: Settings > Portal."); return; }
    rows();
  }
} postsScreen;

// ---- the posts kept for good, from every publication ----
struct KeptList : PostList {
  std::vector<articles::Kept> items;
  int count() override { items = articles::kept(); return (int)items.size(); }
  bool at(int i, articles::Source *&s, articles::Post *&p) override { if (i < 0 || i >= (int)items.size()) return false; s = items[i].s; p = items[i].p; return true; }
  bool withSource() override { return true; }
  void enter() override { page = 0; focus = -1; }
  void draw() override {
    int n = count(); clamp(); cv.clear(); statusBar(); navHeader("Kept");
    if (!n) { message(IC_BOOKMARK, "Nothing kept yet", "Hold a post in a list to keep it on this device for good."); return; }
    rows();
  }
} keptScreen;

// ---- Articles: the kept posts first, then each publication, favourites before the rest ----
struct Sources : Paged {
  bool keptRow() { for (auto &s : articles::all) for (auto &p : s.posts) if ((p.flags & articles::KEEP) && p.here) return true; return false; }
  int count() override { return (int)articles::all.size() + (keptRow() ? 1 : 0); }
  int perPage() override { return portrait() ? 5 : 4; }
  int dotsY() override { return portrait() ? H() - 45 : H() - 17; }
  Rect slot(int k) override { return portrait() ? Rect{0, CONTENT_Y + k * 120, W(), 120} : Rect{8 + (k % 2) * 392, CONTENT_Y + 8 + (k / 2) * 164, 392, 148}; }
  Rect focusRect(int k) override { Rect r = slot(k); return portrait() ? Rect{8, r.y + 4, r.w - 16, r.h - 8} : r; }
  void enter() override {
    page = 0; focus = -1; if (!articles::loaded) articles::load(); articles::check(true);
    if (store::getInt("articlesnew", 0)) { store::setInt("articlesnew", 0); store::save(); }
  }
  bool onEvent(const Event &e) override {
    if (e.type == Ev::Tick && articles::changed) { articles::changed = false; invalidate(); }
    return Paged::onEvent(e);
  }
  void draw() override {
    int n = count(); clamp(); cv.clear(); statusBar(); int ns = (int)articles::all.size();
    char hb[24]; snprintf(hb, sizeof hb, ns == 1 ? "1 source" : "%d sources", ns);
    if (ns) text(F22, W() - M, SB_H + NAV_H / 2, hb, RIGHT);
    navHeader("Articles", ns ? width(F22, hb) + 16 : 0);
    if (!cloud::on() && !ns) { message(IC_GLOBE, "Connect to the Portal", "Publications you follow in the Portal come here. Settings > Portal."); return; }
    if (!n) { message(IC_NEWSPAPER, "Nothing followed yet", "Follow publications in the Portal, under Articles."); return; }
    int per = perPage(), off = keptRow() ? 1 : 0;
    for (int k = 0; k < per && page * per + k < n; k++) {
      int i = page * per + k; Rect r = slot(k); int right = r.x + r.w - M, cy1 = r.y + 40, cy2 = r.y + r.h - 34, x = r.x + M;
      if (off && i == 0) {
        int kn = (int)articles::kept().size(); char b[24]; snprintf(b, sizeof b, kn == 1 ? "1 post" : "%d posts", kn);
        icon(IC28, x + 14, cy1, IC_BOOKMARK); text(F28S, x + 28 + 12, cy1, "Kept"); text(F22, x, cy2, std::string(b) + ", on this device for good");
      } else {
        const articles::Source &s = articles::all[i - off]; int u = articles::unread(s), w = 0;
        if (u) { char b[16]; snprintf(b, sizeof b, "%d new", u); w = width(F20S, b) + 20; outline(right - w, cy1 - 15, w, 30, 15); text(F20S, right - w / 2, cy1, b, CENTER); w += 12; }
        else if (articles::downloading(s)) { icon(IC24, right - 12, cy1, IC_ARROW_DOWN_TO_LINE); w = 36; }
        if (s.fav) { icon(IC24, x + 12, cy1, IC_STAR); x += 24 + 10; }
        text(F28S, x, cy1, fit(F28S, s.title.empty() ? s.id : s.title, right - w - x));
        std::string sub = s.posts.empty() ? std::string("No posts listed yet") : s.posts[0].title;
        text(F22, r.x + M, cy2, fit(F22, sub, r.w - 2 * M));
      }
      if (portrait() && k < per - 1 && i < n - 1) rule(r.x + M, r.y + r.h - 1, r.w - 2 * M);
    }
    drawPaging();
  }
  void activate(int i) override {
    int off = keptRow() ? 1 : 0; if (i < 0 || i >= count()) return;
    if (off && i == 0) { push(&keptScreen); return; }
    postsScreen.sid = articles::all[i - off].id; push(&postsScreen);
  }
} sourcesScreen;

}  // namespace articlesui
