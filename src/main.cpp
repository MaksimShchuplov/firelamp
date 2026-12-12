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
CRGB     ledsOut[NUM_LEDS];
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
TaskHandle_t showTaskHandle = NULL;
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
std::atomic<bool>    stripBlanked{false};
std::atomic<uint8_t> otaProgress{0};

// =============================================================================
//  LED TASKS  (both pinned to Core 0)
// =============================================================================

// LEDTask renders into leds[]; ShowTask sends ledsOut[]. FastLED.show() blocks
// for the ~24 ms the strip takes, and in its own task that time is free for
// LEDTask to render the next frame. ShowTask has the higher priority and the
// same core, so LEDTask runs only while ShowTask is blocked: waiting for a
// frame, or inside the driver waiting for the transmission to end.
//
// The hand-off variables are plain on purpose. Each has one writer, and its
// reader runs only after the notification or the semaphore that follows the
// write; none is touched from Core 1.
static SemaphoreHandle_t s_showDone;      // given by ShowTask after each frame
static uint8_t           s_showScale;     // LEDTask → ShowTask: the frame's brightness scale
static bool              s_showLatchGap;  // LEDTask → ShowTask: the previous frame was overlapped, this one may follow its show at once
static uint32_t          s_showStartUs;   // ShowTask → LEDTask: micros() around FastLED.show()
static uint32_t          s_showEndUs;

// After setup() this is the only code that calls into FastLED, so a frame's
// brightness scale travels with it instead of going through setBrightness().
// No setDither(): show() turns dithering off whenever FastLED's measured rate is
// under 100 FPS, and one data line for 800 LEDs tops out near 40.
static void showTask(void *) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        // Only after an overlapped frame, whose successor can be ready the
        // moment its show ends. Any other frame comes after LEDTask's tick
        // delay and its render, as it did before there was an overlap, and
        // must not be held here: a fire frame pushed past the next tick lasts
        // 1 ms longer, a slower fire.
        if (s_showLatchGap)
            while (micros() - s_showEndUs < STRIP_LATCH_US) {}
        const uint8_t scale = s_showScale;
        s_showStartUs = micros();
        FastLED.show(scale);
        s_showEndUs = micros();
        xSemaphoreGive(s_showDone);
    }
}

// No timeout: LEDTask is the task the watchdog monitors, and a transmission
// that never ends must leave it blocked here so the watchdog resets the chip.
static void awaitShow(FrameStats &stats) {
    xSemaphoreTake(s_showDone, portMAX_DELAY);
    stats.addShow(s_showStartUs, s_showEndUs);
}

static bool stripIsDark() {
    for (const CRGB &c : ledsOut)
        if (c.r | c.g | c.b) return false;
    return true;
}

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

static void ledTask(void *) {
    // Register with task watchdog so the WDT catches a hung LED loop.
    if (esp_task_wdt_add(NULL) != ESP_OK)
        LOG_WARN("TWDT add failed — LED task not watchdog-monitored");
    FrameStats stats;
    bool    showing = false;   // ShowTask has a frame that awaitShow() has not collected yet
    uint8_t blackRun = 0;      // black frames sent completely, in a row (blackFrameRun())
    for (;;) {
        const uint8_t  slotBefore = renderedFxSlot();
        const uint32_t start = micros();
        updateWind();
        fireEffect();
        const uint32_t rendered = micros();
        // Core 1 can change the mode between the read above and the one
        // inside fireEffect(). Such a frame counts toward no effect: one
        // wrong sample would sit in the average of an effect that is no
        // longer drawing, with nothing to wash it out. It is also shown
        // without overlap, which is right for whatever was drawn.
        const uint8_t fxSlot = (renderedFxSlot() == slotBefore) ? slotBefore : FRAME_FX_NONE;
        stats.addRender(fxSlot, start, rendered);

        // ledsOut[] is ShowTask's until its frame is out. A copy, not leds[]
        // itself: by then the next frame is being blended into leds[].
        if (showing) awaitShow(stats);
        memcpy(ledsOut, leds, sizeof(ledsOut));
        s_showScale = appliedRaw.load(std::memory_order_relaxed);
        s_showLatchGap = showing;
        xTaskNotifyGive(showTaskHandle);
        showing = frameOverlapsShow(fxSlot);
        bool sentBlack = false;
        if (!showing) {
            awaitShow(stats);
            // Judged by what was sent, so it cannot be wrong about a frame
            // rendered just before the request; the flag only spares the scan
            // on other frames.
            sentBlack = isBlanking.load(std::memory_order_relaxed) && stripIsDark();
        }
        blackRun = blackFrameRun(blackRun, sentBlack);
        // The acknowledgement blankStripForRestart() waits for.
        if (blackRun >= BLANK_ACK_FRAMES) stripBlanked.store(true);
        publishFrameStats(stats, fxSlot);
        esp_task_wdt_reset();
        // Also on the overlap path, where it costs nothing: the next render
        // and this delay both fit inside the transmission.
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

// =============================================================================
//  SETUP / LOOP
// =============================================================================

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
    // This first show, on Core 1, is also where the driver allocates its RMT
    // interrupt, which therefore stays on Core 1 whichever task shows later.
    FastLED.addLeds<WS2812B, LED_PIN, LED_COLOR_ORDER>(ledsOut, NUM_LEDS);
    FastLED.setMaxPowerInVoltsAndMilliamps(PSU_VOLTS, PSU_MAX_MA);
    FastLED.clear(true);

#if COLOR_TEST
    // Strip MUST show solid RED. Green/blue → wrong LED_COLOR_ORDER in config.h.
    // Runs at FastLED's default scale: the boot scale below would keep it dark.
    fill_solid(ledsOut, NUM_LEDS, CRGB(255, 0, 0));
    FastLED.show(); delay(1000); FastLED.clear(true);
#endif
    FastLED.setBrightness(BRIGHT_RAW_BOOT);   // keeps FastLED in step with appliedRaw's initial value

    std::fill(std::begin(windDir),    std::end(windDir),    0.0f);
    std::fill(std::begin(windTarget), std::end(windTarget), 0.0f);

    loadSettings();   // loads NVS → builds palette

    // ShowTask first: LEDTask notifies it from its first frame on.
    s_showDone = xSemaphoreCreateBinary();
    const bool ok = s_showDone
        && xTaskCreatePinnedToCore(showTask, "ShowTask", SHOWTASK_STACK_BYTES, NULL,
                                   SHOWTASK_PRIORITY, &showTaskHandle, 0) == pdPASS
        && xTaskCreatePinnedToCore(ledTask, "LEDTask", LEDTASK_STACK_BYTES, NULL,
                                   LEDTASK_PRIORITY, &ledTaskHandle, 0) == pdPASS;
    if (!ok) {
        // Do NOT call markBootSuccess() here — the firmware didn't fully initialise.
        // abort() rather than ESP.restart(): safeBootCheck() counts only panic and
        // watchdog resets, so an image that consistently fails LED task creation
        // (heap exhaustion) must reset as a panic to reach the three-crash rollback.
        LOG_ERROR("LED task creation failed (heap?) — aborting so the boot-loop counter sees it");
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
    // ShowTask has no such caveat: every frame takes the same path through FastLED.
    LOG_INFO("ShowTask stack watermark: %u bytes free of %u",
             (unsigned)uxTaskGetStackHighWaterMark(showTaskHandle), SHOWTASK_STACK_BYTES);
}

void loop() {
    serviceNetwork();
    vTaskDelay(pdMS_TO_TICKS(10));   // yield Core 1
}
