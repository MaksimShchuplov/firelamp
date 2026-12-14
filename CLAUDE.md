# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Git workflow

Always commit and push directly to `main`. Do not create feature branches unless explicitly asked.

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

## Choosing models for subagents

The owner has authorised this: pick the model and reasoning effort for each
subagent or workflow stage yourself, matched to how hard that piece of work is.
Do not ask first. Rough guide:

- **haiku**, low effort: mechanical, fully specified work. Searches, listing
  call sites, applying a known edit across files, pulling facts from CI logs,
  doc-consistency sweeps.
- **sonnet**, medium effort: routine work with clear acceptance criteria.
  Tests written to a spec, small bug fixes, UI text and layout tweaks.
- **The most capable model available (opus / fable)**, high effort: open-ended
  or risky work. Cross-core concurrency and memory ordering; OTA, boot, flash
  and NVS paths; anything that changes how the lamp looks; design decisions;
  adversarially verifying findings.
- `max` effort only when the owner asks for it.

When the choice mattered, mention it in one line in the report. This rule covers
model and effort selection only. It does not by itself authorise large
multi-agent fan-outs; ask before running one at scale.

## Fire Lamp in brief

ESP32-S3 firmware for an 800-LED WS2812B fire-effect lamp (20 columns × 40 rows).
Web UI served from PROGMEM over WiFi. OTA updates from GitHub Releases. Core 0
runs LEDTask (render) and ShowTask (`FastLED.show()` for the overlapped effects);
Core 1 runs `loop()`: web server, MQTT, deferred NVS writes.

```bash
pio run -e esp32s3                        # compile
pio run -e esp32s3 -t upload              # flash via USB
pio device monitor --baud 115200          # serial output
pio run -e esp32s3 -t upload && pio device monitor   # flash + monitor
```

`FIRMWARE_VERSION` is injected automatically from `git rev-parse --short HEAD` by `get_version.py`.

## Where the detail lives

Area detail is in `.claude/rules/*.md`. Each file has `paths:` frontmatter, and
Claude Code loads it by itself when you read or edit a matching file; nothing
else loads it. Each fact has one home: update the rule file in the same commit
as the code. `ARCHITECTURE.md` is only the index and the per-file project map.
If you work on an area without opening its files (planning, review, a question),
read its rule file yourself.

| `.claude/rules/` | Covers | Loads with |
|-----------|--------|------------|
| `render-show.md` | dual-core split, render/show overlap, FPS ceiling, cross-core atomics, palette flip, frame timing | `main.cpp`, `frame_stats.h`, `fire.cpp` |
| `effects.md` | fire warm-up, lava, aurora, fireflies, `dt` rescaling, palette seams | `fire*`, `effect_math.h`, `lava*`, `aurora*`, `firefl*` |
| `ota-boot-network.md` | WiFi provisioning and portal, OTA flow, restart blank, crash counter, rollback, crash dump | `ota*`, `boot.cpp`, `network.cpp`, `flash.cpp`, `certs.h` |
| `mqtt-params.md` | MQTT topics and reconnect, NVS persistence, new-UI-parameter checklist | `mqtt*`, `params*`, `json_number.h`, `ui/js/mqtt.js` |
| `http.md` | HTTP API table, Host/CSRF rules, route ownership, shared helpers, handler pattern | `handlers.cpp`, `presets.cpp`, `net_helpers.h`, `text_utils.h`, `pwa.cpp`, other route owners |
| `ui.md` | `/state` polling, preset list, offline banner, how the page ships, JS conventions | `ui/**`, UI tests, `build_page.py` |
| `tests-ci.md` | what each suite covers, CI order and release gate | `test/**`, `Makefile`, `.github/**`, lint configs |
| `hardware-config.md` | key constants, PSU/power limiter, upload flags, partition table | `config.h`, `platformio.ini`, partitions CSV |

## File routing — read only what you need

These rules exist so AI-assisted edits stay scoped: touch one file, load one file.

| Task | Read |
|------|------|
| New HTTP endpoint | The module that owns it (handlers/presets/ota/mqtt/flash/pwa) |
| New constant / limit | `config.h` only |
| Slider param range | `config.h` only (`*_MIN`/`*_MAX`) — single source for HTTP, MQTT, NVS clamp |
| Param registry (key/NVS key/range/default/side-effect) | `params.cpp` (+ `params.h` for `ParamDesc` / `applyJsonParams`) |
| Add a UI parameter | the 13-step checklist in `.claude/rules/mqtt-params.md` |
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

## Never break these

**The look.** Before changing anything that alters how the lamp *looks*, read
`ROADMAP.md`: its "Rejected" section records visual behaviour that looks like a
bug, is not, and has already been "fixed" and reverted more than once. Two
examples: the dark palette seams in `heatRamp()` (`effects.md`), and the power
limiter set above the PSU rating (`hardware-config.md`); also the `y == 1`
convection edge clamp.

**Concurrency.**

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

## Code style

- No comments explaining WHAT the code does — names do that.
- Comments only for non-obvious WHY: hardware constraints, cross-core invariants, subtle limits.
- No error handling for impossible cases (internal calls, framework guarantees).
- No backwards-compat shims unless explicitly asked.
- Buffer sizes: use `sizeof(buf)` in snprintf, never hardcode. Validate at system boundaries only.
- Magic numbers → named constants in `config.h`. Never inline numbers in logic.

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
`effect_math.h`, `lava_math.h`, `aurora_math.h`, `firefly_math.h`, `tongue_fire.h`, `frame_stats.h`), update the test in the same commit.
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
