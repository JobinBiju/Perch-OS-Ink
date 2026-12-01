#pragma once
// reTerminal Sticky pins, as Seeed's hardware overview and three independent firmwares agree on them.
// Confirmed on a device by the probe: both I2C buses and every address below, the keys' idle level, and the panel's
// SPI pins with an SSD1677 (BUSY high while busy). Not confirmed: how GPIO 46 is used, and GPIO 7 as the IMU's interrupt.
namespace pin {
constexpr int PWR_HOLD = 45, PWR_LOCK = 46;                       // drive HOLD high first thing to stay on
constexpr int EPD_SCK = 13, EPD_MOSI = 14, EPD_MISO = 12, EPD_CS = 15, EPD_DC = 16, EPD_RST = 17, EPD_BUSY = 18, EPD_EN = 47;   // EN high: panel supply on
constexpr int TP_SDA = 3, TP_SCL = 2, TP_INT = 21, TP_RST = 41, TP_EN = 42;   // GT911 on its own I2C bus
constexpr int I2C_SDA = 1, I2C_SCL = 0;                           // SHT40 0x44, PCF8563 0x51, BQ27220 0x55, LSM6DS3TR-C 0x6A
constexpr int KEY_OK = 4, KEY_UP = 5, KEY_DOWN = 6;               // low when pressed; OK held at reset enters the ROM loader
constexpr int IMU_INT = 7, EXT_POWER = 9, CHG_EN = 39, CHG_STATE = 40;   // EXT_POWER high: USB present; CHG_STATE low: charging
constexpr int SD_CS = 8, SD_EN = 10, SD_DETECT = 11;              // the card shares SCK/MOSI with the panel, MISO on 12
constexpr int BUZZER = 48, MIC_CLK = 19, MIC_DATA = 20;
}
