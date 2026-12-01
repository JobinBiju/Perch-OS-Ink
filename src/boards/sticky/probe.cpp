// Sticky bring-up probe. It keeps the board powered, reports what it finds, and then tests one part per serial command.
// Nothing is drawn until asked, because the panel is one of two controllers with different commands:
//   SSD1677: BUSY is high while busy, refresh is 0x22 + 0x20      SSD2677: BUSY is low while busy, refresh is 0x12
// Commands (one letter, 115200 baud): ? report again   i I2C scan   k keys and inputs   t touch for 10 s
//   s sensors   b beep   e panel: reset and guess the controller   1 draw a test frame as SSD1677   2 as SSD2677
//   0 power off (on battery; with USB connected the board stays up)
// Both command sets are those of the seeed_epaper component as used in renebohne/screentinker_mcu, read byte for byte;
// neither has been checked against a datasheet. Notes for the real driver, from the same source:
//   SSD1677 four greys: 0x3C 00, plane of bit 1 to 0x24 and of bit 0 to 0x26 (stored inverted), 0x1A 67 00, 0x22 D7, 0x20
//   SSD1677 partial: 0x3C 80, no software reset, old frame to 0x26 and new to 0x24, 0x22 FF, 0x20
//   SSD2677 four greys: waveform 0xE6 F1 (to 15 C) or FA, 2 bits a pixel to 0x10 (0 black, 3 white)
//   SSD2677 partial: waveform 08 / 0F / 19 / 23 by temperature (0x40 reads it), pixel = old << 1 | new, power stays on
//   the controller can also be told apart by command 0x70: a reply of 0x07 is the SSD2677
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <esp_flash.h>
#include "pins.h"
using namespace pin;

// Serial is UART0 through the board's CH343 bridge. The chip's own USB pins (19, 20) carry the microphone here.
static void out(const char *fmt, ...) {
  char b[256]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
  Serial.print(b);
}
static int readCmd() {
  if (Serial.available()) return Serial.read();
  return -1;
}

static void report() {
  uint32_t phys = 0; esp_flash_get_physical_size(nullptr, &phys);
  out("\n== Sticky probe ==\nchip %s rev %d, %d cores, %d MHz\n", ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(), ESP.getCpuFreqMHz());
  out("flash: %u MB on the chip, %u MB in the image header\n", (unsigned)(phys >> 20), (unsigned)(ESP.getFlashChipSize() >> 20));
  out("psram: %u KB (%u free), heap %u KB free\n", (unsigned)(ESP.getPsramSize() >> 10), (unsigned)(ESP.getFreePsram() >> 10), (unsigned)(ESP.getFreeHeap() >> 10));
  out("mac %012llx\n", (unsigned long long)ESP.getEfuseMac());
}
static void inputs() {
  out("keys ok=%d up=%d down=%d (0 = pressed)   usb power=%d   charge state=%d (0 = charging)   sd detect=%d (0 = card)   busy=%d   imu int=%d\n",
      digitalRead(KEY_OK), digitalRead(KEY_UP), digitalRead(KEY_DOWN), digitalRead(EXT_POWER), digitalRead(CHG_STATE), digitalRead(SD_DETECT), digitalRead(EPD_BUSY), digitalRead(IMU_INT));
}
static void scan(TwoWire &w, const char *name) {
  out("%s:", name); int n = 0;
  for (int a = 8; a < 120; a++) { w.beginTransmission(a); if (w.endTransmission() == 0) { out(" 0x%02X", a); n++; } }
  out(n ? "\n" : " nothing\n");
}

// ---- touch: GT911. Holding INT low through reset selects address 0x5D.
static uint8_t tpAddr = 0;
static void tpReset() {
  digitalWrite(TP_EN, HIGH); delay(50);
  pinMode(TP_INT, OUTPUT); pinMode(TP_RST, OUTPUT); digitalWrite(TP_INT, LOW); digitalWrite(TP_RST, LOW); delay(20);
  digitalWrite(TP_RST, HIGH); delay(65); pinMode(TP_INT, INPUT); delay(60);   // INT stays low for 50 ms or more after reset is released
}
static bool tpRead(uint16_t reg, uint8_t *b, int n) {
  Wire.beginTransmission(tpAddr); Wire.write(reg >> 8); Wire.write(reg & 255); if (Wire.endTransmission(false)) return false;
  if (Wire.requestFrom((int)tpAddr, n) != n) return false; for (int i = 0; i < n; i++) b[i] = Wire.read(); return true;
}
static void tpWrite(uint16_t reg, uint8_t v) { Wire.beginTransmission(tpAddr); Wire.write(reg >> 8); Wire.write(reg & 255); Wire.write(v); Wire.endTransmission(); }
static void tpFind() {
  for (uint8_t a : {0x5D, 0x14}) { Wire.beginTransmission(a); if (Wire.endTransmission() == 0) { tpAddr = a; break; } }
  if (!tpAddr) { out("touch: no GT911 at 0x5D or 0x14\n"); return; }
  uint8_t id[4] = {0}, res[4] = {0}; tpRead(0x8140, id, 4); tpRead(0x8146, res, 4);
  out("touch: GT911 at 0x%02X, id \"%c%c%c%c\", reports %d x %d\n", tpAddr, id[0], id[1], id[2], id[3], res[0] | res[1] << 8, res[2] | res[3] << 8);
}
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
static void tpDump() {
  uint8_t b[12] = {0}; bool ok = tpRead(0x8140, b, 12); out("touch info 0x8140 (%s):", ok ? "read" : "no answer"); for (int i = 0; i < 12; i++) out(" %02x", b[i]); out("\n");
  uint8_t c[8] = {0}; ok = tpRead(0x8047, c, 8); out("touch config 0x8047 (%s):", ok ? "read" : "no answer"); for (int i = 0; i < 8; i++) out(" %02x", c[i]);
  uint8_t e[2] = {0}; tpRead(0x80FF, e, 2); out("   checksum %02x fresh %02x\n", e[0], e[1]);
}
static void tpConfig() {
  for (int i = 0; i < 186; i += 32) { int n = 186 - i < 32 ? 186 - i : 32; uint16_t reg = 0x8047 + i; Wire.beginTransmission(tpAddr); Wire.write(reg >> 8); Wire.write(reg & 255); Wire.write(GT911_CONFIG + i, n); out("  write 0x%04X +%d -> %d\n", reg, n, Wire.endTransmission()); }
  delay(200); tpDump();
}
static void tpWatch() {
  if (!tpAddr) { out("no touch controller\n"); return; }
  out("touch the screen (10 s): raw coordinates follow\n"); uint32_t t0 = millis();
  while (millis() - t0 < 10000) {
    uint8_t s = 0, p[4];
    if (tpRead(0x814E, &s, 1) && (s & 0x80)) { if ((s & 15) && tpRead(0x8150, p, 4)) out("  x=%d y=%d (%d point%s)\n", p[0] | p[1] << 8, p[2] | p[3] << 8, s & 15, (s & 15) == 1 ? "" : "s"); tpWrite(0x814E, 0); }
    delay(20);
  }
  out("done\n");
}

// ---- the sensors on the second bus
static bool rd(uint8_t a, uint8_t reg, uint8_t *b, int n) {
  Wire1.beginTransmission(a); Wire1.write(reg); if (Wire1.endTransmission(false)) return false;
  if (Wire1.requestFrom((int)a, n) != n) return false; for (int i = 0; i < n; i++) b[i] = Wire1.read(); return true;
}
static void sensors() {
  uint8_t b[8];
  if (rd(0x6A, 0x0F, b, 1)) out("imu: WHO_AM_I 0x%02X (0x6A = LSM6DS3TR-C)\n", b[0]); else out("imu: no answer at 0x6A\n");
  Wire1.beginTransmission(0x44); Wire1.write(0xFD); Wire1.endTransmission(); delay(12);   // SHT40: measure, high precision
  if (Wire1.requestFrom(0x44, 6) == 6) { for (int i = 0; i < 6; i++) b[i] = Wire1.read(); out("sht40: %.1f C, %.0f %%\n", -45 + 175.0 * (b[0] << 8 | b[1]) / 65535, -6 + 125.0 * (b[3] << 8 | b[4]) / 65535); } else out("sht40: no answer\n");
  if (rd(0x51, 0x02, b, 7)) out("rtc: 20%02x-%02x-%02x %02x:%02x:%02x%s\n", b[6], b[5] & 0x1F, b[3] & 0x3F, b[2] & 0x3F, b[1] & 0x7F, b[0] & 0x7F, b[0] & 0x80 ? " (clock was stopped: time not set)" : ""); else out("rtc: no answer\n");
  uint8_t v[2], soc[2], cur[2];
  if (rd(0x55, 0x08, v, 2) && rd(0x55, 0x2C, soc, 2) && rd(0x55, 0x0C, cur, 2)) out("gauge: %d mV, %d %%, %d mA\n", v[0] | v[1] << 8, soc[0] | soc[1] << 8, (int16_t)(cur[0] | cur[1] << 8)); else out("gauge: no answer at 0x55\n");
}

// ---- the panel
static SPISettings epdSpi(10000000, MSBFIRST, SPI_MODE0);
static void cmd(uint8_t c) { SPI.beginTransaction(epdSpi); digitalWrite(EPD_DC, LOW); digitalWrite(EPD_CS, LOW); SPI.transfer(c); digitalWrite(EPD_CS, HIGH); SPI.endTransaction(); }
static void data(const uint8_t *d, size_t n) { SPI.beginTransaction(epdSpi); digitalWrite(EPD_DC, HIGH); digitalWrite(EPD_CS, LOW); SPI.writeBytes(d, n); digitalWrite(EPD_CS, HIGH); SPI.endTransaction(); }
static void cd(uint8_t c, std::initializer_list<uint8_t> d) { cmd(c); if (d.size()) data(d.begin(), d.size()); }
static bool waitBusy(int busyLevel, uint32_t ms, const char *what) {
  delay(20); uint32_t t0 = millis(); while (digitalRead(EPD_BUSY) == busyLevel) { if (millis() - t0 > ms) { out("  %s: still busy after %lu ms\n", what, (unsigned long)ms); return false; } delay(5); }
  out("  %s: %lu ms\n", what, (unsigned long)(millis() - t0)); return true;
}
static void epdReset() { digitalWrite(EPD_EN, HIGH); delay(20); digitalWrite(EPD_RST, LOW); delay(20); digitalWrite(EPD_RST, HIGH); delay(20); }
static int guess = 0;   // 1677 or 2677
static void epdGuess() {
  epdReset(); int hi = 0; for (int i = 0; i < 40; i++) { hi += digitalRead(EPD_BUSY); delay(5); }
  guess = hi > 20 ? 2677 : 1677;
  out("panel: after reset BUSY rests %s, which is what an SSD%d does (it idles %s)\n", hi > 20 ? "high" : "low", guess, hi > 20 ? "high" : "low");
  out("       send %c to draw a test frame with that controller's commands\n", guess == 1677 ? '1' : '2');
}
// the test frame: a black border, the left half white, the right half black, and a 100 px square in the top left corner
static bool inkAt(int x, int y) { return x < 8 || y < 8 || x >= 792 || y >= 472 || x >= 400 || (x < 100 && y < 100); }
static void draw1677() {
  out("SSD1677 test frame\n"); epdReset(); if (!waitBusy(HIGH, 5000, "reset")) return;
  cmd(0x12); if (!waitBusy(HIGH, 10000, "software reset")) return;
  cd(0x18, {0x80}); cd(0x3C, {0x01}); cd(0x0C, {0xAE, 0xC7, 0xC3, 0xC0, 0x80}); cd(0x01, {0xDF, 0x01, 0x02}); cd(0x11, {0x03});
  cd(0x44, {0x00, 0x00, 0x1F, 0x03}); cd(0x45, {0x00, 0x00, 0xDF, 0x01}); cd(0x4E, {0x00, 0x00}); cd(0x4F, {0x00, 0x00}); waitBusy(HIGH, 10000, "init");
  static uint8_t row[100];
  for (uint8_t plane : {0x26, 0x24}) {   // the previous frame, then the new one: both the same picture
    cd(0x4E, {0x00, 0x00}); cd(0x4F, {0x00, 0x00}); cmd(plane);
    for (int y = 0; y < 480; y++) { memset(row, 0xFF, 100); for (int x = 0; x < 800; x++) if (inkAt(x, y)) row[x >> 3] &= ~(0x80 >> (x & 7)); data(row, 100); }   // 1 = white
  }
  cd(0x22, {0xF7}); cmd(0x20); waitBusy(HIGH, 20000, "full refresh");
  cd(0x10, {0x03}); out("panel asleep. Which corner is the square in, and is the black half on the right?\n");
}
static void draw2677() {
  out("SSD2677 test frame\n"); epdReset(); if (!waitBusy(LOW, 30000, "reset")) return;
  cd(0x00, {0x2F, 0x0E}); if (!waitBusy(LOW, 30000, "panel setting")) return;
  cd(0x06, {0x0F, 0x8B, 0x93, 0xC1}); cd(0xE7, {0xC1}); cd(0x30, {0x08}); cd(0x50, {0x77});
  cd(0x62, {0x76, 0x76, 0x76, 0x5A, 0x9D, 0x8A, 0x76, 0x62}); cd(0x61, {0x03, 0x20, 0x02, 0xA8}); cd(0xE0, {0x10}); cd(0x65, {0, 0, 0, 0}); cd(0xE9, {0x01});
  if (!waitBusy(LOW, 30000, "init")) return;
  cd(0xE0, {0x12}); cd(0xE6, {0xEE}); cmd(0xA5); waitBusy(LOW, 30000, "waveform (full, 20-30 C)"); delay(10);
  static uint8_t row[200]; cmd(0x10);
  for (int y = 0; y < 480; y++) { memset(row, 0xFF, 200); for (int x = 0; x < 800; x++) if (inkAt(x, y)) row[x >> 2] &= ~(0xC0 >> ((x & 3) * 2)); data(row, 200); }   // 2 bits a pixel: 3 white, 0 black
  cmd(0x04); waitBusy(LOW, 30000, "power on"); cd(0x12, {0x00}); waitBusy(LOW, 30000, "refresh"); cd(0x02, {0x00}); waitBusy(LOW, 30000, "power off");
  cd(0x07, {0xA5}); out("panel asleep. Which corner is the square in, and is the black half on the right?\n");
}

void setup() {
  pinMode(PWR_HOLD, OUTPUT); digitalWrite(PWR_HOLD, HIGH);   // stay on, before anything else
  pinMode(PWR_LOCK, OUTPUT); digitalWrite(PWR_LOCK, LOW); delayMicroseconds(10); digitalWrite(PWR_LOCK, HIGH); delayMicroseconds(10); digitalWrite(PWR_LOCK, LOW);
  Serial.begin(115200);
  for (int p : {KEY_OK, KEY_UP, KEY_DOWN, SD_DETECT, CHG_STATE}) pinMode(p, INPUT_PULLUP);
  pinMode(EXT_POWER, INPUT); pinMode(IMU_INT, INPUT); pinMode(EPD_BUSY, INPUT);
  for (int p : {EPD_CS, SD_CS}) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); }   // the card shares the panel's bus: keep it deselected
  pinMode(EPD_DC, OUTPUT); pinMode(EPD_RST, OUTPUT); digitalWrite(EPD_RST, HIGH); pinMode(EPD_EN, OUTPUT); digitalWrite(EPD_EN, LOW);
  pinMode(TP_EN, OUTPUT);
  SPI.begin(EPD_SCK, EPD_MISO, EPD_MOSI, -1);
  delay(1500); report(); inputs();
  tpReset(); Wire.begin(TP_SDA, TP_SCL, 100000); Wire1.begin(I2C_SDA, I2C_SCL, 100000);
  scan(Wire, "touch bus (expect 0x5D)"); scan(Wire1, "sensor bus (expect 0x44 0x51 0x55 0x6A)");
  tpFind(); tpDump(); sensors(); epdGuess();
  out("commands: ? i k t s b e 1 2 0\n");
}
void loop() {
  static int last = -1; int keys = digitalRead(KEY_OK) | digitalRead(KEY_UP) << 1 | digitalRead(KEY_DOWN) << 2;
  if (keys != last) { last = keys; if (keys != 7) out("key: %s%s%s\n", keys & 1 ? "" : "OK ", keys & 2 ? "" : "Up ", keys & 4 ? "" : "Down"); }
  switch (readCmd()) {
    case '?': report(); inputs(); break;
    case 'i': scan(Wire, "touch bus"); scan(Wire1, "sensor bus"); break;
    case 'k': inputs(); break;
    case 't': tpWatch(); break;
    case 'c': tpDump(); break;
    case 'w': tpConfig(); break;
    case 's': sensors(); break;
    case 'b': tone(BUZZER, 2000, 120); out("beep\n"); break;
    case 'e': epdGuess(); break;
    case '1': draw1677(); break;
    case '2': draw2677(); break;
    case '0': out("power off: hold low, then a pulse on lock\n"); Serial.flush(); digitalWrite(EPD_EN, LOW); digitalWrite(TP_EN, LOW);
      digitalWrite(PWR_HOLD, LOW); digitalWrite(PWR_LOCK, HIGH); delayMicroseconds(10); digitalWrite(PWR_LOCK, LOW); delay(500); out("still running: USB is powering the board\n"); break;
  }
  delay(10);
}
