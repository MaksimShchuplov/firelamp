# FireLamp — AI Agent Instructions

ESP32-S3 firmware for an 800-LED WS2812B fire-effect lamp (20 col × 40 rows).
Web UI served from PROGMEM over WiFi. OTA updates from GitHub Releases.
Always commit and push directly to `main`. Do not create feature branches unless asked.

## Saying "I don't know"

The owner explicitly allows, and prefers, "I don't know" (in Russian: «не знаю»)
over a confident guess. You are not required to answer what you are not sure of.

- Say plainly when you don't know or are unsure: a hardware behaviour, a library
  internal, what the lamp will actually show, a number. Do not present a guess
  in the tone of a fact.
- Mark how each claim is known: **checked** (you read the code or ran it),
  **estimated** (a model or an assumption; name it), or **unknown**. Never turn
  an estimate into a fact by rounding off its caveat.
- Say what would settle it: the file to read, the test to run, or the
  measurement on the lamp (`/debug`, `/log`) that only the owner can take.
- A partial answer ("this part I checked, this part I don't know") beats a
  complete-sounding one. Pass subagents' uncertainty through to the owner
  instead of hardening it in the summary.
- This is not a reason to skip work: if reading a file or running a test would
  answer the question, do that instead of saying "I don't know".

## Build

```bash
pio run -e esp32s3                      # compile
pio run -e esp32s3 -t upload            # flash via USB
pio device monitor --baud 115200        # serial output
```

Tests (no hardware): `make test`, `make lint`, `make sanitize`, `make mutants`; details in `CODING.md`.

## File map — read only what you need

| Task | File |
|------|------|
| New HTTP endpoint | The module that owns it (see Module ownership below) |
| New constant / limit | `src/config.h` |
| New shared variable | `src/globals.h` + `src/main.cpp` |
| Fire physics / palette | `src/fire.cpp` (+ `src/fire_math.h`, the math the tests run) |
| Lava-lamp effect | `src/lava.cpp`, `src/lava_math.h` |
| Aurora effect | `src/aurora.cpp`, `src/aurora_math.h` |
| Fireflies effect | `src/fireflies.cpp`, `src/firefly_math.h` |
| Helper shared by those three effects | `src/effect_math.h` |
| Web UI (HTML/CSS/JS) | `ui/index.html`, `ui/css/*.css`, `ui/js/*.js` — edit sources, not generated `src/page.h` |
| WiFi startup / mDNS | `src/network.cpp` |
| OTA / version check | `src/ota.cpp` |
| Preset CRUD | `src/presets.cpp` |
| MQTT | `src/mqtt.cpp`, `ui/js/mqtt.js` |
| Manual flash (`/flash`) | `src/flash.cpp` |
| PWA manifest / icon | `src/pwa.cpp` |
| Param registry (presets, MQTT JSON, NVS) | `src/params.cpp` |
| Shared HTTP utilities | `src/net_helpers.h` |

Never read `page.h` for C++ changes. Never read all files for a single-concern edit.

## Module ownership

Each module owns its routes; `network.cpp` only wires them together.

```
handlers.cpp  →  registerBasicHandlers()   root, app.css, app.js, state, setb/c/co/sp/bl/theme, setfx, reset, info, debug, log, resetwifi
presets.cpp   →  registerPresetHandlers()  getpresets, savepreset, loadpreset, deletepreset
ota.cpp       →  registerOtaHandlers()     checkupdate, update; + startAutoUpdateTask()
mqtt.cpp      →  registerMqttHandlers()    setmqtt, getmqtt; + initMqtt(), serviceMqtt()
flash.cpp     →  registerFlashHandlers()   /flash (GET form, POST upload)
pwa.cpp       →  registerPwaHandlers()     manifest.json, icon.png
network.cpp   →  startNetwork() / serviceNetwork() — no handlers, only wiring
```

To add a new endpoint: add handler + `server.on()` inside the relevant `registerXxx()`. Do NOT touch `network.cpp`.

## Shared utilities — never re-implement

Declared in `src/net_helpers.h`, implemented in `src/handlers.cpp`:

```cpp
bool   isWebRequest();                              // CSRF guard — add at top of every mutating handler
bool   parseIntArg(const char*, int lo, int hi, int&); // parse + range-check query param
String jsonEscape(const String&);                   // escape for JSON string value
void   sendVal();                                   // send current lamp state {b,c,co,sp,w,bl,th,fx,upd}
bool   flushPrefs();                                // write the 7 UI params (b,c,co,sp,bl,th,fx) + bright_on to NVS
void   markDirty();                                 // (globals.h inline) mark NVS dirty, reset debounce
```

## Concurrency — never break these

- **All** variables shared between Core 0 (LEDTask) and Core 1 (network) use `std::atomic<T>`.
- `markDirty()`, `buildHeatPalette()`, `recalcCooling()` — Core 1 only.
- `windDir[]`, `windTarget[]`, `lastWindChange` — Core 0 only.
- `heatPalette` uses double-buffer + `seq_cst` atomic index flip (`activePal`).
- Render code writes `leds[]` only and never calls `FastLED.*`. After `setup()` exactly one task at a time calls into FastLED: ShowTask for overlapped frames (lava, aurora, fireflies: LEDTask renders the next one meanwhile), LEDTask itself for serial frames (fire, bars, blank), and only once it has awaited ShowTask's frame. Only the copy into `ledsOut[]` and the timing of the show (~10 µs together, estimated) go between the fire's render and its show (`FrameHandOff::send()`, `frame_stats.h`).

## HTTP handler pattern

```cpp
static void handleXxx() {
    if (!isWebRequest()) return;           // CSRF — all mutating endpoints
    int v;
    if (!parseIntArg("v", LO, HI, v)) {
        server.send(400, "application/json", "{\"error\":\"invalid\"}"); return;
    }
    // apply change
    markDirty();
    sendVal();
}
```

CSRF exceptions (read-only, no outbound requests): `/`, `GET /flash` (the form; `POST` checks), `/state`, `/info`, `/log`, `/getpresets`, `/getmqtt`, `/manifest.json`, `/icon.png`, `/app.css`, `/app.js`.
`/debug` keeps the guard — it exposes SSID, heap stats, and all tuning params.
The guard (`isWebRequest()`) also requires the `Host` header to be `firelamp.local`, `firelamp` or the lamp's IP (DNS rebinding); `/info`, `/log`, `/getmqtt` check the Host alone (`requireLampHost()`), the `/flash` upload checks both.

## Code style

- No comments explaining WHAT — names do that. Comments only for non-obvious WHY.
- No error handling for impossible cases (internal calls, framework guarantees).
- Magic numbers → named constants in `config.h`.
- Buffer sizes: always use `sizeof(buf)` in `snprintf`, never hardcode.

## Key constants (src/config.h)

`COLUMNS 20` · `ROWS 40` · `NUM_LEDS 800` · `PRESET_COUNT 8` · `THEME_COUNT 4`
`BRIGHT_DEFAULT 100` · `CONTRAST_DEFAULT 50` · `COOLING_DEFAULT 46` · `SPARKING_DEFAULT 26`
`BLEND_DEFAULT 50` · `THEME_DEFAULT 0` (0=Fire 1=Ember 2=Plasma 3=Ice)
`NVS_COMMIT_DELAY_MS 2500` · `UPDCHK_STACK_BYTES 12288`

## HTTP API

All state-mutating endpoints require `X-Requested-With: firelamp` header (CSRF).

| Endpoint | Params | Notes |
|----------|--------|-------|
| `GET /state` | — | `{b,c,co,sp,w,bl,th,fx,upd}` |
| `GET /setb` | `v=0..100` | brightness |
| `GET /setc` | `v=0..100` | contrast |
| `GET /setco` | `v=20..150` | cooling |
| `GET /setsp` | `v=0..255` | sparking |
| `GET /setbl` | `v=0..255` | blend |
| `GET /settheme` | `v=0..3` | theme |
| `GET /setfx` | `v=0..3` | effect: 0 flames, 1 lava lamp, 2 aurora, 3 fireflies |
| `GET /reset` | — | restore defaults |
| `GET /checkupdate` | — | compare version (60 s cache) |
| `GET /update` | — | start OTA; reboots on success |
| `GET /info` | — | flash_mb, free_heap, min_heap, rssi_dbm, uptime_s, ip, led_stack_free, version, `build_n`, build, `reset`, `crashes` |
| `GET /getpresets` | — | array of 8 preset slots |
| `GET /savepreset` | `slot=0..7&name=str[&b,c,co,sp,bl,th,fx][&imp=1]` | save live params, or the explicit ones (import) |
| `GET /loadpreset` | `slot=0..7` | load preset |
| `GET /deletepreset` | `slot=0..7` | clear slot |
| `GET /resetwifi` | — | clear credentials + reboot |
| `POST /setmqtt`, `GET /getmqtt` | `ip,pt,u,p,t` | MQTT broker config; password never returned, and dropped when `ip` or `pt` changes without a new one |
| `GET /debug` | — | heap, params, stack and frame timing (CSRF required) |
| `GET /log`, `/manifest.json`, `/icon.png`, `/app.css`, `/app.js`, `/flash` | — | no CSRF; `POST /flash` checks the header and the Host |
