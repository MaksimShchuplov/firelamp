#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Update.h>
#include <ArduinoJson.h>
#include "globals.h"
#include "ota_utils.h"
#include "net_helpers.h"
#include "certs.h"

// Trust store and handshake bound for every GitHub connection. The core's
// default lets a stalled handshake hold the calling task for 120 s per
// connection, and a check can open five; the loop task serves the web UI, MQTT
// pings and the NVS flush in between.
static void prepareTls(WiFiClientSecure &client) {
    client.setCACertBundle(x509_crt_bundle_start);
    client.setHandshakeTimeout(TLS_HANDSHAKE_TIMEOUT_S);
}

// HTTPClient reports every failed connect as -1, whatever the reason. The TLS
// layer keeps the real one: this is what tells "certificate not trusted" (the
// day GitHub's chain leaves the frozen bundle in certs.h) from a timeout.
// lastError() is the last connect's result: an mbedTLS code (below -1), -1 for
// a refused TCP connect or a handshake cut off by the bound above, the socket
// number (positive) after a connect that worked, 0 when DNS failed first.
// Call before http.end(). Not inlined: two line buffers stay off the fetch path.
static void __attribute__((noinline)) logFetchFailure(const char *what, int code, WiFiClientSecure &client) {
    char tls[96] = "";
    const int err = code < 0 ? client.lastError(tls, sizeof(tls)) : 0;
    if (err < -1)       LOG_WARN("%s: HTTP %d, TLS -0x%04x %s", what, code, (unsigned)-err, tls);
    else if (err == -1) LOG_WARN("%s: HTTP %d, no TCP connection or TLS handshake over %d s", what, code, TLS_HANDSHAKE_TIMEOUT_S);
    else if (code < 0)  LOG_WARN("%s: HTTP %d (%s), no TLS error", what, code, HTTPClient::errorToString(code).c_str());
    else                LOG_WARN("%s returned HTTP %d", what, code);
}

// GitHub's /releases/download/<tag>/<file> endpoint, which VERSION_URL and
// FIRMWARE_URL redirect through, took 10.5-11 s to answer its redirect in
// Nov 2026 and returned 504 for about one request in five; the old 8 s timeout
// therefore failed every check. The API answers in ~0.3 s, and an asset's API
// URL fetched with Accept: application/octet-stream redirects straight to the
// asset host. So both files are located through the API; the direct URLs stay
// only as a fallback for when the API refuses, the lookup or an asset GET.
static bool resolveReleaseAssets(String &verUrl, String &fwUrl) {
    String body;
    {
        WiFiClientSecure client;
        prepareTls(client);
        HTTPClient http;
        http.setTimeout(HTTP_TIMEOUT_MS);
        if (!http.begin(client, RELEASE_API_URL)) return false;
        http.addHeader("Accept", "application/vnd.github+json");
        int code = http.GET();
        if (code != 200) {
            logFetchFailure("release API", code, client);
            http.end(); return false;
        }
        body = http.getString();
        http.end();
    }  // TLS session freed before the caller opens the next one
    JsonDocument filter;
    filter["assets"][0]["name"] = true;
    filter["assets"][0]["url"]  = true;
    JsonDocument doc;
    if (deserializeJson(doc, body, DeserializationOption::Filter(filter)) != DeserializationError::Ok) {
        LOG_WARN("release API: parse failed");
        return false;
    }
    verUrl = ""; fwUrl = "";
    for (JsonObject a : doc["assets"].as<JsonArray>()) {
        const char *name = a["name"] | "";
        const char *url  = a["url"]  | "";
        if      (strcmp(name, "version.json") == 0) verUrl = url;
        else if (strcmp(name, "firmware.bin") == 0) fwUrl  = url;
    }
    if (verUrl.length() == 0 || fwUrl.length() == 0) {
        LOG_WARN("release API: version.json or firmware.bin missing");
        return false;
    }
    return true;
}

// HTTPClient::setTimeout() takes a uint16_t in arduino-esp32 2.0.x, so a timeout
// above 65535 ms would wrap silently to a much shorter one.
static_assert(HTTP_TIMEOUT_MS <= UINT16_MAX, "HTTP_TIMEOUT_MS must fit HTTPClient::setTimeout(uint16_t)");
static_assert(OTA_DOWNLOAD_TIMEOUT_MS <= UINT16_MAX, "OTA_DOWNLOAD_TIMEOUT_MS must fit HTTPClient::setTimeout(uint16_t)");

// Opens a GET on a release asset. The Accept header makes an API asset URL
// redirect to the file instead of returning its metadata; the direct fallback
// URLs ignore it.
static int openAsset(HTTPClient &http, WiFiClientSecure &client, const String &url, uint32_t timeoutMs) {
    prepareTls(client);
    http.setTimeout(timeoutMs);
    http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
    if (!http.begin(client, url)) return HTTPC_ERROR_CONNECTION_REFUSED;
    http.addHeader("Accept", "application/octet-stream");
    return http.GET();
}

static bool fetchVersionJson(const String &url, String &ver, String &md5, uint32_t &buildN) {
    String body;
    {
        WiFiClientSecure client;
        HTTPClient http;
        int code = openAsset(http, client, url, HTTP_TIMEOUT_MS);
        if (code != 200) {
            logFetchFailure("version fetch", code, client);
            http.end(); return false;
        }
        body = http.getString();
        http.end();
    }
    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok) {
        LOG_WARN("version.json parse failed");
        return false;
    }
    ver    = doc["version"] | "";
    md5    = doc["md5"] | "";
    buildN = (uint32_t)(doc["build_n"] | 0u);
    if (ver.length() == 0) { LOG_WARN("version.json: missing version field"); return false; }
    return true;
}

// Fetches version.json from GitHub. Caches result for VERSION_CACHE_MS. Returns false on error.
// outFwUrl receives the firmware.bin URL resolved in the same lookup, so the md5
// and the binary come from one snapshot of the release.
static bool fetchVersionInfo(String &ver, String &md5, uint32_t &buildN, bool *outBusy = nullptr,
                             bool force = false, String *outFwUrl = nullptr) {
    static String            s_ver, s_md5, s_fwUrl;
    static uint32_t          s_buildN = 0, s_at = 0;
    static std::atomic<bool> s_busy{false};

    // Guard against re-entrant calls from autoUpdateCheck task and HTTP handlers
    // running on the same core under preemptive FreeRTOS scheduling.
    // compare_exchange_strong atomically checks-and-sets, avoiding the TOCTOU
    // race that a separate load + store would have under preemptive scheduling.
    // Cache read is also inside the lock so s_ver/s_md5/s_buildN are never
    // read while another task is writing them.
    bool expected = false;
    if (!s_busy.compare_exchange_strong(expected, true)) {
        if (outBusy) *outBusy = true;
        return false;
    }

    // RAII: unconditionally release the lock on all exit paths.
    struct Guard { std::atomic<bool> &f; ~Guard() { f.store(false, std::memory_order_seq_cst); } } guard{s_busy};

    // handleUpdate passes force: publishing `latest` replaces firmware.bin and
    // version.json in separate requests, so a cached md5 from before that window
    // can describe a different binary than the one about to be downloaded.
    if (!force && s_ver.length() > 0 && millis() - s_at < VERSION_CACHE_MS) {
        ver = s_ver; md5 = s_md5; buildN = s_buildN;
        if (outFwUrl) *outFwUrl = s_fwUrl;
        return true;
    }

    String verUrl, fwUrl;
    const bool viaApi = resolveReleaseAssets(verUrl, fwUrl);
    if (!viaApi) {
        verUrl = VERSION_URL; fwUrl = FIRMWARE_URL;
    }
    if (!fetchVersionJson(verUrl, ver, md5, buildN)) {
        if (!viaApi) return false;
        // The asset URLs are api.github.com too, so the lookup can take the last
        // request of the hour and leave this GET refused. The direct pair is
        // switched in together: md5 and binary then come from the same path.
        fwUrl = FIRMWARE_URL;
        if (!fetchVersionJson(VERSION_URL, ver, md5, buildN)) return false;
    }
    s_ver = ver; s_md5 = md5; s_buildN = buildN; s_fwUrl = fwUrl; s_at = millis();
    if (outFwUrl) *outFwUrl = fwUrl;
    return true;
}

static void handleCheckUpdate() {
    if (!isWebRequest()) return;
    String ver, md5;
    uint32_t buildN;
    bool busy = false;
    if (!fetchVersionInfo(ver, md5, buildN, &busy)) {
        server.send(503, "application/json", busy ? "{\"error\":\"busy\"}" : "{\"error\":\"fetch_failed\"}"); return;
    }
    bool avail = isOfferedBuild(buildN, ver, rolledBackBuild);
    // The build numbers let the UI recognise a rebuild of the same commit
    // (same SHA, higher build_n) as installed after the reboot.
    server.send(200, "application/json",
        "{\"current\":\"" FIRMWARE_VERSION "\",\"latest\":\"" + jsonEscape(ver) +
        "\",\"update_available\":" + (avail ? "true" : "false") +
        // Newer than this image and still not offered: the lamp rolled back from it.
        ",\"latest_rolled_back\":" + (!avail && isNewerBuild(buildN, ver) ? "true" : "false") +
        ",\"current_build_n\":" + String((uint32_t)BUILD_N) +
        ",\"latest_build_n\":" + String(buildN) +
        ",\"date\":\"" __DATE__ " " __TIME__ "\"}");
}

static void handleUpdate() {
    if (!isWebRequest()) return;
    String ver, md5, fwUrl;
    uint32_t buildN;
    bool busy = false;
    if (!fetchVersionInfo(ver, md5, buildN, &busy, true, &fwUrl) || !isValidMd5(md5)) {
        server.send(503, "application/json", busy ? "{\"error\":\"busy\"}" : "{\"error\":\"fetch_failed\"}");
        return;
    }
    // Flush any pending NVS writes before rebooting so no settings are lost.
    if (prefsDirty.load(std::memory_order_relaxed)) {
        if (flushPrefs())
            prefsDirty.store(false, std::memory_order_relaxed);
        else
            LOG_WARN("OTA pre-flush: NVS write failed — settings may not persist after update");
    }
    server.send(200, "text/plain", "Update starting...");
    server.client().flush();
    server.client().stop();

    otaProgress.store(0, std::memory_order_relaxed);
    isUpdating.store(true, std::memory_order_release);

    // The retry gets a client of its own: a connect that fails on DNS leaves
    // lastError() as it was, so on a reused client the log would name the first
    // attempt's TLS error.
    WiFiClientSecure dlClient;
    WiFiClientSecure directClient;
    WiFiClientSecure *used = &dlClient;
    HTTPClient http;
    LOG_INFO("OTA → %s  md5: %s", ver.c_str(), md5.c_str());
    int code = openAsset(http, dlClient, fwUrl, OTA_DOWNLOAD_TIMEOUT_MS);
    if (code != 200 && fwUrl != FIRMWARE_URL) {
        // An API asset URL refused (rate limit) after the lookup succeeded. The
        // md5 is re-read from the direct version.json so it describes the same
        // release snapshot as the direct firmware.bin, not the API's.
        logFetchFailure("OTA firmware asset (retrying via the direct URLs)", code, dlClient);
        http.end();
        dlClient.stop();   // end() keeps a keep-alive socket open, and it is api.github.com's
        if (!fetchVersionJson(VERSION_URL, ver, md5, buildN) || !isValidMd5(md5)) {
            // code still belongs to the refused asset, which is already logged.
            LOG_WARN("OTA: no md5 from the direct version.json — direct firmware.bin not tried");
            isUpdating.store(false, std::memory_order_relaxed);
            return;
        }
        used = &directClient;
        code = openAsset(http, directClient, FIRMWARE_URL, OTA_DOWNLOAD_TIMEOUT_MS);
    }
    if (code != 200) {
        logFetchFailure("OTA firmware fetch", code, *used);
        http.end();
        isUpdating.store(false, std::memory_order_relaxed);
        return;
    }
    const int fwSize = http.getSize();
    if (fwSize <= 0) {
        // No Content-Length (or chunked framing). An unknown size can never satisfy
        // Update.end(), and the raw-socket stream below would write chunk headers
        // into flash. GitHub's asset hosts always send Content-Length.
        LOG_ERROR("OTA: firmware response has no usable Content-Length (%d)", fwSize);
        http.end();
        isUpdating.store(false, std::memory_order_relaxed);
        return;
    }
    if (!Update.begin((size_t)fwSize)) {
        LOG_ERROR("OTA Update.begin: %s", Update.errorString());
        http.end();
        isUpdating.store(false, std::memory_order_relaxed);
        return;
    }
    // setMD5 must be called AFTER begin() — begin() resets the expected hash.
    Update.setMD5(md5.c_str());

    // Stream in 512-byte chunks so the LEDTask on Core 0 gets a tick between
    // flash writes and otaProgress stays fresh for the progress bar.
    // The idle deadline is kept here, not left to readBytes(): Stream's own
    // timeout stays at its 1 s default, because http.setTimeout() only reaches
    // WiFiClientSecure's private copy, so any 1 s gap in the CDN stream ended
    // the download. readBytes() is only asked for what is already decrypted.
    WiFiClient *stream = http.getStreamPtr();
    size_t written = 0;
    uint8_t buf[512];
    uint32_t lastDataMs = millis();
    while (Update.remaining() > 0) {
        const int avail = stream->available();
        if (avail <= 0) {
            if (!stream->connected() || millis() - lastDataMs >= OTA_DOWNLOAD_TIMEOUT_MS) break;
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }
        size_t toRead = min(min(sizeof(buf), Update.remaining()), (size_t)avail);
        size_t n = stream->readBytes(buf, toRead);
        if (n == 0) break;
        if (Update.write(buf, n) != n) break;
        written += n;
        lastDataMs = millis();
        otaProgress.store((uint8_t)(written * 100UL / (size_t)fwSize), std::memory_order_relaxed);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    if (Update.remaining() > 0)
        LOG_ERROR("OTA stream ended at %u of %d bytes", (unsigned)written, fwSize);
    http.end();

    // Keep isUpdating true on the success path so the LED bar stays full until the
    // reboot; only revert to fire if the flash actually failed (no reboot happens then).
    if (!Update.end()) {
        LOG_ERROR("OTA Update.end: %s", Update.errorString());
        isUpdating.store(false, std::memory_order_relaxed);
        return;
    }
    LOG_INFO("OTA written %u bytes — rebooting", (unsigned)written);
    blankStripForRestart();
    ESP.restart();
}

// The measurement UPDCHK_STACK_BYTES is sized against: the deepest the task's
// stack got across its TLS fetches. Not inlined, so that LOG_INFO's line buffer
// is not part of autoUpdateCheck()'s frame, where it would sit under every
// fetch and add itself to the depth it reports.
static void __attribute__((noinline)) logUpdChkStack() {
    LOG_INFO("UpdChk stack watermark: %u bytes free of %u",
             (unsigned)uxTaskGetStackHighWaterMark(NULL), UPDCHK_STACK_BYTES);
}

// One successful fetch per boot sets the badge; a failure (no DNS yet, GitHub
// unreachable, or the cache lock busy) is retried with quadrupling back-off
// instead of leaving the badge off until the next reboot.
static void autoUpdateCheck(void *) {
    uint32_t wait = OTA_CHECK_DELAY_MS;
    for (int attempt = 0; attempt < OTA_CHECK_MAX_TRIES; attempt++) {
        vTaskDelay(pdMS_TO_TICKS(wait));
        bool ok;
        {
            String ver, md5;
            uint32_t buildN;
            ok = fetchVersionInfo(ver, md5, buildN);
            if (ok) updatePending = isOfferedBuild(buildN, ver, rolledBackBuild);
        }  // ver, md5 destructors run here, before the next sleep / vTaskDelete
        if (ok) break;
        wait = min(wait * 4, (uint32_t)OTA_CHECK_RETRY_MAX_MS);
    }
    logUpdChkStack();
    vTaskDelete(NULL);
}

void registerOtaHandlers() {
    server.on("/checkupdate", handleCheckUpdate);
    server.on("/update",      handleUpdate);
}

void startAutoUpdateTask() {
    if (xTaskCreatePinnedToCore(autoUpdateCheck, "UpdChk", UPDCHK_STACK_BYTES, NULL, 1, NULL, 1) != pdPASS)
        LOG_WARN("autoUpdateCheck task not created — OTA badge disabled");
}
