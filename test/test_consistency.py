"""
Cross-file consistency tests: config.h is the single source of truth for
parameter ranges/defaults, but the UI mirrors them in four places
(index.html slider attrs, state.js clamps, sliders.js vibration bounds,
lang.js SLIDER_DESC description buckets). These tests catch the drift that
one-file edits inevitably produce — e.g. the historical cooling 45/46,
sparking 36/26 mismatch between index.html and config.h.

Run with:  pytest test/ -v
"""
import pathlib
import re

_ROOT = pathlib.Path(__file__).parent.parent

_CONFIG   = (_ROOT / "src" / "config.h").read_text(encoding="utf-8")
_HTML     = (_ROOT / "ui" / "index.html").read_text(encoding="utf-8")
_STATE    = (_ROOT / "ui" / "js" / "state.js").read_text(encoding="utf-8")
_SLIDERS  = (_ROOT / "ui" / "js" / "sliders.js").read_text(encoding="utf-8")
_GLOBALS  = (_ROOT / "ui" / "js" / "globals.js").read_text(encoding="utf-8")
_LANG     = (_ROOT / "ui" / "js" / "lang.js").read_text(encoding="utf-8")
_PARAMS   = (_ROOT / "src" / "params.cpp").read_text(encoding="utf-8")
_PRESETS  = (_ROOT / "ui" / "js" / "presets.js").read_text(encoding="utf-8")


def _define(name):
    m = re.search(r"#define\s+%s\s+(\d+)" % re.escape(name), _CONFIG)
    assert m, "config.h: missing #define %s" % name
    return int(m.group(1))


# slider id -> config.h prefix
SLIDER_PARAMS = {
    "sb":  "BRIGHT",
    "sc":  "CONTRAST",
    "sco": "COOLING",
    "ssp": "SPARKING",
    "sbl": "BLEND",
}


# ===========================================================================
# index.html slider min/max/value vs config.h *_MIN/*_MAX/*_DEFAULT
# ===========================================================================

def _html_slider(sid):
    m = re.search(r"<input[^>]*id=%s\b[^>]*>" % sid, _HTML)
    assert m, "index.html: no slider with id=%s" % sid
    tag = m.group(0)
    attrs = dict(re.findall(r"(min|max|value)=(\d+)", tag))
    assert set(attrs) == {"min", "max", "value"}, "index.html %s: missing attrs" % sid
    return {k: int(v) for k, v in attrs.items()}


def test_html_slider_ranges_match_config():
    for sid, prefix in SLIDER_PARAMS.items():
        got = _html_slider(sid)
        assert got["min"] == _define(prefix + "_MIN"), "%s min" % sid
        assert got["max"] == _define(prefix + "_MAX"), "%s max" % sid
        assert got["value"] == _define(prefix + "_DEFAULT"), "%s default" % sid


# ===========================================================================
# state.js applySlider(lo, hi, ...) clamps vs config.h
# ===========================================================================

def test_state_js_clamps_match_config():
    fns = {"sb": "applyBright", "sc": "applyContrast", "sco": "applyCooling",
           "ssp": "applySparking", "sbl": "applyBlend"}
    for sid, fn in fns.items():
        m = re.search(r"function %s\(n\) \{[^}]*?applySlider\((\d+), (\d+), \$\('v\w+'\), \$\('%s'\)," % (fn, sid), _STATE)
        assert m, "state.js: %s() does not call applySlider(lo, hi, ..., $('%s'), n)" % (fn, sid)
        prefix = SLIDER_PARAMS[sid]
        assert int(m.group(1)) == _define(prefix + "_MIN"), "%s lo" % fn
        assert int(m.group(2)) == _define(prefix + "_MAX"), "%s hi" % fn


# ===========================================================================
# sliders.js bindSlider(..., min, max) vibration bounds vs config.h
# ===========================================================================

def test_sliders_js_vib_bounds_match_config():
    # bindSlider passes min/max to vibrateAtEnd(); each slider is bound once.
    assert "vibrateAtEnd(+slider.value, min, max);" in _bind_slider_body()
    found = set()
    for m in re.finditer(r"bindSlider\('(s\w+)', apply\w+, '/set\w+', (\d+), (\d+)\);", _SLIDERS):
        sid, lo, hi = m.group(1), int(m.group(2)), int(m.group(3))
        prefix = SLIDER_PARAMS[sid]
        assert lo == _define(prefix + "_MIN"), "bindSlider %s lo" % sid
        assert hi == _define(prefix + "_MAX"), "bindSlider %s hi" % sid
        assert sid not in found, "bindSlider called twice for %s" % sid
        found.add(sid)
    # Without this the test passes vacuously if the bindSlider() call shape ever changes.
    assert found == set(SLIDER_PARAMS), "bindSlider() calls found for %r, expected %r" % (found, set(SLIDER_PARAMS))


def _bind_slider_body():
    m = re.search(r"^function bindSlider\(id, apply, path, min, max\) \{\n(.*?)^\}", _SLIDERS, re.M | re.S)
    assert m, "sliders.js: function bindSlider(id, apply, path, min, max) not found"
    return m.group(1)


def test_slider_debounce_captures_value_at_input_time():
    # Reading slider.value inside the 120 ms setTimeout lets a /state poll that lands
    # mid-debounce rewrite the input, so the request transmits the polled value
    # instead of the user's. The handler must snapshot into a local first.
    h = _bind_slider_body()
    snap = h.find("const value = slider.value;")
    send = h.find("setTimeout(() => csrfFetch(`${path}?v=${value}`), SLIDER_DEBOUNCE_MS)")
    assert snap >= 0, "bindSlider: value not snapshotted"
    assert send >= 0, "bindSlider: debounce still reads the live DOM value"
    assert snap < send, "bindSlider: snapshot must be taken before the debounce is armed"
    # The debounced send must carry only the snapshot, never slider.value.
    assert "slider.value" not in h[send:], "bindSlider: debounce reads slider.value"


# ===========================================================================
# lang.js SLIDER_DESC description buckets: full coverage, contiguous, EN == RU
# ===========================================================================

def _dd_buckets():
    out = {}
    table = re.search(r"^const SLIDER_DESC = \{\n(.*?)^\};", _LANG, re.M | re.S)
    assert table, "lang.js: const SLIDER_DESC table not found"
    for m in re.finditer(r"(s\w+): \{\s*en: (\[\[.*?\]\]),\s*ru: (\[\[.*?\]\]),?\s*\}",
                         table.group(1), re.DOTALL):
        sid = m.group(1)
        out[sid] = {
            lang: [(int(a), int(b))
                   for a, b in re.findall(r"\[(\d+), (\d+), '", m.group(i))]
            for i, lang in ((2, "en"), (3, "ru"))
        }
    return out


def test_dd_buckets_cover_config_ranges():
    dd = _dd_buckets()
    assert set(dd) == set(SLIDER_PARAMS), "SLIDER_DESC sliders != expected set"
    for sid, langs in dd.items():
        prefix = SLIDER_PARAMS[sid]
        lo, hi = _define(prefix + "_MIN"), _define(prefix + "_MAX")
        assert langs["en"] == langs["ru"], "SLIDER_DESC %s: EN/RU boundaries differ" % sid
        b = langs["en"]
        assert b[0][0] == lo, "SLIDER_DESC %s: first bucket starts at %d, want %d" % (sid, b[0][0], lo)
        assert b[-1][1] == hi, "SLIDER_DESC %s: last bucket ends at %d, want %d" % (sid, b[-1][1], hi)
        for (a1, b1), (a2, _) in zip(b, b[1:]):
            assert a2 == b1 + 1, "SLIDER_DESC %s: gap/overlap at %d..%d" % (sid, b1, a2)


# ===========================================================================
# params.cpp registry keys vs presets.js import key list, counts vs config.h
# ===========================================================================

def test_presets_js_keys_match_registry():
    reg = re.findall(r'\{"(\w+)",', _PARAMS)
    assert reg, "params.cpp: PARAMS[] keys not found"
    m = re.search(r"const PRESET_KEYS = \[([^\]]*)\];", _PRESETS)
    assert m, "presets.js: import key list not found"
    assert "for (const key of PRESET_KEYS)" in _PRESETS, "presets.js: import does not use PRESET_KEYS"
    js = re.findall(r"'(\w+)'", m.group(1))
    assert js == [k for k in reg if k != "b"] or js == reg, \
        "presets.js keys %r != params.cpp registry %r" % (js, reg)


def test_button_counts_match_config():
    themes = {int(n) for n in re.findall(r"id=tb(\d+)", _HTML)}
    assert themes == set(range(_define("THEME_COUNT"))), "theme buttons vs THEME_COUNT"
    presets = {int(n) for n in re.findall(r"id=pr(\d+)", _HTML)}
    assert presets == set(range(_define("PRESET_COUNT"))), "preset buttons vs PRESET_COUNT"
    m = re.search(r"^const PRESET_COUNT = (\d+);", _PRESETS, re.M)
    assert m and int(m.group(1)) == _define("PRESET_COUNT"), "presets.js PRESET_COUNT vs config.h"
    assert "pr.slot > PRESET_COUNT - 1" in _PRESETS, "presets.js import slot bound vs PRESET_COUNT"
    m = re.search(r"^const THEME_COUNT = (\d+);", _GLOBALS, re.M)
    assert m and int(m.group(1)) == _define("THEME_COUNT"), "globals.js THEME_COUNT vs config.h"


# ===========================================================================
# MQTT: pl_on/pl_off are used in BOTH directions by HA's default light schema
# (published to cmd_t, and string-compared against the templated state
# payload). If discovery advertises bare ON/OFF, the callback must accept
# them; if it advertises JSON, stat_val_tpl must emit JSON. Changing one side
# alone leaves the HA entity permanently "unknown".
# ===========================================================================

def test_mqtt_discovery_onoff_matches_callback():
    src = (_ROOT / "src" / "mqtt.cpp").read_text(encoding="utf-8")
    advertises_bare = r'\"pl_on\":\"ON\",\"pl_off\":\"OFF\"' in src
    assert advertises_bare, "mqtt.cpp: discovery no longer advertises bare ON/OFF"
    assert 'memcmp(payload, "ON"' in src and 'memcmp(payload, "OFF"' in src, \
        "mqtt.cpp: discovery advertises bare ON/OFF but the callback cannot parse them"
    assert 'value_json.state' in src, "mqtt.cpp: stat_val_tpl no longer yields the bare state"


# ===========================================================================
# PRESET_NAME_MAX_LEN is mirrored as PRESET_NAME_MAX in presets.js clampName() and was
# additionally mirrored as index.html's maxlength — which counts UTF-16 units
# while the firmware counts codepoints. Pin both the number and the algorithm
# shape, and assert maxlength stays off.
# ===========================================================================

def test_preset_name_len_mirrors_config():
    n = _define("PRESET_NAME_MAX_LEN")
    m = re.search(r"^const PRESET_NAME_MAX = (\d+);", _PRESETS, re.M)
    assert m and int(m.group(1)) == n, "presets.js: PRESET_NAME_MAX != PRESET_NAME_MAX_LEN %d" % n
    assert "Array.from(name).slice(0, PRESET_NAME_MAX).join('')" in _PRESETS, \
        "presets.js: clampName() no longer clamps by codepoint"
    # clampName() is defined once and used by both savePreset() and the file import.
    assert _PRESETS.count("clampName(") == 3, "presets.js: expected clampName() definition + 2 uses"
    assert len(re.findall(r"\.slice\(0,", _PRESETS)) == 1, "presets.js: a second, unshared name clamp"
    tag = re.search(r"<input id=prename[^>]*>", _HTML)
    assert tag, "index.html: #prename input not found"
    assert "maxlength" not in tag.group(0), \
        "index.html: maxlength counts UTF-16 units; the clamp belongs in clampName()"


# ===========================================================================
# Boot-loop rollback arming. safeBootCheck() must run before the LED driver
# (a panic inside FastLED init must still be counted), and the counter must be
# cleared from serviceNetwork() after BOOT_STABLE_MS, never from setup() — a
# crash in the first handlers / TLS fetch / MQTT connect must still count.
# Both were regressed once by an "optimisation" that moved them.
# ===========================================================================

def test_boot_rollback_stays_armed():
    main = (_ROOT / "src" / "main.cpp").read_text(encoding="utf-8")
    net = (_ROOT / "src" / "network.cpp").read_text(encoding="utf-8")
    setup = main[main.index("void setup()"):]
    assert setup.index("safeBootCheck()") < setup.index("FastLED.addLeds"), \
        "main.cpp: safeBootCheck() must precede FastLED init"
    assert not re.search(r"^\s*markBootSuccess\(\);", main, re.M), \
        "main.cpp: markBootSuccess() must not be called from setup()"
    assert "BOOT_STABLE_MS" in net and "markBootSuccess()" in net, \
        "network.cpp: markBootSuccess() must be gated on BOOT_STABLE_MS"
    assert _define("BOOT_STABLE_MS") > _define("OTA_CHECK_DELAY_MS") + 10000, \
        "BOOT_STABLE_MS must outlast the first UpdChk TLS fetch"


# ===========================================================================
# FX_COUNT (config.h) is mirrored by the effect buttons in index.html, the
# EFFECT_COUNT in globals.js, the button loops in sliders.js / state.js and
# applyEffect()'s range check.
# ===========================================================================

def test_effect_count_mirrors_config():
    n = _define("FX_COUNT")
    ids = re.findall(r"id=fx(\d+) data-fx=(\d+)", _HTML)
    assert [int(a) for a, _ in ids] == list(range(n)), "index.html: fx buttons != FX_COUNT %d" % n
    assert all(a == b for a, b in ids), "index.html: fx id and data-fx disagree"
    m = re.search(r"^const EFFECT_COUNT = (\d+);", _GLOBALS, re.M)
    assert m and int(m.group(1)) == n, "globals.js: EFFECT_COUNT != FX_COUNT %d" % n
    assert "for (let fx = 0; fx < EFFECT_COUNT; fx++)" in _SLIDERS
    assert "for (let i = 0; i < EFFECT_COUNT; i++) markChoice($(`fx${i}`), i === n);" in _STATE
    assert "if (!(Number.isInteger(n) && n > 0 && n < EFFECT_COUNT)) n = 0;" in _STATE, \
        "state.js: applyEffect() accepts a different effect range than FX_COUNT"


# ===========================================================================
# Source-level pins for firmware fixes that no native test can link against
# (the .cpp files need the Arduino framework).
# ===========================================================================

def _src(name):
    return (_ROOT / "src" / name).read_text(encoding="utf-8")


def test_every_registry_param_is_exposed_everywhere():
    # Adding a param to PARAMS[] but forgetting /state, /debug or the MQTT state
    # (fx was missing from /debug) leaves a field that silently disappears.
    keys = re.findall(r'^\s*\{"(\w+)",\s*&ui', _PARAMS, re.M)
    assert len(keys) >= 7, "params.cpp: registry rows not found"
    handlers, mqtt = _src("handlers.cpp"), _src("mqtt.cpp")
    for k in keys:
        field = '\\"%s\\":%%d' % k
        assert handlers.count(field) >= 2, "handlers.cpp: %s must appear in /state and /debug" % k
        assert mqtt.count(field) >= 1, "mqtt.cpp: %s missing from the published state" % k
    flush = re.search(r"bool flushPrefs\(\)\s*\{(.*?)\n\}", handlers, re.S).group(1)
    written = re.findall(r'putUChar\("(\w+)"', flush)
    # One NVS value per registry param, plus the MQTT "ON" restore point.
    assert len(written) == len(keys) + 1 and "bright_on" in written, \
        "flushPrefs() writes %r, registry has %d params" % (written, len(keys))
    load = re.search(r"void loadSettings\(\)\s*\{(.*?)\n\}", _src("network.cpp"), re.S).group(1)
    read = set(re.findall(r'getUChar\("(\w+)"', load))
    assert set(written) <= read, "saved but never loaded back: %r" % sorted(set(written) - read)


def test_mqtt_on_restore_point_is_shared_and_persisted():
    # A function-local static in the MQTT callback forgot web/preset brightness
    # and reset to 100 on every boot; the restore point is the global instead.
    mqtt = _src("mqtt.cpp")
    assert "static uint8_t last_b" not in mqtt
    assert "uiBright.load(std::memory_order_relaxed), lastOnBright)" in mqtt
    assert "lastOnBright = bd.last_b;" in mqtt
    # markDirty() runs on every parameter change from every source, so a preset
    # or Reset becomes the restore point at once, not only at the next flush.
    globals_h = _src("globals.h")
    mark = re.search(r"inline void markDirty\(\)\s*\{(.*?)\n\}", globals_h, re.S).group(1)
    assert "if (b > 0) lastOnBright = b;" in mark
    for f in ("presets.cpp", "handlers.cpp", "fire.cpp", "mqtt.cpp"):
        assert "markDirty();" in _src(f), "%s: brightness changes must go through markDirty()" % f
    load = re.search(r"void loadSettings\(\)\s*\{(.*?)\n\}", _src("network.cpp"), re.S).group(1)
    assert 'getUChar("bright_on", BRIGHT_DEFAULT), 1, BRIGHT_MAX)' in load, "restore point must be 1..BRIGHT_MAX"


def test_json_params_accept_floats_like_brightness():
    # HA renders input_number states as "60.0"; ArduinoJson stores that as a float,
    # and is<int>() is false for it, so every registry param silently ignored it.
    params_h = _src("params.h")
    assert "is<int>() || doc[p.key].is<float>()" in params_h
    # as<int>() of 1e10 is 0, which would clamp to the minimum instead of the maximum
    assert "as<float>()" in params_h


def test_boot_brightness_state_is_initialised_consistently():
    # appliedRaw and FastLED's scale must start equal, or a saved brightness of 0
    # never reaches FastLED.setBrightness() and the lamp boots at scale 255.
    main = _src("main.cpp")
    assert re.search(r"appliedRaw\s*\{BRIGHT_RAW_BOOT\}", main)
    assert "FastLED.setBrightness(BRIGHT_RAW_BOOT)" in main
    assert re.search(r"#define\s+BRIGHT_RAW_BOOT\s+0\b", _CONFIG)


def test_rollback_happens_once_and_the_flag_is_cleared_on_success():
    boot = _src("boot.cpp")
    crash = boot[boot.index("void safeBootCheck"):boot.index("void markBootSuccess")]
    # tagged with the restored slot, not a bare flag: an older image that never clears
    # the tag must not block a rollback after a later update into the other slot
    assert 'getUInt("rolledto"' in crash and "!alreadyRolledBack" in crash
    assert 'putUInt("rolledto", other->address)' in crash
    assert re.search(r'putUInt\("crashes",\s*0\)', crash), "restored image needs a fresh crash budget"
    assert "blankStripBeforeParking();" in crash
    success = boot[boot.index("void markBootSuccess"):]
    assert 'putUInt("rolledto", 0)' in success


def test_preset_import_flag_is_mirrored_in_firmware_and_ui():
    assert 'hasArg("imp")' in _src("presets.cpp")
    assert "url += '&imp=1';" in _PRESETS


def test_ota_refuses_a_download_without_content_length():
    ota = _src("ota.cpp")
    assert "UPDATE_SIZE_UNKNOWN" not in ota
    assert "fwSize <= 0" in ota


def test_mqtt_backoff_is_reset_by_initmqtt():
    mqtt = _src("mqtt.cpp")
    init = mqtt[mqtt.index("void initMqtt()"):]
    assert "backoff = MQTT_RECONNECT_MIN_MS;" in init[:400]
    assert "static unsigned long backoff" not in mqtt[mqtt.index("void serviceMqtt()"):]
