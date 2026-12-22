#include <Arduino.h>
#include <Preferences.h>
#include <Update.h>
#include <esp_system.h>
#include <esp_ota_ops.h>
#include <esp_core_dump.h>
#include <FastLED.h>
#include "globals.h"
#include "ota_utils.h"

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
static bool resetWasCrash() {
    const esp_reset_reason_t r = esp_reset_reason();
    return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT;
}

// Start of an image's ELF hash: which image it is, whatever slot it sits in.
static uint32_t imageTag(const esp_app_desc_t &desc) {
    uint32_t tag;
    memcpy(&tag, desc.app_elf_sha256, sizeof(tag));
    return tag;
}

void safeBootCheck() {
    if (!resetWasCrash()) return;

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
            // For the restored image to read (loadRollbackRecord()). The boot slot
            // is already switched: if any of this fails, only the report is lost.
            p.putUInt("badbuild", std::max<uint32_t>(BUILD_N, p.getUInt("badbuild", 0)));   // an older image must not lower it
            esp_app_desc_t restored;
            if (esp_ota_get_partition_description(other, &restored) == ESP_OK) {
                p.putUInt("rbelf", imageTag(restored));
                p.putUChar("rbstate", RB_PENDING);
            }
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

// Reads what safeBootCheck() stored when it rolled back, and moves the report on
// by one step. The step is written before the dump is read: a dump that crashes
// or hangs its reader costs the restored image one boot, not three and a halt.
static RollbackBoot loadRollbackRecord() {
    Preferences p;
    if (!p.begin("boot", false)) return {};
    rolledBackBuild = p.getUInt("badbuild", 0);
    RollbackBoot rb = rollbackBoot(p.getUInt("rbelf", 0), p.getUChar("rbstate", RB_DONE),
                                   imageTag(*esp_ota_get_app_description()));
    bootAfterRollback = rb.restored;
    if (rb.report && p.putUChar("rbstate", RB_REPORTING) == 0) rb.report = false;
    if (rb.skipDump) p.putUChar("rbstate", RB_DONE);
    if (rb.forget) {
        p.putUInt("rbelf", 0);
        p.putUChar("rbstate", RB_DONE);
    }
    p.end();
    return rb;
}

static void finishRollbackReport() {
    Preferences p;
    p.begin("boot", false);
    p.putUChar("rbstate", RB_DONE);
    p.end();
}

// The panic handler writes a core dump to flash on every crash and nothing read
// it. On the boot after a crash this puts what it says into /log: the task, the
// PC and the backtrace addresses, which addr2line turns into file:line against
// the firmware.elf of that build. Then the dump is erased, so that a later
// crash which leaves none (an RTC watchdog reset writes no dump) cannot be
// reported with this one's addresses. Also on the first boot after a rollback:
// the third crash restarts before it gets here, and the restored image boots
// with a software reset, so the dump of the image that failed is read then.
// Any other boot costs a few NVS reads.
// Called from setup() before the LED tasks exist: the erase stops both cores
// for its flash operations, which would otherwise stutter the boot bar.
void reportCrashDump() {
    const RollbackBoot rb = loadRollbackRecord();
    if (rb.skipDump) {
        LOG_WARN("the core dump was not read: the last attempt did not finish");
        return;
    }
    if (rb.report) {
        LOG_ERROR("the previous firmware was rolled back after repeated crashes; this is the restored one");
        // Not "it was build N": a local build that crashed records none, and an older record stays.
        if (rolledBackBuild > 0)
            LOG_WARN("builds up to %lu will not be offered as updates (/flash still takes them)", (unsigned long)rolledBackBuild);
    }
    if (!rb.report && !resetWasCrash()) return;
    const uint32_t t0 = millis();
    esp_core_dump_summary_t dump;
    // A half-written dump is checked (CRC) before it is parsed.
    const bool valid = esp_core_dump_image_check() == ESP_OK;
    const bool have = valid && esp_core_dump_get_summary(&dump) == ESP_OK;
    if (have) {
        // After a rollback the dump on flash is the other image's: its addresses
        // mean nothing against this firmware's ELF.
        char running[sizeof(dump.app_elf_sha256)] = "";
        esp_ota_get_app_elf_sha256(running, sizeof(running));
        const bool ours = strncmp(running, (const char *)dump.app_elf_sha256, sizeof(running)) == 0;
        LOG_ERROR("crash dump: task %.15s, PC 0x%08lx, cause %lu, vaddr 0x%08lx, ELF %.16s (%s)",
                  dump.exc_task, (unsigned long)dump.exc_pc, (unsigned long)dump.ex_info.exc_cause,
                  (unsigned long)dump.ex_info.exc_vaddr, (const char *)dump.app_elf_sha256,
                  ours ? "this firmware" : "NOT this firmware");
        char bt[CRASH_BT_FRAMES * 11 + 1] = "";
        const uint32_t depth = min(dump.exc_bt_info.depth, (uint32_t)CRASH_BT_FRAMES);
        for (uint32_t i = 0; i < depth; i++)
            snprintf(bt + i * 11, sizeof(bt) - i * 11, " 0x%08lx", (unsigned long)dump.exc_bt_info.bt[i]);
        LOG_ERROR("crash backtrace%s:%s", dump.exc_bt_info.corrupted ? " (corrupted)" : "", bt);
    } else {
        LOG_WARN("the crash left no readable core dump");
    }
    if (valid) {
        const esp_err_t err = esp_core_dump_image_erase();
        LOG_INFO("core dump %s (read + erase took %lu ms)", err == ESP_OK ? "erased" : "NOT erased",
                 (unsigned long)(millis() - t0));
    }
    if (rb.report) finishRollbackReport();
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
    // "rbelf" and "badbuild" stay: /info and the update badge need them for as long as this image runs.
    p.end();
    esp_ota_mark_app_valid_cancel_rollback();
    LOG_INFO("boot stable — crash counter cleared");
}
