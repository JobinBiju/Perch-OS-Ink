#pragma once
// The second place for firmware (partitions.csv) behind hal::Updater, and the trial start of a new one. The
// bootloader starts a new firmware once: if it is not marked good before the next reset, whatever caused that, the one
// before it is started again. The core would mark it good before setup() even runs; verifyRollbackLater stops that.
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include "../../hal/hal.h"

extern "C" bool verifyRollbackLater() { return true; }

struct StickyUpdater : hal::Updater {
  esp_ota_handle_t h = 0; bool open = false; mbedtls_sha256_context sha; const esp_partition_t *to = nullptr;
  uint32_t room() override { const esp_partition_t *p = esp_ota_get_next_update_partition(nullptr); return p && p != esp_ota_get_running_partition() ? p->size : 0; }
  bool begin(uint32_t size) override {
    abort(); to = esp_ota_get_next_update_partition(nullptr); if (!to || size > to->size) return false;
    esp_err_t e = esp_ota_begin(to, OTA_WITH_SEQUENTIAL_WRITES, &h);   // each block emptied as it is reached, not all of them first
    if (e != ESP_OK) { Serial.printf("update: no place to write (%d)\n", (int)e); return false; }
    mbedtls_sha256_init(&sha); mbedtls_sha256_starts(&sha, 0); open = true; return true;
  }
  bool write(const uint8_t *p, size_t n) override {
    if (!open) return false; mbedtls_sha256_update(&sha, p, n);
    esp_err_t e = esp_ota_write(h, p, n); if (e != ESP_OK) Serial.printf("update: writing failed (%d)\n", (int)e); return e == ESP_OK;
  }
  bool finish(const std::string &want) override {
    if (!open) return false; uint8_t d[32]; char hex[65]; mbedtls_sha256_finish(&sha, d); mbedtls_sha256_free(&sha);
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", d[i]);
    if (want != hex) { esp_ota_abort(h); open = false; Serial.println("update: not the firmware that was named"); return false; }
    open = false; esp_err_t e = esp_ota_end(h); if (e == ESP_OK) e = esp_ota_set_boot_partition(to);   // end() checks the image itself too
    Serial.printf("update: %s\n", e == ESP_OK ? "written and checked; it starts next" : "the image was refused"); return e == ESP_OK;
  }
  void abort() override { if (open) { esp_ota_abort(h); mbedtls_sha256_free(&sha); open = false; } }
};

namespace ota {
inline bool onTrial() { esp_ota_img_states_t s; return esp_ota_get_state_partition(esp_ota_get_running_partition(), &s) == ESP_OK && s == ESP_OTA_IMG_PENDING_VERIFY; }
inline bool trial = false;       // this start is a new firmware's first
inline void begin() { trial = onTrial(); if (trial) Serial.println("update: new firmware, on trial"); }
inline void good() { if (!trial) return; trial = false; esp_ota_mark_app_valid_cancel_rollback(); Serial.println("update: new firmware works, kept"); }
inline void goBack(const char *why) { if (!trial) return; Serial.printf("update: %s, back to the firmware before\n", why); Serial.flush(); esp_ota_mark_app_invalid_rollback_and_reboot(); }
}  // namespace ota
