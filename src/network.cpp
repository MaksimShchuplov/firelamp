#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include "globals.h"
#include "net_helpers.h"
#include "mqtt.h"

void loadSettings() {
    // The Gemini integration was removed; erase the API key it left in NVS so
    // the secret does not linger in flash. A read-only begin() fails (with a
    // harmless log line) when the namespace no longer exists.
    {
        Preferences g;
        if (g.begin("gemini", true)) {
            g.end();
            if (g.begin("gemini", false)) { g.clear(); g.end(); }
        }
    }
    prefs.begin("lamp", false);
    // "bright2": key renamed from "bright" after gamma curve change to force
    // NVS re-read on existing devices; keep as-is to preserve field settings.
    uiBright   = prefs.getUChar("bright2",  BRIGHT_DEFAULT);
    uiContrast = prefs.getUChar("contrast", CONTRAST_DEFAULT);
    uiCooling  = prefs.getUChar("cooling",  COOLING_DEFAULT);
    uiSparking = prefs.getUChar("sparking", SPARKING_DEFAULT);
    uiBlend    = prefs.getUChar("blend",    BLEND_DEFAULT);
    uiTheme    = prefs.getUChar("theme",    THEME_DEFAULT);
    uiFx       = prefs.getUChar("fx",       FX_DEFAULT);
    // Sanity-clamp in case NVS held out-of-range bytes from a corrupt write
    // or a downgrade from a future firmware with wider parameter ranges.
    uiBright   = (uint8_t)constrain((int)uiBright,   BRIGHT_MIN,   BRIGHT_MAX);
    uiContrast = (uint8_t)constrain((int)uiContrast, CONTRAST_MIN, CONTRAST_MAX);
    uiCooling  = (uint8_t)constrain((int)uiCooling,  COOLING_MIN,  COOLING_MAX);
    uiSparking = (uint8_t)constrain((int)uiSparking, SPARKING_MIN, SPARKING_MAX);
    uiBlend    = (uint8_t)constrain((int)uiBlend,    BLEND_MIN,    BLEND_MAX);
    uiTheme    = (uint8_t)constrain((int)uiTheme,    0,            THEME_COUNT - 1);
    uiFx       = (uint8_t)constrain((int)uiFx,       0,            FX_COUNT - 1);
    // A saved brightness of 0 (switched off) must not become the ON restore
    // point; before the first flush the key is absent and ON gives the default.
    lastOnBright = uiBright > 0 ? (uint8_t)uiBright
                 : (uint8_t)constrain((int)prefs.getUChar("bright_on", BRIGHT_DEFAULT), 1, BRIGHT_MAX);
    applyBrightness();
    buildHeatPalette();
    recalcCooling();
}

// One-shot: mDNS and the version-check task must come up on whichever path
// first establishes the link — autoConnect() at boot, or serviceNetwork()'s
// reconnect after the AP was down during boot. Both call sites are Core 1, so
// the latch needs no synchronisation. Not driven from the WiFi event handler:
// that runs on the arduino_events task with a small stack, and MDNS.begin()
// allocates and spawns a task.
static void startNetServices() {
    static bool up = false;
    if (up) return;
    up = true;
    LOG_INFO("UI: http://%s.local  |  http://%s", MDNS_NAME, WiFi.localIP().toString().c_str());
    if (MDNS.begin(MDNS_NAME)) MDNS.addService("http", "tcp", 80);
    else                       LOG_WARN("mDNS start failed — firelamp.local will not resolve");
    startAutoUpdateTask();
}

void startNetwork() {
    initMqtt();

    WiFi.setHostname(MDNS_NAME);
    WiFi.setSleep(false);

    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
        // Only fast-path the FIRST drop after a successful association. The
        // driver posts this same event for the failures of our own retries, so
        // zeroing unconditionally makes the WIFI_RETRY_MS guard always true and
        // serviceNetwork() re-fires WiFi.reconnect() every ~10 ms loop pass.
        // Touched only from the arduino_events task, so a plain static is correct.
        static bool wasConnected = false;
        if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            if (wasConnected) { wasConnected = false; wifiRetryAt = 0; }
            LOG_WARN("WiFi disconnected (reason %d)", info.wifi_sta_disconnected.reason);
        } else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            wasConnected = true;
            LOG_INFO("WiFi connected — IP %s  RSSI %d dBm",
                     WiFi.localIP().toString().c_str(), WiFi.RSSI());
        }
    });

    // While the config portal is open the boot bar would otherwise run for the
    // whole portal timeout: the bar masks the STA join, and a beaconing AP is
    // not one. Run the fire instead.
    wm.setAPCallback([](WiFiManager *) {
        isBooting.store(false, std::memory_order_relaxed);
        LOG_WARN("config portal open — fire running");
    });
    // WiFiManager's own portal OTA restarts without passing through our
    // handlers; blank the strip there too (see blankStripForRestart).
    wm.setPreOtaUpdateCallback(blankStripForRestart);

    wm.setConnectTimeout(10);
    wm.setConfigPortalTimeout(WIFI_PORTAL_TIMEOUT_S);
    wm.setConnectRetries(2);

    const bool joined = wm.autoConnect(WIFI_PORTAL_SSID);
    // The pre-OTA callback above blanks the strip for a restart that a successful
    // portal upload performs before this line. A failed or aborted upload (wrong
    // file, dropped link) never restarts, and nothing else clears the flag, so
    // without this the lamp would stay dark for the rest of the boot.
    isBlanking.store(false, std::memory_order_relaxed);
    if (joined) {
        startNetServices();
    } else {
        LOG_WARN("WiFi not configured — connect to \"%s\"", WIFI_PORTAL_SSID);
    }

    registerBasicHandlers();
    registerPresetHandlers();
    registerOtaHandlers();
    registerMqttHandlers();
    registerFlashHandlers();
    registerPwaHandlers();
    server.onNotFound([]() { server.send(404, "text/plain", "404"); });
    static const char *hdrs[] = {"X-Requested-With"};
    server.collectHeaders(hdrs, 1);
    server.begin();
}

void serviceNetwork() {
    server.handleClient();

    if (prefsDirty.load(std::memory_order_acquire) && millis() - prefsTouch.load(std::memory_order_relaxed) > NVS_COMMIT_DELAY_MS) {
        static uint8_t nvsFails = 0;
        if (flushPrefs()) {
            prefsDirty.store(false, std::memory_order_relaxed);
            nvsFails = 0;
        } else if (++nvsFails >= NVS_WRITE_MAX_RETRIES) {
            // Degraded flash: stop hammering it every NVS_COMMIT_DELAY_MS forever.
            // The next markDirty() re-arms a fresh round of retries.
            LOG_ERROR("NVS write failed %d times — giving up until next change", NVS_WRITE_MAX_RETRIES);
            prefsDirty.store(false, std::memory_order_relaxed);
            nvsFails = 0;
        } else {
            LOG_ERROR("NVS write failed — will retry in %d ms", NVS_COMMIT_DELAY_MS);
            prefsTouch.store(millis(), std::memory_order_relaxed);
        }
    }

    serviceMqtt();

    // Crash counter stays armed until the firmware has run long enough to have
    // exercised its risky first-minute paths (see BOOT_STABLE_MS).
    static bool bootMarked = false;
    if (!bootMarked && millis() > BOOT_STABLE_MS) {
        bootMarked = true;
        markBootSuccess();
    }

    // Refresh per-row cooling caps periodically so they vary over time rather than
    // staying frozen at the single random sample taken on the last parameter change.
    static uint32_t lastCoolRecalc = 0;
    if (millis() - lastCoolRecalc > COOLING_RECALC_INTERVAL_MS) {
        recalcCooling();
        lastCoolRecalc = millis();
    }

    if (WiFi.status() == WL_CONNECTED) {
        startNetServices();                       // no-op after the first call
    } else if (millis() - wifiRetryAt > WIFI_RETRY_MS) {
        wifiRetryAt = millis();
        WiFi.reconnect();
    }
}
