// Perch OS on the Seeed reTerminal Sticky: the drivers behind the hal interfaces, and the loop that feeds the UI.
// Native landscape is with the three buttons along the bottom edge and USB-C on the left.
// Working: the panel (SSD1677), touch (GT911), buttons, battery gauge, clock, room sensor, buzzer, books on the flash,
// Wi-Fi with the time, cloud sync and the cloud shelf (net.h), auto-rotation.
// Sleep after the idle time in Settings, waking on a button to the page that was open.
// Not yet: weather, Spotify, the portal's web server, the microSD card, tilt to turn, the SSD2677 panel.
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <LittleFS.h>
#include <SD.h>
#include <esp_random.h>
#include <esp_sleep.h>
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
#include <driver/rtc_io.h>
#include <driver/gpio.h>
#include <time.h>
#include "pins.h"
#include "../../ui/ui.h"
#include "../../ui/control.h"
#include "../../apps/home.h"
#include "../../apps/settings.h"
#include "../../apps/reader.h"
#include "../../apps/info.h"
#include "../../apps/network.h"
#include "../../apps/weather.h"
#include "../../apps/spotify.h"
#include "../../apps/photos.h"
#include "../../apps/manga.h"
#include "../../apps/articles.h"
#include "../../apps/games.h"
#include "../../apps/games_word.h"
#include "../../apps/games_mines.h"
#include "../../apps/games_sudoku.h"
#include "../../apps/games_solitaire.h"
#include "../../apps/splash.h"
#include "jpeg.h"
#include "luts.h"
#include <miniz.h>   // the inflater in the chip's ROM
#include "../../apps/sleep.h"
#include "net.h"
#include "ota.h"
#include "old_storage.h"
using namespace pin;

// ---- the panel: SSD1677, 800 x 480. Its columns run right to left as the device is held, so rows are sent mirrored.
// Commands as in Seeed's seeed_epaper component. A mono refresh sends the frame the glass shows (0x26) and the new one
// (0x24); four greys send the two bit planes instead. The controller sleeps between refreshes and a reset wakes it.
struct StickyPanel : hal::Panel {
  static constexpr int ROW = Canvas::PW / 8, N = ROW * Canvas::PH;
  uint8_t *glass = nullptr, *next = nullptr, *low = nullptr;   // 1 bit a pixel as sent: what is shown, the new frame, the low grey bit
  // Letter edges (gfx/canvas.h glyph()) are drawn grey by the text waveform. greyOn marks the pixels left grey on the
  // glass, which `glass` counts as dark; the next mono update drives each of them, whatever its target.
  uint8_t *greyOn = nullptr; bool anyGrey = false;
  // 20 MHz once corrupted the picture on this board (speckles, old text left behind), while the microSD card still took
  // in stray bytes from these wires and switched its supply beside the panel. With the card kept off the bus while the
  // panel talks, 20 MHz came out clean (sending a frame: 90 ms -> 51). "spi <MHz>" changes it, remembered.
  SPISettings spi{20000000, MSBFIRST, SPI_MODE0};
  // The controller picks its partial waveform by temperature: 718 ms at 0 C down to 470 ms from 25 C up (timed on a
  // device). Its own reading chose slower ones than the room called for, so the board's room sensor supplies it.
  int roomTemp = -1, fastTemp = -1;   // degrees from the room sensor; a fixed value for experiments (the "fast" serial line)
  bool optBooster = true;   // send the booster soft-start setting (0x0C); under test, because the microSD card stops answering after it
  bool optAwake = true, optTemp = true, optRows = true;   // the three ways a partial update was made faster, switchable while they are being proven ("opt" serial line)
  // The controller forgets both of its frames whenever it is reset or put to sleep: what it wakes with is noise.
  // ramValid is true only while it has stayed awake since both were last sent whole; only then may rows be skipped.
  bool ramValid = false;
  // Updates that only add dark pixels (typed characters, a mark appearing) are drawn with a short waveform of our own
  // in place of the controller's 470 ms one: about 250 ms an update against 570. On unless "lut off" is typed on the
  // serial line, which is remembered; the other "lut" settings are for experiments and last until a restart. A pixel that does not change gets no voltage at all; one
  // that changes is driven one way for lutFrames frames, lutPasses times over. The table goes into the controller's
  // working memory only (0x32), is sent again before each use, and any factory update loads the factory one back.
  // The drive voltages are never set here: the factory waveform is loaded first, without drawing, and they stay as
  // that leaves them. Shorter drive means weaker contrast and more ghosting.
  bool lutOn = true, lutSwap = false, lutText = true, lutAdd = true;   // lutAdd: only for updates that add dark and erase nothing (erasing left ghosts even at 200 ms)
   int lutFrames = 12, lutPasses = 1, lutWhite = 0; uint8_t lutRate = 0x8F;   // lutWhite: more frames for pixels going light only (seen: 12 frames draw dark well but leave what they erase as a grey ghost)
  // A new page (a Text update) is drawn with the FreeInk SDK's one-pass text waveform for this panel (luts.h) in place
  // of the factory partial one: 456 ms against 472 on a device, and judged better on the glass (blacker, cleaner). Every
  // pixel is driven to its target, so the whole frame is sent. "lut page 0" goes back, remembered; "lut volts 1" (until
  // a restart) also sends the drive voltages that table was tuned with.
  bool lutPage = true, lutVolts = false;
  void loadLut() {
    uint8_t t[105] = {0};   // five rows of voltage choices (kept dark, dark to light, light to dark, kept light, common), ten timing groups, five frame rates
    t[10] = lutSwap ? 0x40 : 0xA0; t[20] = lutSwap ? 0xA0 : 0x40;   // first group: both driven in its first phase (10 the low source voltage, 01 the high one), going light also in its second
    if (lutSwap) { t[10] = 0x40; t[20] = 0xA0; } t[50] = (uint8_t)lutFrames; t[51] = (uint8_t)lutWhite; for (int k = 100; k < 105; k++) t[k] = lutRate;
    cmd(0x32); data(t, sizeof t);
  }
  // The card's supply switching on beside the controller can cost it its settings or part of a frame (seen as bands
  // of the old picture left on the glass). disturbed() is called at each switch: the next update sends everything again.
  void disturbed() { awake = false; ramValid = false; }
  int oldY0 = 0, oldY1 = Canvas::PH;   // rows whose "shown" copy in the controller is out of date: those of the update before
  bool primed = false;   // a factory partial update has run since the controller was last set up
  uint32_t lastMs = 0, lastAt = 0, spent = 0; bool awake = false;   // spent: all the time refreshes have taken, for the touch timings   // awake: set up for partial updates with its drive voltages left on
  void (*idle)() = nullptr;   // called while the glass is busy, so the board can keep listening for touches
  void (*bus)() = nullptr;    // called before anything is sent: the microSD card must be off the shared wires first

  void cmd(uint8_t c) { if (bus) bus(); SPI.beginTransaction(spi); digitalWrite(EPD_DC, LOW); digitalWrite(EPD_CS, LOW); SPI.transfer(c); digitalWrite(EPD_CS, HIGH); SPI.endTransaction(); }
  void data(const uint8_t *d, size_t n) { if (bus) bus(); SPI.beginTransaction(spi); digitalWrite(EPD_DC, HIGH); digitalWrite(EPD_CS, LOW); SPI.transferBytes(d, nullptr, n); digitalWrite(EPD_CS, HIGH); SPI.endTransaction(); }   // not writeBytes: after it the microSD card's answers could no longer be read
  void cd(uint8_t c, std::initializer_list<uint8_t> d) { cmd(c); data(d.begin(), d.size()); }
  bool wait(uint32_t ms) { delay(2); uint32_t t0 = millis(); while (digitalRead(EPD_BUSY)) { if (millis() - t0 > ms) { Serial.println("panel: busy timeout"); return false; } if (idle) idle(); delay(4); } return true; }
  void plane(uint8_t reg, const uint8_t *p) { rows(reg, p, 0, Canvas::PH); }
  // rows y0 .. y0 + n - 1 of a plane, into the same rows of the controller's memory
  void rows(uint8_t reg, const uint8_t *p, int y0, int n) {
    int y1 = y0 + n - 1; cd(0x45, {(uint8_t)y0, (uint8_t)(y0 >> 8), (uint8_t)y1, (uint8_t)(y1 >> 8)}); cd(0x4E, {0, 0}); cd(0x4F, {(uint8_t)y0, (uint8_t)(y0 >> 8)});
    cmd(reg); data(p + y0 * ROW, (size_t)n * ROW);
  }
  // The reset line is pulsed once, in begin(): a pulse on it stops the microSD card answering until the card is set up
  // again (found on a device; data for the panel alone does not). After that the controller is only ever reset by
  // command, and is left in standby between updates, not in its deep sleep, which only that line ends.
  void init(uint8_t border, bool soft) {
    if (soft) { cmd(0x12); wait(10000); }
    cd(0x18, {0x80}); cd(0x3C, {border}); if (optBooster) cd(0x0C, {0xAE, 0xC7, 0xC3, 0xC0, 0x80}); cd(0x01, {0xDF, 0x01, 0x02}); cd(0x11, {0x03});
    cd(0x44, {0x00, 0x00, 0x1F, 0x03}); cd(0x45, {0x00, 0x00, 0xDF, 0x01}); wait(10000);
  }
  // one bit of each pixel's level (0 black .. 3 white) into a mirrored 1-bit plane; bit 1 alone is the mono picture.
  // A source byte holds four pixels; pick[bit][byte] is that bit of each of them, in reverse order, as a nibble.
  uint8_t pick[2][256];
  void bits(const uint8_t *fb, uint8_t *out, int bit, int y0 = 0, int n = Canvas::PH) {
    const uint8_t *t = pick[bit];
    for (int y = y0; y < y0 + n; y++) {
      const uint8_t *s = fb + y * (Canvas::PW / 4) + Canvas::PW / 4 - 1; uint8_t *d = out + y * ROW;
      for (int j = 0; j < ROW; j++, s -= 2) d[j] = t[s[0]] << 4 | t[s[-1]];
    }
  }
  bool begin() override {
    glass = (uint8_t *)ps_malloc(N); next = (uint8_t *)ps_malloc(N); low = (uint8_t *)ps_malloc(N); greyOn = (uint8_t *)ps_malloc(N); if (!glass || !next || !low || !greyOn) return false;
    for (int b = 0; b < 2; b++) for (int v = 0; v < 256; v++) { uint8_t o = 0; for (int k = 0; k < 4; k++) if ((v >> (k * 2 + b)) & 1) o |= 8 >> k; pick[b][v] = o; }
    memset(glass, 0xFF, N); pinMode(EPD_BUSY, INPUT); pinMode(EPD_DC, OUTPUT); pinMode(EPD_RST, OUTPUT); digitalWrite(EPD_RST, HIGH);
    pinMode(EPD_EN, OUTPUT); digitalWrite(EPD_EN, HIGH); delay(20);
    digitalWrite(EPD_RST, LOW); delay(10); digitalWrite(EPD_RST, HIGH); delay(10); wait(5000); return true;
  }
  void refresh(const uint8_t *fb, Rect area, hal::Refresh mode) override {
    uint32_t t0 = millis(); digitalWrite(EPD_EN, HIGH); bits(fb, next, 1); uint32_t t1 = millis(); bool custom = false, page = false;
    if (mode == hal::Refresh::Grey) {
      // The four-grey waveform reads its two planes the other way up from the mono ones: 0 is the light end. (Sent as
      // they stand, covers and picture pages came out as negatives.) The mono plane is put back for the next update.
      bits(fb, low, 0); for (int k = 0; k < N; k++) { next[k] = ~next[k]; low[k] = ~low[k]; }
      init(0x00, false); plane(0x24, next); plane(0x26, low); cd(0x1A, {0x67, 0x00}); cd(0x22, {0xD7});
      for (int k = 0; k < N; k++) next[k] = ~next[k];
    } else if (mode == hal::Refresh::Full) {
      init(0x01, true); plane(0x26, next); plane(0x24, next);
      cd(0x22, {0xF7});   // (supplying the room's temperature, as partial updates do, makes no difference to how long this takes: 1.7 s either way)
    } else if (lutPage && optAwake && mode == hal::Refresh::Text) {   // a page in one pass of the text waveform
      page = true;
      if (!awake) { init(0x80, false); awake = true; }
      factoryVolts();
      // Each pixel's code: black 00; an edge (level 1 or 2) grey 01; white that stays white held, 10; white that was
      // dark (or grey) driven white, 11. `next` becomes the white plane, which is also what the glass is taken to show.
      bits(fb, low, 0); bool any = false;
      for (int k = 0; k < N; k++) {
        uint8_t gr = next[k] ^ low[k], hi = next[k] & ~gr;
        uint8_t white = anyGrey ? glass[k] & ~greyOn[k] : glass[k];   // grey on the glass is not white to hold
        low[k] = gr | (hi & ~white); next[k] = hi; greyOn[k] = gr; any |= gr != 0;
      }
      anyGrey = any;
      plane(0x24, next); plane(0x26, low); textLut();
      ramValid = false; primed = false;   // the second plane holds codes now, not the frame shown, and the table is ours
    } else {   // a partial update leaves the controller awake and its voltages up, which saves most of a second on the next one
      if (anyGrey) {   // grey on the glass: an edge that is an edge still is left as it is (shown = new); any other is
        bits(fb, low, 0); bool any = false;   // counted as the opposite of where it goes, so it is driven there
        for (int k = 0; k < N; k++) {
          uint8_t g = greyOn[k], still = g & (next[k] ^ low[k]), gone = g & ~still;
          glass[k] = (glass[k] & ~g) | (next[k] & still) | (~next[k] & gone); greyOn[k] = still; any |= still != 0;
        }
        anyGrey = any; ramValid = false;   // the shown plane changed anywhere: sent whole
      }
      custom = lutOn && optAwake && (mode == hal::Refresh::Fast || lutText);
      if (custom && lutAdd) {   // only when nothing is erased: no pixel that is dark on the glass is light in the new frame (0 is dark)
        const uint32_t *g = (const uint32_t *)glass, *q = (const uint32_t *)next; uint32_t lit = 0;
        for (int k = 0; k < N / 4; k++) lit |= ~g[k] & q[k];
        custom = !lit;
      }
      if (!awake || !optAwake) { init(0x80, false); awake = true; ramValid = false; primed = false; }
      // Our short waveform straight after the controller was set up again (a full or grey update came before) drew
      // nothing at all, and went on drawing nothing: seen in Word, whose every key is such an update and which opens
      // on a full one. So the first update after a set-up is always the factory's own, which leaves the voltages as
      // ours needs them.
      if (!primed) custom = false;
      primed = true;
      if (!optRows || !ramValid) { area.y = 0; area.h = Canvas::PH; oldY0 = 0; oldY1 = Canvas::PH; }   // everything, after a reset
      else {   // a margin of unchanged rows round the change: lines lying on the first and last rows sent were left on the glass
        int y0 = area.y - 16, y1 = area.y + area.h + 16; if (y0 < 0) y0 = 0; if (y1 > Canvas::PH) y1 = Canvas::PH; area.y = y0; area.h = y1 - y0;
      }
      // the new rows that changed; and the shown copy for those rows and for the rows of the update before, which the
      // controller still holds from two frames back
      int a = area.y < oldY0 ? area.y : oldY0, b = area.y + area.h > oldY1 ? area.y + area.h : oldY1;
      rows(0x26, glass, a, b - a); rows(0x24, next, area.y, area.h); oldY0 = area.y; oldY1 = area.y + area.h; ramValid = true;
      int t = fastTemp >= 0 ? fastTemp : optTemp ? roomTemp : -1;
      if (custom) {   // the factory waveform for this temperature is loaded without drawing, which sets the drive voltages it goes with; then our table over it
        if (t >= 0) { cd(0x1A, {(uint8_t)t, 0x00}); cd(0x22, {0x99}); } else cd(0x22, {0xB9});
        cmd(0x20); wait(5000); loadLut(); cd(0x22, {0xCC});   // 0xCC: as 0xDC without loading the factory waveform
      }
      else if (!optAwake) cd(0x22, {0xFF}); else if (t >= 0) { cd(0x1A, {(uint8_t)t, 0x00}); cd(0x22, {0xDC}); } else cd(0x22, {0xFC});   // 0xDC: as 0xFC, without reading the controller's own sensor
    }
    uint32_t t2 = millis(); cmd(0x20); wait(20000);
    if (custom) for (int k = 1; k < lutPasses; k++) { cd(0x22, {0xCC}); cmd(0x20); wait(20000); }   // the same pixels again
    if (mode == hal::Refresh::Grey || mode == hal::Refresh::Full || !optAwake) { awake = false; ramValid = false; }   // those updates end with the voltages off
    if (mode == hal::Refresh::Grey || mode == hal::Refresh::Full) anyGrey = false;   // every pixel driven to its level
    // The factory full waveform shows two levels, so a page's letter edges came out as paper and the page looked
    // rough until its next update (seen on a device): a full refresh of a frame with edges is followed by a text pass.
    if (mode == hal::Refresh::Full && lutPage && optAwake && edges(fb)) refresh(fb, area, hal::Refresh::Text);
    memcpy(glass, next, N); lastMs = millis() - t0; lastAt = millis(); spent += lastMs;
    Serial.printf("panel: %s refresh, %lu ms (%lu preparing, %lu sending, %lu drawing)\n", mode == hal::Refresh::Grey ? "grey" : mode == hal::Refresh::Full ? "full" : page ? "text" : custom ? "custom" : mode == hal::Refresh::Text ? "partial" : "fast", (unsigned long)lastMs, (unsigned long)(t1 - t0), (unsigned long)(t2 - t1), (unsigned long)(millis() - t2));
  }
  // how long the partial waveform for a given temperature runs, without changing the picture (both frames the same)
  uint32_t timeWave(int temp) {
    if (!awake) { init(0x80, false); awake = true; }
    ramValid = false; plane(0x26, glass); plane(0x24, glass); cd(0x1A, {(uint8_t)temp, 0x00}); cd(0x22, {0xDC}); uint32_t t0 = millis(); cmd(0x20); wait(20000); lastAt = millis(); return millis() - t0;
  }
  // how long our own waveform runs, without changing the picture: a factory update first, so the voltages are set
  uint32_t timeLut() {
    timeWave(fastTemp >= 0 ? fastTemp : roomTemp >= 0 ? roomTemp : 25); loadLut(); cd(0x22, {0xCC}); uint32_t t0 = millis(); cmd(0x20); wait(20000); lastAt = millis(); return millis() - t0;
  }
  static bool edges(const uint8_t *fb) { for (int i = 0; i < Canvas::FB; i++) { uint8_t b = fb[i]; if ((b ^ (b >> 1)) & 0x55) return true; } return false; }   // a pixel of level 1 or 2
  // the factory partial waveform for the room's temperature loaded without drawing: it sets the drive voltages a table of ours runs at
  void factoryVolts() {
    int t = fastTemp >= 0 ? fastTemp : optTemp ? roomTemp : -1;
    if (t >= 0) { cd(0x1A, {(uint8_t)t, 0x00}); cd(0x22, {0x99}); } else cd(0x22, {0xB9});
    cmd(0x20); wait(5000);
  }
  void textLut() {
    const uint8_t *L = luts::stickyText; cmd(0x32); data(L, 105);
    if (lutVolts) { cd(0x03, {L[105]}); cd(0x04, {L[106], L[107], L[108]}); cd(0x2C, {L[109]}); }
    cd(0x22, {0xCC});
  }
  // how long the text waveform runs: the picture is kept (its dark driven dark again, its white held)
  uint32_t timeText() {
    timeWave(fastTemp >= 0 ? fastTemp : roomTemp >= 0 ? roomTemp : 25); memset(low, 0, N); plane(0x24, glass); plane(0x26, low); textLut();
    uint32_t t0 = millis(); cmd(0x20); wait(20000); lastAt = millis(); ramValid = false; primed = false; return millis() - t0;
  }
  // voltages off and the controller asleep, once nothing has been drawn for a few seconds
  void rest() { if (!awake) return; cd(0x22, {0x83}); cmd(0x20); wait(5000); awake = false; ramValid = false; }
  void sleep() override { rest(); cd(0x10, {0x03}); delay(20); digitalWrite(EPD_EN, LOW); }   // the device is going to sleep: the controller too, then its supply
};

// ---- touch: GT911. It reports its own 480 x 800 portrait grid; toPanel() turns that into the panel's 800 x 480.
// The chip keeps no settings of its own on this board: without the block below it answers but reports a 0 x 0 grid and
// no touches. These 186 bytes (registers 0x8047 to 0x8100: 480 x 800, five fingers, the sensor's channel order, a
// checksum and the "apply" flag) are the ones Seeed's factory firmware sends, read out of a device's flash.
static const uint8_t GT911_CONFIG[186] = {
  0x63, 0xE0, 0x01, 0x20, 0x03, 0x05, 0x35, 0x00, 0x01, 0x0A, 0x28, 0x0F, 0x50, 0x3C, 0x03, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x17,
  0x18, 0x1E, 0x14, 0x86, 0x27, 0x08, 0x33, 0x35, 0x02, 0x08, 0x00, 0x00, 0x01, 0x02, 0x42, 0x1C, 0x00, 0x01, 0x00, 0x0F, 0x00, 0x2A, 0xFF, 0x7F,
  0x00, 0x46, 0x32, 0x28, 0x55, 0x94, 0xD5, 0x02, 0x07, 0x00, 0x00, 0x04, 0x90, 0x2B, 0x00, 0x80, 0x32, 0x00, 0x71, 0x3A, 0x00, 0x65, 0x43, 0x00,
  0x5B, 0x4F, 0x00, 0x5B, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x4A, 0x3A, 0xFF, 0xFF, 0x27, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x0C, 0x0A, 0x08, 0x06, 0x04, 0x02,
  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x24, 0x22,
  0x21, 0x20, 0x1F, 0x1E, 0x1D, 0x0A, 0x08, 0x06, 0x04, 0x02, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x0B, 0x01,
};
struct StickyTouch : hal::Touch {
  uint8_t addr = 0; uint32_t seen = 0; int lx = 0, ly = 0; bool down = false, log = true;
  bool rd(uint16_t reg, uint8_t *b, int n) {
    Wire.beginTransmission(addr); Wire.write(reg >> 8); Wire.write(reg & 255); if (Wire.endTransmission(false)) return false;
    if (Wire.requestFrom((int)addr, n) != n) return false; for (int i = 0; i < n; i++) b[i] = Wire.read(); return true;
  }
  void wr(uint16_t reg, uint8_t v) { Wire.beginTransmission(addr); Wire.write(reg >> 8); Wire.write(reg & 255); Wire.write(v); Wire.endTransmission(); }
  void power(bool on) override {
    pinMode(TP_EN, OUTPUT); digitalWrite(TP_EN, on); if (!on) return;
    delay(50); pinMode(TP_INT, OUTPUT); pinMode(TP_RST, OUTPUT); digitalWrite(TP_INT, LOW); digitalWrite(TP_RST, LOW); delay(20);   // INT low through reset: address 0x5D
    digitalWrite(TP_RST, HIGH); delay(65); pinMode(TP_INT, INPUT); delay(60);   // INT stays low for 50 ms or more after reset is released
  }
  bool begin() override {
    power(true); Wire.begin(TP_SDA, TP_SCL, 100000);
    for (uint8_t a : {0x5D, 0x14}) { Wire.beginTransmission(a); if (Wire.endTransmission() == 0) { addr = a; break; } }
    if (!addr) return false;
    uint8_t id[4] = {0}, r[4] = {0}; bool a = rd(0x8140, id, 4), b = rd(0x8146, r, 4);
    if (b && !(r[0] | r[1] | r[2] | r[3])) {   // no grid: send the settings, 32 bytes a message
      for (int i = 0; i < 186; i += 32) { int n = 186 - i < 32 ? 186 - i : 32; uint16_t reg = 0x8047 + i; Wire.beginTransmission(addr); Wire.write(reg >> 8); Wire.write(reg & 255); Wire.write(GT911_CONFIG + i, n); Wire.endTransmission(); }
      delay(100); b = rd(0x8146, r, 4); Serial.println("touch: settings sent");
    }
    Serial.printf("touch: GT911 at 0x%02X, id %02x %02x %02x %02x (%s), grid %d x %d (%s)\n", addr, id[0], id[1], id[2], id[3], a ? "read" : "no answer", r[0] | r[1] << 8, r[2] | r[3] << 8, b ? "read" : "no answer"); wr(0x814E, 0); return true;
  }
  // raw (0..479, 0..799) to panel pixels: the chip's long axis runs along the panel's width. Checked by tapping a tile.
  static void toPanel(int rx, int ry, int &px, int &py) { px = ry; py = rx; }
  bool read(int &px, int &py) override {
    if (!addr) return false; uint8_t s = 0, p[4]; bool ok = rd(0x814E, &s, 1);
    static uint32_t said = 0; static uint8_t lastS = 0xEE; static int fails = 0; if (!ok) fails++;
    if (log && (s != lastS || !ok) && millis() - said > 300) { said = millis(); lastS = s; Serial.printf("touch: status %02x%s, int pin %d, %d failed reads\n", s, ok ? "" : " (no answer)", digitalRead(TP_INT), fails); }
    if (ok && (s & 0x80)) {
      if ((s & 15) && rd(0x8150, p, 4)) {
        int rx = p[0] | p[1] << 8, ry = p[2] | p[3] << 8; toPanel(rx, ry, lx, ly);
        if (log && !down) Serial.printf("touch: raw %d,%d -> panel %d,%d\n", rx, ry, lx, ly);
        down = true; seen = millis();
      } else down = false;
      wr(0x814E, 0);
    } else if (down && millis() - seen > 80) down = false;   // no report for a while: the finger left
    lx = constrain(lx, 0, Canvas::PW - 1); ly = constrain(ly, 0, Canvas::PH - 1); px = lx; py = ly; return down;
  }
};

struct StickyKeys : hal::Keys {
  void begin() { for (int p : {KEY_OK, KEY_UP, KEY_DOWN}) pinMode(p, INPUT_PULLUP); }
  uint8_t held() override { return (digitalRead(KEY_UP) ? 0 : hal::ACT_PREV) | (digitalRead(KEY_DOWN) ? 0 : hal::ACT_NEXT) | (digitalRead(KEY_OK) ? 0 : hal::ACT_SELECT); }
};

// ---- the second I2C bus: fuel gauge, clock, room sensor, motion sensor
static bool rd1(uint8_t a, uint8_t reg, uint8_t *b, int n) {
  Wire1.beginTransmission(a); Wire1.write(reg); if (Wire1.endTransmission(false)) return false;
  if (Wire1.requestFrom((int)a, n) != n) return false; for (int i = 0; i < n; i++) b[i] = Wire1.read(); return true;
}
static void wr1(uint8_t a, uint8_t reg, const uint8_t *b, int n) { Wire1.beginTransmission(a); Wire1.write(reg); Wire1.write(b, n); Wire1.endTransmission(); }
static int gauge(uint8_t reg) { uint8_t b[2]; return rd1(0x55, reg, b, 2) ? (int16_t)(b[0] | b[1] << 8) : -1; }   // BQ27220

struct StickyPower : hal::Power {
  void begin() override {   // hold the supply, as the first thing after reset
    pinMode(PWR_HOLD, OUTPUT); digitalWrite(PWR_HOLD, HIGH);
    gpio_deep_sleep_hold_dis(); for (int p : {PWR_HOLD, EPD_EN, TP_EN, SD_EN, CHG_EN}) gpio_hold_dis((gpio_num_t)p);   // pins frozen through a deep sleep follow the program again (the supply's is already high)
    pinMode(PWR_LOCK, OUTPUT); digitalWrite(PWR_LOCK, LOW); delayMicroseconds(10); digitalWrite(PWR_LOCK, HIGH); delayMicroseconds(10); digitalWrite(PWR_LOCK, LOW);
    pinMode(EXT_POWER, INPUT); pinMode(CHG_STATE, INPUT_PULLUP);
    pinMode(CHG_EN, OUTPUT); digitalWrite(CHG_EN, LOW);   // the charger's enable is active low and floats high (the pin is the chip's JTAG clock): undriven, the cell never charges
  }
  // The gauge's own figure settles a few percent short of full; on external power with the charger finished, the cell is full.
  int percent() override { int v = gauge(0x2C); v = v < 0 ? 0 : v > 100 ? 100 : v; return v >= 90 && external() && digitalRead(CHG_STATE) ? 100 : v; }
  int millivolts() override { int v = gauge(0x08); return v < 0 ? 0 : v; }
  bool external() override { return digitalRead(EXT_POWER); }
  bool charging() { return external() && !digitalRead(CHG_STATE); }   // the charger's status line: low while it charges, high when done or idle
  uint8_t wakeSources() override { return hal::WAKE_KEY | hal::WAKE_TIMER; }
  // Deep sleep: the chip is off but for its wake logic, and wakes as from a reset. The supply latch and the two
  // power switches are frozen as they are, and any of the three buttons (low when pressed) wakes it.
  void deepSleep(uint8_t, uint32_t seconds) override {
    uint64_t mask = 0;
    for (int p : {KEY_OK, KEY_UP, KEY_DOWN}) { mask |= 1ULL << p; rtc_gpio_init((gpio_num_t)p); rtc_gpio_set_direction((gpio_num_t)p, RTC_GPIO_MODE_INPUT_ONLY); rtc_gpio_pullup_en((gpio_num_t)p); rtc_gpio_pulldown_dis((gpio_num_t)p); }
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);   // keeps those pull-ups alive
    esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
    if (seconds) esp_sleep_enable_timer_wakeup((uint64_t)seconds * 1000000ULL);
    digitalWrite(EPD_EN, LOW); digitalWrite(TP_EN, LOW); pinMode(SD_EN, OUTPUT); digitalWrite(SD_EN, LOW);
    for (int p : {PWR_HOLD, EPD_EN, TP_EN, SD_EN, CHG_EN}) gpio_hold_en((gpio_num_t)p);   // the charger stays enabled, so it charges asleep too
    gpio_deep_sleep_hold_en(); Serial.flush(); esp_deep_sleep_start();
  }
  uint8_t wokeBy() override { auto c = esp_sleep_get_wakeup_cause(); return c == ESP_SLEEP_WAKEUP_EXT1 ? hal::WAKE_KEY : c == ESP_SLEEP_WAKEUP_TIMER ? hal::WAKE_TIMER : 0; }
};

// PCF8563, kept in UTC
static uint8_t bcd(int v) { return (v / 10) << 4 | v % 10; } static int dec(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
struct StickyClock : hal::Clock {
  bool now(uint32_t &e) override {
    uint8_t b[7]; if (!rd1(0x51, 0x02, b, 7) || (b[0] & 0x80)) return false;   // bit 7 of seconds: the clock stopped at some point
    struct tm t = {}; t.tm_sec = dec(b[0] & 0x7F); t.tm_min = dec(b[1] & 0x7F); t.tm_hour = dec(b[2] & 0x3F); t.tm_mday = dec(b[3] & 0x3F); t.tm_mon = dec(b[5] & 0x1F) - 1; t.tm_year = dec(b[6]) + 100;
    int64_t days = 0; { int y = t.tm_year + 1900, m = t.tm_mon + 1; if (m <= 2) { y--; m += 12; } days = 365LL * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + t.tm_mday - 719469; }
    e = (uint32_t)(days * 86400 + t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec); return true;
  }
  void set(uint32_t e) override {
    time_t t = e; struct tm g; gmtime_r(&t, &g);
    uint8_t b[7] = {bcd(g.tm_sec), bcd(g.tm_min), bcd(g.tm_hour), bcd(g.tm_mday), (uint8_t)g.tm_wday, bcd(g.tm_mon + 1), bcd(g.tm_year % 100)}; wr1(0x51, 0x02, b, 7);
  }
};
struct StickyEnv : hal::Env {   // SHT40
  bool read(float &c, float &h) override {
    Wire1.beginTransmission(0x44); Wire1.write(0xFD); if (Wire1.endTransmission()) return false; delay(10);
    uint8_t b[6]; if (Wire1.requestFrom(0x44, 6) != 6) return false; for (int i = 0; i < 6; i++) b[i] = Wire1.read();
    c = -45 + 175.0f * (b[0] << 8 | b[1]) / 65535; h = -6 + 125.0f * (b[3] << 8 | b[4]) / 65535; return true;
  }
};
// LSM6DS3TR-C. It sits a quarter turn from the panel: upright with the buttons at the bottom it reads x +0.9, with
// the panel's right edge up y -0.9, and flat z +1 (found from photos of the screen turning the wrong way).
static bool imuRaw(float &x, float &y, float &z) {
  static bool on = false; if (!on) { uint8_t v = 0x40; wr1(0x6A, 0x10, &v, 1); on = true; delay(20); }   // accelerometer at 104 Hz, 2 g
  uint8_t b[6]; if (!rd1(0x6A, 0x28, b, 6)) return false;
  x = (int16_t)(b[0] | b[1] << 8) * 0.000061f; y = (int16_t)(b[2] | b[3] << 8) * 0.000061f; z = (int16_t)(b[4] | b[5] << 8) * 0.000061f; return true;
}
struct StickyMotion : hal::Motion {
  bool accel(float &x, float &y, float &z) override {   // into the panel's axes: x to the right, y down, z out of the glass
    float sx, sy, sz; if (!imuRaw(sx, sy, sz)) return false; x = -sy; y = -sx; z = sz; return true;
  }
  int orientation() override {   // which edge is up; -1 lying flat or in between
    float x, y, z; if (!accel(x, y, z)) return -1;
    float ax = fabsf(x), ay = fabsf(y), big = ax > ay ? ax : ay, small = ax > ay ? ay : ax;
    if (big < 0.35f || small > big * 0.6f) return -1;   // leaning back in a hand still counts (about 20 degrees up from flat); near a diagonal does not
    return ay > ax ? (y < 0 ? 0 : 2) : (x > 0 ? 3 : 1);   // the top edge up, or the bottom; the right edge up, or the left
  }
  void armWake(bool) override {}
};
// The buzzer is a bare piezo on a PWM pin: its pitch is the PWM's frequency, and its loudness follows how wide the
// pulse is, from a sliver (quiet) to half the period (as loud as it gets). Notes wait in a queue and a small task
// plays them one after another, so a pattern keeps its timing while the screen is being drawn.
struct StickyBuzzer : hal::Buzzer {
  struct Note { uint16_t hz, ms, duty; };
  QueueHandle_t q = nullptr; uint16_t duty = 96;
  static void task(void *self) {
    StickyBuzzer *b = (StickyBuzzer *)self; Note n; bool attached = false;
    for (;;) {
      if (xQueueReceive(b->q, &n, attached ? pdMS_TO_TICKS(200) : portMAX_DELAY) != pdTRUE) { ledcDetach(BUZZER); pinMode(BUZZER, OUTPUT); digitalWrite(BUZZER, LOW); attached = false; continue; }   // quiet for a while: the pin is let go
      if (!attached) { ledcAttach(BUZZER, 2000, 10); attached = true; }
      if (n.hz) { ledcWriteTone(BUZZER, n.hz); ledcWrite(BUZZER, n.duty); } else ledcWrite(BUZZER, 0);
      vTaskDelay(pdMS_TO_TICKS(n.ms)); ledcWrite(BUZZER, 0);
    }
  }
  void begin() { q = xQueueCreate(16, sizeof(Note)); xTaskCreatePinnedToCore(task, "buzzer", 3072, this, 3, nullptr, 0); }
  void volume(int level) override { duty = level <= 1 ? 12 : level == 2 ? 96 : 512; }   // of 1024: a sliver, a tenth, a half
  void tone(int hz, int ms) override { if (!q) return; Note n = {(uint16_t)hz, (uint16_t)ms, duty}; xQueueSend(q, &n, 0); }
};
struct StickyFlash : hal::Storage {
  bool up = false;
  bool mount() override { if (!up) up = LittleFS.begin(true, "/flash", 10, "spiffs"); return up; }   // formats itself the first time
  void unmount() override {}
  const char *root() override { return "/flash"; }
  bool usage(uint64_t &u, uint64_t &t) override { if (!up) return false; u = LittleFS.usedBytes(); t = LittleFS.totalBytes(); return true; }
};

// The microSD card. It shares the panel's SPI wires, and on this board it takes in whatever passes on them even with
// its chip select high: one stray byte of panel data (0xAE, found on a device) and it stops answering until it is set
// up again, and a run of them could one day read as a command to write. So the card is powered and mounted only
// while files are being used, and switched off before anything goes to the panel (the panel's `bus` hook calls
// unmount). Mounting takes about a tenth of a second. FAT32, at /sd.
// Its free space is counted once, while idle: the file system walks its whole table for that, seconds on 16 GB.
struct StickyCard : hal::Storage {
  bool up = false, seen = false, counted = false; uint64_t used = 0, total = 0; uint32_t mountMs = 0;
  bool present() { pinMode(SD_DETECT, INPUT_PULLUP); return !digitalRead(SD_DETECT); }
  bool mount() override {
    if (up) return true;
    if (!present()) { seen = false; return false; }
    uint32_t t0 = millis(); pinMode(SD_CS, OUTPUT); digitalWrite(SD_CS, HIGH); pinMode(SD_EN, OUTPUT); digitalWrite(SD_EN, HIGH); delay(30);
    for (int tries = 0; tries < 3 && !up; tries++) { up = SD.begin(SD_CS, SPI, 10000000, "/sd", 8); if (!up) { SD.end(); digitalWrite(SD_EN, LOW); delay(150); digitalWrite(SD_EN, HIGH); delay(250); } }   // a slow card gets a longer second chance
    if (!up) { digitalWrite(SD_EN, LOW); if (!seen) Serial.println("card: could not be read (is it FAT32?)"); return false; }
    if (!seen) { seen = true; mkdir("/sd/books", 0755); total = SD.cardSize(); Serial.printf("card: %llu MB, ready in %lu ms\n", total >> 20, (unsigned long)(millis() - t0)); }
    mountMs = millis() - t0; if (switched) switched(); return true;
  }
  void unmount() override { if (up) { if (closing) closing(); SD.end(); up = false; if (switched) switched(); } pinMode(SD_EN, OUTPUT); digitalWrite(SD_EN, LOW); }
  void (*switched)() = nullptr;   // the card's supply went on or off
  void (*closing)() = nullptr;    // the card is about to go off: whatever holds files open on it lets go
  const char *root() override { return "/sd"; }
  void count() { if (mount() && !counted) { uint32_t t0 = millis(); total = SD.totalBytes(); used = SD.usedBytes(); if (used > total) used = total; counted = true; Serial.printf("card: %llu MB of %llu MB free (counted in %lu ms)\n", (total - used) >> 20, total >> 20, (unsigned long)(millis() - t0)); } }
  bool usage(uint64_t &u, uint64_t &t) override { if (!seen) return false; u = used; t = total; return true; }   // until counted the card reads as empty: it is far larger than any book
};

static StickyPanel panel; static StickyTouch touch; static StickyKeys keys; static StickyPower power; static StickyClock rtc;
static StickyEnv env; static StickyBuzzer buzzer; static StickyFlash flashVol; static StickyMotion motion; static StickyCard cardVol;
static StickyUpdater updater;
static hal::Board sticky = {"reTerminal Sticky", 20, &panel, &touch, &keys, &power, &rtc, &motion, &flashVol, &buzzer, nullptr, &env, nullptr, "sticky", &updater};
hal::Board &hal::board() { return sticky; }
uint32_t hal::ms() { return millis(); }
uint32_t hal::entropy() { return esp_random(); }

// the sample book, put on a new device's flash
extern const uint8_t noto0[] asm("_binary_build_fonts_notoserif_v5_pfp_start"), noto1[] asm("_binary_build_fonts_notoserif_v5_pfp_end");
// the font packs the firmware carries (platformio.ini embed_files): Noto Serif Malayalam, so a Malayalam book opens with nothing to fetch
static const uint8_t *builtinPack(const char *file, size_t &n) { if (!strcmp(file, "notoserif.v5.pfp")) { n = noto1 - noto0; return noto0; } return nullptr; }
extern const uint8_t wtxt0[] asm("_binary_sim_data_flash_books_welcome_txt_start"), wtxt1[] asm("_binary_sim_data_flash_books_welcome_txt_end");
extern const uint8_t wcov0[] asm("_binary_sim_data_flash_books_welcome_cov_start"), wcov1[] asm("_binary_sim_data_flash_books_welcome_cov_end");
extern const uint8_t wcvl0[] asm("_binary_sim_data_flash_books_welcome_cvl_start"), wcvl1[] asm("_binary_sim_data_flash_books_welcome_cvl_end");
extern const uint8_t wimg0[] asm("_binary_sim_data_flash_books_welcome_img_start"), wimg1[] asm("_binary_sim_data_flash_books_welcome_img_end");
static void put(const char *path, const uint8_t *a, const uint8_t *b) { if (FILE *f = fopen(path, "wb")) { fwrite(a, 1, b - a, f); fclose(f); } }
static void firstBooks() {
  struct stat s; if (!stat("/flash/books", &s)) return;
  mkdir("/flash/books", 0755);
  put("/flash/books/welcome.txt", wtxt0, wtxt1); put("/flash/books/welcome.cov", wcov0, wcov1); put("/flash/books/welcome.cvl", wcvl0, wcvl1); put("/flash/books/welcome.img", wimg0, wimg1);
  Serial.println("flash: sample book written");
}

// Touch is read by its own small task, every 10 ms whatever the main loop is doing: a refresh takes half a second
// and a network request up to three, and a tap made meanwhile must still count. The task keeps each change of state
// with its time; the loop plays them back in order.
struct Sample { bool down; int16_t x, y; uint32_t t; };
static Sample waiting[48]; static int nWaiting = 0; static Sample finger = {false, 0, 0, 0};
static SemaphoreHandle_t touchLock; static volatile bool touchOn = false;
// The buttons are watched from the same task, every 10 ms, and each press and release is kept with its time. The loop
// can be away for most of a second (a screen being drawn, a page being prepared, a file being read), and a press made
// and let go within that time was never seen by a loop that only looked at the buttons when it came round.
struct KeyEdge { uint8_t mask; uint32_t t; };
static KeyEdge keyWaiting[16]; static int nKeyWaiting = 0; static uint8_t keyNow = 0;
static void touchTask(void *) {
  if (!touch.begin()) Serial.println("touch: not found");   // its reset takes a fifth of a second: done here, beside the rest of start-up
  uint8_t keySeen = 0;
  for (;;) {
    uint8_t k = keys.held();   // a change counts once two looks in a row agree: a contact's bounce is over well within 10 ms
    if (k == keySeen && k != keyNow) { xSemaphoreTake(touchLock, portMAX_DELAY); keyNow = k; if (nKeyWaiting < 16) keyWaiting[nKeyWaiting++] = {k, millis()}; xSemaphoreGive(touchLock); }
    keySeen = k;
    if (touchOn) {
      int px, py; bool d = touch.read(px, py);
      xSemaphoreTake(touchLock, portMAX_DELAY);
      bool moved = d && finger.down && (abs(px - finger.x) > 12 || abs(py - finger.y) > 12);
      if (d != finger.down || moved) { finger = {d, (int16_t)px, (int16_t)py, millis()}; if (nWaiting < 48) waiting[nWaiting++] = finger; }   // only changes, and moves worth keeping
      xSemaphoreGive(touchLock);
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

static void cardTest(const char *when) {
  if (!cardVol.mount()) { Serial.printf("card test %s: no card\n", when); return; }   // while the card is being brought up: does it still answer at this point?
  uint32_t t0 = millis(); errno = 0; FILE *f = fopen("/sd/ptest.txt", "w"); int e1 = errno; int wr = f ? fputs("perch", f) : -1; if (f) fclose(f);
  char buf[8] = ""; errno = 0; f = fopen("/sd/ptest.txt", "r"); int e2 = errno; if (f) { fgets(buf, sizeof buf, f); fclose(f); }
  File d = SD.open("/"); int n = 0; String names; if (d) { for (File x = d.openNextFile(); x && n < 8; x = d.openNextFile()) { names += String(x.name()) + " "; n++; } d.close(); }
  File a = SD.open("/atest.txt", FILE_WRITE); int aw = a ? (int)a.print("perch") : -1; if (a) a.close();
  Serial.printf("card test %s: fopen w %s (errno %d), read \"%s\" (errno %d), root %s: %s, SD.open write %d, type %d, miso %d, %lu ms\n", when, wr >= 0 ? "ok" : "FAILED", e1, buf, e2, d ? "listed" : "NOT OPENED", names.c_str(), aw, (int)SD.cardType(), digitalRead(EPD_MISO), (unsigned long)(millis() - t0));
}
// Taps and presses that arrived while the panel was busy: all handled, then the screen drawn once (two quick page
// turns are one refresh, not two in a row). "coalesce 0" draws each in turn, remembered.
static bool coalesce = true;
static uint32_t filesMs = 0;   // time spent bringing the card up, for the touch timings
static void files() { if (sticky.card && !cardVol.up) { uint32_t t = millis(); cardVol.mount(); filesMs += millis() - t; } }   // the card, for whatever is about to touch files
static home::Home homeScreen;
static settings::Settings settingsScreen;
static ui::Input input;
static int lastMin = -1;

// the clock and the battery into the status the screens read. The RTC keeps UTC; "tz" is minutes east of it, a plain
// setting until the time service knows the zone.
static void readStatus() {
  uint32_t e = 0;
  if (rtc.now(e)) {
    time_t t = e + atoi(store::get("tz", "330").c_str()) * 60; struct tm g; gmtime_r(&t, &g);
    st.hour = g.tm_hour; st.min = g.tm_min; st.wday = g.tm_wday; st.day = g.tm_mday; st.month = g.tm_mon + 1; st.year = g.tm_year + 1900;
  }
  st.batPct = power.percent(); st.batMv = power.millivolts(); st.external = power.external(); st.charging = power.charging(); st.upMin = millis() / 60000;
  float c, h; if (env.read(c, h)) { st.envValid = true; st.inTemp = c; st.inHum = h; panel.roomTemp = c < 0 ? 0 : c > 60 ? 60 : (int)(c + 0.5f); }
}

// ---- sleep. After cfg.sleepMin idle minutes the place is saved and pushed, the glass gets the sleep screen (the
// cover of the book being read), and the chip goes into deep sleep until a button is pressed. Waking is a restart:
// it comes back to the book that was open, or to Home.
static uint32_t lastActive = 0; static bool stayAwake = false;
// while asleep the timer wakes the device to look for new manga chapters, when there are series to look for
static uint32_t mangaWake() {
  if (!sticky.card || !cloud::on() || cfg.mangaCheck == 2) return 0;
  if (!manga::loaded) { cardVol.mount(); manga::load(); }
  if (manga::all.empty()) return 0;
  uint32_t s = manga::sleepFor(cfg.mangaCheck, st.hour, st.min); Serial.printf("sleep: manga check in %lu min\n", (unsigned long)(s / 60)); return s;
}
static void goToSleep() {
  // not by the button or the control centre either: the download would be lost, and the screen says to keep Perch on
  if (update::state == update::INSTALLING || update::state == update::RESTARTING) { Serial.println("sleep: not while an update is being installed"); return; }
  if (ota::trial) { ota::good(); update::kept(); }   // a new firmware that got as far as being put to sleep works; waking is a reset, which would undo it
  // "In a book" means the page is on the screen, or under a menu opened from it. A book stays loaded after it is left
  // for Home, so that alone does not say the reader is where to come back to.
  bool reading = false; for (int i = 0; i < ui::depth; i++) if (ui::stack[i] == &reader::pageScreen) reading = true;
  Serial.printf("sleep: after %lu s idle%s\n", (unsigned long)((millis() - lastActive) / 1000), reading ? ", in a book" : "");
  if (book::bk.isOpen()) { book::savePlace(); book::syncPush(); }
  mangaui::sleeping();
  store::set("resume", reading ? "1" : "0"); store::save();
  if (sticky.card) cardVol.mount();   // the sleep screen's cover may be on the card
  asleep::show(); ui::flush(); cardVol.unmount(); panel.sleep(); touchOn = false; delay(30);   // the cover first, so the press is answered at once
  if (net::up()) { cloud::service(); if (sticky.card) cardVol.mount(); manga::sendSession(); }   // then the place and any reading session go to the cloud, before the radio stops
  ::WiFi.disconnect(true); ::WiFi.mode(WIFI_OFF);
  power.deepSleep(hal::WAKE_KEY, mangaWake());
}

// a line typed over serial. Secrets are never echoed back.
static void command() {
  static std::string line;
  while (Serial.available()) {
    char c = Serial.read(); if (c != '\n' && c != '\r') { if (line.size() < 1500) line += c; continue; }
    std::string l = line; line.clear(); if (l.empty()) continue;
    auto arg = [&](size_t &i) { while (i < l.size() && l[i] == ' ') i++; size_t s = i; while (i < l.size() && l[i] != ' ') i++; return l.substr(s, i - s); };
    size_t i = 0; std::string w = arg(i);
    if (w == "r") ui::setRotation((cfg.rot + 1) & 3);
    else if (w == "f") { ui::refresher.forceFull = true; ui::invalidate(); }
    else if (w == "t") touch.log = !touch.log;
    else if (w == "tap") { int x = atoi(arg(i).c_str()), y = atoi(arg(i).c_str()); ui::dispatch({ui::Ev::Tap, (int16_t)x, (int16_t)y, 0}); lastActive = millis(); }   // a tap at screen coordinates, for testing
    else if (w == "wave") { int a = atoi(arg(i).c_str()), b = atoi(arg(i).c_str()); if (b < a) b = a; for (int t = a; t <= b; t += 5) Serial.printf("wave: %d C -> %lu ms\n", t, (unsigned long)panel.timeWave(t)); }
    else if (w == "fast") { panel.fastTemp = atoi(arg(i).c_str()); store::set("fasttemp", std::to_string(panel.fastTemp)); store::save(); Serial.printf("fast: partial updates use %d\n", panel.fastTemp); }
    else if (w == "opt") {   // opt awake|temp|rows 0|1
      std::string n = arg(i); bool v = atoi(arg(i).c_str()); bool *o = n == "awake" ? &panel.optAwake : n == "temp" ? &panel.optTemp : n == "rows" ? &panel.optRows : n == "booster" ? &panel.optBooster : nullptr;
      if (o) { *o = v; store::set("opt" + n, v ? "1" : "0"); store::save(); }
      Serial.printf("opt: awake %d, temp %d, rows %d, booster %d\n", panel.optAwake, panel.optTemp, panel.optRows, panel.optBooster); ui::refresher.forceFull = true; ui::invalidate();
    }
    else if (w == "lut") {   // lut on|off, lut frames n, lut passes n, lut swap 0|1, lut text 0|1, lut rate n: the short-waveform experiment
      std::string n = arg(i), v = arg(i); int x = (int)strtol(v.c_str(), nullptr, 0);
      if (n == "on" || n == "off") { panel.lutOn = n == "on"; store::set("lut", panel.lutOn ? "1" : "0"); store::save(); }
      else if (n == "time") { for (int f : {1, 6, 12, 24, 40}) { int keep = panel.lutFrames; panel.lutFrames = f; Serial.printf("lut: %d frames -> %lu ms\n", f, (unsigned long)panel.timeLut()); panel.lutFrames = keep; } ui::refresher.forceFull = true; ui::invalidate(); }
      else if (n == "frames") panel.lutFrames = x < 1 ? 1 : x > 40 ? 40 : x;
      else if (n == "white") panel.lutWhite = x < 0 ? 0 : x > 60 ? 60 : x;
      else if (n == "passes") panel.lutPasses = x < 1 ? 1 : x > 4 ? 4 : x;
      else if (n == "page") { panel.lutPage = x; store::set("lutpage", x ? "1" : "0"); store::save(); } else if (n == "volts") panel.lutVolts = x;
      else if (n == "texttime") { Serial.printf("lut: the text waveform runs %lu ms\n", (unsigned long)panel.timeText()); ui::refresher.forceFull = true; ui::invalidate(); }
      else if (n == "swap") panel.lutSwap = x; else if (n == "text") panel.lutText = x; else if (n == "add") panel.lutAdd = x; else if (n == "rate") panel.lutRate = (uint8_t)x;
      Serial.printf("lut: %s, %d frames (+%d going light) x %d passes, swap %d, page turns too %d, additions only %d, rate 0x%02X; text waveform for pages %d, its voltages %d\n", panel.lutOn ? "on" : "off", panel.lutFrames, panel.lutWhite, panel.lutPasses, panel.lutSwap, panel.lutText, panel.lutAdd, panel.lutRate, panel.lutPage, panel.lutVolts);
    }
    else if (w == "update") {   // update [check | install | test-fail]: test-fail makes the next update fail its first start, to see it go back
      std::string n = arg(i); if (n == "check") update::check(); else if (n == "install") update::install(); else if (n == "test-fail") { store::set("uptest", "fail"); store::save(); }
      const esp_partition_t *run = esp_ota_get_running_partition();
      Serial.printf("update: build %u (%s) in %s%s, room for %u KB; state %d, why %d, offered %u, %u of %u bytes\n", (unsigned)update::thisBuild, PERCH_COMMIT, run ? run->label : "?", ota::trial ? ", on trial" : "", (unsigned)(updater.room() >> 10), update::state, update::why, (unsigned)update::offer.build, (unsigned)update::got, (unsigned)update::offer.size);
    }
    else if (w == "card") cardTest("on request");
    else if (w == "spi") { int m = atoi(arg(i).c_str()); if (m >= 4 && m <= 40) { panel.spi = SPISettings((uint32_t)m * 1000000, MSBFIRST, SPI_MODE0); store::set("spimhz", std::to_string(m)); store::save(); } Serial.printf("spi: the panel at %d MHz\n", m); ui::refresher.forceFull = true; ui::invalidate(); }
    else if (w == "coalesce") { coalesce = atoi(arg(i).c_str()); store::set("coalesce", coalesce ? "1" : "0"); store::save(); Serial.printf("coalesce: %d\n", coalesce); }
    else if (w == "key") { std::string k = arg(i); ui::dispatch({ui::Ev::Key, 0, 0, (uint8_t)(k == "up" ? hal::ACT_PREV : k == "down" ? hal::ACT_NEXT : hal::ACT_SELECT)}); lastActive = millis(); }   // a button press, for testing
    else if (w == "portal") ui::push(&info::portalScreen);   // open Settings > Portal, for testing the setup page
    else if (w == "time") { uint32_t e = 0; bool ok = rtc.now(e); readStatus(); Serial.printf("time: clock chip %lu (%s), system %lu, shown %02d:%02d\n", (unsigned long)e, ok ? "running" : "NOT SET", (unsigned long)time(nullptr), st.hour, st.min); }
    else if (w == "spc") { net::sp::clientId = arg(i); net::sp::save(); Serial.println("spotify: client id saved"); }   // from tools/spotify_link.py
    else if (w == "sp") { net::sp::refresh = arg(i); net::sp::save(); Serial.println(net::sp::linked() ? "spotify: linked" : "spotify: token saved, client id still missing"); ui::invalidate(); }
    else if (w == "sp-state") Serial.printf("spotify: %s, client id %u chars, sign-in %u chars, screen %s, last answer \"%s\"\n", net::sp::linked() ? "linked" : "not linked", (unsigned)net::sp::clientId.size(), (unsigned)net::sp::refresh.size(), ui::top() == &spotify::spotifyScreen ? "showing" : "not showing", net::sp::err.c_str());   // lengths only, never the values
    else if (w == "auth-test") Serial.printf("auth: this board's SHA-256 and HMAC %s the published values\n", reqauth::selfTest() ? "give" : "DO NOT give");
    else if (w == "sp-off") { net::sp::clientId.clear(); net::sp::refresh.clear(); net::sp::save(); now.valid = false; Serial.println("spotify: sign-in removed"); ui::invalidate(); }
    else if (w == "get") {   // get <http address> <file>: a large file straight into storage (a dictionary, say). The screen waits meanwhile.
      // the connection is declared first so it outlives the request that uses it
      std::string url = arg(i), path = arg(i); files(); WiFiClient c; HTTPClient h; size_t got = 0; uint32_t t0 = millis();
      if (url.compare(0, 7, "http://") || path.compare(0, 1, "/")) Serial.println("get: needs an http:// address and a file path");
      else if (!h.begin(c, url.c_str()) || h.GET() != 200) Serial.println("get: the address did not answer with the file");
      else {
        std::string dir = path.substr(0, path.find_last_of('/')); mkdir(dir.c_str(), 0755);
        FILE *f = fopen((path + ".part").c_str(), "wb"); int size = h.getSize(); WiFiClient *st = h.getStreamPtr(); uint8_t *buf = (uint8_t *)ps_malloc(32768); uint32_t idle = millis(), said = 0;
        ::WiFi.setSleep(false);
        while (f && buf && h.connected() && (size < 0 || got < (size_t)size) && millis() - idle < 15000) {
          size_t n = st->available(); if (!n) { delay(1); continue; }
          int r = st->read(buf, n > 32768 ? 32768 : n); if (r <= 0) continue;
          if (fwrite(buf, 1, r, f) != (size_t)r) break; got += r; idle = millis();
          if (millis() - said > 5000) { said = millis(); Serial.printf("get: %u of %d KB\n", (unsigned)(got >> 10), size >> 10); }
        }
        ::WiFi.setSleep(true); if (f) fclose(f); free(buf);
        bool ok = f && size > 0 && got == (size_t)size; if (ok) { remove(path.c_str()); ok = !rename((path + ".part").c_str(), path.c_str()); } else remove((path + ".part").c_str());
        Serial.printf("get: %s, %u bytes in %lu s\n", ok ? "saved" : "FAILED", (unsigned)got, (unsigned long)((millis() - t0) / 1000));
      }
      h.end(); lastActive = millis();
    }
    else if (w == "define") { std::string word = arg(i), raw, head; files(); uint32_t t0 = millis(); bool ok = dict::find(word, raw, head); Serial.printf("define: %s -> %s, %u bytes in %lu ms\n", word.c_str(), ok ? head.c_str() : "not found", (unsigned)raw.size(), (unsigned long)(millis() - t0)); }
    else if (w == "sleep") goToSleep();
    else if (w == "city") { cities.query = arg(i); cities.found.clear(); cities.state = 1; }   // a city search, as Settings > Location makes it; the answer is logged
    else if (w == "tls") { std::string host = arg(i), out; int code = net::get("https://" + host + "/", out); Serial.printf("tls: %s -> %d (%s)\n", host.c_str(), code, code > 0 ? "answered: its certificate was accepted" : "refused or unreachable"); }   // tls <host>: does a request to it get through the certificate check
    else if (w == "bat") {   // the gauge counts current and capacity in tenths (the board's sense resistor is 100 milliohms, and the 750 mAh cell is entered as 7500)
      auto tenth = [](int v) { return (v + (v < 0 ? -5 : 5)) / 10; }; int left = gauge(0x16);   // minutes to empty; 65535 (read as -1) when not discharging
      Serial.printf("bat: gauge %d %%, %d mV, %d mA (average %d), %d of %d mAh, ", gauge(0x2C), gauge(0x08), tenth(gauge(0x0C)), tenth(gauge(0x14)), tenth(gauge(0x10)), tenth(gauge(0x12)));
      if (left > 0) Serial.printf("%d min left, ", left);
      Serial.printf("%d cycles, health %d %%, design %d, usb %d, charge pin %d (0 = charging), shown %d %%\n", gauge(0x2A), gauge(0x2E), gauge(0x3C), power.external(), digitalRead(CHG_STATE), power.percent());
    }
    else if (w == "book") {   // the open book: Malayalam or not, its typeface, how long its chapter took to lay out; the font packs here
      Serial.printf("book: %s, ml %d, face %d, chapter %d page %d/%d, laid out in %lu ms, %u runs shaped so far; pack \"%s\", wanted \"%s\", failed \"%s\" (%d); here:", book::bk.isOpen() ? "open" : "none", book::bk.ml, book::bk.family, book::bk.ch + 1, book::bk.page + 1, book::bk.npages(), (unsigned long)book::bk.layMs, (unsigned)fontpack::shapes, fontpack::pack.id.c_str(), fontpack::want.c_str(), fontpack::failedId.c_str(), fontpack::failed);
      for (int i = 0; i < fontpack::NML; i++) if (fontpack::have(fontpack::ML[i].id)) Serial.printf(" %s", fontpack::ML[i].id);
      Serial.println();
    }
    else if (w == "heap") {   // the internal heap (what TLS needs: some 40 KB, much of it in one piece) and the PSRAM
      Serial.printf("heap: internal %u KB free, largest block %u KB, lowest %u KB; psram %u KB free\n", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >> 10), (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >> 10), (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >> 10), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >> 10));
    }
    else if (w == "state") {
      float x = 0, y = 0, z = 0; imuRaw(x, y, z);
      Serial.printf("state: rot %d, auto-rotate %d, sensor says %d (x %.2f y %.2f z %.2f), city \"%s\", auto location %d, places:", cfg.rot, cfg.autoRotate, motion.orientation(), x, y, z, cfg.city, cfg.autoLocation);
      for (auto &p : places) Serial.printf(" [%s]", p.c_str());
      { uint64_t u = 0, t = 0; if (cardVol.usage(u, t)) Serial.printf("\n       card %llu MB, %llu MB free", t >> 20, (t - u) >> 20); else Serial.printf("\n       no card"); uint64_t fu = 0, ft = 0; flashVol.usage(fu, ft); Serial.printf("; flash %llu KB free; %d books", (ft - fu) >> 10, (int)book::lib.size()); } Serial.printf("\n       sleep %d min, full every %d, wifi %d, heap %u KB\n", cfg.sleepMin, cfg.fullEvery, st.wifi, (unsigned)(ESP.getFreeHeap() >> 10));
    }
    else if (w == "notes") {   // the open book's highlights, bookmarks and removals as stored: ids and times only
      Serial.printf("notes: now %lu, gen %lu sent %lu, sync \"%s\"\n", (unsigned long)book::epoch(), (unsigned long)cloud::notesGen, (unsigned long)cloud::notesSentGen, cloud::err.c_str());
      for (auto &n : book::notes) Serial.printf("  h id %lu ch %d rel %d end %d len %d t %lu\n", (unsigned long)n.id, n.ch, n.rel, n.end, n.len, (unsigned long)n.t);
      for (auto &m : book::marks) Serial.printf("  m id %lu ch %d rel %d t %lu\n", (unsigned long)m.id, m.ch, m.rel, (unsigned long)m.t);
      for (auto &x : book::tombs) Serial.printf("  x id %lu t %lu\n", (unsigned long)x.id, (unsigned long)x.t);
    }
    else if (w == "stay") { stayAwake = !stayAwake; Serial.println(stayAwake ? "staying awake until restart" : "sleeping when idle again"); }
    else if (w == "shelf") { shelf::check(); Serial.printf("shelf: checking (last error: %s)\n", shelf::err.c_str()); }
    // manga: each series and its chapters as known (flags 1 wanted, 2 asked, 4 failed; pages here / prepared / in all);
    // "manga get <n>" asks for the n newest chapters of every series, for testing more than the newest one
    else if (w == "articles") {   // articles [check | get]: each source and its posts as known (flags 1 wanted, 2 failed, 4 kept, 8 no pictures, 16 removed here, 32 no writer's picture)
      files(); if (!articles::loaded) articles::load(); std::string sub = arg(i);
      if (sub == "check") { for (auto &so : articles::all) so.checked = 0; articles::check(true); }
      if (sub == "get") for (auto &so : articles::all) for (auto &po : so.posts) if (!po.gate && !po.here) { articles::ask(so, po); break; }   // the newest open post of each source not yet here
      Serial.printf("articles: %d sources, want %d, last error \"%s\", kept in %s\n", (int)articles::all.size(), (int)articles::want, articles::err.c_str(), articles::root().c_str());
      for (auto &so : articles::all) {
        Serial.printf("  %s \"%s\" %s fav %d, checked %lu, %d posts\n", so.id.c_str(), so.title.c_str(), so.kind.c_str(), (int)so.fav, (unsigned long)so.checked, (int)so.posts.size());
        for (auto &po : so.posts) Serial.printf("    %s flags %d gate %d pics %d %s %ld+%ld bytes, subtitle %d bytes, writer's picture %ld\n", po.id.c_str(), po.flags, po.gate, po.pics, po.here ? "here" : "-", articles::sizeOf(articles::textPath(so, po)), articles::sizeOf(articles::picsPath(so, po)), (int)po.sub.size(), articles::sizeOf(articles::facePath(so, po)));
      }
    }
    else if (w == "manga") {
      files(); if (!manga::loaded) manga::load(); std::string sub = arg(i); int n = atoi(arg(i).c_str());
      if (sub == "get" && n > 0) for (auto &se : manga::all) for (int k = 0; k < n && k < (int)se.chapters.size(); k++) if (se.chapters[k].ready < se.chapters[k].pages) manga::ask(se, se.chapters[k]);
      if (sub == "check" || sub == "get") manga::check(true);
      Serial.printf("manga: %d series, want %d, last error \"%s\"\n", (int)manga::all.size(), (int)manga::want, manga::err.c_str());
      if (!manga::prepStat.empty()) Serial.printf("manga: last prepared %s\n", manga::prepStat.c_str());
      for (auto &se : manga::all) {
        Serial.printf("  %s (%d chapters)\n", se.title.c_str(), (int)se.chapters.size());
        for (auto &c : se.chapters) Serial.printf("    ch %s flags %d pages %d/%d/%d%s\n", c.num.c_str(), c.flags, c.got, c.ready, c.pages, manga::place(c.id).done ? " read" : "");
      }
    }
    else if (w == "tz") { store::set("tz", arg(i)); store::save(); Serial.println("tz: saved"); }
    else if (w == "wifi") { std::string ssid = arg(i); while (i < l.size() && l[i] == ' ') i++; net::connect(ssid, l.substr(i)); }   // a name without spaces; the rest is the password
    else if (w == "sync") {
      std::string url = arg(i), key = arg(i); if (url == "off") url = key = "";
      if (url == "address") { url = key; key = cloud::key; }   // sync address <address>: a new address for the service, the home key kept as it is
      Serial.println(cloud::configure(url, key) ? (url.empty() ? "sync: off" : "sync: saved") : "sync: needs an https address and a key of 24 to 128 characters");
      shelf::check();
    }
    else Serial.println("unknown command");
  }
}

// raw deflate into exactly outLen bytes, by the ROM's inflater; its state (some 11 KB) on the heap, not the stack
static bool romInflate(const uint8_t *in, size_t inLen, uint8_t *out, size_t outLen) {
  tinfl_decompressor *d = (tinfl_decompressor *)malloc(sizeof(tinfl_decompressor)); if (!d) return false;
  tinfl_init(d); size_t il = inLen, ol = outLen;
  tinfl_status st = tinfl_decompress(d, in, &il, out, out, &ol, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
  free(d); return st == TINFL_STATUS_DONE && ol == outLen;
}
static uint32_t lastUser = 0; static bool slow = false; static void uiStep(); static void netPump();

// Woken by the timer, not by a person: new manga chapters are fetched and prepared with the screen left as it is,
// and the device goes back to sleep. Only when chapters arrived is the sleep screen drawn again, with their count.
// A button pressed meanwhile wakes it properly: false, and the start carries on as from a button.
static bool quietCheck() {
  Serial.println("woke: looking for new manga chapters");
  net::pump = [] {}; net::filesReady = [] { if (sticky.card) cardVol.mount(); };
  cardVol.mount(); manga::load(); int before = manga::unreadAll();
  net::setup(&rtc); uint32_t t0 = millis(); bool asked = false;
  while (millis() - t0 < 180000) {
    if (keys.held()) { Serial.println("woke: a button, so awake after all"); return false; }
    bool up = net::up();
    if (up && !asked && cloud::on()) { manga::check(true); asked = true; }
    net::service(true); cardVol.mount();
    if (manga::busy()) manga::prepareOne();
    if (asked && !manga::want && !manga::busy()) break;
    if (!up && millis() - t0 > 45000) { Serial.println("woke: no Wi-Fi"); break; }
    delay(10);
  }
  int fresh = manga::unreadAll() - before; Serial.printf("woke: %d new chapter(s) in %lu s\n", fresh > 0 ? fresh : 0, (unsigned long)((millis() - t0) / 1000));
  if (fresh > 0) { store::setInt("manganew", store::getInt("manganew", 0) + fresh); store::save(); asleep::show(); ui::flush(); cardVol.unmount(); panel.sleep(); }
  ::WiFi.disconnect(true); ::WiFi.mode(WIFI_OFF);
  power.deepSleep(hal::WAKE_KEY, mangaWake());
  return true;
}
bool testSPIRAM(void) { return true; }   // the core's start-up test of all 8 MB of PSRAM is skipped: it costs most of a second on every wake
// TLS (mbedTLS) works in the PSRAM, not the internal heap: a handshake with its certificate check takes some 57 KB at
// its peak, which with Articles and the rest loaded left the internal heap at 1 KB, and below that every request failed
static void *tlsCalloc(size_t n, size_t size) { void *p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); return p ? p : heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }

// a line or two in the middle of the glass before there is a screen to show it on
static void notice(const char *a, const char *b) {
  cv.setRotation(0); cv.clear(); cv.textMid(F28B, cv.W / 2, cv.H / 2 - 20, a, BLACK, CENTER); cv.textMid(F22, cv.W / 2, cv.H / 2 + 24, b, BLACK, CENTER);
  ui::refresher.forceFull = true; ui::refresher.flush(cv, false);
}
// The first start on the flash's new layout: the storage is moved (old_storage.h). It waits for a card as long as it
// takes, since going on without one would start an empty storage over the old one.
static void moveStorage() {
  if (!old_storage::pending() && !old_storage::there()) return;
  move::Host h; h.room = 15u << 20;   // of 16 MB: what is left is for LittleFS itself
  h.oldThere = old_storage::there; h.openOld = old_storage::open; h.closeOld = old_storage::close; h.makeNew = old_storage::makeNew; h.forgetOld = old_storage::forget;
  h.pending = old_storage::pending; h.setPending = old_storage::setPending;
  h.card = [] { return cardVol.mount() ? std::string(cardVol.root()) : std::string(); }; h.say = [](const char *s) { Serial.println(s); };
  // The card is switched on and off once before anything is drawn, as every other start does (setup). Until then its
  // supply is undefined, and drawing first was seen to go wrong twice over: the refresh ended after 22 ms of its 1.7 s,
  // and the card then took no writes (error 5), however often it was set up again.
  cardVol.mount(); cardVol.unmount(); delay(300);
  bool asked = false; int failed = 0; Serial.println("move: the storage is in its old place"); notice("Moving your books and settings", "Keep Perch on. This takes a few minutes.");
  for (;;) {
    if (asked && cardVol.present()) { asked = false; notice("Moving your books and settings", "Keep Perch on. This takes a few minutes."); }
    std::string why; uint32_t t0 = millis(); move::Result r = move::run(h, why); if (r == move::MOVED || r == move::NOTHING) { Serial.printf("move: done in %lu s\n", (unsigned long)((millis() - t0) / 1000)); return; }
    Serial.printf("move: not done, %s\n", why.c_str());
    if (r == move::NO_CARD && !asked) { asked = true; cardVol.unmount(); notice("Put in the microSD card", "Your books and settings are copied to it for a moment."); }
    else if (r == move::FAILED && ++failed >= 5) { cardVol.unmount(); notice("Your books and settings could not be moved", "They are still safe. Restart Perch to try again."); for (;;) delay(1000); }
    cardVol.unmount(); delay(3000);
  }
}

void setup() {
  fontpack::builtin = builtinPack;
  power.begin(); uint32_t began = millis();
  Serial.setRxBufferSize(2048);   // room for a whole Spotify sign-in line while the screen is busy
  Serial.begin(115200);
  Serial.printf("\nPerch OS Ink on %s: psram %u KB, heap %u KB\n", sticky.name, (unsigned)(ESP.getPsramSize() >> 10), (unsigned)(ESP.getFreeHeap() >> 10));
  mbedtls_platform_set_calloc_free(tlsCalloc, heap_caps_free);
  cv.attach((uint8_t *)ps_malloc(Canvas::FB)); ui::refresher.attach((uint8_t *)ps_malloc(Canvas::FB), (uint8_t *)ps_malloc(Canvas::FB));
  for (int p : {EPD_CS, SD_CS}) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); }   // the card shares the panel's bus: keep it deselected
  SPI.begin(EPD_SCK, EPD_MISO, EPD_MOSI, -1);
  Wire1.begin(I2C_SDA, I2C_SCL, 100000);
  keys.begin(); if (!panel.begin()) Serial.println("panel: no memory");
  buzzer.begin(); touchLock = xSemaphoreCreateMutex(); touchOn = true; xTaskCreatePinnedToCore(touchTask, "touch", 4096, nullptr, 2, nullptr, 0);
  ota::begin(); moveStorage();
  uint32_t t0 = millis(); bool fs = flashVol.mount(); if (!fs) ota::goBack("the storage did not open"); Serial.printf("flash: %s in %lu ms, %u KB free\n", fs ? "mounted" : "FAILED", (unsigned long)(millis() - t0), fs ? (unsigned)((LittleFS.totalBytes() - LittleFS.usedBytes()) >> 10) : 0);
  if (cardVol.mount()) {   // a second library, and where new books go
    sticky.card = &cardVol; std::string pak = std::string(cardVol.root()) + move::PACK;
    if (!old_storage::pending() && move::there(pak)) Serial.printf("move: the copy left on the card is %s\n", remove(pak.c_str()) ? "STILL THERE" : "deleted");   // it holds the settings
  }
  if (fs) { firstBooks(); store::begin("/flash"); store::loadSettings(); update::begin(ota::trial); pairing::load(); cloud::load(); book::loadLast(); }
  if (fs) { panel.fastTemp = atoi(store::get("fasttemp", "-1").c_str()); panel.optAwake = store::get("optawake", "1") == "1"; panel.lutOn = store::get("lut", "1") == "1"; panel.optTemp = store::get("opttemp", "1") == "1"; panel.optRows = store::get("optrows", "1") == "1"; panel.optBooster = store::get("optbooster", "1") == "1";
            panel.lutPage = store::get("lutpage", "1") == "1"; int mhz = atoi(store::get("spimhz", "20").c_str()); if (mhz >= 4 && mhz <= 40) panel.spi = SPISettings((uint32_t)mhz * 1000000, MSBFIRST, SPI_MODE0);
            coalesce = store::get("coalesce", "1") == "1"; }
  if (fs && sticky.card) {   // the free space as last counted, if that was within a day
    uint32_t e = 0; rtc.now(e); uint32_t at = strtoul(store::get("cardat", "0").c_str(), nullptr, 10);
    if (at && e && e - at < 86400) { cardVol.used = (uint64_t)strtoul(store::get("cardused", "0").c_str(), nullptr, 10) << 10; cardVol.counted = true; }
  }
  if (fs) net::recallWeather();   // the last forecast, until a new one arrives
  cv.setRotation(cfg.rot); readStatus(); st.bootPct = st.batPct; lastMin = st.min;

  ui::statusSheet = &ui::control; ui::control.settings = &settingsScreen; ui::control.portal = &info::portalScreen;
  home::target[0] = &reader::libraryScreen; home::target[1] = home::weatherTarget = &weather::weatherScreen; home::target[2] = &spotify::spotifyScreen; home::target[3] = &settingsScreen; home::target[4] = &gallery::grid; home::target[5] = &mangaui::libraryScreen; home::target[6] = &articlesui::sourcesScreen; home::target[7] = &games::menuScreen; photos::decode = jpeg::decode; manga::inflate = romInflate; manga::jpegStart = jpeg::asideStart; manga::jpegPoll = jpeg::asidePoll; manga::jpegCancel = jpeg::asideCancel; net::receiving = [] { return ui::top() == &gallery::grid || ui::top() == &gallery::viewer || ui::top() == &info::portalScreen; };
  home::openLastBook = [] { if (last.kind == 1) mangaui::openLast(); else if (last.kind == 2) articlesui::openLast(); else reader::openLast(); }; book::shelfSetup();
  settings::sub[settings::R_WIFI] = &network::wifiScreen; settings::sub[settings::R_LOCATION] = &network::locationScreen;
  settings::sub[settings::R_BATTERY] = &info::batteryScreen; settings::sub[settings::R_STORAGE] = &info::storageScreen; settings::sub[settings::R_ABOUT] = &info::aboutScreen; settings::sub[settings::R_PORTAL] = &info::portalScreen; settings::sub[settings::R_MANGA] = &mangaui::settingsScreen; settings::sub[settings::R_ARTICLES] = &articlesui::settingsScreen;
  panel.bus = [] { if (cardVol.up) cardVol.unmount(); }; cardVol.switched = [] { panel.disturbed(); }; cardVol.closing = [] { dict::release(); }; ui::powerKey = goToSleep; sleepNow = goToSleep;   // the top button, pressed with nothing to select, puts the device to sleep
  ui::push(&homeScreen);
  bool netStarted = false;
  if (power.wokeBy() == hal::WAKE_TIMER) { if (quietCheck()) return; netStarted = true; }   // asleep still: nothing below runs
  bool woke = power.wokeBy() != 0;
  if (woke && store::get("resume") == "1" && last.valid) reader::openLast();   // back to the page that was open
  uint32_t drawAt = millis();
  if (woke) ui::flush();   // waking: straight to the page that was open
  else splash::show();     // switched on or restarted: Perch's mark first
  if (!netStarted) net::setup(&rtc);   // the radio after the first screen: it takes a few tenths of a second to start, and nothing on the screen waits for it
  if (!woke) { delay(900); ui::refresher.forceFull = true; ui::invalidate(); ui::flush(); }   // long enough to be seen, then Home on a clean screen
  if (woke) { uint32_t t0 = millis(); while (keys.held() && millis() - t0 < 3000) delay(10); delay(30); xSemaphoreTake(touchLock, portMAX_DELAY); nKeyWaiting = 0; xSemaphoreGive(touchLock); Serial.println("woke from sleep"); }   // the press that woke it is not also a command
  Serial.printf("up %lu ms after reset (setup began at %lu, first screen sent at %lu)\n", (unsigned long)millis(), (unsigned long)began, (unsigned long)drawAt);
  lastActive = lastUser = millis(); net::pump = netPump; net::filesReady = files;
  net::fullSpeed = [] { if (slow) { slow = false; setCpuFrequencyMhz(240); } };   // a request's handshake at 80 MHz takes three times as long
  Serial.println("ready. serial lines: r (turn), f (full refresh), t (touch log), sleep, stay, wifi <name> <password>, sync <address> <key>, sync address <address>, sync off, tz <minutes east>, shelf, manga [check | get <n>]");
}

// Touches, buttons and the redraw they cause. The loop runs it every pass, and the network service runs it while a
// request is in flight (net::pump), so a page turns during a ten-second request as it does at any other time.
// A touch that takes long to answer, in the log: how long, and how much of it laying a book out and shaping Malayalam
// What a pass of touches spent its time on: handling them, bringing the card up, drawing screens, and the panel.
static uint32_t dispMs = 0, flushMs = 0; static int flushes = 0, events = 0;
static void disp(const ui::Event &e) { uint32_t t = millis(); ui::dispatch(e); dispMs += millis() - t; events++; }
static void flushNow() { if (!ui::invalid) return; uint32_t t = millis(); ui::flush(); flushMs += millis() - t; flushes++; }
struct PassStart { uint32_t t, shapes, lay, files, disp, flush, panel; int flushes, events; };
static PassStart passStart(uint32_t now) { return {now, fontpack::shapes, book::bk.layMs, filesMs, dispMs, flushMs, panel.spent, flushes, events}; }
static void slowPass(const PassStart &a) {
  uint32_t ms = millis() - a.t; if (ms < 700) return;   // a partial refresh alone is some 575 ms
  uint32_t pan = panel.spent - a.panel, fl = flushMs - a.flush;
  Serial.printf("slow: a touch took %lu ms (%u runs shaped%s; heap %u KB, largest %u KB)\n", (unsigned long)ms, (unsigned)(fontpack::shapes - a.shapes),
                book::bk.layMs != a.lay ? (", layout " + std::to_string(book::bk.layMs) + " ms").c_str() : "", (unsigned)(ESP.getFreeHeap() >> 10), (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >> 10));
  Serial.printf("slow: %d events, %d draws; card %lu ms, handling %lu, drawing %lu, panel %lu, the rest %lu\n", events - a.events, flushes - a.flushes, (unsigned long)(filesMs - a.files),
                (unsigned long)(dispMs - a.disp), (unsigned long)(fl > pan ? fl - pan : 0), (unsigned long)pan, (unsigned long)(ms - (filesMs - a.files) - (dispMs - a.disp) - (fl > pan ? fl : pan)));
}
static void uiStep() {
  ui::Event e; uint32_t now = millis(); PassStart start = passStart(now); bool touched = false; Sample got[48]; int n; Sample cur; KeyEdge edge[16]; int nk; uint8_t k;
  xSemaphoreTake(touchLock, portMAX_DELAY);
  n = nWaiting; memcpy(got, waiting, n * sizeof(Sample)); nWaiting = 0; cur = finger;
  nk = nKeyWaiting; memcpy(edge, keyWaiting, nk * sizeof(KeyEdge)); nKeyWaiting = 0; k = keyNow;
  xSemaphoreGive(touchLock);
  touched = n || nk;
  if (n || cur.down || nk || k || Serial.available()) { lastUser = lastActive = now; if (slow) { slow = false; setCpuFrequencyMhz(240); } files(); }   // full speed, and the card, as soon as something happens
  for (int i = 0; i < n; i++) if (input.touch(cv, got[i].down, got[i].x, got[i].y, got[i].t, e)) { files(); disp(e); if (!coalesce) flushNow(); }   // what was touched since the last pass, one event (and its redraw) at a time
  if (input.touch(cv, cur.down, cur.x, cur.y, now, e)) { files(); disp(e); }   // and the finger as it is now, for a hold
  static uint8_t fed = 0;
  for (int i = 0; i < nk; i++) {   // each press and release since the last pass, at the time it happened
    uint8_t m = edge[i].mask; Serial.printf("keys: %s%s%s (%lu ms ago)\n", m & hal::ACT_PREV ? "Up " : "", m & hal::ACT_NEXT ? "Down " : "", m & hal::ACT_SELECT ? "OK" : m ? "" : "released", (unsigned long)(now - edge[i].t));
    if (!m && fed && input.keys(fed, edge[i].t, e)) { files(); disp(e); if (!coalesce) flushNow(); }   // held long before it was let go: a long press, though the loop was away for all of it
    if (input.keys(m, edge[i].t, e)) { files(); disp(e); if (!coalesce) flushNow(); }
    fed = m;
  }
  if (input.keys(k, now, e)) { files(); disp(e); }   // and as they are now, for a long press
  if (ui::invalid) files();   // a screen about to be drawn may read covers or pictures
  flushNow();
  if (touched) slowPass(start);
}

// one short turn (about 40 ms) of preparing manga pages, once nobody has touched for a moment; the loop runs it, and so
// does the wait for a request (netPump), so pages are prepared while the next one downloads
static void mangaPrep() {
  if (!sticky.card || ui::overlay || finger.down || millis() - lastUser <= 1500 || !manga::busy()) return;
  files(); uint32_t t = millis(); bool did = manga::prepareOne(); if (millis() - t > 250) Serial.printf("slow: preparing a manga page took %lu ms\n", (unsigned long)(millis() - t));
  if (did) { lastActive = millis(); if (manga::changed) { manga::changed = false; ui::dispatch({ui::Ev::Tick, 0, 0, 0}); } }
}
static void netPump() {
  uiStep(); static uint32_t at = 0; if (millis() - at >= 100) { at = millis(); mangaPrep(); }   // a turn in every 100 ms, so the download keeps its pace
  if (ui::top() == &info::updateScreen && info::updateScreen.behind()) ui::invalidate();
  static int quarter = -1; int q = fontpack::busy ? shelf::progress / 25 : -1;   // a font pack someone waits for: its bar moves a quarter at a time
  if (q != quarter) { quarter = q; if (q >= 0 && (ui::top() == &reader::pageScreen || ui::top() == &reader::fontsScreen)) ui::dispatch({ui::Ev::Tick, 0, 0, 0}); }   // only the screens that show it
}
void loop() {
  uint32_t now = millis();
  bool busy = now - lastActive < 6000 || shelf::want || manga::want || articles::want;
  if (sticky.card && busy) cardVol.mount(); else if (cardVol.up && !busy) cardVol.unmount();   // on for whatever this pass does with files; off again once the device is left alone
  uiStep();
  static uint32_t statusAt = 0;
  if (now - statusAt >= 5000) {   // the minute, the battery and the room
    statusAt = now; readStatus();
    if (st.min != lastMin) { lastMin = st.min; files(); ui::dispatch({ui::Ev::Tick, 0, 0, 0}); }
  }
  static uint32_t imuAt = 0; static int seenWay = -1;
  if (cfg.autoRotate && now - imuAt >= 400) {   // the same edge up for two looks in a row turns the screen (Settings > Rotation on Auto)
    imuAt = now; int way = motion.orientation();
    if (way >= 0 && way == seenWay && way != cfg.rot) { lastActive = now; files(); ui::dispatch({ui::Ev::Rotate, 0, 0, (uint8_t)way}); }
    seenWay = way;
  }
  if (panel.awake && now - panel.lastAt > 4000) panel.rest();
  // The card's free space takes seconds to count, during which nothing else happens, so it is counted rarely: when
  // the figure kept with the settings is a day old (or absent), and only after a minute untouched on external power.
  if (sticky.card && !cardVol.counted && now - lastActive > 60000 && st.external) {
    uint32_t e = 0; rtc.now(e); cardVol.count(); store::set("cardused", std::to_string((unsigned long)(cardVol.used >> 10))); store::set("cardat", std::to_string((unsigned long)e)); store::save(); ui::invalidate();
  }
  if (ota::trial && now > 10000) {   // a new firmware's first start: up, drawn and answering for ten seconds
    if (store::get("uptest") == "fail") { store::set("uptest", ""); store::save(); Serial.println("update: a failed start, as asked for"); Serial.flush(); esp_restart(); }
    ota::good(); update::kept();
  }
  if (update::state == update::RESTARTING) {   // written and checked: into it
    if (book::bk.isOpen()) book::savePlace(); store::save(); ui::flush(); Serial.println("update: restarting"); Serial.flush(); if (cardVol.up) cardVol.unmount(); delay(300); esp_restart();
  }
  if (update::busy() || shelf::want || manga::want || articles::want || net::portal()) lastActive = now;   // a download keeps the device awake, and so does the setup page while it is being used; neither is the user
  // This pass can last as long as a download does (an update took 380 s), so the idle time is counted from its end:
  // counted from its start, the device would sleep the moment it was done, before starting the new firmware.
  uint32_t asked = millis(); bool news = net::service(millis() - lastUser > 1500 && !finger.down); if (millis() - asked > 60000) lastActive = millis();
  if (news) { files(); ui::dispatch({ui::Ev::Tick, 0, 0, 0}); }   // requests wait for a pause in use
  // a screen's slow work (preparing photos), a piece at a time and only while nobody is touching
  if (ui::top() && !ui::overlay && !finger.down && millis() - lastUser > 400 && ui::top()->busy()) { files(); ui::top()->work(); lastActive = millis(); }
  // manga pages downloaded and not yet prepared, a page at a time, only once nobody has touched for a moment
  // Preparing a page takes seconds and cannot be stopped half way, and a press waits for it. While something is being
  // read (a book's or post's page, a manga page) the next press comes any moment: there it waits for a long pause.
  else mangaPrep();
  if (Serial.available()) files();
  command();
  if (ui::invalid) files();   // a screen about to be drawn may read covers or pictures
  ui::flush();
  if (!stayAwake && cfg.sleepMin > 0 && millis() - lastActive > (uint32_t)cfg.sleepMin * 60000UL) goToSleep();
  // between touches the chip has little to do: a slower clock once nothing has happened for a few seconds
  if (!slow && net::job.done && millis() - lastActive > 15000) { slow = true; setCpuFrequencyMhz(80); }   // not at once: the requests that follow a pause in use run at full speed
  delay(slow ? 25 : 8);
}
