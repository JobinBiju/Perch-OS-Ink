#pragma once
// Font packs: the typefaces Malayalam books are set in. Malayalam is shaped (a vowel sign drawn before its consonant,
// conjuncts, chillus), so these fonts are drawn glyph by glyph: HarfBuzz (lib/harfbuzz) turns a run of text into glyph
// ids and positions with the font's own tables, and the glyphs come from bitmaps kept by glyph id. tools/mlfont.py
// makes the packs and gives their layout; each holds a regular and a bold, the regular at the reader's three text
// sizes and the bold at those and the 40 px of chapter titles. There is no italic: italic is set upright.
//
// Latin reading faces that are not built in come as packs too (LATIN, made by tools/fontgen.py): the same fonts as a
// built-in face, keyed by codepoint, with kerning and edges; no shaping. One of each kind is loaded at a time.
//
// The packs are not in the firmware, but for the ones a board builds in (`builtin`: Noto Serif Malayalam on the
// Sticky). Each other is fetched from the service once, the first time it is wanted, to
// <internal volume>/fonts/<id>.v<version>.pfp:
//   GET <url>/v1/fonts/<id>.v<version>.pfp      the pack, as tools/mlfont.py writes it
// A face's version (ML[].v) goes up with a changed pack (here and in tools/mlfont.py): the new file is fetched and the old one dropped.
// One pack is loaded at a time, the one the open book (or else the library) is set in, whole into PSRAM. A pack is
// downloaded content: every offset in it is checked before it is used.
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <string>
#include <vector>
#include <hb/hb.h>
#include "../gfx/font.h"
#include "../hal/hal.h"
#include "shelf.h"
#include "state.h"
#include "sync.h"

namespace fontpack {

struct Info { const char *id, *name, *size; int v; };   // v: the pack's version, in its file name
// the Malayalam typefaces, in the order the Font list shows them; `size` is what the list says before one is fetched
// versions (as in tools/mlfont.py): 2, heavier regulars; 3, wide conjuncts (ജ്ഞ) no longer cut short; 4, grey letter edges
// (Noto Serif Malayalam); then each one up for four text sizes
static const Info ML[] = {{"manjari", "Manjari", "0.8 MB", 4}, {"anek", "Anek Malayalam", "0.5 MB", 4}, {"arima", "Arima", "1.0 MB", 4}, {"notoserif", "Noto Serif Malayalam", "0.9 MB", 5}};
static constexpr int NML = sizeof ML / sizeof ML[0], ML_DEFAULT = 3;   // Noto Serif Malayalam until another is chosen
// the Latin reading faces that are packs (book::FACES names them by id); versions as tools/fontgen.py's LATIN_V
static const Info LATIN[] = {{"sourceserif", "Source Serif 4", "0.5 MB", 2}, {"newsreader", "Newsreader", "0.5 MB", 2}, {"atkinson", "Atkinson Hyperlegible", "0.6 MB", 2}};
static constexpr int NLATIN = sizeof LATIN / sizeof LATIN[0];
// a pack the firmware carries, by file name: its bytes and length, or null. Set by the board.
inline const uint8_t *(*builtin)(const char *file, size_t &n) = nullptr;

struct Table { bool bold; Font f; uint8_t style = 0; };   // style: a Latin pack's 0 regular, 1 italic, 2 bold, 3 bold italic
struct Pack {
  std::string id; std::vector<uint8_t> data; hb_blob_t *blob[2] = {}; hb_face_t *face[2] = {}; std::vector<Table> t; bool latin = false;
  hb_font_t *unit[2] = {}; int upem[2] = {1000, 1000};   // each weight unscaled: positions in font units, for any size
  void clear() {
    for (auto &x : t) if (x.f.shaper) hb_font_destroy((hb_font_t *)x.f.shaper);
    for (auto &u : unit) { if (u) hb_font_destroy(u); u = nullptr; }
    for (int i = 0; i < 2; i++) { if (face[i]) hb_face_destroy(face[i]); if (blob[i]) hb_blob_destroy(blob[i]); face[i] = nullptr; blob[i] = nullptr; }
    t.clear(); data.clear(); data.shrink_to_fit(); id.clear(); latin = false;
  }
};
inline Pack pack;          // the one loaded
inline int chosen() { return cfg.mlFace < 0 || cfg.mlFace >= NML ? ML_DEFAULT : cfg.mlFace; }   // the library's titles are drawn in it too

inline std::string root() { return std::string(hal::board().storage->root()) + "/fonts"; }   // where packs are kept
inline const Info *info(const std::string &id) {
  for (auto &i : ML) if (id == i.id) return &i;
  for (auto &i : LATIN) if (id == i.id) return &i;
  return nullptr;
}
inline std::string file(const char *id) { const Info *i = info(id); return std::string(id) + ".v" + std::to_string(i ? i->v : 0) + ".pfp"; }
inline std::string path(const char *id) { return root() + "/" + file(id); }
inline const uint8_t *inside(const char *id, size_t &n) { n = 0; return builtin ? builtin(file(id).c_str(), n) : nullptr; }
inline bool isBuiltin(const char *id) { size_t n; return inside(id, n) != nullptr; }
inline bool have(const char *id) { if (isBuiltin(id)) return true; FILE *f = fopen(path(id).c_str(), "rb"); if (!f) return false; fclose(f); return true; }
inline int find(const std::string &id) { for (int i = 0; i < NML; i++) if (id == ML[i].id) return i; return -1; }

// ---- reading a pack ----
inline uint16_t u16(const uint8_t *p) { return p[0] | p[1] << 8; }
inline uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
// the pack in `d` is whole and every offset in it points inside it: then its tables are made
inline bool parseLatin(Pack &p);
inline bool parse(Pack &p) {
  const std::vector<uint8_t> &d = p.data; size_t n = d.size();
  if (n < 24 || memcmp(d.data(), "PFP1", 4)) return false;
  if (u16(&d[6]) == 1) return parseLatin(p);
  if (u16(&d[6]) != 0) return false;
  int count = u16(&d[4]); if (count < 1 || count > 16 || 24 + 24 * (size_t)count > n) return false;
  for (int w = 0; w < 2; w++) {
    uint32_t off = u32(&d[8 + w * 8]), len = u32(&d[12 + w * 8]);
    if (!len || off > n || len > n - off) return false;
    p.blob[w] = hb_blob_create((const char *)d.data() + off, len, HB_MEMORY_MODE_READONLY, nullptr, nullptr);
    p.face[w] = hb_face_create(p.blob[w], 0); if (!hb_face_get_glyph_count(p.face[w])) return false;
    int u = (int)hb_face_get_upem(p.face[w]); if (u < 16 || u > 16384) return false;
    p.upem[w] = u; p.unit[w] = hb_font_create(p.face[w]); hb_font_set_scale(p.unit[w], u, u);
  }
  for (int i = 0; i < count; i++) {
    const uint8_t *e = &d[24 + 24 * i]; bool bold = e[0] != 0; int px = u16(e + 2), glyphs = u16(e + 10);
    uint32_t go = u32(e + 12), bo = u32(e + 16), bl = u32(e + 20); bool edges = e[1] & 1;   // edges: a mask as long as the bitmaps follows them
    if (px < 8 || px > 96 || !glyphs || go % 4 || go > n || (size_t)glyphs * sizeof(Glyph) > n - go || bo > n || (uint64_t)bl * (edges ? 2 : 1) > n - bo) return false;
    const Glyph *g = (const Glyph *)(d.data() + go);
    for (int k = 0; k < glyphs; k++) {   // in glyph id order, and every bitmap inside the pack's bitmaps
      if (g[k].code != k || g[k].w > 8 * px || g[k].h > 8 * px) return false;
      if ((uint64_t)g[k].off + (uint64_t)(g[k].w + 7) / 8 * g[k].h > bl) return false;
    }
    Table t{bold, {}}; t.f.px = px; t.f.ascent = (int16_t)u16(e + 4); t.f.descent = (int16_t)u16(e + 6); t.f.cap = (int16_t)u16(e + 8);
    t.f.n = glyphs; t.f.g = g; t.f.bits = d.data() + bo; if (edges) t.f.grey = d.data() + bo + bl;
    hb_font_t *hf = hb_font_create(p.face[bold]); hb_font_set_scale(hf, px * 64, px * 64); t.f.shaper = hf;   // positions come out in 1/64 px
    p.t.push_back(t);
  }
  return true;
}

// A Latin pack (tools/fontgen.py write_pack): its tables become fonts like the built-in ones, every offset checked.
inline bool parseLatin(Pack &p) {
  static_assert(sizeof(Glyph) == 16 && sizeof(Kern) == 6, "the pack's records are these structs");
  const std::vector<uint8_t> &d = p.data; size_t n = d.size(); int count = u16(&d[4]);
  if (count < 1 || count > 32 || 24 + 32 * (size_t)count > n) return false;
  for (int i = 0; i < count; i++) {
    const uint8_t *e = &d[24 + 32 * i]; int style = e[0], px = u16(e + 2), glyphs = u16(e + 10), kerns = u16(e + 12); bool edges = e[1] & 1;
    uint32_t go = u32(e + 14), bo = u32(e + 18), bl = u32(e + 22), ko = u32(e + 26);
    if (style > 3 || px < 8 || px > 96 || !glyphs || go % 4 || go > n || (size_t)glyphs * sizeof(Glyph) > n - go || bo > n || (uint64_t)bl * (edges ? 2 : 1) > n - bo) return false;
    if (ko % 2 || ko > n || (size_t)kerns * sizeof(Kern) > n - ko) return false;
    const Glyph *g = (const Glyph *)(d.data() + go);
    for (int k = 0; k < glyphs; k++) {   // sorted by codepoint, for find(); every bitmap inside the bitmaps
      if ((k && g[k].code <= g[k - 1].code) || g[k].w > 8 * px || g[k].h > 8 * px) return false;
      if ((uint64_t)g[k].off + (uint64_t)(g[k].w + 7) / 8 * g[k].h > bl) return false;
    }
    Table t{style >= 2, {}, (uint8_t)style}; t.f.px = px; t.f.ascent = (int16_t)u16(e + 4); t.f.descent = (int16_t)u16(e + 6); t.f.cap = (int16_t)u16(e + 8);
    t.f.n = glyphs; t.f.g = g; t.f.bits = d.data() + bo; if (edges) t.f.grey = d.data() + bo + bl;
    t.f.nk = kerns; t.f.kp = kerns ? (const Kern *)(d.data() + ko) : nullptr;
    p.t.push_back(t);
  }
  p.latin = true; return true;
}

// ---- shaping ----
inline bool hasMalayalam(const char *s, const char *e = nullptr) {   // U+0D00..U+0D7F is E0 B4 xx and E0 B5 xx in UTF-8
  for (; e ? s < e : *s; s++) if ((uint8_t)s[0] == 0xE0 && (e ? s + 1 < e : s[1]) && ((uint8_t)s[1] == 0xB4 || (uint8_t)s[1] == 0xB5)) return true;
  return false;
}
inline uint32_t shapes = 0;   // runs shaped since the start, for the "book" serial command
inline hb_buffer_t *shapeBuf(hb_font_t *font, const char *s, const char *e) {   // [s, e) shaped, in a buffer kept for it
  shapes++;
  static hb_buffer_t *buf = nullptr; if (!buf) buf = hb_buffer_create();
  hb_buffer_clear_contents(buf); hb_buffer_add_utf8(buf, s, (int)(e - s), 0, (int)(e - s));
  if (hasMalayalam(s, e)) hb_buffer_set_script(buf, HB_SCRIPT_MALAYALAM);   // "Ch 1 · <title>" too: a run with any Malayalam is shaped as Malayalam
  hb_buffer_guess_segment_properties(buf);   // else the Latin words and figures a Malayalam book also has
  hb_shape(font, buf, nullptr, 0);
  return buf;
}
// A long run (a paragraph) shaped in the loaded pack's regular or bold, in font units (pack.upem[bold] to the em):
// `fn` gets each glyph, its cluster (byte offset in [s, e)), advance and offsets, in order. A book keeps these for its
// chapter, so turning a page or changing the text size calls HarfBuzz no more (book::shapeChapter).
inline void shapeUnits(bool bold, const char *s, const char *e, void (*fn)(void *, uint16_t, uint32_t, int32_t, int32_t, int32_t), void *ctx) {
  if (!pack.unit[bold]) return;
  hb_buffer_t *buf = shapeBuf(pack.unit[bold], s, e); unsigned n = 0;
  const hb_glyph_info_t *gi = hb_buffer_get_glyph_infos(buf, &n); const hb_glyph_position_t *gp = hb_buffer_get_glyph_positions(buf, nullptr);
  for (unsigned i = 0; i < n; i++) fn(ctx, (uint16_t)gi[i].codepoint, gi[i].cluster, gp[i].x_advance, gp[i].x_offset, gp[i].y_offset);
}
inline int run(const Font &f, const char *s, const char *e, GlyphFn fn, void *ctx) {
  hb_buffer_t *buf = shapeBuf((hb_font_t *)f.shaper, s, e);
  unsigned n = 0; const hb_glyph_info_t *gi = hb_buffer_get_glyph_infos(buf, &n); const hb_glyph_position_t *gp = hb_buffer_get_glyph_positions(buf, nullptr);
  int pen = 0;
  for (unsigned i = 0; i < n; i++) {
    if (fn && gi[i].codepoint) fn(ctx, (uint16_t)gi[i].codepoint, (pen + gp[i].x_offset + 32) >> 6, (gp[i].y_offset + 32) >> 6);   // glyph 0: a character the font lacks, left out rather than drawn as a box
    pen += gp[i].x_advance;
  }
  return (pen + 32) >> 6;
}

// ---- the loaded pack's fonts ----
// a pack's table nearest px in that weight (a regular asked for at 40 px gets the 32)
inline const Font *fontIn(const Pack &p, int px, bool bold) {
  const Font *best = nullptr; int bd = 1 << 30;
  for (auto &t : p.t) if (t.bold == bold) { int d = t.f.px > px ? t.f.px - px : px - t.f.px; if (d < bd) { bd = d; best = &t.f; } }
  return best;
}
inline const Font *font(int px, bool bold) { return fontIn(pack, px, bold); }
inline bool load(const char *id);
// an interface string with Malayalam in it (a book's title in the library) is drawn in the chosen typeface, if it is here
inline const Font *alt(const Font &f, const char *s) {
  if (!hasMalayalam(s)) return nullptr;
  if (pack.id.empty() && !load(ML[chosen()].id)) { for (int i = 0; i < NML && pack.id.empty(); i++) load(ML[i].id); }   // any pack there is
  return font(f.px, false);
}
// read the pack `id` into p; false (p empty) when it is missing or not a pack, which is then removed, to be fetched again
inline bool readInto(Pack &p, const char *id) {
  p.clear(); size_t bn; if (const uint8_t *b = inside(id, bn)) { p.data.assign(b, b + bn); if (!parse(p)) { p.clear(); return false; } p.id = id; return true; }   // in the firmware: copied, so it is aligned as a file is
  FILE *f = fopen(path(id).c_str(), "rb"); if (!f) return false; uint32_t t0 = hal::ms();
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  bool ok = n > 0 && n <= 4 * 1024 * 1024; if (ok) { p.data.resize(n); ok = fread(p.data.data(), 1, n, f) == (size_t)n; } fclose(f);
  if (!ok || !parse(p)) { p.clear(); remove(path(id).c_str()); return false; }
  if (hal::ms() - t0 >= 100) fprintf(stderr, "fontpack: %s read in %lu ms (%u bytes)\n", id, (unsigned long)(hal::ms() - t0), (unsigned)p.data.size());   // the serial log, on the Sticky
  p.id = id; return true;
}
// make `id` the pack in use; false (and none loaded) when it is not here
inline uint32_t loads = 0;   // packs made the one in use: anything kept by its fonts' addresses is stale when it changes
inline bool load(const char *id) { if (pack.id == id) return true; loads++; if (!readInto(pack, id)) return false; if (pack.latin) { pack.clear(); return false; } return true; }
// The Latin face that is a pack, loaded beside the Malayalam one: its font in a style at px, or null when it is not here
inline Pack latin;
inline bool loadLatin(const char *id) { if (latin.id == id) return true; loads++; if (!readInto(latin, id)) return false; if (!latin.latin) { latin.clear(); return false; } return true; }
inline const Font *latinIn(const Pack &p, int style, int px) { for (auto &t : p.t) if (t.style == style && t.f.px == px) return &t.f; return nullptr; }
inline const bool hooked = (shapeRun = run, altFont = alt, true);   // the canvas shapes through these from the start
// The Font list shows each typeface that is here in itself: the others are loaded beside the one in use while it is
// open, and let go when it closes.
inline std::vector<Pack *> previews;
inline const Pack *preview(const char *id) {
  if (pack.id == id) return &pack;
  if (latin.id == id) return &latin;
  for (auto *p : previews) if (p->id == id) return p;
  Pack *p = new Pack; if (!readInto(*p, id)) { delete p; return nullptr; }
  previews.push_back(p); return p;
}
inline void dropPreviews() { for (auto *p : previews) { p->clear(); delete p; } previews.clear(); }

// ---- fetching ----
inline std::string want;      // the pack to fetch, or ""
inline bool busy = false;     // fetching it now
inline std::string failedId;  // the last pack whose fetch failed, and why: 1 no answer, 2 the service said no or sent no pack
inline int failed = 0;
inline bool changed = false;  // a pack arrived or failed: the screen showing it draws again
inline uint32_t arrivals = 0; // packs fetched whole since the start
// packs of another version, or left half-fetched: gone, so the space is not taken twice
inline void tidy() {
  DIR *d = opendir(root().c_str()); if (!d) return; std::vector<std::string> old;
  while (dirent *e = readdir(d)) {
    std::string n = e->d_name; if (n == "." || n == "..") continue; bool cur = false;
    for (auto &i : ML) if (root() + "/" + n == path(i.id) && !isBuiltin(i.id)) cur = true;   // a built-in pack's file is spare
    for (auto &i : LATIN) if (root() + "/" + n == path(i.id) && !isBuiltin(i.id)) cur = true;
    if (!cur) old.push_back(root() + "/" + n);
  }
  closedir(d); for (auto &p : old) remove(p.c_str());
}
inline void get(const char *id) { if (have(id) || want == id) return; if (want.empty()) tidy(); want = id; if (failedId == id) { failedId.clear(); failed = 0; } }
// What a pack is doing, for the page and the Font list to say: here, on its way, waiting for Wi-Fi, failed (and why:
// failed is 1 or 2), or nothing (not asked for)
enum State { HERE, FETCHING, NO_WIFI, FAILED, IDLE };
inline State state(const char *id) {
  if (have(id)) return HERE;
  if (failedId == id) return FAILED;
  if (want == id) return st.wifi || busy ? FETCHING : NO_WIFI;
  return IDLE;
}
// one request: the pack wanted, to a .part file renamed when whole and a pack
inline void service() {
  if (want.empty() || !shelf::fetch || !cloud::on()) return;
  std::string id = want, dst = path(id.c_str()), part = dst + ".part"; mkdir(root().c_str(), 0755);
  busy = true; shelf::progress = 0; int code = shelf::fetch(cloud::url + "/v1/fonts/" + dst.substr(dst.find_last_of('/') + 1), cloud::key, part); busy = false; shelf::progress = -1;
  bool ok = false;
  if (code == 200) {   // whole and a pack, or thrown away
    Pack test; FILE *f = fopen(part.c_str(), "rb");
    if (f) { fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); if (n > 0 && n <= 4 * 1024 * 1024) { test.data.resize(n); ok = fread(test.data.data(), 1, n, f) == (size_t)n; } fclose(f); }
    ok = ok && parse(test); test.clear();
    if (ok) { remove(dst.c_str()); ok = !rename(part.c_str(), dst.c_str()); }   // the card will not rename onto a file that is there
  }
  if (!ok) remove(part.c_str());
  if (want == id) want.clear();
  if (ok) { arrivals++; if (failedId == id) failedId.clear(); } else { failedId = id; failed = code <= 0 ? 1 : 2; }
  changed = true;
}

}  // namespace fontpack
