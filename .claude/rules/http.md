---
paths:
  - "src/handlers.cpp"
  - "src/presets.cpp"
  - "src/net_helpers.h"
  - "src/text_utils.h"
  - "src/pwa.cpp"
  - "src/network.cpp"
  - "src/flash.cpp"
  - "src/ota.cpp"
  - "src/mqtt.cpp"
---

<!-- Loaded automatically when Claude reads or edits a file matching `paths`. This file is the only copy of its text (moved from ARCHITECTURE.md / CODING.md); update it in the same commit as the code it describes. Other agents: read it before touching those files. -->

# HTTP API, route ownership and handler pattern

## HTTP API

All state-mutating endpoints require header `X-Requested-With: firelamp` (CSRF) and a `Host` header that is the lamp itself: `firelamp.local`, `firelamp` or its current IP address, each optionally with `:80`, case-insensitive, plus the name mDNS gives after a clash: `firelamp-N` with or without `.local`, where N is one to three digits (`isLampHost()`, `text_utils.h`); anything else, a request with no `Host` included, gets 403. The guards read `server.header("Host")` (collected in `network.cpp`, reset by the core for every request), never `server.hostHeader()`, which keeps the previous request's value when a request has none. The Host rule is what stops DNS rebinding, where a page on the attacker's own name, re-pointed at the lamp's address, is same-origin and can send the header. `/getmqtt`, `/info` and `/log` need no CSRF header but apply the same Host rule. A router's own name for the lamp (`firelamp.lan`, `firelamp.fritz.box`) is refused for those requests; `GET /` and `GET /flash` under such a name answer 302 to the same path at `http://<lamp IP>`, so the page opens where its requests work (`redirectedToLampIp()`; a redirect to another origin gives a rebound page nothing to read). The 302 is sent only while WiFi is connected in STA mode (otherwise there is no address to send to) and only if the request has a `Host` (a client that sends none would be redirected for ever); in those cases the page is served as it is. The first refused Host of a boot is written to `/log`. Neither check is authentication: any client on the LAN can send both.

| Endpoint | Params | Notes |
|----------|--------|-------|
| `GET /state` | — | JSON: `b,c,co,sp,w,bl,th,fx,upd` |
| `GET /setb` | `v=0..100` | brightness |
| `GET /setc` | `v=0..100` | contrast |
| `GET /setco` | `v=20..150` | cooling |
| `GET /setsp` | `v=0..255` | sparking |
| `GET /setbl` | `v=0..255` | blend |
| `GET /settheme` | `v=0..3` | color theme; calls `buildHeatPalette()` |
| `GET /setfx` | `v=0..4` | effect: 0 = flames, 1 = lava lamp, 2 = aurora, 3 = fireflies, 4 = tongues (a second fire: distinct tongues from an ember bed, no vertical stripes, `effects.md`) |
| `GET /reset` | — | restore all defaults |
| `GET /checkupdate` | — | compare version (60 s cache): `current`, `latest`, `update_available`, `latest_rolled_back` (newer than this image, but this lamp rolled back from it after a crash loop, so `update_available` is false), `current_build_n`, `latest_build_n`, `date` |
| `GET /update` | — | start OTA; ESP reboots on success |
| `GET /info` | — | flash_mb, free_heap, min_heap, rssi_dbm, uptime_s, ip, led_stack_free, version, `build_n` (CI run number, 0 for local builds), build, `reset` (last reset reason), `crashes` (consecutive crashes that led to this boot), `rolled_back` (true while the running image is the one a crash-loop rollback restored, until another image is installed), `fx`, `fps`, `frame_us`, `render_us`, `show_us` (the same frame timing as `/debug`, readable from a phone browser, which cannot send the CSRF header) (no CSRF; Host checked) |
| `GET /deletepreset` | `slot=0..7` | clear a preset slot |
| `GET /resetwifi` | — | clear credentials + reboot |
| `POST /setmqtt` | `ip,pt,u,p,t` | save MQTT broker config; `p=-` clears stored password; an empty `p` keeps it only if `ip` and `pt` are unchanged |
| `GET /getmqtt` | — | `{"ip","pt","u","p_set":bool,"t"}` — password never returned (no CSRF; Host checked) |
| `GET /` | — | the HTML shell (PROGMEM, `no-cache`) + inline init script with current params |
| `GET /app.css`, `GET /app.js` | `v` | the gzipped CSS/JS bundles; `immutable` caching only when `v` is the current content hash (no CSRF) |
| `GET /manifest.json` | — | PWA manifest (no CSRF) |
| `GET /icon.png` | — | 192 px home-screen and tab icon (no CSRF) |
| `GET /log` | — | last 30 log lines as HTML, auto-refresh (no CSRF; Host checked) |
| `GET /debug` | — | heap, SSID, all params (b,c,co,sp,bl,th,fx); stack headroom: `led_stack_free`, `show_stack_free`, `loop_stack_free` (fewest free bytes so far on LEDTask, on ShowTask, which has shown nothing until lava, aurora or fireflies has run, and on the loop task, which also runs the TLS of `/checkupdate` and `/update`); frame timing in µs (wall time, see Shared-state concurrency in `render-show.md`), averaged over ~16 frames: `render_us` (`updateWind()` + `fireEffect()` in LEDTask), `show_us` (`FastLED.show()`, in LEDTask for the fire and the overlays, in ShowTask for the other effects), `frame_us` (frame period: start of one show to the start of the next; less than render + show when the render overlaps the show) and the `fps` derived from it, `render_us_fx` (render average per effect, indexed by `fx`; 0 until that effect has drawn; overlay frames excluded), `render_peak_us` (slowest render of the last 256–512 frames) — **CSRF required** |
| `GET /getpresets` | — | all 8 slots as JSON (no CSRF) |
| `GET /savepreset` | `slot,name[,b,c,co,sp,bl,th,fx][,imp=1]` | save live params (or explicit ones, used by import). With `imp=1` a missing or invalid param is stored as its factory default instead of the live value |
| `GET /loadpreset` | `slot` | apply a slot; returns full state |
| `GET /flash` | — | manual-flash recovery page (no CSRF); 302 to the lamp's IP under another name, as for `/` |
| `POST /flash` | multipart `firmware` | write the uploaded image; CSRF header and Host checked at upload start; a refusal is sent after the body has been read and says which of the two failed, and 400 means no file part. TCP keepalive on the upload socket is shortened (`FLASH_KEEPALIVE_*`, ~25 s) so an uploader that vanishes mid-upload cannot block `loop()` for lwIP's default ~2 h; one that stays connected but sends nothing for `FLASH_STALL_TIMEOUT_MS` (30 s) is cut off (stall watchdog, `ota-boot-network.md`) |

## Module ownership — each module registers its own routes

```
handlers.cpp  →  registerBasicHandlers()   — root, app.css, app.js, state, setb/c/co/sp/bl/theme, setfx, reset, info, debug, log, resetwifi
presets.cpp   →  registerPresetHandlers()  — getpresets, savepreset, loadpreset, deletepreset
ota.cpp       →  registerOtaHandlers()     — checkupdate, update; plus startAutoUpdateTask()
mqtt.cpp      →  registerMqttHandlers()    — setmqtt, getmqtt; plus initMqtt(), serviceMqtt()
flash.cpp     →  registerFlashHandlers()   — /flash (GET form + POST upload)
pwa.cpp       →  registerPwaHandlers()     — manifest.json, icon.png
network.cpp   →  startNetwork() / serviceNetwork() — no handlers, just wiring
params.cpp    →  PARAMS[] registry         — one row per UI param: key, NVS key, atomic, default, range, side-effect; drives presets, MQTT JSON apply and NVS save/load
```

To add a new endpoint: add handler + `server.on()` inside the relevant `registerXxx()`.
Do NOT touch `network.cpp` or `net_helpers.h` for a single endpoint addition.

## Shared utilities — already available, never re-implement

Declared in `net_helpers.h`, implemented in `handlers.cpp`:

```cpp
bool   isWebRequest();                             // CSRF header + Host guard — call at top of mutating handlers
bool   requireLampHost();                          // the Host half alone (DNS rebinding) — for read-only handlers with something to hide
bool   redirectedToLampIp(const char *path);       // for pages: 302 to the lamp's IP when opened under another name
bool   parseIntArg(const char*, int lo, int hi, int&); // parse + range-check a query param
String jsonEscape(const String&);                  // escape for JSON string value
void   sendVal();                                  // send current lamp state as JSON {b,c,co,sp,w,bl,th,fx,upd}
bool   flushPrefs();                               // write the 7 UI params (b,c,co,sp,bl,th,fx) + bright_on to NVS
inline void markDirty();                           // in globals.h — mark NVS dirty, reset debounce
```

## HTTP handler pattern

```cpp
static void handleXxx() {
    if (!isWebRequest()) return;          // CSRF guard (all mutating endpoints)
    int v;
    if (!parseIntArg("v", LO, HI, v)) {
        server.send(400, "application/json", "{\"error\":\"invalid\"}"); return;
    }
    // apply change
    markDirty();
    sendVal();                            // returns current state including w (watts)
}
```

CSRF guard exceptions (read-only, no outbound requests): `/` (the page), `/state`, `/info`, `/log`, `/getpresets`, `/getmqtt`, `/manifest.json`, `/icon.png`, `/app.css`, `/app.js`, and `GET /flash` (the upload form; the `POST` checks the header).
`/debug` is NOT an exception — it exposes SSID, heap details, and all tuning params, so it keeps the guard.
Of the exceptions, `/info`, `/log` and `/getmqtt` still call `requireLampHost()`: no header, but the `Host` must be the lamp (`isLampHost()`, `text_utils.h`), so a DNS-rebound page cannot read them. The `/flash` upload checks both at its start (`hostIsLamp()`).
