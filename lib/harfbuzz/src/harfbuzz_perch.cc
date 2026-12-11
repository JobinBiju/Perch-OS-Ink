// HarfBuzz for Perch: shapes Malayalam text for the reader (src/sys/fontpack.h). One translation unit, the library's
// own harfbuzz.cc, cut down to what that needs: HB_TINY's list (no AAT, CFF, colour, drawing, variations or the like)
// but with its lookup, cmap and GDEF caches kept, which HB_TINY leaves out to save memory and which make shaping a
// book much faster (their memory is PSRAM here); and only the default and Indic shapers. The Makefile builds the
// simulator's copy from this file too.
#define HB_LEAN
#define HB_MINI
#define HB_NO_SVG
#define HB_NO_MT
#define HB_NO_UCD_UNASSIGNED
#define HB_OPTIMIZE_SIZE
#ifndef NDEBUG
#define NDEBUG
#endif
#define HB_NO_OT_SHAPER_ARABIC
#define HB_NO_OT_SHAPER_HANGUL
#define HB_NO_OT_SHAPER_HEBREW
#define HB_NO_OT_SHAPER_KHMER
#define HB_NO_OT_SHAPER_MYANMAR
#define HB_NO_OT_SHAPER_THAI
#define HB_NO_OT_SHAPER_USE
#ifdef ESP_PLATFORM
// On the Sticky its memory comes from PSRAM first: the internal heap is kept for TLS (see setup() in main.cpp).
#include <esp_heap_caps.h>
#define hb_malloc_impl hb_malloc_impl
#define hb_calloc_impl hb_calloc_impl
#define hb_realloc_impl hb_realloc_impl
#define hb_free_impl hb_free_impl
static const uint32_t PERCH_SPIRAM = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, PERCH_ANY = MALLOC_CAP_8BIT;
extern "C" void *hb_malloc_impl(size_t n) { void *p = heap_caps_malloc(n, PERCH_SPIRAM); return p ? p : heap_caps_malloc(n, PERCH_ANY); }
extern "C" void *hb_calloc_impl(size_t k, size_t n) { void *p = heap_caps_calloc(k, n, PERCH_SPIRAM); return p ? p : heap_caps_calloc(k, n, PERCH_ANY); }
extern "C" void *hb_realloc_impl(void *q, size_t n) { void *p = heap_caps_realloc(q, n, PERCH_SPIRAM); return p ? p : heap_caps_realloc(q, n, PERCH_ANY); }
extern "C" void hb_free_impl(void *p) { heap_caps_free(p); }
#endif
#include "hb/harfbuzz.cc"
