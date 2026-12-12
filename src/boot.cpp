#include <Arduino.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_system.h>
#include <esp_ota_ops.h>
#include <FastLED.h>
#include "globals.h"

// WS2812B latches its last frame. Before the chip is parked in deep sleep (or
// handed to the bootloader) the strip must be dark, or the frame of the last
// crash keeps all 800 LEDs lit until the power is cut. setup() has not
// initialised the driver yet when this runs, and never continues past it.
static void blankStripBeforeParking() {
    FastLED.addLeds<WS2812B, LED_PIN, LED_COLOR_ORDER>(ledsOut, NUM_LEDS);
    FastLED.clear(true);
    delay(BLANK_SETTLE_MS);   // let the strip latch the black frame before a restart or sleep can disturb the line
}

// Counts consecutive hard crashes (panic / watchdog). On the third crash
// rolls back to the previous OTA firmware partition, once: NVS "rolledto" holds
// the flash address of the slot that was restored, and stays set until that
// image proves stable. If the image running now IS that slot and crashes three
// times, the lamp halts instead of flipping back to the image that just failed.
// Tagging the slot (not a bare flag) matters: an older image that never clears
// the tag must not block a rollback after a later update into the other slot.
// Normal power-ons and OTA-triggered restarts are ignored.
void safeBootCheck() {
    esp_reset_reason_t r = esp_reset_reason();
    if (r != ESP_RST_PANIC && r != ESP_RST_INT_WDT &&
        r != ESP_RST_TASK_WDT && r != ESP_RST_WDT) return;

    Preferences p;
    p.begin("boot", false);
    uint32_t crashes = p.getUInt("crashes", 0) + 1;
    bootCrashCount = crashes;
    if (crashes >= 3) {
        LOG_ERROR("boot loop detected — rolling back firmware");
        const esp_partition_t *running = esp_ota_get_running_partition();
        const esp_partition_t *other   = esp_ota_get_next_update_partition(NULL);   // where rollBack() goes
        const bool alreadyRolledBack = running && p.getUInt("rolledto", 0) == running->address;
        blankStripBeforeParking();
        if (!alreadyRolledBack && other && Update.canRollBack() && Update.rollBack()) {
            // The restored image gets a fresh three-crash budget. Leaving the
            // counter at 3 made its very first crash count as the fourth and
            // flip straight back to the bad image.
            p.putUInt("crashes", 0);
            p.putUInt("rolledto", other->address);
            p.end();
            ESP.restart();
        }
        p.end();
        // The halt paths write nothing, so NVS still holds the earlier count (2):
        // the next counted crash makes it 3 again and halts again rather than
        // silently looping. A manually re-flashed image calls markBootSuccess()
        // on a clean boot, which clears the counter and the tag.
        // Two literals, not a ?: — LOG_ERROR pastes its format onto a string literal.
        if (alreadyRolledBack) LOG_ERROR("restored firmware also crashes — halting. Reflash via USB.");
        else                   LOG_ERROR("rollback failed or unavailable — halting. Reflash via USB.");
        esp_deep_sleep_start();
    } else {
        LOG_WARN("crash %lu/3 — incrementing counter", (unsigned long)crashes);
        p.putUInt("crashes", crashes);
        p.end();
    }
}

// Called from serviceNetwork() once uptime passes BOOT_STABLE_MS — not from
// setup() — so a crash in the first handlers, the UpdChk TLS fetch or the
// first MQTT connect still counts. Signals the firmware is stable regardless
// of WiFi state.
// The NVS crash counter is the only rollback guard once setup() runs: the
// core's initArduino() already marked a freshly flashed image valid before
// setup() (its weak verifyRollbackLater() returns false), so the bootloader's
// own rollback is never pending by now. The esp_ota call is redundant on this
// core and only keeps an image from staying unconfirmed if a core stops doing that.
void markBootSuccess() {
    Preferences p;
    p.begin("boot", false);
    p.putUInt("crashes", 0);
    p.putUInt("rolledto", 0);   // a slot address is never 0
    p.end();
    esp_ota_mark_app_valid_cancel_rollback();
    LOG_INFO("boot stable — crash counter cleared");
}
