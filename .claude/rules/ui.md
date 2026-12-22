---
paths:
  - "ui/**"
  - "test/ui/**"
  - "test/ui_*"
  - "test/test_ui.js"
  - "build_page.py"
---

<!-- Loaded automatically when Claude reads or edits a file matching `paths`. This file is the only copy of its text (moved from ARCHITECTURE.md / CODING.md); update it in the same commit as the code it describes. Other agents: read it before touching those files. -->

# Web UI: browser sync, page shipping, JS conventions

## Browser state sync
The browser polls `/state` every 5 s (`poll.js`). The poll is skipped while the tab is hidden (`document.hidden`); a `visibilitychange` listener in `poll.js` triggers an immediate poll on tab restore. `pausePoll()` / `resumePoll()` in `poll.js` are the single pause path, used by OTA and by the update check (`ota.js`: the firmware fetches from GitHub inside `/checkupdate` and serves nothing else for 15 s or more, so polls would raise a false offline banner; the check is bounded at 120 s (`CHECK_TIMEOUT_MS`), since the firmware can chain the API release lookup, the API `version.json` GET and its redirect, and the direct `version.json` fallback with its ~11 s redirect: up to five TLS connections, each with its own connect timeout and a 15 s `HTTP_TIMEOUT_MS` that restarts per hop, 75 s and more in the tail); `visibilitychange` respects the pause. A `/state` response is discarded if a slider moved while the request was in flight or within the last second, so a stale poll cannot overwrite the user's value; a poll also skips the focused slider for `FOCUS_HOLD_MS` (10 s) after its last input, and no longer, since Chrome and Firefox keep a range input focused after release. `/reset` and `/settheme` apply their own responses directly instead of scheduling a poll.

**Taps and polls**: `invalidatePolls()` (`poll.js`, `pollSeq++`, the same step `pausePoll()` takes) runs at the start of every effect/theme tap, of Reset and of a preset load, so a `/state` request the lamp answered before the tap cannot land after the tap's own answer and restore the old state for up to 5 s. A discarded success still clears the offline banner; a discarded failure is ignored and the interval keeps ticking, so neither the banner logic nor the poll chain changes.

**Instant effect/theme taps**: `tapChoice(kind, n)` (`sliders.js`) highlights the button (and shows/hides the flame sliders) at once with `paintEffect()` / `paintTheme()`, then sends `/setfx` or `/settheme`. `confirmedFx` / `confirmedTh` (`state.js`) hold what the lamp last reported (set by `applyEffect()` / `applyTheme()`, i.e. the init script, polls and answers). A failed or non-2xx answer repaints the confirmed value, and only if no newer tap of the same kind exists (`lastTap[kind]`); an answer to an older tap is applied with `skip` so it updates `confirmed*` but does not repaint (no flash of A over B). While any tap is unanswered (`choicePending`), a poll leaves effect and theme alone; `TAP_TIMEOUT_MS` (10 s) bounds that on a dead connection, after which the tap counts as failed. OTA locks the buttons (disabled), so no tap starts; presets and Reset are not optimistic.

**Preset list**: until `/getpresets` has succeeded once, every slot shows `+`, so each answered `/state` poll retries it (one request at a time, 8 s timeout). A `+` is never trusted on its own, even from a list that loaded: another phone may have saved into that slot since, and `/savepreset` overwrites without asking. A tap or long press on a `+` slot therefore refetches the list first (`editEmptySlot()`) and opens the Save name box only if that refetch succeeded and still shows the slot empty; if the slot is now filled the fresh list is just shown (nothing is loaded or saved), and a failed or error-status refetch opens nothing. "Save to this slot" on a filled slot's action sheet is a deliberate overwrite and opens the name box directly.

**Browser offline detection**: `pollFails` increments on each failed `/state` fetch; `showOffline()` fires at 3 consecutive failures (~15 s). Any successful `/state` response (even one discarded by the slider gate), or `/loadpreset` resets `pollFails` and calls `hideOffline()`.

**Home-screen app**: `GET /manifest.json` (PROGMEM) makes the page installable as a home-screen app on iOS and Android. There is no service worker: browsers expose `navigator.serviceWorker` only in secure contexts, and the lamp is served over plain HTTP (`http://firelamp.local` or its IP), so one could never register; it was removed rather than kept as dead code. With the lamp off, an installed app shows the browser's own offline page.

**How the page ships**: `build_page.py` (pre-build) writes `src/page.h`: a small HTML shell, the CSS and the JS each joined from `ui/` and gzipped byte for byte (there is no minifier, so the build cannot change what the code means), the manifest and the icon. The shell links them as `/app.css?v=<hash>` and `/app.js?v=<hash>`, where the hash is of the uncompressed content, so the browser caches them for good and an OTA that changes a file changes its URL; the shell itself is `no-cache`. The shell starts as `<html class=ld>` and `.ld body{visibility:hidden}` (first rule of `base.css`) keeps it blank until the init script `handleRoot()` appends has applied the live values; that script removes the class as its first statement, so a failed `app.js` still shows the page with HTML defaults. Both the rule and that order are load-bearing: without them the page briefly shows the default slider positions. Load: ~32 KB the first time (~23 KB of it shell, CSS and JS, plus the 8 KB `/icon.png`), ~6 KB after that (was ~50 KB every time); sizes from the built `page.h` symbols, not a browser measurement.

**Effect buttons**: five in one row, in the order Flames, Tongues, Lava, Aurora, Fireflies (`fx0`, `fx4`, `fx1`, `fx2`, `fx3`: the ids are the lamp's `fx` numbers, the two fires sit together). `FIRE_EFFECTS` (`globals.js`, `[0, 4]`) lists the effects the flame sliders shape; `applyEffect()` hides `#fireopts` for every other one. The English labels are also the Home Assistant effect names (`MQTT_FX_NAMES`, checked by `test_consistency.py`). The buttons share the spare width equally (`flex:1 1 auto`): at equal widths the longest name touched its border on a 390 px iPhone. Under 430 px the row (`.fxrow`) gets a 4 px gap and 10 px type without letter spacing: at 11 px with letter spacing the five names need 287 px in English and 278 px in Russian, and the row has only 246 px at a 320 px viewport and 283 px at 360 px; compact, they need 233 / 226 px. Narrower than that (a viewport under ~310 px in English, ~300 px in Russian) it wraps to a second row instead of overflowing. Checked in headless Chrome (not on a phone) at 320, 360, 375, 390, 393, 402, 414, 430 and 440 px: one row in both languages, 2–3 px between a label and its border at 320 px, 6 px or more from 360 px up.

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
