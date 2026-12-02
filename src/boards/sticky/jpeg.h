#pragma once
// A JPEG file into grey pixels, with the decoder in the chip's ROM. It reads the file a piece at a time, so a camera
// file of several megabytes never has to fit in memory, and it can hand back the picture at a half, a quarter or an
// eighth of its size: the smallest of those that still has `need` pixels on the long side is asked for. Baseline
// JPEGs only; a progressive one is refused, which the caller shows as a photo that cannot be shown.
#include <Arduino.h>
#include <esp32s3/rom/tjpgd.h>
#include <string>
#include <vector>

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
