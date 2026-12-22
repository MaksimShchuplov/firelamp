#pragma once
#include <atomic>
#include <FastLED.h>
#include <WebServer.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include "config.h"

// ---- LED buffers -----------------------------------------------------------
// leds[] is the render buffer: LEDTask only, and it must persist between frames
// because every renderer blends into it. ledsOut[] is the array registered with
// FastLED, a copy LEDTask makes of each finished frame, so that the next one
// can be rendered while ShowTask sends it (lava, aurora, fireflies; every other
// frame LEDTask sends itself). Render code never writes ledsOut[]; Core 1 may
// read it for the power estimate.
extern CRGB    leds[NUM_LEDS];
extern CRGB    ledsOut[NUM_LEDS];
extern uint8_t heat[ROWS][COLUMNS];

// Double-buffered palette. buildHeatPalette() writes the inactive buffer then
// flips activePal with a seq_cst store; fireEffect() reads it with acquire, and
// that release/acquire pair is what makes the palette stores visible to Core 0
// before the new index is observed. fireEffect() snapshots activePal once per
// frame so a mid-frame flip cannot split palette reads, and buildHeatPalette()
// spaces flips PALETTE_FLIP_MIN_MS apart so two flips can never land in one.
extern CRGB                 heatPalette[2][256];
extern std::atomic<uint8_t> activePal;

// ---- Wind state ------------------------------------------------------------
// windDir, windTarget, lastWindChange are accessed exclusively from LEDTask (Core 0).
// Do NOT read or write them from Core 1 network handlers without a mutex.
extern float             windDir[ROWS];
extern float             windTarget[ROWS];
extern std::atomic<uint8_t> coolMax[ROWS];  // written Core 1 (recalcCooling), read Core 0
extern std::atomic<uint8_t> tongueCoolMax[ROWS];  // FX_FIRE_TONGUES' ceilings for the same draws; written Core 1 (recalcCooling), read Core 0
extern uint32_t          lastWindChange;  // LEDTask-only

// ---- Shared singletons -----------------------------------------------------
extern WebServer   server;
extern WiFiManager wm;
extern Preferences prefs;

// ---- UI parameters (std::atomic: written Core 1, read Core 0) -------------
// std::atomic<T> makes atomicity a language contract, not an ISA assumption.
// Changing a parameter's underlying type no longer silently breaks the
// cross-core contract the way volatile + "trust the ISA" would.
extern std::atomic<uint8_t>  uiBright;
extern std::atomic<uint8_t>  uiContrast;
extern std::atomic<uint8_t>  uiCooling;
extern std::atomic<uint8_t>  uiSparking;
extern std::atomic<uint8_t>  uiBlend;
extern std::atomic<uint8_t>  uiTheme;
extern std::atomic<uint8_t>  uiFx;       // 0 .. FX_COUNT-1: FX_FIRE, FX_LAVA, FX_AURORA, FX_FIREFLIES, FX_FIRE_TONGUES
// The brightness an MQTT / Home Assistant "ON" restores: the last non-zero
// brightness from any source (web, MQTT, preset, Reset), kept in NVS as
// "bright_on" so it survives a reboot. Core 1 only, hence not atomic.
extern uint8_t               lastOnBright;
extern std::atomic<uint8_t>  appliedRaw;
extern std::atomic<uint32_t> currentPowerMw;  // milliwatts
extern std::atomic<bool>     updatePending;

// ---- NVS deferred-write state (Core 1 only) ------------------------------------
// prefsDirty/prefsTouch are written by markDirty() (Core 1 HTTP handlers) and
// read/written in serviceNetwork() (Core 1). Kept atomic for the release/acquire
// pairing in markDirty() that publishes prefsTouch before prefsDirty.
extern std::atomic<bool>     prefsDirty;
extern std::atomic<uint32_t> prefsTouch;
// Written from WiFi event callback (Core 0 WiFi task) and read/written from
// serviceNetwork (Core 1). Must be atomic to avoid a formal data race on LX7.
extern std::atomic<uint32_t> wifiRetryAt;

// Marks NVS dirty and resets the debounce timer. Call from Core 1 only.
// prefsTouch is stored first (relaxed), then prefsDirty with release ordering so
// serviceNetwork()'s acquire load of prefsDirty guarantees a consistent timestamp.
// Every parameter change (web, MQTT, preset, Reset) ends here, so this is also
// where a non-zero brightness becomes the MQTT "ON" restore point at once.
inline void markDirty() {
    const uint8_t b = uiBright.load(std::memory_order_relaxed);
    if (b > 0) lastOnBright = b;
    prefsTouch.store(millis(), std::memory_order_relaxed);
    prefsDirty.store(true, std::memory_order_release);
}
extern std::atomic<uint32_t> lastPowerCalc;  // written Core 0 (fireEffect) + Core 1 (handlers)
extern std::atomic<bool>     isBooting;      // true while WiFi is connecting
extern std::atomic<bool>     isUpdating;     // true while OTA firmware is streaming to flash
extern std::atomic<bool>     isBlanking;     // render path: push a black frame before a self-restart
extern std::atomic<bool>     stripBlanked;   // LEDTask's answer: black frames are on the strip (see blankStripForRestart)
extern std::atomic<uint8_t>  otaProgress;    // 0-100 during OTA download

// ---- Frame timing (written Core 0 by LEDTask, read Core 1 by /debug) --------
// Microseconds; see frame_stats.h. Relaxed order throughout: each is a separate
// statistic for display, nothing is published through them, and no decision
// depends on two of them belonging to the same frame.
extern std::atomic<uint32_t> frameRenderUs;          // updateWind() + fireEffect(), moving average
extern std::atomic<uint32_t> frameShowUs;            // FastLED.show(), timed by the task that makes the call, moving average
extern std::atomic<uint32_t> framePeriodUs;          // start of one show to the start of the next, moving average
extern std::atomic<uint32_t> frameRenderPeakUs;      // slowest render in the last FRAME_PEAK_WINDOW..2x frames
extern std::atomic<uint32_t> fxRenderUs[FX_COUNT];   // render average per effect; 0 until that effect has drawn a frame

// ---- Task handles ----------------------------------------------------------
extern TaskHandle_t ledTaskHandle;   // set in setup(); used for stack watermark queries
extern TaskHandle_t showTaskHandle;  // likewise; LEDTask also notifies it with each overlapped frame
// Consecutive crashes that led to THIS boot. Written once by safeBootCheck() on
// Core 1 before any reader exists; read by /info. A RAM copy is needed because
// markBootSuccess() zeroes the NVS counter once the firmware proves stable.
extern uint32_t bootCrashCount;
// Set by reportCrashDump() in setup(), before any reader exists; constant after.
extern bool     bootAfterRollback;   // this image was restored by a crash-loop rollback (/info "rolled_back")
extern uint32_t rolledBackBuild;     // build_n of the image last rolled back from, never offered again; 0 = none

// ---- Structured logging ----------------------------------------------------
// All log output includes a millisecond timestamp so serial captures are
// trivially grep-able for [ERROR] / [WARN] even without an RTC.
// logAppend() also writes to an in-memory ring buffer readable via GET /log.
#define LOG_BUF_LINES 30
#define LOG_BUF_WIDTH 192
extern char        logBuf[LOG_BUF_LINES][LOG_BUF_WIDTH];
extern int         logHead;
extern portMUX_TYPE logMux;
void logAppend(const char *line);

#define LOG_ERROR(fmt, ...) do { char _lb[LOG_BUF_WIDTH]; snprintf(_lb, sizeof(_lb), "[ERROR] %7lums " fmt, (unsigned long)millis(), ##__VA_ARGS__); Serial.println(_lb); logAppend(_lb); } while(0)
#define LOG_WARN(fmt, ...)  do { char _lb[LOG_BUF_WIDTH]; snprintf(_lb, sizeof(_lb), "[WARN]  %7lums " fmt, (unsigned long)millis(), ##__VA_ARGS__); Serial.println(_lb); logAppend(_lb); } while(0)
#define LOG_INFO(fmt, ...)  do { char _lb[LOG_BUF_WIDTH]; snprintf(_lb, sizeof(_lb), "[INFO]  %7lums " fmt, (unsigned long)millis(), ##__VA_ARGS__); Serial.println(_lb); logAppend(_lb); } while(0)

// ---- Function declarations (implemented across modules) --------------------
void buildHeatPalette();
void applyBrightness();
void setBright(int v);
void recalcCooling();
void updatePowerCalc();
void fireEffect();
void lavaEffect();   // lava.cpp — Core 0 only, called from fireEffect()
void auroraEffect(); // aurora.cpp — Core 0 only, called from fireEffect()
void firefliesEffect(); // fireflies.cpp — Core 0 only, called from fireEffect()
// fire_tongues.cpp — Core 0 only, called from fireEffect(). Advances FX_FIRE_TONGUES
// one frame and returns its heat field for fireEffect() to draw.
const uint8_t (*fireTonguesStep(const uint8_t coolSnap[ROWS], uint8_t sparking))[COLUMNS];
void updateWind();
// Drives the strip dark and returns once BLANK_ACK_FRAMES black frames have
// been sent to it (or after BLANK_TIMEOUT_MS). Call before any self-restart: WS2812B latches its last
// frame, so restarting while the OTA bar is lit holds all 800 LEDs near
// white-hot across the whole bootloader window. Core 1 only.
void blankStripForRestart();

void safeBootCheck();
void reportCrashDump();
void markBootSuccess();

void loadSettings();
void startNetwork();
void serviceNetwork();

