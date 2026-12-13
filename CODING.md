# Coding Guidelines — Token-Efficient Development

These rules exist so AI-assisted edits stay scoped: touch one file, load one file.

## File routing — read only what you need

| Task | Read |
|------|------|
| New HTTP endpoint | The module that owns it (handlers/presets/ota/mqtt/flash/pwa) |
| New constant / limit | `config.h` only |
| Slider param range | `config.h` only (`*_MIN`/`*_MAX`) — single source for HTTP, MQTT, NVS clamp |
| Param registry (key/NVS key/range/default/side-effect) | `params.cpp` (+ `params.h` for `ParamDesc` / `applyJsonParams`) |
| New shared variable | `globals.h` only |
| Fire physics / palette | `fire.cpp` (+ `fire_math.h` for the palette/convection/cooling math the tests run) |
| Lava-lamp effect | `lava_math.h` (math + `lavaRender()`, what the tests run); `lava.cpp` is only state, clock and blend |
| Aurora effect | `aurora_math.h` (math + `auroraRender()`); `aurora.cpp` likewise |
| Fireflies effect | `firefly_math.h` (math + `flyRender()`); `fireflies.cpp` likewise |
| Helper shared by those effects (mix, phase wrap, frame dt, frame buffer) | `effect_math.h` |
| Which task shows a frame and in what order, which frames render during the show | `frame_stats.h` (`FrameHandOff::send()`, `frameOverlapsShow()`), `main.cpp` (`StripPort`, `ledTask()`, `showTask()`) |
| Number of effects | `config.h` `FX_COUNT` — mirrored in index.html and `EFFECT_COUNT` in globals.js (checked by test_consistency.py) |
| Web UI layout / HTML | `ui/index.html` only |
| Web UI styles / CSS  | `ui/css/<name>.css` only |
| Web UI logic / JS    | `ui/js/<name>.js` only |
| Startup / WiFi / mDNS | `network.cpp` only |
| OTA / version check | `ota.cpp` only |
| Preset CRUD | `presets.cpp` only |
| MQTT broker / config | `mqtt.cpp` + `ui/js/mqtt.js` |
| Manual flash recovery (`/flash`) | `flash.cpp` only |
| PWA manifest / icon | `pwa.cpp` only (icon source: `ui/icon.svg` → `ui/icon.png`) |
| Browser poll / offline detection | `ui/js/poll.js` (+ `ui/js/ui.js` for the banner) |
| Cross-module signature | `net_helpers.h` + the one relevant `.cpp` |

Never read all files. Never read UI files for C++ changes. `src/page.h` is generated — edit `ui/` sources instead.

## Module ownership — each module registers its own routes

```
handlers.cpp  →  registerBasicHandlers()   — root, app.css, app.js, state, setb/c/co/sp/bl/theme, reset, info, debug, log, resetwifi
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
bool   parseIntArg(const char*, int lo, int hi, int&); // parse + range-check a query param
String jsonEscape(const String&);                  // escape for JSON string value
void   sendVal();                                  // send current lamp state as JSON
bool   flushPrefs();                               // write the 7 UI params (b,c,co,sp,bl,th,fx) + bright_on to NVS
inline void markDirty();                           // in globals.h — mark NVS dirty, reset debounce
```

Before changing anything that alters how the lamp *looks*, read `ROADMAP.md` —
its "Rejected" section records visual behaviour that looks like a bug, is not,
and has already been "fixed" and reverted more than once.

## Concurrency rules — never break these

- All variables shared Core 0 ↔ Core 1 are `std::atomic<T>`. Do not use plain types.
- `markDirty()` — Core 1 only (network handlers). Never call from Core 0.
- `windDir[]`, `windTarget[]`, `lastWindChange` — Core 0 only. Never read/write from Core 1.
- `buildHeatPalette()` — Core 1 only. Double-buffer + seq_cst flip keeps Core 0 safe.
- `recalcCooling()` — Core 1 only. Writes `coolMax[]` (atomic array, read Core 0).
- `leds[]` — LEDTask only, and the only buffer render code writes. `ledsOut[]` is what FastLED sends: LEDTask copies a finished frame into it (`StripPort::copyFrame()`, `main.cpp`) when no show is running, and nothing else writes it.
- `FastLED.*` — once `setup()` has run, exactly one task at a time: ShowTask for overlapped frames, LEDTask for serial frames (`StripPort::showHere()`), and LEDTask only when no ShowTask frame is outstanding (it has awaited it). ShowTask never calls FastLED unless notified. `FrameHandOff::send()` (`frame_stats.h`) is the only caller of either path. No `FastLED.clear()`, `setBrightness()` or `show()` in render code: `FastLED.show()` may be running in ShowTask at that moment, and `FastLED.clear()` clears `ledsOut[]`, the frame being sent. Clear `leds[]` with `clearFrame()` (`fire.cpp`); brightness goes through `appliedRaw`.
- Lava, aurora, fireflies render during the show, at a frame rate that is not fixed: nothing in them may change by a fixed amount per frame. Motion takes `dt`; a per-frame blend goes through `blendForDt()`, per-frame randomness through a √dt step like `flyWanderDt()`.
- The fire advances one step per frame and must stay out of `frameOverlapsShow()`: a shorter period speeds the flames up. A longer one slows them: its period is render + show rounded up to the 1 ms tick, so a serial frame is shown by LEDTask itself with only the copy into `ledsOut[]` and the timing of the show in between. No notification, semaphore, delay or hand-over to another task on that path.
- `blankStripForRestart()` — Core 1 only; returns when LEDTask has acknowledged `BLANK_ACK_FRAMES` black frames in a row.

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

## Code style

- No comments explaining WHAT the code does — names do that.
- Comments only for non-obvious WHY: hardware constraints, cross-core invariants, subtle limits.
- No error handling for impossible cases (internal calls, framework guarantees).
- No backwards-compat shims unless explicitly asked.
- Buffer sizes: use `sizeof(buf)` in snprintf, never hardcode. Validate at system boundaries only.
- Magic numbers → named constants in `config.h`. Never inline numbers in logic.

## Adding a new UI parameter

Checklist (in order):

1. `config.h` — add `FOO_DEFAULT`, range limits as `#define`
2. `globals.h` — add `extern std::atomic<uint8_t> uiFoo;`
3. `main.cpp` — add definition `std::atomic<uint8_t> uiFoo{FOO_DEFAULT};`
4. `params.cpp` — add `PARAMS[]` row `{"fo", "foo", &uiFoo, FOO_DEFAULT, FOO_MIN, FOO_MAX, sideEffectOrNullptr, true}` — this alone makes presets, MQTT `firelamp/set` and NVS (`flushPrefs()` saves it under `"foo"`, `loadSettings()` loads and clamps it) pick it up. The NVS key is at most 15 characters and never renamed once shipped. A side-effect that must also run at boot is called at the end of `network.cpp:loadSettings()`, as `buildHeatPalette()` and `recalcCooling()` are
5. `handlers.cpp` — add `handleSetFoo()` + wire in `registerBasicHandlers()`
6. `handlers.cpp:formatState()` — add field to JSON response
7. `fire.cpp` — use `uiFoo` in simulation
8. `ui/js/state.js` — add `applyFoo(n)` (one `applySlider(min, max, ...)` call) and a line in `applyState()`
9. `ui/js/lang.js` — add the label to `TEXT` (EN + RU) and the description buckets to `SLIDER_DESC`
10. `ui/js/sliders.js` — add one `bindSlider('sfo', applyFoo, '/setfoo', min, max);` call
11. `ui/js/ui.js` — add the slider id to `describeAllSliders()`
12. `ui/index.html` — add slider, label, description `<div>`
13. `ui/css/sliders.css` — add styles if needed

Each step is one file. Read only that file.

## UI conventions (ui/js/)

- Style: plain classic scripts sharing one global scope (no modules, no `'use strict'`); `function` for every
  named function, `const`/`let` (never `var`), every top-level name unique across all files, nothing newer than
  ES2020, WHY-only comments. Code that runs at load may only use what earlier files (or lines above) declare.
- All UI text goes through `tr(en, ru)` (`globals.js`). Static labels live in the `TEXT` table in `lang.js`,
  phrases used by more than one file in `PHRASES`; `applyLanguage()` re-applies them on a switch. Add both languages.
- `csrfFetch(url, opts)` — fetch with the CSRF header. Use for all mutating calls (sliders, presets, OTA, etc.).
- `applyBright/applyContrast/applyCooling/applySparking/applyBlend/applyTheme/applyEffect(n)` — apply a server
  value to the UI (`state.js`). The firmware init script in `handleRoot()` calls them by name.
- Slider debounce: 120 ms (`SLIDER_DEBOUNCE_MS`), handled per slider inside `bindSlider()` in `sliders.js`.
- `describeSlider('sid', val)` (`ui.js`) — maps a value to its description text from `SLIDER_DESC` in `lang.js`.
- `$(id)` looks an element up where it is used; DOM ids are shared with CSS and tests, never rename them.
- `build_page.py` assembles `ui/` into `src/page.h` at pre-build time. Order is declared in `CSS_FILES` / `JS_FILES` lists in `build_page.py`.

## Tests — run before every commit

```bash
make test                            # all suites: C++ (Unity), UI JS (node:test), Python (pytest)
make lint                            # eslint (ui/js as one classic-script scope, ES2020; tests as node) + ruff
make sanitize                        # the C++ tests again under ASan/UBSan (also in CI)
make mutants                         # re-introduce every fixed UI bug + hunted regressions; each must fail the suite (~30 s locally, also in CI)
node --check ui/js/<changed>.js      # syntax check any edited JS (it ships as one gzipped bundle)
```

No hardware needed — everything is native (the C++ tests build against the ArduinoJson PlatformIO fetches: run `pio pkg install -e esp32s3` once in a fresh clone). `make test` takes ~4 s; `make mutants` ~30 s locally (~1.5–3 min in CI). If a change
touches a header-only helper tested natively (`text_utils.h`, `ota_utils.h`, `mqtt_state.h`, `json_number.h`, `fire_math.h`,
`effect_math.h`, `lava_math.h`, `aurora_math.h`, `firefly_math.h`, `frame_stats.h`), update the test in the same commit.
`test/native/test_main.cpp` includes the shipped headers and calls their functions; no firmware formula is mirrored there; the one copy left is FastLED 3.9.4's `nblend` (`nblendChannel`), to update if FastLED is upgraded.

`test/ui/*.test.js` run the REAL `ui/js` scripts (in `JS_FILES` order, plus
once as the gzipped bundle that ships) against a virtual clock and a hand-driven
`fetch` — see `test/ui_harness.js`. When you fix a UI bug, add the test that would
have caught it AND a mutant in `test/ui_mutants.js` that re-introduces the bug.
`make mutants` also replays `test/ui_mutants_hunt.json` — plausible regressions an
adversarial hunt produced; a new behaviour must not let any of them survive.

`test/test_consistency.py` cross-checks config.h ranges/defaults against their UI
mirrors (index.html slider attrs, state.js clamps, sliders.js bindSlider bounds, lang.js
SLIDER_DESC buckets, presets.js import keys vs params.cpp). If it fails after your edit, you
changed one side of a mirrored value — fix the other side, don't weaken the test.

The same file also pins firmware source text for invariants that cannot run natively (cross-core, OTA, boot rollback, MQTT, WiFi portal, `/flash`) (statement lists of ShowTask, `StripPort` and the LEDTask loop, literal strings). A deliberate refactor of that code updates those pins in the same commit; the mirrored-value checks above must not be weakened.

`test/ui_mutants.js` and `ui_mutants_hunt.json` find their mutation by a string in the UI source. When the pinned line changes the mutant goes STALE and fails CI: re-target it, never delete it to get green.
