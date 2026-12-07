#pragma once
// A JPEG file into grey pixels, with the decoder in the chip's ROM. It reads the file a piece at a time, so a camera
// file of several megabytes never has to fit in memory, and it can hand back the picture at a half, a quarter or an
// eighth of its size: the smallest of those that still has `need` pixels on the long side is asked for. Baseline
// JPEGs only; a progressive one is refused, which the caller shows as a photo that cannot be shown.
#include <Arduino.h>
#include <esp32s3/rom/tjpgd.h>
#include <string>
#include <vector>
#include <atomic>

namespace jpeg {
struct Job { FILE *f; std::vector<uint8_t> *lum; int w, h; };
inline UINT in(JDEC *jd, BYTE *buf, UINT n) { Job *j = (Job *)jd->device; if (buf) return fread(buf, 1, n, j->f); return fseek(j->f, n, SEEK_CUR) ? 0 : n; }
inline UINT out(JDEC *jd, void *bitmap, JRECT *r) {
  Job *j = (Job *)jd->device; const uint8_t *s = (const uint8_t *)bitmap; uint8_t *px = j->lum->data();
  for (int y = r->top; y <= r->bottom; y++) for (int x = r->left; x <= r->right; x++, s += 3) if (x < j->w && y < j->h) px[(size_t)y * j->w + x] = (s[0] * 77 + s[1] * 150 + s[2] * 29) >> 8;
  return 1;
}
inline bool decode(const std::string &path, int need, std::vector<uint8_t> &lum, int &w, int &h) {
  FILE *f = fopen(path.c_str(), "rb"); if (!f) return false;
  static char buf[32768]; setvbuf(f, buf, _IOFBF, sizeof buf);   // a card answers small reads slowly
  static uint8_t pool[4096]; JDEC jd; Job j = {f, &lum, 0, 0}; uint32_t t0 = millis();
  JRESULT res = jd_prepare(&jd, in, pool, sizeof pool, &j);
  if (res == JDR_OK) {
    int s = 0, big = jd.width > jd.height ? jd.width : jd.height; while (s < 3 && (big >> (s + 1)) >= need) s++;
    j.w = w = (jd.width + (1 << s) - 1) >> s; j.h = h = (jd.height + (1 << s) - 1) >> s;
    if ((size_t)w * h > (4u << 20)) res = JDR_MEM1;   // larger than this board can hold even at an eighth
    else { lum.assign((size_t)w * h, 255); res = jd_decomp(&jd, out, s); }
    Serial.printf("photo: %u x %u at 1/%d -> %d x %d, %s in %lu ms\n", (unsigned)jd.width, (unsigned)jd.height, 1 << s, w, h, res == JDR_OK ? "decoded" : "failed", (unsigned long)(millis() - t0));
  } else Serial.printf("photo: not a JPEG this board can read (%d)\n", (int)res);
  fclose(f); return res == JDR_OK;
}
}  // namespace jpeg

// A JPEG already in memory, decoded by a task of its own, so the screen's turn never waits for it: the decoder in ROM
// cannot stop part way, and a manga page takes it well over a second. The task runs on the loop's core below the loop,
// so it has the time the loop sleeps and gives way the moment a touch wants it. It never touches the card (which is let
// go around screen refreshes): its bytes come in memory and its pixels go back in memory. One at a time.
namespace jpeg {
struct Aside { std::atomic<int> state{0}; std::atomic<bool> stop{false}; std::vector<uint8_t> src, lum; size_t at = 0; int need = 0, w = 0, h = 0; uint32_t ms = 0; TaskHandle_t task = nullptr; };
inline Aside &aside() { static Aside a; return a; }   // state: 0 idle, 1 running, 2 done, 3 failed
inline UINT asideIn(JDEC *, BYTE *buf, UINT n) { Aside &a = aside(); size_t left = a.src.size() - a.at; if (n > left) n = left; if (buf) memcpy(buf, a.src.data() + a.at, n); a.at += n; return n; }
inline UINT asideOut(JDEC *, void *bitmap, JRECT *r) {
  Aside &a = aside(); if (a.stop) return 0;   // asked to stop: the decoder gives up
  const uint8_t *s = (const uint8_t *)bitmap; uint8_t *px = a.lum.data();
  for (int y = r->top; y <= r->bottom; y++) for (int x = r->left; x <= r->right; x++, s += 3) if (x < a.w && y < a.h) px[(size_t)y * a.w + x] = (s[0] * 77 + s[1] * 150 + s[2] * 29) >> 8;
  return 1;
}
inline void asideTask(void *) {
  static uint8_t pool[4096];   // its own, as the gallery's decoder may run meanwhile
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    Aside &a = aside(); JDEC jd; a.at = 0; uint32_t t0 = millis();
    JRESULT res = jd_prepare(&jd, asideIn, pool, sizeof pool, &a);
    if (res == JDR_OK) {
      int s = 0, big = jd.width > jd.height ? jd.width : jd.height; while (s < 3 && (big >> (s + 1)) >= a.need) s++;
      a.w = (jd.width + (1 << s) - 1) >> s; a.h = (jd.height + (1 << s) - 1) >> s;
      if ((size_t)a.w * a.h > (4u << 20)) res = JDR_MEM1;
      else { a.lum.assign((size_t)a.w * a.h, 255); res = a.stop ? JDR_INTR : jd_decomp(&jd, asideOut, s); }
      Serial.printf("photo: %u x %u at 1/%d -> %d x %d, %s aside in %lu ms\n", (unsigned)jd.width, (unsigned)jd.height, 1 << s, a.w, a.h, res == JDR_OK ? "decoded" : "failed", (unsigned long)(millis() - t0));
    } else Serial.printf("photo: not a JPEG this board can read (%d)\n", (int)res);
    std::vector<uint8_t>().swap(a.src); if (res != JDR_OK) std::vector<uint8_t>().swap(a.lum);
    a.ms = millis() - t0; a.state = res == JDR_OK ? 2 : 3;
  }
}
inline bool asideStart(std::vector<uint8_t> &bytes, int need) {
  Aside &a = aside(); if (a.state == 1) return false;
  if (!a.task && xTaskCreatePinnedToCore(asideTask, "jpeg", 8192, nullptr, 0, &a.task, 1) != pdPASS) { a.task = nullptr; return false; }
  std::vector<uint8_t>().swap(a.lum); a.src.swap(bytes); a.need = need; a.stop = false; a.state = 1; xTaskNotifyGive(a.task); return true;
}
inline int asidePoll(std::vector<uint8_t> &lum, int &w, int &h) {
  Aside &a = aside(); int s = a.state; if (s == 1) return 0;
  if (s == 2) { lum.swap(a.lum); w = a.w; h = a.h; }
  std::vector<uint8_t>().swap(a.lum); a.state = 0; return s == 2 ? 1 : -1;
}
inline void asideCancel() { aside().stop = true; }
}  // namespace jpeg
