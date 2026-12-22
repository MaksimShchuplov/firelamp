#include <Arduino.h>
#include <Update.h>
#include <lwip/sockets.h>
#include <atomic>
#include <freertos/semphr.h>
#include <freertos/timers.h>
#include "globals.h"
#include "ota_utils.h"
#include "net_helpers.h"

// =============================================================================
//  MANUAL FIRMWARE FLASH  (/flash)
//  Recovery endpoint: user downloads firmware.bin from GitHub Releases in their
//  browser, then uploads it directly to the lamp over local HTTP — no TLS to
//  GitHub required.  Useful when the OTA-to-GitHub path is broken.
// =============================================================================

static std::atomic<bool> s_flashAuth{false};

static void handleFlashPage() {
    if (redirectedToLampIp("/flash")) return;
    server.send(200, "text/html", F(
        "<!doctype html><meta name='viewport' content='width=device-width'>"
        "<style>body{font:15px sans-serif;max-width:420px;margin:40px auto;"
        "padding:0 16px;background:#111;color:#eee}h2{color:#f80}a{color:#f80}"
        "button{padding:10px 20px;background:#c44;color:#fff;border:none;"
        "border-radius:4px;cursor:pointer;font-size:15px}button:disabled{opacity:.4}"
        "pre{background:#222;padding:10px;border-radius:4px;white-space:pre-wrap}"
        "input{display:block;margin:12px 0}</style>"
        "<h2>Manual Firmware Flash</h2>"
        "<p>1. Download <code>firmware.bin</code> from "
        "<a href='https://github.com/maksimshchuplov/firelamp/releases/latest'"
        " target='_blank'>GitHub Releases</a>.</p>"
        "<p>2. Select the file below and click Upload.</p>"
        "<input type='file' id='f' accept='.bin'>"
        "<button id='b' onclick='up()'>Upload</button>"
        "<pre id='s'></pre>"
        "<script>"
        "function up(){"
        "var f=document.getElementById('f').files[0];"
        "if(!f){alert('Select firmware.bin first');return;}"
        "if(f.size<50000){alert('File too small — wrong file?');return;}"
        "var s=document.getElementById('s');"
        "document.getElementById('b').disabled=true;"
        "s.textContent='Uploading '+Math.round(f.size/1024)+' KB…';"
        "var fd=new FormData();fd.append('firmware',f);"
        "fetch('/flash',{method:'POST',headers:{'X-Requested-With':'firelamp'},body:fd})"
        ".then(r=>r.text().then(t=>({ok:r.ok,t})))"
        ".then(({ok,t})=>{"
        "if(ok){s.textContent=t+'\\nReloading in 8 s…';"
        "setTimeout(()=>location.href='/',8000);}"
        "else{s.textContent='Error: '+t;"
        "document.getElementById('b').disabled=false;}})"
        ".catch(()=>{"
        "s.textContent='Connection closed: the lamp is rebooting, or the upload was cut off.\\nReloading in 10 s. Check the version at /info.';"
        "setTimeout(()=>location.href='/',10000);});}"
        "</script>"
    ));
}

// Why: see FLASH_KEEPALIVE_* in config.h. A dead peer then fails connected(),
// the core ends the upload with UPLOAD_FILE_ABORTED, and that aborts Update.
static void shortenUploadKeepalive() {
    WiFiClient c = server.client();
    const int on = 1, idle = FLASH_KEEPALIVE_IDLE_S, intvl = FLASH_KEEPALIVE_INTVL_S, cnt = FLASH_KEEPALIVE_COUNT;
    c.setSocketOption(SOL_SOCKET,  SO_KEEPALIVE,  &on,    sizeof(on));
    c.setSocketOption(IPPROTO_TCP, TCP_KEEPIDLE,  &idle,  sizeof(idle));
    c.setSocketOption(IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
    c.setSocketOption(IPPROTO_TCP, TCP_KEEPCNT,   &cnt,   sizeof(cnt));
}

// ---- Stall watchdog ---------------------------------------------------------
// The core's multipart reader loops on this task while the socket looks connected
// (_uploadReadByte(), Parsing.cpp), so only another task can end the wait. A
// timer shuts the socket down; connected() then fails and the core ends the
// upload with UPLOAD_FILE_ABORTED, the same path as a dropped connection.
// The FreeRTOS timer task, not esp_timer: shutdown() blocks until the TCP/IP
// task has done it, and WiFi depends on esp_timer callbacks.
//
// s_uploadClient shares ownership of the socket from START to END/ABORTED. The
// core drops its own reference as soon as a read fails, before it calls us, and
// the freed descriptor could be another task's socket by the time the timer fires.
// s_stallLock: once pauseStallWatch() returns, the timer is done with the descriptor.
static StallWatch        s_stall;              // under s_stallLock
static SemaphoreHandle_t s_stallLock;
static TimerHandle_t     s_stallTimer;
static std::atomic<bool> s_stalled{false};
static WiFiClient        s_uploadClient;       // loop task only

static void onStallTimer(TimerHandle_t) {
    xSemaphoreTake(s_stallLock, portMAX_DELAY);
    const int fd = s_stall.takeStalled(millis(), FLASH_STALL_TIMEOUT_MS);
    if (fd >= 0) {
        s_stalled = true;      // logged by the loop task: a log line is much of this task's 3 KB stack
        shutdown(fd, SHUT_RDWR);
    }
    xSemaphoreGive(s_stallLock);
}

static void pauseStallWatch() {
    xSemaphoreTake(s_stallLock, portMAX_DELAY);
    s_stall.disarm();
    xSemaphoreGive(s_stallLock);
}

static void armStallWatch() {
    xSemaphoreTake(s_stallLock, portMAX_DELAY);
    s_stall.arm(s_uploadClient.fd(), millis());
    xSemaphoreGive(s_stallLock);
}

static void beginStallWatch() {
    s_uploadClient = server.client();
    s_stalled = false;
    if (xTimerStart(s_stallTimer, 0) != pdPASS)
        LOG_WARN("Flash: stall timer not started — a stalled upload will not be ended");
}

static void endStallWatch() {
    xTimerStop(s_stallTimer, 0);   // if refused, it ticks on with nothing armed
    s_uploadClient = WiFiClient();
    if (s_stalled.exchange(false))
        LOG_WARN("Flash: upload ended, nothing received for %d s", FLASH_STALL_TIMEOUT_MS / 1000);
}

static void handleFlashUpload() {
    HTTPUpload &up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        // Before the header check: the core reads the body of a refused
        // request just the same, so it can hang just the same.
        shortenUploadKeepalive();
        // s_flashAuth is the header and Host check only. Update errors are left in
        // Update.hasError() so handleFlashDone() can report the real text; clearing
        // the auth flag here used to turn every write/begin failure into a 403.
        // The Host half matters most here: through DNS rebinding a web page
        // could otherwise flash its own image (see isLampHost(), text_utils.h).
        s_flashAuth = (server.header("X-Requested-With") == "firelamp") && hostIsLamp();
        if (s_flashAuth && !Update.begin(UPDATE_SIZE_UNKNOWN))
            LOG_ERROR("Flash: Update.begin: %s", Update.errorString());
    } else if (up.status == UPLOAD_FILE_WRITE) {
        // No abort() on failure: it would replace the real error with "Aborted",
        // and write() returns 0 instantly once an error is set, so the remaining
        // chunks are cheap.
        if (s_flashAuth && !Update.hasError() && Update.write(up.buf, up.currentSize) != up.currentSize)
            LOG_ERROR("Flash: write failed at offset %u: %s", (unsigned)up.totalSize, Update.errorString());
    } else if (up.status == UPLOAD_FILE_END) {
        if (s_flashAuth && !Update.hasError() && !Update.end(true))
            LOG_ERROR("Flash: Update.end: %s", Update.errorString());
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (s_flashAuth) Update.abort();
        s_flashAuth = false;
    }
}

// Armed only between two calls from the core, which is when it waits for the
// socket: flash erase and write time never counts, and the last call of an upload
// leaves nothing armed. A refused upload is watched too, the core reads its body.
static void watchedFlashUpload() {
    pauseStallWatch();
    const HTTPUploadStatus status = server.upload().status;
    if (status == UPLOAD_FILE_START) beginStallWatch();
    handleFlashUpload();
    if (status == UPLOAD_FILE_START || status == UPLOAD_FILE_WRITE) armStallWatch();
    else endStallWatch();
}

static void handleFlashDone() {
    if (!s_flashAuth) {
        // Answers with the reason: the missing header, or a Host that is not the lamp.
        if (isWebRequest()) server.send(400, "text/plain", "No firmware file in the request");
        return;
    }
    if (Update.hasError()) {
        String e = Update.errorString();
        Update.abort();          // resets _size so a retry's Update.begin() is not refused as "already running"
        s_flashAuth = false;
        server.send(500, "text/plain", String("Flash failed: ") + e);
        return;
    }
    s_flashAuth = false;
    if (prefsDirty.load(std::memory_order_relaxed)) {
        if (flushPrefs())
            prefsDirty.store(false, std::memory_order_relaxed);
        else
            LOG_WARN("Flash: NVS pre-flush failed — settings may not persist");
    }
    server.send(200, "text/plain", "Flash complete — rebooting...");
    server.client().flush();
    server.client().stop();
    blankStripForRestart();
    ESP.restart();
}

void registerFlashHandlers() {
    // Static storage: neither can fail for lack of heap.
    static StaticSemaphore_t lockMem;
    static StaticTimer_t timerMem;
    s_stallLock  = xSemaphoreCreateMutexStatic(&lockMem);
    s_stallTimer = xTimerCreateStatic("FlashStall", pdMS_TO_TICKS(FLASH_STALL_CHECK_MS), pdTRUE, NULL,
                                      onStallTimer, &timerMem);
    server.on("/flash", HTTP_GET,  handleFlashPage);
    server.on("/flash", HTTP_POST, handleFlashDone, watchedFlashUpload);
}
