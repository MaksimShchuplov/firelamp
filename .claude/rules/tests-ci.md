---
paths:
  - "test/**"
  - "Makefile"
  - ".github/**"
  - "eslint.config.js"
  - "ruff.toml"
  - "get_version.py"
---

<!-- Loaded automatically when Claude reads or edits a file matching `paths`. This file is the only copy of its text (moved from ARCHITECTURE.md / CODING.md); update it in the same commit as the code it describes. Other agents: read it before touching those files. -->

# Test suites and CI

## Test suites (no hardware required)

```bash
make test                    # all suites; or individually:
make -C test/native          # C++ unit tests (Unity): text_utils, ota_utils (md5, build comparison, first boots after a rollback, upload stall watch), mqtt_state, json_number, fire_math (palette, convection, cooling, the fire step on `random8()` against a frozen copy of the old statements, Xoshiro128, the tongues' step (`tongue_fire.h`) against a frozen copy of the study's variant Z (`tongue_fire_frozen.h`), the two fires compared on the model in `fire_model.h`), the lava/aurora/firefly renderers; needs ArduinoJson from `pio pkg install -e esp32s3`
node test/test_ui.js         # UI tables and helpers on the real scripts: SLIDER_DESC/describeSlider, csrfFetch, applySlider, THEME_COLORS
node --test 'test/ui/*.test.js'  # real ui/js scripts on a virtual clock: polling, sliders, OTA, presets, sheets, lang/MQTT
make lint                    # eslint (ui/js as one ES2020 script scope, duplicate top-level names fail) + ruff
make sanitize                # the C++ tests under ASan/UBSan
make mutants                 # every fixed UI bug re-introduced; the behaviour suite must fail on each
python3 -m pytest test/ -q   # build scripts + config.h↔UI consistency (test_consistency.py)
```

## CI
Every push to `main` builds the firmware, generates `version.json` (git short-SHA + MD5), publishes a versioned release tagged `build-<UTC yyyymmdd-hhmmss>-<sha>` (the timestamp makes a lexicographic sort chronological; the changelog step relies on it) pinned to the built commit, and updates the rolling `latest` release. Runs are serialised by a `concurrency` group; a run that is still *pending* when a newer push lands is replaced, so a commit may get no `build-*` release of its own — its commits appear in the next release's changelog. The OTA endpoint always points to `latest`.

The tests gate the build, so a failure publishes nothing. Order in `build.yml`: lint (`make lint`), pytest, UI tests (`test_ui.js`, `node --test`), UI mutation check, `pio pkg install` (the native tests build against its ArduinoJson), native C++ tests, the same under ASan/UBSan (`make sanitize`), then `pio run`, then the release steps. Those run only if `src/`, `ui/`, `platformio.ini`, `partitions*.csv`, `build_page.py` or `get_version.py` differ from the last `build-*` tag (or on a manual `workflow_dispatch`, or with no tag), so a docs-only or tests-only push builds and tests but offers the lamp no update. The mutation check runs each mutant against its area's test files first and the whole suite only if it survives. A run took ~2.5–4.5 min in Dec 2026 (142–269 s, read from CI history by an audit, before the area-first mutation check; not re-measured). `platformio.ini` pins the platform (`espressif32@7.1.3`) and its Arduino framework exactly.
