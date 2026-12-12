#include <Arduino.h>
#include <FastLED.h>
#include <WebServer.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include "globals.h"
#include "frame_stats.h"

// =============================================================================
//  GLOBAL DEFINITIONS  (extern declarations live in globals.h)
// =============================================================================

CRGB     leds[NUM_LEDS];
uint8_t  heat[ROWS][COLUMNS];

CRGB             heatPalette[2][256];
std::atomic<uint8_t> activePal{0};

float             windDir[ROWS];
float             windTarget[ROWS];
std::atomic<uint8_t> coolMax[ROWS];
uint32_t          lastWindChange = 0;

WebServer   server(80);
WiFiManager wm;
Preferences prefs;

std::atomic<uint8_t>  uiBright    {BRIGHT_DEFAULT};
uint8_t               lastOnBright = BRIGHT_DEFAULT;
std::atomic<uint8_t>  uiContrast  {CONTRAST_DEFAULT};
std::atomic<uint8_t>  uiCooling   {COOLING_DEFAULT};
std::atomic<uint8_t>  uiSparking  {SPARKING_DEFAULT};
std::atomic<uint8_t>  uiBlend     {BLEND_DEFAULT};
std::atomic<uint8_t>  uiTheme     {THEME_DEFAULT};
std::atomic<uint8_t>  uiFx        {FX_DEFAULT};
std::atomic<uint8_t>  appliedRaw  {BRIGHT_RAW_BOOT};
std::atomic<uint32_t> currentPowerMw{0};
std::atomic<bool>     updatePending{false};

std::atomic<uint32_t> frameRenderUs{0};
std::atomic<uint32_t> frameShowUs{0};
std::atomic<uint32_t> framePeriodUs{0};
std::atomic<uint32_t> frameRenderPeakUs{0};
std::atomic<uint32_t> fxRenderUs[FX_COUNT];

TaskHandle_t ledTaskHandle = NULL;
uint32_t     bootCrashCount = 0;

char        logBuf[LOG_BUF_LINES][LOG_BUF_WIDTH] = {};
int         logHead = 0;
portMUX_TYPE logMux = portMUX_INITIALIZER_UNLOCKED;

void logAppend(const char *line) {
    portENTER_CRITICAL(&logMux);
    strncpy(logBuf[logHead], line, LOG_BUF_WIDTH - 1);
    logBuf[logHead][LOG_BUF_WIDTH - 1] = '\0';
    logHead = (logHead + 1) % LOG_BUF_LINES;
    portEXIT_CRITICAL(&logMux);
}

std::atomic<bool> prefsDirty{false};
std::atomic<uint32_t> prefsTouch{0};
std::atomic<uint32_t> wifiRetryAt{0};
std::atomic<uint32_t> lastPowerCalc{0};
std::atomic<bool>    isBooting{true};
std::atomic<bool>    isUpdating{false};
std::atomic<bool>    isBlanking{false};
std::atomic<uint8_t> otaProgress{0};

// =============================================================================
//  SETUP / LOOP
// =============================================================================

// Core 0. The same mode flags fireEffect() branches on, read again from outside
// so the render path itself stays untouched.
static uint8_t renderedFxSlot() {
    const bool overlay = isBlanking.load(std::memory_order_relaxed)
                      || isBooting.load(std::memory_order_relaxed)
                      || isUpdating.load(std::memory_order_relaxed);
    return frameFxSlot(overlay, uiFx.load(std::memory_order_relaxed));
}

static void publishFrameStats(const FrameStats &stats, uint8_t fxSlot) {
    frameRenderUs.store(stats.renderUs(), std::memory_order_relaxed);
    frameShowUs.store(stats.showUs(), std::memory_order_relaxed);
    framePeriodUs.store(stats.frameUs(), std::memory_order_relaxed);
    frameRenderPeakUs.store(stats.renderPeakUs(), std::memory_order_relaxed);
    if (fxSlot < FX_COUNT)
        fxRenderUs[fxSlot].store(stats.renderUsFx(fxSlot), std::memory_order_relaxed);
}

void setup() {
    // safeBootCheck() first. On power-on / SW / brownout boots it is a single
    // esp_reset_reason() call, so it does not delay the blank below in the
    // rail-collapse case (brownout is not counted). It must precede the LED
    // driver: a panic inside FastLED init would otherwise reset the chip before
    // the crash counter is incremented, and the OTA rollback it exists for
    // could never fire.
    Serial.begin(115200);
    safeBootCheck();

    // Then blank the strip before any further NVS access: WS2812B latches its
    // last frame, so an unexpected reset while the strip was bright leaves it
    // drawing peak current until we do this.
    FastLED.addLeds<WS2812B, LED_PIN, LED_COLOR_ORDER>(leds, NUM_LEDS);
    FastLED.setMaxPowerInVoltsAndMilliamps(PSU_VOLTS, PSU_MAX_MA);
    FastLED.clear(true);

#if COLOR_TEST
    // Strip MUST show solid RED. Green/blue → wrong LED_COLOR_ORDER in config.h.
    // Runs at FastLED's default scale: the boot scale below would keep it dark.
    fill_solid(leds, NUM_LEDS, CRGB(255, 0, 0));
    FastLED.show(); delay(1000); FastLED.clear(true);
#endif
    FastLED.setBrightness(BRIGHT_RAW_BOOT);   // keeps FastLED in step with appliedRaw's initial value

    std::fill(std::begin(windDir),    std::end(windDir),    0.0f);
    std::fill(std::begin(windTarget), std::end(windTarget), 0.0f);

    loadSettings();   // loads NVS → builds palette

    BaseType_t ok = xTaskCreatePinnedToCore(
        [](void *) {
            // Register with task watchdog so the WDT catches a hung LED loop.
            if (esp_task_wdt_add(NULL) != ESP_OK)
                LOG_WARN("TWDT add failed — LED task not watchdog-monitored");
            FrameStats stats;
            for (;;) {
                const uint8_t  slotBefore = renderedFxSlot();
                const uint32_t start = micros();
                updateWind();
                fireEffect();
                const uint32_t rendered = micros();
                FastLED.show();
                const uint32_t shown = micros();
                // Core 1 can change the mode between the read above and the one
                // inside fireEffect(). Such a frame counts toward no effect: one
                // wrong sample would sit in the average of an effect that is no
                // longer drawing, with nothing to wash it out.
                const uint8_t fxSlot = (renderedFxSlot() == slotBefore) ? slotBefore : FRAME_FX_NONE;
                stats.add(fxSlot, start, rendered, shown);
                publishFrameStats(stats, fxSlot);
                esp_task_wdt_reset();
                vTaskDelay(pdMS_TO_TICKS(1));
            }
        },
        "LEDTask", LEDTASK_STACK_BYTES, NULL, 1, &ledTaskHandle, 0   // pinned to Core 0
    );
    if (ok != pdPASS) {
        // Do NOT call markBootSuccess() here — the firmware didn't fully initialise.
        // abort() rather than ESP.restart(): safeBootCheck() counts only panic and
        // watchdog resets, so an image that consistently fails LEDTask creation
        // (heap exhaustion) must reset as a panic to reach the three-crash rollback.
        LOG_ERROR("LEDTask creation failed (heap?) — aborting so the boot-loop counter sees it");
        abort();
    }
    
    startNetwork(); // joins WiFi → starts web server (non-blocking)
    isBooting.store(false, std::memory_order_relaxed);
    // markBootSuccess() is deliberately NOT called here: serviceNetwork() calls
    // it once uptime passes BOOT_STABLE_MS, so a crash in the first handlers,
    // the UpdChk TLS fetch or the first MQTT connect still counts toward rollback.

    // LEDTask has rendered only the boot bar so far: the fire and the other effect
    // renderers have not run yet, so this is a floor, not the peak. /debug reports
    // the live watermark (led_stack_free); a shrinking value across framework
    // upgrades is the early warning before a stack overflow.
    LOG_INFO("LEDTask stack watermark: %u bytes free of %u",
             (unsigned)uxTaskGetStackHighWaterMark(ledTaskHandle), LEDTASK_STACK_BYTES);
}

void loop() {
    serviceNetwork();
    vTaskDelay(pdMS_TO_TICKS(10));   // yield Core 1
}
