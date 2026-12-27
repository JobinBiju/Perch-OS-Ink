#pragma once
// A Sticky flashed before December 2026 kept its storage at 0x810000, 24 MB of it, where the second firmware now goes
// (partitions.csv). This opens that old storage from the new firmware and moves it (sys/move.h). The table no longer
// names the old place, so it is described here by hand.
#include <LittleFS.h>
#include <esp_flash.h>
#include <esp_littlefs.h>
#include <esp_partition.h>
#include <Preferences.h>
#include "../../sys/move.h"

namespace old_storage {

static constexpr uint32_t AT = 0x810000, SIZE = 0x17E0000, BLOCK = 4096;
inline const esp_partition_t *part() {
  static esp_partition_t p = {}; const esp_partition_t *now = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
  if (!now) return nullptr;
  p = *now; p.address = AT; p.size = SIZE; p.readonly = true; strcpy(p.label, "old"); return &p;
}
// LittleFS writes its name into the first two blocks of a storage, 8 bytes in; and its length in blocks, 24 bytes in,
// tells this storage from firmware that happens to lie here
inline bool there() {
  const esp_partition_t *now = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
  if (!now || now->address == AT) return false;   // flashed with the old table still: nothing to move
  for (uint32_t b = 0; b < 2; b++) { uint8_t h[32]; if (esp_flash_read(nullptr, h, AT + b * BLOCK, sizeof h) == ESP_OK && !memcmp(h + 8, "littlefs", 8)) return true; }
  return false;
}
inline std::string open() {
  esp_vfs_littlefs_conf_t c = {}; c.base_path = "/old"; c.partition = part(); c.read_only = true; if (!c.partition) return "";
  esp_err_t e = esp_vfs_littlefs_register(&c); if (e != ESP_OK) { Serial.printf("move: the old storage did not open (%d)\n", (int)e); return ""; }
  return "/old";
}
inline void close() { esp_vfs_littlefs_unregister_partition(part()); }
inline void forget() { if (there()) for (uint32_t b = 0; b < 2; b++) esp_flash_erase_region(nullptr, AT + b * BLOCK, BLOCK); }
inline std::string makeNew() {
  LittleFS.end(); LittleFS.begin(false, "/flash", 10, "spiffs");   // names the partition for format(); it may well not open
  if (!LittleFS.format()) return "";
  return LittleFS.begin(false, "/flash", 10, "spiffs") ? "/flash" : "";
}

// the note that a move is half done, in the chip's own settings (nvs), which no storage of ours touches
inline bool pending() { Preferences p; if (!p.begin("perch", true)) return false; bool on = p.getBool("moving", false); p.end(); return on; }
inline void setPending(bool on) { Preferences p; if (!p.begin("perch", false)) return; if (on) p.putBool("moving", true); else p.remove("moving"); p.end(); }

}  // namespace old_storage
