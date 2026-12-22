---
paths:
  - "src/mqtt.cpp"
  - "src/mqtt.h"
  - "src/mqtt_state.h"
  - "src/params.cpp"
  - "src/params.h"
  - "src/json_number.h"
  - "ui/js/mqtt.js"
---

<!-- Loaded automatically when Claude reads or edits a file matching `paths`. This file is the only copy of its text (moved from ARCHITECTURE.md / CODING.md); update it in the same commit as the code it describes. Other agents: read it before touching those files. -->

# MQTT, the param registry and NVS

## MQTT

`mqtt.cpp` integrates the lamp as a Home Assistant–compatible MQTT device using the **PubSubClient** library.

**Config** is stored in the `mqtt` NVS namespace (`ip`, `pt`, `u`, `p`, `t`). Password is write-only: `GET /getmqtt` returns `p_set: true/false` but never the plaintext value. Sending `p=-` clears a saved password. An empty `p` keeps it only while the broker address and port stay the same: a save that changes either without a new password drops the saved one (`mqttPasswordAction()`, `mqtt_state.h`), because the lamp would otherwise send it, in the clear, to whatever host the request named. The UI's password hint changes to "New broker: re-enter password" while the address or port field differs from the stored one. All string fields are clamped to 64 chars (`MQTT_TEXT_MAX`) at write time to prevent NVS exhaustion.

**Topics** (default prefix `firelamp`, configurable):
- `firelamp/set` — subscribed; accepts a JSON payload with any subset of `state` (ON/OFF), `b`, `c`, `co`, `sp`, `bl`, `th`, `fx` (0 = flames, 1 = lava lamp, 2 = aurora, 3 = fireflies, 4 = tongues). Numbers may be integers, floats or numeric strings (`50`, `60.0`, `"50"`, `"60.0"` from a Home Assistant template are accepted and truncated); `null`, booleans and non-numeric strings are ignored. State OFF saves the current brightness and sets it to 0; ON restores it. The restore point (`lastOnBright`) is the last non-zero brightness from any source — web slider, MQTT, preset or Reset — and is saved in NVS as `bright_on`, so ON brings back the previous brightness after a reboot or after the web slider was dragged to 0, not 100.
- `firelamp/state` — published **retained** after every received command and on reconnect; mirrors the full lamp state, so an HA restart repopulates the entity immediately.
- `firelamp/avail` — retained availability. `online` is published on connect; `offline` is the broker-held last will, so a power cut marks the lamp unavailable instead of leaving it stuck "on".
- `homeassistant/light/firelamp_<mac>/config` — retained HA MQTT Discovery config published on every connect; HA auto-creates a light entity (on/off, brightness with `bri_scl: 100`, and an effect list: Flames, Lava, Aurora, Fireflies, Tongues). The effect travels as the same `fx` number in `firelamp/set` and `firelamp/state`; HA translates with two templates in the payload (`fx_val_tpl` indexes the name list, `fx_cmd_tpl` looks the name up in a dict literal; both render in Jinja2's sandbox, not tried against a Home Assistant). Retained delivery covers HA restarts. The payload (`mqttDiscoveryPayload()`, `mqtt_state.h`) is 715 B with the default prefix and 1107 B with a 64-char one (both with a 7-character version; 1116 B with a 64-char prefix and a 16-character version, the size the test leaves room for), built in a `MQTT_DISCOVERY_BYTES` (1280) buffer; PubSubClient's packet buffer is `MQTT_BUFFER_BYTES` (1536, its default is 256) and must hold payload + topic + 7. A publish it refuses is logged.

**Reconnect loop** in `serviceMqtt()`: the first attempt (after `initMqtt()` or a dropped connection) is immediate; each failure doubles the back-off from `MQTT_RECONNECT_MIN_MS` (5 s), so the waits are 10, 20, 40 s, capped at `MQTT_RECONNECT_MAX_MS` (60 s); `initMqtt()` resets it, so a corrected config is tried at once. It connects with a MAC-derived `clientId` (`firelamp_<mac24>`). The id must be stable: with a last-will attached, a random id would let a reconnect after a WiFi blip run as a second client while the broker still holds the old session, so the old session's will would fire *after* the new birth message and pin a live lamp to `offline`. A fixed id forces a session takeover instead. `initMqtt()` is called once at boot and again after each `POST /setmqtt` to apply new credentials without a reboot.

## NVS persistence
UI parameters (`bright2`, `contrast`, `cooling`, `sparking`, `blend`, `theme`, `fx`), plus the MQTT ON restore point `bright_on`, are written to the `lamp` NVS namespace after 2.5 s of inactivity (`NVS_COMMIT_DELAY_MS`) to avoid flash wear from slider dragging.

MQTT credentials are written immediately on `POST /setmqtt` (not deferred) since they are set infrequently.

The boot-loop crash counter uses a separate `boot` NVS namespace so it never shares an open `Preferences` handle with the UI params.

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
