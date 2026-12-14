---
paths:
  - "src/config.h"
  - "platformio.ini"
  - "partitions_ota_4mb.csv"
---

<!-- Loaded automatically when Claude reads or edits a file matching `paths`. This file is the only copy of its text (moved from ARCHITECTURE.md / CODING.md); update it in the same commit as the code it describes. Other agents: read it before touching those files. -->

# Hardware, key constants, partitions

## Key Constants (src/config.h)

- `COLUMNS 20`, `ROWS 40`, `NUM_LEDS 800`
- `BLEND_DEFAULT 50` — default temporal smoothing; runtime value is `uiBlend` (0 = freeze after a short warm-up, 255 = instant)
- `THEME_DEFAULT 0` — default color theme; 0=Fire 1=Ember 2=Plasma 3=Ice; runtime value is `uiTheme`
- `SPARK_INTENSITY 240` — upper bound of the heat a spark adds (exclusive: sparks add 200–239)
- `BRIGHT_GAMMA 2.2` — perceptual brightness curve
- `PSU_VOLTS 5`, `PSU_MAX_MA 20000` — FastLED power limiter (intentionally above PSU rating)
- `WIFI_PORTAL_TIMEOUT_S 120` — the config portal closes this long after its last page load; the fire runs throughout (the AP callback in `network.cpp` clears `isBooting`)
- `MDNS_NAME "firelamp"`
- `PRESET_COUNT 8` · `THEME_COUNT 4` · `BRIGHT_DEFAULT 100` · `CONTRAST_DEFAULT 50` · `COOLING_DEFAULT 46` · `SPARKING_DEFAULT 26` · `NVS_COMMIT_DELAY_MS 2500` · `UPDCHK_STACK_BYTES 12288`
- The FPS ceiling (WS2812B protocol limit, ~24 ms per frame) is in `render-show.md`.

## Hardware Notes

- **PSU**: Mean Well 60 W (5 V 12 A). FastLED power limiter set to 20 A (100 W) — empirically tuned on the real build, intentionally above PSU rating to allow full brightness, relying on voltage drop along the 800-LED strip to keep real current below 12 A. Do not "correct" it to the PSU datasheet without re-measuring on hardware.
- **Upload**: `--no-stub` flag required, speed 57600 (native USB CDC disabled, `ARDUINO_USB_MODE=0`).

## Flash partition layout
| Partition | Size | Purpose |
|-----------|------|---------|
| nvs | 20 KB | WiFi credentials, lamp settings, crash counter |
| app0 / app1 | 1.75 MB each | OTA dual-bank |
| coredump | 64 KB | Post-mortem crash dump; summarised in `/log` on the next boot, then erased |
| nvs2 | 384 KB | Reserved NVS space |
