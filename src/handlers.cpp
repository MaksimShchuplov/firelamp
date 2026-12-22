#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include "globals.h"
#include "text_utils.h"
#include "frame_stats.h"
#include "net_helpers.h"
#include "page.h"
#include "mqtt.h"
#include "params.h"

// The AP address counts only while the AP is up. The lamp's own server is
// stopped while WiFiManager's portal runs, so nothing is known to be served
// there; it is accepted so that a route that ever is does not lock anyone out
// (an address literal cannot be a rebound name).
bool hostIsLamp() {
    // Not server.hostHeader(): the core never clears that one, so a request
    // without a Host was judged by the one before it. Collected headers are
    // reset for every request (collectHeaders(), network.cpp); absent is "",
    // which isLampHost() refuses.
    const String host = server.header("Host");
    const bool apUp = (WiFi.getMode() & WIFI_MODE_AP) != 0;
    if (isLampHost(host.c_str(), MDNS_NAME, WiFi.localIP().toString().c_str(),
                   apUp ? WiFi.softAPIP().toString().c_str() : ""))
        return true;
    // Once per boot: the name that was refused is what the owner needs when a
    // router name (firelamp.lan) stops working, and a hostile page must not be
    // able to push everything else out of the 30-line log.
    static bool logged = false;
    if (!logged) {
        logged = true;
        LOG_WARN("refused a request for Host \"%.64s\" — only %s.local, %s and the lamp's IP are served",
                 host.c_str(), MDNS_NAME, MDNS_NAME);
    }
    return false;
}

bool requireLampHost() {
    if (hostIsLamp()) return true;
    server.send(403, "text/plain", "Forbidden: open the lamp as http://" MDNS_NAME ".local or by its IP address");
    return false;
}

// Opened by a router name (firelamp.lan) a page would load and every change
// would get 403. Send the browser to the lamp's IP instead: a redirect to
// another origin gives a rebound page nothing it can read. A client that sends
// no Host would send none to the IP either, and be redirected for ever.
bool redirectedToLampIp(const char *path) {
    if (server.header("Host").isEmpty() || hostIsLamp() || WiFi.status() != WL_CONNECTED) return false;
    server.sendHeader("Location", "http://" + WiFi.localIP().toString() + path);
    server.send(302, "text/plain", "");
    return true;
}

// See net_helpers.h: the header stops cross-site pages, the Host check stops
// DNS rebinding.
bool isWebRequest() {
    if (server.header("X-Requested-With") != "firelamp") {
        server.send(403, "text/plain", "Forbidden");
        return false;
    }
    return requireLampHost();
}

bool parseIntArg(const char *name, int lo, int hi, int &out) {
    if (!server.hasArg(name)) return false;
    const String &s = server.arg(name);
    if (s.isEmpty()) return false;
    // Require the string to be exactly [-]digit+ so that inputs like
    // '12abc', '--5', or '0x10' are rejected rather than silently coerced
    // by toInt()'s first-valid-prefix behaviour.
    unsigned i = (s[0] == '-') ? 1 : 0;
    if (i >= s.length()) return false;  // lone '-' with no digits
    for (; i < s.length(); i++)
        if (!isdigit((unsigned char)s[i])) return false;
    long v = s.toInt();
    if (v < lo || v > hi) return false;
    out = (int)v;
    return true;
}

void formatState(char *buf, size_t len) {
    snprintf(buf, len,
             "{\"b\":%d,\"c\":%d,\"co\":%d,\"sp\":%d,\"w\":%.1f,\"bl\":%d,\"th\":%d,\"fx\":%d,\"upd\":%d}",
             (int)uiBright, (int)uiContrast, (int)uiCooling, (int)uiSparking,
             (float)currentPowerMw / 1000.0f, (int)uiBlend, (int)uiTheme, (int)uiFx, updatePending ? 1 : 0);
}

void sendVal() {
    char j[96];
    formatState(j, sizeof(j));
    server.send(200, "application/json", j);
    mqttPublishState();
}

// Uses the always-open global prefs handle (opened in loadSettings(), which
// setup() calls before startNetwork()).
bool flushPrefs() {
    bool ok = true;
    for (size_t i = 0; i < PARAM_COUNT; i++)
        ok &= (prefs.putUChar(PARAMS[i].nvsKey, *PARAMS[i].value) != 0);
    ok &= (prefs.putUChar("bright_on", lastOnBright) != 0);
    return ok;
}

// =============================================================================
//  HTTP HANDLERS
// =============================================================================

static void sendInvalid() { server.send(400, "application/json", "{\"error\":\"invalid\"}"); }

// Shared body for setc/setco/setsp/setbl/settheme: validate → change-check → side-effect → dirty → respond.
static bool applySimpleParam(int lo, int hi, std::atomic<uint8_t> &param, void (*onChanged)() = nullptr) {
    if (!isWebRequest()) return false;
    int v;
    if (!parseIntArg("v", lo, hi, v)) { sendInvalid(); return false; }
    if (param.load(std::memory_order_relaxed) != (uint8_t)v) {
        param.store((uint8_t)v, std::memory_order_relaxed);
        if (onChanged) onChanged();
        markDirty();
    }
    updatePowerCalc(); sendVal();
    return true;
}

static void handleRoot() {
    if (redirectedToLampIp("/")) return;
    server.sendHeader("X-Content-Type-Options", "nosniff");
    server.sendHeader("X-Frame-Options", "SAMEORIGIN");
    server.sendHeader("Referrer-Policy", "no-referrer");
    server.sendHeader("Content-Security-Policy",
        "default-src 'self'; style-src 'self' 'unsafe-inline'; script-src 'self' 'unsafe-inline'; object-src 'none'; base-uri 'self'");
    // Carries the live parameters and the ?v= of the assets it needs, so it is
    // never reused from cache: after an OTA it must name the new bundle.
    server.sendHeader("Cache-Control", "no-cache");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "text/html", "");
    server.sendContent_P(PAGE);
    char init[256];
    // Un-hide first (see link_assets() in build_page.py): if app.js failed to
    // load, applyBright() throws, and the page should still show with HTML defaults.
    snprintf(init, sizeof(init), "<script>document.documentElement.classList.remove('ld');applyBright(%d);applyContrast(%d);applyCooling(%d);applySparking(%d);applyBlend(%d);applyTheme(%d);applyEffect(%d);</script>",
             (int)uiBright, (int)uiContrast, (int)uiCooling, (int)uiSparking,
             (int)uiBlend, (int)uiTheme, (int)uiFx);
    server.sendContent(init);
    server.sendContent("");
}

// The CSS/JS bundles are gzipped at build time. Every browser the UI targets
// sends Accept-Encoding: gzip, so there is no plaintext copy to keep in flash.
// PAGE names each as /app.*?v=<its content hash>; only that exact URL may be
// cached for good. Any other ?v= (a page from before an OTA) gets the current
// bytes uncached, so they are never stored under an old version's key.
static void sendGzAsset(const char *type, const char *ver, const uint8_t *gz, size_t len) {
    const bool current = server.arg("v") == ver;
    server.sendHeader("Cache-Control", current ? "public, max-age=31536000, immutable" : "no-cache");
    server.sendHeader("Content-Encoding", "gzip");
    server.sendHeader("X-Content-Type-Options", "nosniff");
    server.send_P(200, type, reinterpret_cast<PGM_P>(gz), len);
}

static void handleAppCss() { sendGzAsset("text/css", UI_CSS_VER, APP_CSS_GZ, sizeof(APP_CSS_GZ)); }
static void handleAppJs()  { sendGzAsset("application/javascript", UI_JS_VER, APP_JS_GZ, sizeof(APP_JS_GZ)); }

static void handleSetB() {
    if (!isWebRequest()) return;
    int v;
    if (!parseIntArg("v", BRIGHT_MIN, BRIGHT_MAX, v)) { sendInvalid(); return; }
    setBright(v); updatePowerCalc();
    sendVal();
}

static void handleSetC()     { applySimpleParam(CONTRAST_MIN, CONTRAST_MAX,   uiContrast, buildHeatPalette); }
static void handleSetCo()    { applySimpleParam(COOLING_MIN,  COOLING_MAX,    uiCooling,  recalcCooling); }
static void handleSetSp()    { applySimpleParam(SPARKING_MIN, SPARKING_MAX,   uiSparking); }
static void handleSetBl()    { applySimpleParam(BLEND_MIN,    BLEND_MAX,      uiBlend); }
static void handleSetTheme() { applySimpleParam(0,            THEME_COUNT-1,  uiTheme,    buildHeatPalette); }
static void handleSetFx()    { applySimpleParam(0,            FX_COUNT-1,     uiFx); }

static void handleReset() {
    if (!isWebRequest()) return;
    uiBright = BRIGHT_DEFAULT; uiContrast = CONTRAST_DEFAULT;
    uiCooling = COOLING_DEFAULT; uiSparking = SPARKING_DEFAULT;
    uiBlend = BLEND_DEFAULT; uiTheme = THEME_DEFAULT; uiFx = FX_DEFAULT;
    buildHeatPalette(); recalcCooling();
    markDirty();
    updatePowerCalc(); sendVal();
}

// Why the last boot happened, and how many consecutive crashes led to it (the
// RAM copy safeBootCheck() takes before markBootSuccess() zeroes NVS). Exposed
// because a lamp that reset unexpectedly is otherwise undiagnosable after the
// fact — the /log ring buffer lives in RAM and does not survive the very reset
// you want to explain.
static const char *resetReasonName() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:  return "poweron";
        case ESP_RST_SW:       return "sw";       // ESP.restart(), e.g. after OTA
        case ESP_RST_PANIC:    return "panic";
        case ESP_RST_INT_WDT:  return "int_wdt";
        case ESP_RST_TASK_WDT: return "task_wdt";
        case ESP_RST_WDT:      return "wdt";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_DEEPSLEEP:return "deepsleep";
        case ESP_RST_EXT:      return "ext";
        default:               return "unknown";
    }
}

static void handleInfo() {
    if (!requireLampHost()) return;
    char j[512];
    String ip = WiFi.localIP().toString();
    uint32_t watermark = ledTaskHandle ? uxTaskGetStackHighWaterMark(ledTaskHandle) : 0;
    const uint32_t fps10 = fpsTenths(framePeriodUs.load(std::memory_order_relaxed));
    snprintf(j, sizeof(j),
             "{\"flash_mb\":%u,\"free_heap\":%u,\"min_heap\":%u,"
             "\"rssi_dbm\":%d,\"uptime_s\":%lu,\"ip\":\"%s\","
             "\"led_stack_free\":%lu,\"reset\":\"%s\",\"crashes\":%lu,\"rolled_back\":%s,"
             // Frame timing here too: /debug needs the CSRF header, which a phone
             // browser cannot send, and these are the numbers the owner checks.
             "\"fx\":%u,\"fps\":%lu.%lu,\"frame_us\":%lu,\"render_us\":%lu,\"show_us\":%lu,"
             // build_n: a rebuild of the same commit keeps the version, so the
             // UI needs it to tell the new image from the old one after an OTA.
             "\"version\":\"" FIRMWARE_VERSION "\",\"build_n\":%lu,\"build\":\"" __DATE__ " " __TIME__ "\"}",
             (unsigned)(ESP.getFlashChipSize() / (1024 * 1024)),
             (unsigned)ESP.getFreeHeap(),
             (unsigned)ESP.getMinFreeHeap(),
             (int)WiFi.RSSI(),
             (unsigned long)(millis() / 1000),
             ip.c_str(),
             (unsigned long)watermark,
             resetReasonName(), (unsigned long)bootCrashCount, bootAfterRollback ? "true" : "false",
             (unsigned)uiFx.load(std::memory_order_relaxed),
             (unsigned long)(fps10 / 10), (unsigned long)(fps10 % 10),
             (unsigned long)framePeriodUs.load(std::memory_order_relaxed),
             (unsigned long)frameRenderUs.load(std::memory_order_relaxed),
             (unsigned long)frameShowUs.load(std::memory_order_relaxed),
             (unsigned long)BUILD_N);
    server.send(200, "application/json", j);
}

static void handleDebug() {
    if (!isWebRequest()) return;
    char j[768];
    uint32_t watermark = ledTaskHandle ? uxTaskGetStackHighWaterMark(ledTaskHandle) : 0;
    uint32_t showFree  = showTaskHandle ? uxTaskGetStackHighWaterMark(showTaskHandle) : 0;
    String   ssid      = jsonEscape(WiFi.SSID());
    String   ip        = WiFi.localIP().toString();
    const uint32_t fps10 = fpsTenths(framePeriodUs.load(std::memory_order_relaxed));
    String   perFx;
    for (int fx = 0; fx < FX_COUNT; fx++) {
        if (fx) perFx += ',';
        perFx += String(fxRenderUs[fx].load(std::memory_order_relaxed));
    }
    snprintf(j, sizeof(j),
             "{\"uptime_s\":%lu,\"free_heap\":%u,\"min_heap\":%u,"
             // loop_stack_free: this handler runs on loopTask, the task that also
             // does the TLS for /checkupdate and /update on its 8 KB stack.
             "\"led_stack_free\":%lu,\"show_stack_free\":%lu,\"loop_stack_free\":%lu,\"task_count\":%u,"
             "\"rssi_dbm\":%d,\"ssid\":\"%s\",\"ip\":\"%s\","
             "\"b\":%d,\"c\":%d,\"co\":%d,\"sp\":%d,\"bl\":%d,\"th\":%d,\"fx\":%d,"
             "\"bright_raw\":%d,\"power_mw\":%lu,\"upd\":%d,"
             "\"render_us\":%lu,\"show_us\":%lu,\"frame_us\":%lu,\"fps\":%lu.%lu,"
             "\"render_peak_us\":%lu,\"render_us_fx\":[%s],"
             "\"version\":\"" FIRMWARE_VERSION "\"}",
             (unsigned long)(millis() / 1000),
             (unsigned)ESP.getFreeHeap(),
             (unsigned)ESP.getMinFreeHeap(),
             (unsigned long)watermark,
             (unsigned long)showFree,
             (unsigned long)uxTaskGetStackHighWaterMark(NULL),
             (unsigned)uxTaskGetNumberOfTasks(),
             (int)WiFi.RSSI(), ssid.c_str(), ip.c_str(),
             (int)uiBright, (int)uiContrast, (int)uiCooling,
             (int)uiSparking, (int)uiBlend, (int)uiTheme, (int)uiFx,
             (int)appliedRaw, (unsigned long)currentPowerMw,
             updatePending ? 1 : 0,
             (unsigned long)frameRenderUs.load(std::memory_order_relaxed),
             (unsigned long)frameShowUs.load(std::memory_order_relaxed),
             (unsigned long)framePeriodUs.load(std::memory_order_relaxed),
             (unsigned long)(fps10 / 10), (unsigned long)(fps10 % 10),
             (unsigned long)frameRenderPeakUs.load(std::memory_order_relaxed),
             perFx.c_str());
    server.send(200, "application/json", j);
}

static String htmlEscape(const char *s) {
    String r;
    for (; *s; s++) {
        if      (*s == '&')  r += F("&amp;");
        else if (*s == '<')  r += F("&lt;");
        else if (*s == '>')  r += F("&gt;");
        else if (*s == '"')  r += F("&quot;");
        else                 r += *s;
    }
    return r;
}

static void handleLog() {
    if (!requireLampHost()) return;
    static char snap[LOG_BUF_LINES][LOG_BUF_WIDTH];
    int  snapHead;
    portENTER_CRITICAL(&logMux);
    memcpy(snap, logBuf, sizeof(snap));
    snapHead = logHead;
    portEXIT_CRITICAL(&logMux);

    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    // Log lines carry UTF-8 (e.g. "—"); without a declared charset Safari
    // renders them as Windows-1251 mojibake.
    server.send(200, "text/html; charset=utf-8", "");
    server.sendContent(F("<!doctype html><meta charset=utf-8><meta name='viewport' content='width=device-width'>"
                   "<style>body{background:#111;color:#ccc;font:13px monospace;padding:8px}"
                   "pre{white-space:pre-wrap;word-break:break-all}</style><pre>"));
                   
    for (int i = 0; i < LOG_BUF_LINES; i++) {
        int idx = (snapHead + i) % LOG_BUF_LINES;
        if (snap[idx][0]) {
            server.sendContent(htmlEscape(snap[idx]));
            server.sendContent("\n");
        }
    }
    server.sendContent(F("</pre><script>setTimeout(()=>location.reload(),5000)</script>"));
    server.sendContent("");
}

static void handleResetWifi() {
    if (!isWebRequest()) return;
    // Same pre-flush as the other two reboot paths: the deferred NVS write runs
    // on this very task, so a handler that reboots can never let it happen.
    // wm.resetSettings() only clears nvs.net80211, so the lamp namespace would
    // survive with a stale value.
    if (prefsDirty.load(std::memory_order_relaxed)) {
        if (flushPrefs()) prefsDirty.store(false, std::memory_order_relaxed);
        else              LOG_WARN("resetwifi: NVS pre-flush failed — settings may not persist");
    }
    server.send(200, "text/plain", "WiFi cleared — rebooting into setup mode...");
    server.client().stop();
    delay(200);
    wm.resetSettings();
    blankStripForRestart();
    ESP.restart();
}

static void handleState() {
    char j[96];
    formatState(j, sizeof(j));
    server.send(200, "application/json", j);
}

void registerBasicHandlers() {
    server.on("/",          handleRoot);
    server.on("/app.css",   handleAppCss);
    server.on("/app.js",    handleAppJs);
    server.on("/state",     handleState);
    server.on("/setb",      handleSetB);
    server.on("/setc",      handleSetC);
    server.on("/setco",     handleSetCo);
    server.on("/setsp",     handleSetSp);
    server.on("/setbl",     handleSetBl);
    server.on("/settheme",  handleSetTheme);
    server.on("/setfx",     handleSetFx);
    server.on("/reset",     handleReset);
    server.on("/info",      handleInfo);
    server.on("/debug",     handleDebug);
    server.on("/log",       handleLog);
    server.on("/resetwifi", handleResetWifi);
}
