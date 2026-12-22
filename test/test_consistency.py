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
        m = re.search(r"function %s\(n\) \{[^}]*?applySlider\((\d+), (\d+), \$\('v\w+'\), \$\('%s'\),"
                      % (fn, sid), _STATE)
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
        for (_a1, b1), (a2, _) in zip(b, b[1:], strict=False):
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
    payload = _fn_body(_src("mqtt_state.h"), "inline int mqttDiscoveryPayload(")
    advertises_bare = r'\"pl_on\":\"ON\",\"pl_off\":\"OFF\"' in payload
    assert advertises_bare, "mqtt_state.h: discovery no longer advertises bare ON/OFF"
    assert 'memcmp(payload, "ON"' in src and 'memcmp(payload, "OFF"' in src, \
        "mqtt.cpp: discovery advertises bare ON/OFF but the callback cannot parse them"
    assert 'value_json.state' in payload, "mqtt_state.h: stat_val_tpl no longer yields the bare state"
    assert "mqttDiscoveryPayload(payload, sizeof(payload), uid, t, FIRMWARE_VERSION)" in src


def test_mqtt_discovery_effects_use_the_fx_number_the_lamp_already_speaks():
    # Home Assistant picks an effect by name; the lamp keeps one "fx" number in
    # firelamp/set and firelamp/state. The two templates translate, so the state
    # JSON and the callback need no effect name of their own.
    payload = _fn_body(_src("mqtt_state.h"), "inline int mqttDiscoveryPayload(")
    assert "[value_json.fx]" in payload and r'{\\\"fx\\\":{{ {%s}[value] }}}' in payload
    mqtt = _src("mqtt.cpp")
    assert r'\"fx\":%d' in _fn_body(mqtt, "void mqttPublishState()"), "firelamp/state must carry fx"
    row = re.search(r'\{\s*"fx"\s*,[^}]*\}', _src("params.cpp")).group(0)
    assert row.rstrip("} ").endswith("true"), "fx must stay settable through firelamp/set (autoJson)"
    ui_names = re.findall(r"<button class=\"tbtn fxbtn[^>]*data-fx=(\d)>([^<]+)<", _HTML)
    fw_names = re.findall(r'"([^"]+)"', re.search(r"MQTT_FX_NAMES\[\] = \{([^}]*)\}", _src("mqtt_state.h")).group(1))
    assert [n for _, n in sorted(ui_names)] == fw_names, "HA effect names differ from the web UI's buttons"


def test_mqtt_discovery_buffers_come_from_config_and_a_refused_publish_is_logged():
    # PubSubClient drops a packet larger than its buffer and says so only through
    # publish()'s return value; the sizes themselves are checked by the native
    # test test_mqtt_discovery_fits_the_buffers.
    mqtt = _src("mqtt.cpp")
    assert "mqttClient.setBufferSize(MQTT_BUFFER_BYTES);" in mqtt
    disc = _fn_body(mqtt, "static void publishDiscovery()")
    assert "char payload[MQTT_DISCOVERY_BYTES];" in disc
    assert "if (!mqttClient.publish(topic, payload, true))" in disc
    assert _define("MQTT_BUFFER_BYTES") > _define("MQTT_DISCOVERY_BYTES")


# ===========================================================================
# DNS rebinding. A page on the attacker's own name, re-pointed at the lamp's
# address, is same-origin: it can send X-Requested-With and read the answers.
# Only the Host header gives it away, so every guard must look at it.
# ===========================================================================

def test_state_changing_requests_check_the_host_header():
    handlers = _src("handlers.cpp")
    guard = _fn_body(handlers, "bool isWebRequest()")
    assert 'server.header("X-Requested-With") != "firelamp"' in guard
    assert "return requireLampHost();" in guard
    host = _fn_body(handlers, "bool hostIsLamp()")
    assert "isLampHost(host.c_str(), MDNS_NAME, WiFi.localIP().toString().c_str()," in host
    # hostHeader() is never cleared by the core: a request without a Host would be
    # judged by the previous one. Collected headers are reset per request.
    assert 'server.header("Host")' in host
    assert not any("hostHeader()" in _code(p.name) for p in (_ROOT / "src").glob("*.cpp"))
    net = _src("network.cpp")
    assert re.search(r'hdrs\[\] = \{"X-Requested-With", "Host"\};', net)
    assert "server.collectHeaders(hdrs, sizeof(hdrs) / sizeof(hdrs[0]));" in net
    assert "server.send(403" in _fn_body(handlers, "bool requireLampHost()")
    # The route that matters most: an upload is not a handler that can call isWebRequest().
    flash = _src("flash.cpp")
    start = flash[flash.index("UPLOAD_FILE_START"):flash.index("UPLOAD_FILE_WRITE")]
    assert 's_flashAuth = (server.header("X-Requested-With") == "firelamp") && hostIsLamp();' in start


def test_the_fire_random_sequence_is_still_stirred_on_core_0():
    # A model of the fire showed that without these extra draws the fire is
    # brighter, leans to one side and can repeat itself (config.h FIRE_RNG_STIR_MS).
    src = (_ROOT / "src" / "fire.cpp").read_text(encoding="utf-8")
    body = src[src.index("void fireEffect()"):]
    body = body[:body.index("// Render with temporal blend.")]
    assert "esp_random() % (uint32_t)(ROWS * COLUMNS)" in body
    assert "FIRE_RNG_STIR_MS" in body
    assert "fireStep(heat, coolSnap, windDir, sparking, stirAt, rng);" in body
    step = (_ROOT / "src" / "fire_math.h").read_text(encoding="utf-8")
    step = step[step.index("inline void fireStep("):]
    loop = step[:step.index("convectHeat(")]
    assert loop.index("y * COLUMNS + x == stirAt") < loop.index("k < FIRE_RNG_STIR_DRAWS; k++) (void)rng.byte();") \
        < loop.index("rng.below(cmax)")
    assert "#define FIRE_RNG_STIR_MS            5000" in _CONFIG
    assert "#define FIRE_RNG_STIR_DRAWS         40" in _CONFIG


def test_the_first_fire_still_draws_from_random8_and_the_second_never_does():
    # FX_FIRE's look includes random8()'s sequence, and fireStep() is held to the
    # old statements natively only on a source that maps to random8() like this.
    # FX_FIRE_TONGUES must leave that sequence and FX_FIRE's flames alone.
    fire = (_ROOT / "src" / "fire.cpp").read_text(encoding="utf-8")
    lcg = fire[fire.index("struct Lcg8 {"):fire.index("};", fire.index("struct Lcg8 {"))]
    assert "uint8_t byte()                          { return random8(); }" in lcg
    assert "uint8_t below(uint8_t lim)              { return random8(lim); }" in lcg
    assert "uint8_t between(uint8_t lo, uint8_t hi) { return random8(lo, hi); }" in lcg
    wind = fire[fire.index("void updateWind() {"):fire.index("void recalcCooling()")]
    assert re.search(r"if \(millis\(\) - lastWindChange > WIND_CHANGE_INTERVAL\) \{\s*Lcg8 rng;\s*"
                     r"windRetarget\(windTarget, rng\);\s*lastWindChange = millis\(\);\s*\}\s*"
                     r"windEase\(windDir, windTarget\);", wind)
    # LEDTask still runs FX_FIRE's wind under every effect, so its draws from
    # random8() do not depend on the effect selected.
    main = (_ROOT / "src" / "main.cpp").read_text(encoding="utf-8")
    loop = main[main.index("static void ledTask(void *)"):]
    assert loop.index("updateWind();") < loop.index("fireEffect();")
    body = fire[fire.index("void fireEffect()"):]
    tongue_branch = body[body.index("if (fx == FX_FIRE_TONGUES) {"):]
    tongue_branch = tongue_branch[:tongue_branch.index("} else {")]
    assert "field = fireTonguesStep(coolSnap, sparking);" in tongue_branch
    assert not re.search(r"random8|esp_random|\bheat\b|windDir", tongue_branch)
    tongues = re.sub(r"//[^\n]*", "", (_ROOT / "src" / "fire_tongues.cpp").read_text(encoding="utf-8"))
    shared = r"\brandom(8|16)\b|\bleds|\bwindDir\b|\bwindTarget\b|\blastWindChange\b|\bheat\b|FastLED"
    assert not re.search(shared, tongues), \
        "fire_tongues.cpp must keep to its own flames, gust and random source"
    # The step itself sees only what it is passed: no globals, no FastLED.
    step = re.sub(r"//[^\n]*", "", (_ROOT / "src" / "tongue_fire.h").read_text(encoding="utf-8"))
    assert re.findall(r'#include "([^"]+)"', step) == ["config.h", "fire_math.h"]
    assert not re.search(r"\brandom(8|16)\b|FastLED|\bLcg8\b|millis|esp_random", step)
    assert "s_rng.x = Xoshiro128::seeded(esp_random(), esp_random(), esp_random(), esp_random());" in tongues
    # The Sparking slider goes in as it is (the step has its own mapping), and the
    # gust is the step's own; FX_FIRE's call stays fireStep() on random8().
    assert "tongueFireStep(s_heat, coolSnap, sparking, s_state, s_rng);" in tongues
    # The palette is fed the swayed copy, after the step, from the same source;
    # the heat itself is never shifted by the sway.
    assert re.search(r"tongueFireStep\(s_heat, coolSnap, sparking, s_state, s_rng\);\s*"
                     r"tongueSway\(s_heat, s_shown, s_state, s_rng\);\s*return s_shown;", tongues)
    assert "tongueGustRetarget(s_state, s_rng);" in tongues
    assert "WIND_CHANGE_INTERVAL" in tongues
    # Its cooling ceilings: the same per-row draws as FX_FIRE's, mapped its own way,
    # written on Core 1 into an atomic array that only fx 4 reads.
    cool = fire[fire.index("void recalcCooling()"):fire.index("void updatePowerCalc()")]
    assert re.search(r"const uint32_t draw = band\.lo \+ esp_random\(\) % \(uint32_t\)\(band\.hi - band\.lo\);\s*"
                     r"coolMax\[y\]\s*= coolMaxFor\(draw\);\s*tongueCoolMax\[y\] = tongueCoolMaxFor\(draw\);", cool)
    globals_h = (_ROOT / "src" / "globals.h").read_text(encoding="utf-8")
    assert "extern std::atomic<uint8_t> tongueCoolMax[ROWS];" in globals_h
    assert "const std::atomic<uint8_t> *cool = (fx == FX_FIRE_TONGUES) ? tongueCoolMax : coolMax;" in body
    assert "fireStep(heat, coolSnap, windDir, sparking, stirAt, rng);" in body


def test_both_fires_are_serial_frames_and_show_the_flame_sliders():
    # A fire advances one step per frame; rendered during the show it would run
    # faster. The web UI hides the flame sliders for every effect not in its list.
    stats = (_ROOT / "src" / "frame_stats.h").read_text(encoding="utf-8")
    assert "return fxSlot < FX_COUNT && fxSlot != FX_FIRE && fxSlot != FX_FIRE_TONGUES;" in stats
    fires = [_define("FX_FIRE"), _define("FX_FIRE_TONGUES")]
    m = re.search(r"^const FIRE_EFFECTS = \[([\d, ]+)\];", _GLOBALS, re.M)
    assert m and [int(v) for v in m.group(1).split(",")] == fires, "globals.js: FIRE_EFFECTS != the two fires"
    assert "document.body.classList.toggle('nofire', !FIRE_EFFECTS.includes(n));" in _STATE
    dispatch = _fire_effect_body()
    assert "if (fx != FX_FIRE && fx != FX_FIRE_TONGUES) {" in dispatch
    # Separate flames: at Blend 0 the one fire's picture must not freeze under the other.
    assert re.search(r"static uint8_t lastFire = FX_FIRE;\s*if \(fx != lastFire\) fireFrames = 0;\s*lastFire = fx;",
                     dispatch)


def test_the_page_opened_by_another_name_redirects_to_the_lamp_ip():
    # Under a router name (firelamp.lan) every change would get 403 while the
    # page looked fine; the redirect sends the browser where requests work.
    # /flash too: the upload form used to open and then refuse the upload.
    src = _src("handlers.cpp")
    redirect = _fn_body(src, "bool redirectedToLampIp(const char *path)")
    # served as is when there is no IP to send to, or no Host (it would loop)
    assert ('if (server.header("Host").isEmpty() || hostIsLamp() || WiFi.status() != WL_CONNECTED) return false;'
            in redirect)
    assert 'sendHeader("Location", "http://" + WiFi.localIP().toString() + path);' in redirect
    assert "302" in redirect
    root = _fn_body(src, "static void handleRoot()")
    assert root.index('if (redirectedToLampIp("/")) return;') < root.index("X-Content-Type-Options")
    page = _fn_body(_src("flash.cpp"), "static void handleFlashPage()")
    assert page.index('if (redirectedToLampIp("/flash")) return;') < page.index("server.send(200")


def test_a_refused_flash_upload_says_why():
    done = _fn_body(_src("flash.cpp"), "static void handleFlashDone()")
    refused = _block(done, "if (!s_flashAuth)")
    assert "if (isWebRequest()) server.send(400" in refused
    assert refused.rstrip().endswith("return;"), "a refused upload must never reach the restart"
    assert '"Forbidden"' not in done


def test_readable_endpoints_with_something_to_hide_check_the_host_header():
    # No CSRF header on these (the page and a browser tab read them plainly), but
    # a rebound page must not: broker and username, addresses, crash backtraces.
    handlers = _src("handlers.cpp")
    for sig, src in (("static void handleGetMqtt()", _src("mqtt.cpp")),
                     ("static void handleInfo()", handlers),
                     ("static void handleLog()", handlers)):
        body = _fn_body(src, sig)
        assert body.index("if (!requireLampHost()) return;") < body.index("server.send"), sig


def test_setmqtt_does_not_send_the_saved_password_to_a_new_broker():
    save = _fn_body(_src("mqtt.cpp"), "static void handleSetMqtt()")
    assert "mqttPasswordAction(pw.c_str(), ip != mqIp || pt != mqPt)" in save
    assert 'if      (pwAction == MqttPwAction::Clear) p.remove("p");' in save
    assert 'else if (pwAction == MqttPwAction::Store) p.putString("p", pw);' in save
    assert save.count('p.putString("p"') == 1 and save.count('p.remove("p")') == 1
    # decided before initMqtt() reloads mqIp/mqPt from what was just written
    assert save.index("mqttPasswordAction(") < save.index("initMqtt();")


# ===========================================================================
# GitHub fetches: every TLS client gets the trust store and the handshake bound,
# and a failed fetch logs the TLS layer's reason, not only HTTPClient's -1.
# ===========================================================================

def test_every_github_connection_bounds_its_tls_handshake():
    ota = _src("ota.cpp")
    prep = _fn_body(ota, "static void prepareTls(WiFiClientSecure &client)")
    assert "client.setCACertBundle(x509_crt_bundle_start);" in prep
    assert "client.setHandshakeTimeout(TLS_HANDSHAKE_TIMEOUT_S);" in prep
    assert ota.count("setCACertBundle(") == 1, "a TLS client set up outside prepareTls() has the core's 120 s handshake"
    assert ota.count("WiFiClientSecure client;") + ota.count("WiFiClientSecure dlClient;") \
        + ota.count("WiFiClientSecure directClient;") == 4
    assert "prepareTls(client);" in _fn_body(ota, "static bool resolveReleaseAssets(")
    assert "prepareTls(client);" in _fn_body(ota, "static int openAsset(")
    # seconds, and no longer than one request may take
    assert re.search(r"#define\s+TLS_HANDSHAKE_TIMEOUT_S\s+\(HTTP_TIMEOUT_MS / 1000\)", _src("config.h"))


def test_a_failed_github_fetch_logs_the_tls_error():
    ota = _src("ota.cpp")
    log = _fn_body(ota, "logFetchFailure(const char *what, int code, WiFiClientSecure &client)")
    assert "client.lastError(tls, sizeof(tls))" in log
    assert ota.count("logFetchFailure(") == 5, "definition + release API, version.json, both firmware GETs"
    for fn in ("static bool resolveReleaseAssets(", "static bool fetchVersionJson("):
        body = _fn_body(ota, fn)
        assert body.index("logFetchFailure(") < body.index("http.end()"), "lastError() is read from the live client"


def test_the_ota_failure_log_describes_the_attempt_that_failed():
    # WiFiClientSecure::connect() leaves _lastError alone when DNS fails, so the
    # retry needs a client of its own; and when the retry is not made, `code` is
    # still the refused asset's and must not be logged as the direct URL's.
    upd = _fn_body(_code("ota.cpp"), "static void handleUpdate()")
    retry = _block(upd, "if (code != 200 && fwUrl != FIRMWARE_URL)")
    no_md5 = _block(retry, "if (!fetchVersionJson(VERSION_URL, ver, md5, buildN) || !isValidMd5(md5))")
    assert "isUpdating.store(false" in no_md5 and no_md5.rstrip().endswith("return;")
    assert "logFetchFailure(" not in no_md5
    after = retry[retry.index(no_md5):]
    assert "used = &directClient;" in after
    assert "openAsset(http, directClient, FIRMWARE_URL" in after
    assert 'logFetchFailure("OTA firmware fetch", code, *used);' in upd
    # http is destroyed first: its destructor stops the client it points to
    assert upd.index("WiFiClientSecure directClient;") < upd.index("HTTPClient http;")


# ===========================================================================
# Core dump summary in /log: only on the boot after a crash, and erased once
# read, so one old crash is not reported as the cause of every later one.
# ===========================================================================

def test_crash_dump_is_reported_once_and_before_the_led_tasks():
    boot = _src("boot.cpp")
    rep = _fn_body(boot, "void reportCrashDump()")
    assert rep.index("if (!rb.report && !resetWasCrash()) return;") < rep.index("esp_core_dump_get_summary(")
    assert rep.index("esp_core_dump_get_summary(") < rep.index("esp_core_dump_image_erase()")
    assert "CRASH_BT_FRAMES" in rep
    was = _fn_body(boot, "static bool resetWasCrash()")
    for reason in ("ESP_RST_PANIC", "ESP_RST_INT_WDT", "ESP_RST_TASK_WDT", "ESP_RST_WDT"):
        assert reason in was
    assert "if (!resetWasCrash()) return;" in _fn_body(boot, "void safeBootCheck()")
    setup = _fn_body(_src("main.cpp"), "void setup()")
    # after the blank (a latched bright frame goes dark first), before any LED
    # task exists (the erase stops both cores for its flash operations)
    report = setup.index("reportCrashDump();")
    assert setup.index("FastLED.clear(true);") < report < setup.index("xTaskCreatePinnedToCore")
    # one LOG_BUF_WIDTH line holds the prefix and " 0x%08lx" per frame
    width = int(re.search(r"#define\s+LOG_BUF_WIDTH\s+(\d+)", _src("globals.h")).group(1))
    assert len("[ERROR] 1234567ms crash backtrace (corrupted):") + 11 * _define("CRASH_BT_FRAMES") < width


def test_a_rollback_is_recorded_after_it_is_certain_and_reported_by_the_restored_image():
    boot = _code("boot.cpp")
    check = _fn_body(boot, "void safeBootCheck()")
    rolled = _block(check, "Update.rollBack())")
    # the counters first, the record after, and nothing between it and the restart
    # that a failed write could divert
    order = [rolled.index(s) for s in ('putUInt("crashes", 0)', 'putUInt("rolledto", other->address)',
                                       'p.putUInt("badbuild", std::max<uint32_t>(BUILD_N, p.getUInt("badbuild", 0)));',
                                       'putUInt("rbelf", imageTag(restored))', "ESP.restart();")]
    assert order == sorted(order)
    assert "return" not in rolled
    for key in ("badbuild", "rbelf", "rbstate"):
        assert boot.index("Update.rollBack()") < boot.index('"%s"' % key)
    load = _fn_body(boot, "static RollbackBoot loadRollbackRecord()")
    assert "bootAfterRollback = rb.restored;" in load
    assert 'rolledBackBuild = p.getUInt("badbuild", 0);' in load
    # no dump is read unless the attempt is on record first
    assert 'if (rb.report && p.putUChar("rbstate", RB_REPORTING) == 0) rb.report = false;' in load
    rep = _fn_body(boot, "void reportCrashDump()")
    assert rep.index("loadRollbackRecord()") < rep.index("if (rb.skipDump)") < rep.index("esp_core_dump_image_check()")
    assert _block(rep, "if (rb.skipDump)").rstrip().endswith("return;")
    assert rep.index("esp_core_dump_image_erase()") < rep.index("if (rb.report) finishRollbackReport();")
    # /info and the badge need the record for as long as the restored image runs
    success = _fn_body(boot, "void markBootSuccess()")
    for key in ("badbuild", "rbelf", "rbstate"):
        assert key not in success
    assert '\\"rolled_back\\":%s' in _fn_body(_src("handlers.cpp"), "static void handleInfo()")


def test_the_build_rolled_back_from_is_not_offered_again():
    ota = _code("ota.cpp")
    assert "updatePending = isOfferedBuild(buildN, ver, rolledBackBuild);" in ota
    chk = _fn_body(ota, "static void handleCheckUpdate()")
    assert "bool avail = isOfferedBuild(buildN, ver, rolledBackBuild);" in chk
    assert '\\"latest_rolled_back\\":" + (!avail && isNewerBuild(buildN, ver)' in chk
    # /flash stays the way to install that build by hand
    assert "rolledBackBuild" not in _src("flash.cpp")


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
    # In any order on the page (the second fire sits next to the first), each once.
    assert sorted(int(a) for a, _ in ids) == list(range(n)), "index.html: fx buttons != FX_COUNT %d" % n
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
    keys = [r[0] for r in _registry_rows()]
    assert len(keys) >= 7, "params.cpp: registry rows not found"
    handlers, mqtt = _src("handlers.cpp"), _src("mqtt.cpp")
    for k in keys:
        field = '\\"%s\\":%%d' % k
        assert handlers.count(field) >= 2, "handlers.cpp: %s must appear in /state and /debug" % k
        assert mqtt.count(field) >= 1, "mqtt.cpp: %s missing from the published state" % k
    # Every registry param is saved and loaded back through its nvsKey; the MQTT
    # "ON" restore point is the only value written by hand.
    flush = re.search(r"bool flushPrefs\(\)\s*\{(.*?)\n\}", handlers, re.S).group(1)
    assert re.search(r"for \(size_t i = 0; i < PARAM_COUNT; i\+\+\)\s*"
                     r"ok &= \(prefs\.putUChar\(PARAMS\[i\]\.nvsKey, \*PARAMS\[i\]\.value\) != 0\);", flush)
    assert re.findall(r'putUChar\("(\w+)"', flush) == ["bright_on"]
    load = re.search(r"void loadSettings\(\)\s*\{(.*?)\n\}", _src("network.cpp"), re.S).group(1)
    assert "for (size_t i = 0; i < PARAM_COUNT; i++)" in load
    assert "prefs.getUChar(p.nvsKey, p.def)" in load
    assert "constrain(v, (int)p.lo, (int)p.hi)" in load, "loaded values must be clamped to the registry range"
    assert re.findall(r'getUChar\("(\w+)"', load) == ["bright_on"]


# (JSON key, NVS key, atomic, default, lo, hi) exactly as loadSettings() and
# flushPrefs() spelled them out before they were driven from PARAMS[]. Lamps in
# the field hold their settings under these NVS keys, so none may change.
_LEGACY_NVS_ROWS = [
    ("b",  "bright2",  "uiBright",   "BRIGHT_DEFAULT",   "BRIGHT_MIN",   "BRIGHT_MAX"),
    ("c",  "contrast", "uiContrast", "CONTRAST_DEFAULT", "CONTRAST_MIN", "CONTRAST_MAX"),
    ("co", "cooling",  "uiCooling",  "COOLING_DEFAULT",  "COOLING_MIN",  "COOLING_MAX"),
    ("sp", "sparking", "uiSparking", "SPARKING_DEFAULT", "SPARKING_MIN", "SPARKING_MAX"),
    ("bl", "blend",    "uiBlend",    "BLEND_DEFAULT",    "BLEND_MIN",    "BLEND_MAX"),
    ("th", "theme",    "uiTheme",    "THEME_DEFAULT",    "0",            "THEME_COUNT-1"),
    ("fx", "fx",       "uiFx",       "FX_DEFAULT",       "0",            "FX_COUNT-1"),
]


def _registry_rows():
    return re.findall(r'^\s*\{"(\w+)",\s*"(\w+)",\s*&(\w+),\s*([\w-]+),\s*([\w-]+),\s*([\w-]+),',
                      _PARAMS, re.M)


def test_registry_nvs_keys_match_the_saved_settings():
    rows = _registry_rows()
    assert rows[:len(_LEGACY_NVS_ROWS)] == _LEGACY_NVS_ROWS
    nvs = [r[1] for r in rows] + ["bright_on"]
    assert len(set(nvs)) == len(nvs), "two values would share one NVS key: %r" % nvs
    # NVS keys are at most 15 characters (NVS_KEY_NAME_MAX_SIZE 16 with the NUL).
    assert all(len(k) <= 15 for k in nvs), nvs


def test_boot_runs_every_registry_side_effect_after_the_load():
    # loadSettings() stores the saved values without firing onChange, so the
    # derived state (palette, cooling table) is built by hand after the loop. A
    # param added with a new onChange would otherwise boot with that state stale.
    load = re.search(r"void loadSettings\(\)\s*\{(.*?)\n\}", _src("network.cpp"), re.S).group(1)
    calls = re.findall(r"^    (\w+)\(\);$", load[load.index("constrain(v, (int)p.lo, (int)p.hi)"):], re.M)
    assert calls[:3] == ["applyBrightness", "buildHeatPalette", "recalcCooling"], calls
    on_change = re.findall(r'^\s*\{"\w+",.*,\s*(\w+),\s*(?:true|false)\},', _PARAMS, re.M)
    assert len(on_change) == len(_registry_rows())
    assert set(on_change) - {"nullptr"} <= set(calls), "onChange never run at boot: %r" % on_change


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
    assert "v.is<int>() || v.is<float>()" in _fn_body(_src("json_number.h"), "bool jsonNumber(")
    # as<int>() of 1e10 is 0, which would clamp to the minimum instead of the maximum
    assert "as<float>()" in _src("json_number.h")
    assert "jsonNumber(doc[p.key], f)" in params_h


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


def _fn_body(src, signature):
    start = src.index(signature)
    end = src.index("\n}\n", start)
    return src[start:end]


def test_ota_download_keeps_its_own_idle_deadline():
    # http.setTimeout() only reaches WiFiClientSecure's private timeout; Stream's
    # stays at 1 s, so a readBytes() that waits for data ended the download at the
    # first 1 s stall. The loop must wait for available() data under its own deadline.
    upd = _fn_body(_src("ota.cpp"), "static void handleUpdate()")
    loop = upd[upd.index("getStreamPtr()"):]
    assert "available()" in loop
    assert re.search(r"millis\(\)\s*-\s*\w+\s*>=\s*OTA_DOWNLOAD_TIMEOUT_MS", loop)
    assert "connected()" in loop, "a closed stream must end the wait at once"


def test_ota_asset_refusal_falls_back_to_the_direct_urls():
    ota = _src("ota.cpp")
    info = _fn_body(ota, "static bool fetchVersionInfo(")
    after_lookup = info[info.index("fetchVersionJson(verUrl"):]
    assert "VERSION_URL" in after_lookup and "FIRMWARE_URL" in after_lookup, \
        "a refused version.json asset GET must switch to the direct pair"
    upd = _fn_body(ota, "static void handleUpdate()")
    retry = upd[upd.index("openAsset(http, dlClient, fwUrl"):upd.index("getStreamPtr()")]
    # md5 re-read from the same place the binary now comes from
    assert "fetchVersionJson(VERSION_URL" in retry and "FIRMWARE_URL" in retry
    assert "dlClient.stop()" in retry, "the refused api.github.com keep-alive socket must not be reused"


def test_flash_upload_shortens_keepalive_before_the_header_check():
    flash = _src("flash.cpp")
    start = flash[flash.index("UPLOAD_FILE_START"):flash.index("UPLOAD_FILE_WRITE")]
    assert start.index("shortenUploadKeepalive();") < start.index("X-Requested-With")
    for opt, const in (("TCP_KEEPIDLE", "FLASH_KEEPALIVE_IDLE_S"),
                       ("TCP_KEEPINTVL", "FLASH_KEEPALIVE_INTVL_S"),
                       ("TCP_KEEPCNT", "FLASH_KEEPALIVE_COUNT")):
        assert opt in flash and const in flash
        _define(const)
    assert "SO_KEEPALIVE" in flash


def test_flash_stall_watch_is_armed_only_while_the_core_waits_for_bytes():
    flash = _code("flash.cpp")
    assert _define("FLASH_STALL_TIMEOUT_MS") >= 30000
    assert 'server.on("/flash", HTTP_POST, handleFlashDone, watchedFlashUpload);' in flash
    assert _statements(_fn_body(flash, "static void watchedFlashUpload()").split("{", 1)[1]) == [
        "pauseStallWatch()",
        "const HTTPUploadStatus status = server.upload().status",
        "if (status == UPLOAD_FILE_START) beginStallWatch()",
        "handleFlashUpload()",
        "if (status == UPLOAD_FILE_START || status == UPLOAD_FILE_WRITE) armStallWatch()",
        "else endStallWatch()",
    ]
    # The core closes its reference to a failed socket before it calls the handler:
    # without one of our own the timer could shut down a reused descriptor.
    assert "s_uploadClient = server.client();" in _fn_body(flash, "static void beginStallWatch()")
    assert "s_uploadClient = WiFiClient();" in _fn_body(flash, "static void endStallWatch()")
    timer = _fn_body(flash, "static void onStallTimer(TimerHandle_t)")
    order = [timer.index(s) for s in ("xSemaphoreTake(s_stallLock, portMAX_DELAY)",
                                      "takeStalled(millis(), FLASH_STALL_TIMEOUT_MS)",
                                      "shutdown(fd, SHUT_RDWR)", "xSemaphoreGive(s_stallLock)")]
    assert order == sorted(order)
    assert "LOG_" not in timer and "close(" not in timer
    for fn in ("static void pauseStallWatch()", "static void armStallWatch()"):
        body = _fn_body(flash, fn)
        assert body.index("xSemaphoreTake(") < body.index("s_stall.") < body.index("xSemaphoreGive(")
    # an aborted upload leaves Update ready for the next one
    aborted = flash[flash.index("up.status == UPLOAD_FILE_ABORTED"):flash.index("static void watchedFlashUpload()")]
    assert "if (s_flashAuth) Update.abort();" in aborted


def test_boot_does_not_claim_a_bootloader_rollback_it_does_not_have():
    # initArduino() marks a new image valid before setup() unless the sketch
    # overrides verifyRollbackLater(); only then could markBootSuccess() cancel one.
    boot = _src("boot.cpp")
    overridden = any("verifyRollbackLater" in p.read_text(encoding="utf-8")
                     for p in (_ROOT / "src").glob("*.cpp"))
    if not overridden:
        assert not re.search(r"rollback cancelled|cancels any pending OTA", boot, re.I)


def test_mqtt_brightness_is_clamped_as_float():
    mqtt = _src("mqtt.cpp")
    assert 'mqttClampBright(bVal)' in mqtt
    assert '(int)doc["b"]' not in mqtt
    # the value comes from jsonNumber() as a float (as<float>), never as<int>()
    helper = _fn_body(_src("json_number.h"), "bool jsonNumber(")
    assert "as<float>()" in helper and "as<int>()" not in helper


def test_mqtt_numbers_go_through_one_shared_helper():
    mqtt, params_h = _src("mqtt.cpp"), _src("params.h")
    assert 'jsonNumber(doc["b"], bVal)' in mqtt
    assert "jsonNumber(doc[p.key], f)" in params_h
    assert "mqttNumberFromText(" in _fn_body(_src("json_number.h"), "bool jsonNumber(")
    assert '#include "json_number.h"' in params_h
    for src in (mqtt, params_h):
        assert 'doc["b"].is<int>()' not in src and "doc[p.key].is<int>()" not in src


def test_format_state_comment_lists_the_keys_it_sends():
    hdr = _src("net_helpers.h")
    documented = re.search(r"Formats current lamp state into buf as JSON \{([^}]*)\}", hdr).group(1).split(",")
    fmt = _fn_body(_src("handlers.cpp"), "void formatState(")
    assert documented == re.findall(r'\\"(\w+)\\":', fmt)
    flush = _fn_body(_src("handlers.cpp"), "bool flushPrefs(")
    if '"bright_on"' in flush:
        assert "bright_on" in hdr[hdr.index("bool flushPrefs") - 300:hdr.index("bool flushPrefs")]


def test_info_reports_frame_timing_for_a_phone_browser():
    # /debug needs the CSRF header, which a phone browser cannot send.
    src = (_ROOT / "src" / "handlers.cpp").read_text(encoding="utf-8")
    body = src[src.index("static void handleInfo()"):]
    body = body[:body.index("\n}\n")]
    for field in ('fps', 'frame_us', 'render_us', 'show_us', 'fx'):
        assert '\\"%s\\":' % field in body, field
    assert "framePeriodUs" in body and "frameRenderUs" in body and "frameShowUs" in body


def test_update_check_and_info_report_build_numbers():
    # ota.js tells a same-SHA rebuild from the old image by build_n.
    chk = _fn_body(_src("ota.cpp"), "static void handleCheckUpdate()")
    assert '\\"current_build_n\\":" + String((uint32_t)BUILD_N)' in chk
    assert '\\"latest_build_n\\":" + String(buildN)' in chk
    info = _fn_body(_src("handlers.cpp"), "static void handleInfo()")
    assert '\\"build_n\\":%lu' in info and "(unsigned long)BUILD_N" in info


# ===========================================================================
# /debug: the frame timing and stack headroom measured on the real lamp. The
# numbers are only as good as the fields that carry them.
# ===========================================================================

def _debug_handler():
    return re.sub(r"//[^\n]*", "", _fn_body(_src("handlers.cpp"), "static void handleDebug()"))


def test_debug_sends_every_field_the_api_table_names():
    arch = (_ROOT / ".claude" / "rules" / "http.md").read_text(encoding="utf-8")
    row = re.search(r"^\| `GET /debug` \|.*$", arch, re.M).group(0)
    fields = re.findall(r"`([a-z_]+)`", row)
    assert {"led_stack_free", "show_stack_free", "loop_stack_free", "render_us", "show_us", "frame_us",
            "fps", "render_us_fx", "render_peak_us"} <= set(fields)
    body = _debug_handler()
    for field in fields:
        assert '\\"%s\\":' % field in body, "/debug does not send %s" % field
    # NULL = the calling task: /debug is served from loopTask, the stack in question.
    assert "uxTaskGetStackHighWaterMark(NULL)" in body
    assert "fx < FX_COUNT" in body, "render_us_fx must carry one value per effect"
    assert "~%d frames" % (1 << _define("FRAME_EMA_SHIFT")) in row
    window = _define("FRAME_PEAK_WINDOW")
    assert "last %d–%d frames" % (window, 2 * window) in row


def test_frame_stats_treat_every_overlay_of_fire_effect_as_no_effect():
    # LEDTask attributes a frame's render time from outside fireEffect(). A new
    # overlay mode it does not know would be averaged into the selected effect.
    overlays = set(re.findall(r"if \((is[A-Z]\w*)\.load\(", _fire_effect_body()))
    assert overlays == {"isBlanking", "isBooting", "isUpdating"}
    slot = _fn_body(_src("main.cpp"), "static uint8_t renderedFxSlot()")
    assert set(re.findall(r"\b(is[A-Z]\w*)\.load\(", slot)) == overlays


def test_a_frame_during_which_the_mode_changed_is_shown_serially_and_counts_toward_no_effect():
    # Core 1 can switch the mode between LEDTask's first read and the one inside
    # fireEffect(). Taking the slot read before the render would overlap a frame
    # that is already fire (a lava-to-fire switch) or the blank, and average its
    # render time into an effect that is no longer drawing.
    loop = _block(_fn_body(_code("main.cpp"), "static void ledTask(void *)"), "for (;;)")
    assert loop.index("const uint8_t  slotBefore = renderedFxSlot();") < loop.index("fireEffect();") \
        < loop.index("const uint8_t fxSlot = (renderedFxSlot() == slotBefore) ? slotBefore : FRAME_FX_NONE;") \
        < loop.index("stats.addRender(fxSlot, start, rendered);") < loop.index("handOff.send(port, fxSlot);") \
        < loop.index("publishFrameStats(stats, fxSlot);")
    assert loop.count("fxSlot") == 4 and loop.count("slotBefore") == 3


def test_debug_json_fits_its_buffer_with_every_number_at_its_type_maximum():
    # snprintf truncates silently and the result is no longer JSON.
    body = _debug_handler()
    size = int(re.search(r"char j\[(\d+)\];", body).group(1))
    start = body.index("snprintf(j, sizeof(j),")
    call = body[start:body.index(");", start)]
    fmt = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', call)).replace('\\"', '"')
    assert call.count("FIRMWARE_VERSION") == 1
    u32, i32, sha, ip, ssid_bytes = 10, 11, 40, 15, 32
    widest = {
        '"ssid":"%s"': 2 * ssid_bytes,                 # every byte escaped
        '"ip":"%s"': ip,
        '[%s]': (u32 + 1) * _define("FX_COUNT") - 1,
    }
    length = sha
    for spec, width in widest.items():
        assert fmt.count(spec) == 1, spec
        fmt = fmt.replace(spec, spec.replace("%s", ""))
        length += width
    assert "%s" not in fmt
    for spec, width in (("%lu", u32), ("%u", u32), ("%d", i32)):
        length += fmt.count(spec) * width
        fmt = fmt.replace(spec, "")
    assert "%" not in fmt
    assert length + len(fmt) + 1 <= size, "worst case %d B for char j[%d]" % (length + len(fmt) + 1, size)


def test_info_json_fits_its_buffer_with_every_number_at_its_type_maximum():
    body = re.sub(r"//[^\n]*", "", _fn_body(_src("handlers.cpp"), "static void handleInfo()"))
    size = int(re.search(r"char j\[(\d+)\];", body).group(1))
    start = body.index("snprintf(j, sizeof(j),")
    call = body[start:body.index(");", start)]
    for macro, widest in (("FIRMWARE_VERSION", "f" * 40), ("__DATE__", "Dec 22 2026"), ("__TIME__", "00:00:00")):
        call = call.replace(macro, '"%s"' % widest)
    fmt = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', call[:call.index("(unsigned)(ESP")])).replace('\\"', '"')
    length = 0
    for spec, width in (('"ip":"%s"', 15), ('"reset":"%s"', len("deepsleep")), ('"rolled_back":%s', len("false"))):
        assert fmt.count(spec) == 1, spec
        fmt = fmt.replace(spec, spec.replace("%s", ""))
        length += width
    assert "%s" not in fmt
    for spec, width in (("%lu", 10), ("%u", 10), ("%d", 11)):
        length += fmt.count(spec) * width
        fmt = fmt.replace(spec, "")
    assert "%" not in fmt
    assert length + len(fmt) + 1 <= size, "worst case %d B for char j[%d]" % (length + len(fmt) + 1, size)


# ===========================================================================
# WiFi provisioning: with credentials saved, a failed boot join must not open
# the open "FireLamp-Setup" AP (its /u takes firmware from anyone in radio
# range). The portal stays the first-setup path, and comes back only as a
# time-gated, non-blocking fallback while there is no link.
# ===========================================================================

def test_boot_portal_is_skipped_only_when_credentials_are_saved():
    net = _src("network.cpp")
    start = _fn_body(net, "void startNetwork()")
    assert net.count("setEnableConfigPortal(") == 1, \
        "network.cpp: setEnableConfigPortal() must be set in one place only"
    m = re.search(r"const bool (\w+) = WiFi\.mode\(WIFI_STA\) && wm\.getWiFiIsSaved\(\);", start)
    assert m, "startNetwork(): the saved check must bring the WiFi driver up first " \
              "(getWiFiIsSaved() reads garbage before esp_wifi_init)"
    guard = "if (%s) wm.setEnableConfigPortal(false);" % m.group(1)
    assert guard in start, "startNetwork(): the boot portal may be disabled only when credentials are saved"
    assert start.index(m.group(0)) < start.index(guard) < start.index("wm.autoConnect("), \
        "startNetwork(): the portal must be disabled before autoConnect()"


def test_fallback_portal_is_time_gated_and_non_blocking():
    net = _src("network.cpp")
    assert net.count("startConfigPortal(") == 1, "network.cpp: one fallback portal call site"
    opener = _fn_body(net, "static void openFallbackPortal()")
    assert "startConfigPortal(" in opener
    assert opener.index("server.stop();") < opener.index("startConfigPortal("), \
        "openFallbackPortal(): our server must free port 80 before the portal binds it"
    assert opener.index("wm.setConfigPortalBlocking(false);") < opener.index("startConfigPortal("), \
        "openFallbackPortal(): a blocking portal would stall loop() for the whole timeout"
    closer = _fn_body(net, "static void serviceFallbackPortal()")
    assert "wm.process();" in closer and "server.begin();" in closer
    assert "lastLinkAt = millis();" in closer, "the next fallback must wait a full period again"

    service = _fn_body(net, "void serviceNetwork()")
    branches = re.search(
        r"if \(fallbackPortalOpen\) \{\s*serviceFallbackPortal\(\);\s*\}"
        r" else if \(WiFi\.status\(\) == WL_CONNECTED\) \{\s*lastLinkAt = millis\(\);"
        r".*?\} else if \(millis\(\) - lastLinkAt > WIFI_PORTAL_FALLBACK_MS\) \{\s*openFallbackPortal\(\);"
        r"\s*\} else if \(millis\(\) - wifiRetryAt > WIFI_RETRY_MS\)",
        service, re.S)
    assert branches, "serviceNetwork(): the fallback must open only after WIFI_PORTAL_FALLBACK_MS " \
                     "without a link, and the reconnect loop must not run while the portal is open"
    assert net.count("openFallbackPortal()") == 2, "openFallbackPortal(): definition + the one gated call"
    fallback = _define("WIFI_PORTAL_FALLBACK_MS")
    assert fallback >= 5 * 60 * 1000, "a short router outage must not open the AP"
    assert fallback > 4 * _define("WIFI_RETRY_MS")


def _fire_effect_body():
    src = re.sub(r"//[^\n]*", "", _src("fire.cpp"))
    start = src.index("{", src.index("void fireEffect()")) + 1
    depth = 1
    for i in range(start, len(src)):
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        if depth == 0:
            return src[start:i]
    raise AssertionError("fire.cpp: unbalanced fireEffect()")


def test_every_frame_the_fire_does_not_draw_restarts_its_warm_up():
    # At Blend 0 nblend writes nothing, so a branch that leaves another frame in
    # leds[] without zeroing fireFrames would freeze that frame instead of the
    # flames. fireBlendStep() is unit-tested natively; the resets live only here.
    body = _fire_effect_body()
    step = body.index("fireBlendStep(uiBlend.load(std::memory_order_relaxed), fireFrames)")
    assert "effectiveBlend(" not in body, "the fire step must go through fireBlendStep()"
    assert re.search(r"static\s+uint16_t\s+fireFrames\s*=\s*0;", body)
    assert len(re.findall(r"\bfireFrames\b(?!\s*=\s*0;)", body)) == 1, \
        "fireFrames may only be declared, reset to 0 and passed to fireBlendStep()"

    blocks, depth, open_at = [], 0, None
    for i, ch in enumerate(body):
        if ch == "{":
            depth += 1
            if depth == 1:
                open_at = i
        elif ch == "}":
            depth -= 1
            if depth == 0:
                blocks.append((open_at, i))
    early = [m.start() for m in re.finditer(r"\breturn\s*;", body) if m.start() < step]
    assert len(early) >= 4, "expected the blanking, boot, OTA and other-effect returns"
    for pos in early:
        block = next((body[a:b] for a, b in blocks if a < pos < b), None)
        assert block is not None, "an early return outside a branch skips the fire step for good"
        assert re.search(r"\bfireFrames\s*=\s*0;", block), \
            "fireEffect(): a branch returning before the fire step does not reset fireFrames:\n" + block[:200]
    for renderer in ("clearFrame()", "lavaEffect()", "auroraEffect()", "firefliesEffect()",
                     "fireTonguesStep(coolSnap, sparking)"):
        assert renderer in body[:step], renderer


# ===========================================================================
# Render / show overlap. LEDTask renders into leds[]; ledsOut[] goes to the
# strip through FastLED, from ShowTask for the frames LEDTask renders the next
# one behind, from LEDTask itself for every other (serial) frame. The order of
# the steps is FrameHandOff::send() in frame_stats.h, run natively against a
# model of the two tasks; what the steps do on the lamp is StripPort in
# main.cpp, which nothing but the hardware can exercise and these tests pin.
# ===========================================================================

def _code(name):
    return re.sub(r"//[^\n]*", "", _src(name))


def _block(code, opener):
    """The braces-balanced body that follows `opener` (a nested function or a struct)."""
    start = code.index("{", code.index(opener)) + 1
    depth = 1
    for i in range(start, len(code)):
        depth += {"{": 1, "}": -1}.get(code[i], 0)
        if depth == 0:
            return code[start:i]
    raise AssertionError("unbalanced block after %r" % opener)


def _statements(body):
    return [st.strip() for st in re.sub(r"\s+", " ", body).split(";") if st.strip()]


_FASTLED_CALL = re.compile(r"\bFastLED\.\w+(?=\s*[<(])")
_TASK_SWITCH = re.compile(r"\b(xTaskNotify\w*|ulTaskNotify\w*|xSemaphore\w+|xQueue\w+|vTaskDelay\w*|delay|yield)\s*\(")


def _strip_port():
    return _block(_code("main.cpp"), "struct StripPort {")


def test_fastled_is_driven_by_one_led_task_at_a_time_after_setup():
    # FastLED.show() reads the scale and rewrites the dither mode, and
    # FastLED.clear() clears the registered array, the frame being sent: one
    # FastLED call in the render path, or from the task that does not hold the
    # frame, is a race or a black flash. ShowTask shows the overlapped frames,
    # LEDTask the serial ones (StripPort::showHere), each when the other is not
    # inside FastLED; FrameHandOff::send() orders that and is tested natively.
    main = _code("main.cpp")
    port = _strip_port()
    show_here = _block(port, "void showHere()")
    assert _FASTLED_CALL.findall(port) == ["FastLED.show"]
    assert _FASTLED_CALL.findall(show_here) == ["FastLED.show"]
    assert _FASTLED_CALL.findall(_fn_body(main, "static void showTask(void *)")) == ["FastLED.show"]
    allowed = {
        "main.cpp": ("static void showTask(void *)", "void setup()"),
        "boot.cpp": ("static void blankStripBeforeParking()",),
        "fire.cpp": ("void blankStripForRestart()",),
    }
    for path in sorted((_ROOT / "src").glob("*.cpp")):
        code = _code(path.name)
        if path.name == "main.cpp":
            code = code.replace(show_here, "")
        for signature in allowed.get(path.name, ()):
            body = _fn_body(code, signature)
            assert _FASTLED_CALL.search(body), "%s: %s no longer drives FastLED" % (path.name, signature)
            code = code.replace(body, "")
        assert not _FASTLED_CALL.findall(code), \
            "%s: FastLED called outside ShowTask / StripPort::showHere / setup" % path.name
    for header in sorted((_ROOT / "src").glob("*.h")):
        assert not _FASTLED_CALL.findall(_code(header.name)), header.name
    # The one call left in fire.cpp is the fallback for a lamp with no LEDTask.
    blank = _fn_body(_code("fire.cpp"), "void blankStripForRestart()")
    assert _FASTLED_CALL.findall(blank) == ["FastLED.clear"]
    assert blank.index("if (!ledTaskHandle)") < blank.index("FastLED.clear(true)")
    assert blank.index("return;") < blank.index("isBlanking.store(true)")

    # ShowTask never calls FastLED unless notified, and reports every frame it has shown.
    show = _statements(_block(_fn_body(main, "static void showTask(void *)"), "for (;;)"))
    assert show == [
        "ulTaskNotifyTake(pdTRUE, portMAX_DELAY)",
        "if (s_showLatchGap) keepLatchGap()",
        "const uint8_t scale = s_showScale",
        "s_showStartUs = micros()",
        "FastLED.show(scale)",
        "s_showEndUs = micros()",
        "xSemaphoreGive(s_showDone)",
    ], show
    # One notification, one frame: sent only for an overlapped frame, and
    # collected only by the wait that FrameHandOff::send() puts before LEDTask's
    # next copy or show.
    assert main.count("xTaskNotifyGive(") == 1 and main.count("xSemaphoreTake(") == 1
    assert main.count("xSemaphoreGive(") == 1 and main.count("ulTaskNotifyTake(") == 1
    assert _statements(_block(port, "void showInShowTask(bool afterOverlap)")) == [
        "s_showScale = appliedRaw.load(std::memory_order_relaxed)",
        "s_showLatchGap = afterOverlap",
        "xTaskNotifyGive(showTaskHandle)",
    ]
    # A hung transmission must leave LEDTask blocked, so its watchdog fires: no
    # timeout on the wait for ShowTask, and FastLED's own wait is portMAX_DELAY.
    assert _statements(_block(port, "void awaitShowTask()")) == [
        "xSemaphoreTake(s_showDone, portMAX_DELAY)",
        "stats.addShow(s_showStartUs, s_showEndUs)",
    ]
    assert "FASTLED_RMT_MAX_TICKS_FOR_GTX_SEM" not in _src("main.cpp") + _src("config.h") \
        + (_ROOT / "platformio.ini").read_text()


def test_a_serial_frame_is_shown_by_led_task_itself_without_a_hand_off():
    # The fire's period is render + show rounded up to the 1 ms tick. A
    # notification, two task switches and a semaphore between the two were
    # enough to push a fire frame past a tick on a lamp whose render + show ends
    # just short of one: 1 ms more in 25. The copy and the timing are all that is left.
    port = _strip_port()
    assert _statements(_block(port, "void showHere()")) == [
        "const uint32_t start = micros()",
        "FastLED.show(appliedRaw.load(std::memory_order_relaxed))",
        "stats.addShow(start, micros())",
    ]
    assert _statements(_block(port, "void copyFrame()")) == ["memcpy(ledsOut, leds, sizeof(ledsOut))"]
    for method in ("void showHere()", "void copyFrame()", "void keepLatchGap()", "bool sentBlack()",
                   "void acknowledgeBlank()"):
        assert not _TASK_SWITCH.search(_block(port, method)), "StripPort::%s must not block or wake a task" % method
    # LEDTask's loop: render, the hand-off, the statistics, the tick delay. Nothing
    # that shows, copies or wakes a task outside FrameHandOff::send().
    loop = _statements(_block(_fn_body(_code("main.cpp"), "static void ledTask(void *)"), "for (;;)"))
    assert loop[-5:] == [
        "stats.addRender(fxSlot, start, rendered)",
        "handOff.send(port, fxSlot)",
        "publishFrameStats(stats, fxSlot)",
        "esp_task_wdt_reset()",
        "vTaskDelay(pdMS_TO_TICKS(1))",
    ], loop
    task = _fn_body(_code("main.cpp"), "static void ledTask(void *)")
    assert re.search(r"FrameStats\s+stats;\s*FrameHandOff\s+handOff;\s*StripPort\s+port\{stats\};", task)
    assert len(_TASK_SWITCH.findall(task)) == 1 and "memcpy" not in task and "showTaskHandle" not in task
    # The order of the steps is run natively (test_main.cpp, FrameHandOff); here,
    # that the serial branch is the one that does not reach ShowTask.
    send = _block(_code("frame_stats.h"), "void send(Port &port, uint8_t fxSlot)")
    overlapped, serial = send[send.index("if (frameOverlapsShow(fxSlot)) {"):].split("} else {", 1)
    assert "port.showInShowTask(afterOverlap);" in overlapped and "showHere" not in overlapped
    assert "port.showHere();" in serial and "ShowTask" not in serial


def test_the_strip_is_registered_as_leds_out_and_rendered_as_leds():
    registered = re.findall(r"FastLED\.addLeds<[^>]*>\((\w+),", _code("main.cpp") + _code("boot.cpp"))
    assert registered == ["ledsOut", "ledsOut"], registered
    for name in ("fire.cpp", "fire_tongues.cpp", "lava.cpp", "aurora.cpp", "fireflies.cpp"):
        code = _code(name)
        uses = [line.strip() for line in code.splitlines() if "ledsOut" in line]
        assert all("calculate_unscaled_power_mW(ledsOut, NUM_LEDS)" in u for u in uses), \
            "%s: render code may only read ledsOut[], for the power estimate: %r" % (name, uses)
    # After setup() the copy in StripPort::copyFrame() is the only write, and
    # FrameHandOff::send() makes it only once ShowTask's frame is out.
    after_setup = _code("main.cpp")
    after_setup = after_setup.replace(_fn_body(after_setup, "void setup()"), "")
    uses = [line.strip() for line in after_setup.splitlines() if "ledsOut" in line]
    assert uses == [
        "CRGB     ledsOut[NUM_LEDS];",
        "for (const CRGB &c : ledsOut)",
        "void copyFrame() { memcpy(ledsOut, leds, sizeof(ledsOut)); }",
    ], uses


def test_show_task_outranks_led_task_on_the_same_core():
    assert _define("SHOWTASK_PRIORITY") > _define("LEDTASK_PRIORITY") >= 1
    setup = _code("main.cpp")[_code("main.cpp").index("void setup()"):]
    show = re.search(r'xTaskCreatePinnedToCore\(showTask, "ShowTask", SHOWTASK_STACK_BYTES, NULL,\s*'
                     r'SHOWTASK_PRIORITY, &showTaskHandle, (\d)\)', setup)
    led = re.search(r'xTaskCreatePinnedToCore\(ledTask, "LEDTask", LEDTASK_STACK_BYTES, NULL,\s*'
                    r'LEDTASK_PRIORITY, &ledTaskHandle, (\d)\)', setup)
    assert show and led and show.group(1) == led.group(1) == "0"
    assert show.start() < led.start(), "LEDTask may notify ShowTask from its first frame"
    # The first show stays in setup(), on Core 1: that is where the driver allocates its interrupt.
    assert setup.index("FastLED.clear(true);") < show.start()
    assert _define("SHOWTASK_STACK_BYTES") >= 4096
    # LEDTask runs the same FastLED.show() for serial frames, under its own frame and the renderers'.
    assert _define("LEDTASK_STACK_BYTES") >= _define("SHOWTASK_STACK_BYTES")
    assert _define("STRIP_LATCH_US") >= 280, "WS2812B reset time"


def test_only_a_frame_that_follows_an_overlapped_one_is_held_for_the_latch_gap():
    # A frame that follows a serial one comes after LEDTask's tick delay and its
    # render, as it always did. Held for the gap as well, a fire frame can miss
    # the next tick: 1 ms more on its period, a slower fire. A frame that follows
    # an overlapped one can be ready the moment that show ends, and is held by
    # whichever task shows it.
    main = _code("main.cpp")
    assert _statements(_block(main, "static void keepLatchGap()")) == \
        ["while (micros() - s_showEndUs < STRIP_LATCH_US) {}"]
    assert main.count("STRIP_LATCH_US") == 1
    assert main.count("keepLatchGap()") == 4, "definition, ShowTask, StripPort's method and its forwarding call"
    show = _fn_body(main, "static void showTask(void *)")
    assert show.index("ulTaskNotifyTake(") < show.index("if (s_showLatchGap) keepLatchGap();") \
        < show.index("FastLED.show(scale);")
    port = _strip_port()
    assert _statements(_block(port, "void keepLatchGap()")) == ["::keepLatchGap()"]
    assert main.count("s_showLatchGap =") == 1 and "s_showLatchGap = afterOverlap;" in port
    # The gap is kept only after an overlapped frame, so it counts from the end
    # of ShowTask's show; LEDTask times its own show without touching it.
    ends = re.findall(r"FastLED\.show\(scale\);\s*s_showEndUs = micros\(\);", main)
    assert len(ends) == main.count("s_showEndUs =") == 1, "written by ShowTask only"
    send = _block(_code("frame_stats.h"), "void send(Port &port, uint8_t fxSlot)")
    assert send.index("const bool afterOverlap = inFlight;") < send.index("if (inFlight) port.awaitShowTask();") \
        < send.index("port.showInShowTask(afterOverlap);") < send.index("if (afterOverlap) port.keepLatchGap();") \
        < send.index("port.showHere();")
    assert send.count("keepLatchGap") == 1


def test_restart_blanking_waits_for_the_black_frame_in_the_safe_order():
    blank = _fn_body(_code("fire.cpp"), "void blankStripForRestart()")
    # Request, then reset the acknowledgement, both seq_cst (see the comment there).
    assert blank.index("isBlanking.store(true);") < blank.index("stripBlanked.store(false);") \
        < blank.index("while (!stripBlanked.load() && millis() - asked < BLANK_TIMEOUT_MS)")
    # The last bit being out is not the frame being latched: no reset before the strip has taken it over.
    assert blank.index("while (!stripBlanked.load()") < blank.index("delayMicroseconds(STRIP_LATCH_US);")
    assert "if (isBlanking.load()) {" in _fire_effect_body()
    # Black frames count only when LEDTask sent them itself, to the end: the
    # answer is judged after its own FastLED.show() has returned, by what was
    # sent. An overlapped frame is still in flight, lit or not, and breaks the run
    # (the order is also run natively, test_main.cpp).
    send = _block(_code("frame_stats.h"), "void send(Port &port, uint8_t fxSlot)")
    branch = send.index("} else {")
    assert send.index("bool sentBlack = false;") < send.index("if (frameOverlapsShow(fxSlot)) {") < branch \
        < send.index("port.showHere();") < send.index("sentBlack = port.sentBlack();") \
        < send.index("blackRun = blackFrameRun(blackRun, sentBlack);") \
        < send.index("if (blackRun >= BLANK_ACK_FRAMES) port.acknowledgeBlank();"), \
        "the acknowledgement must follow the completed show of black frames sent without overlap"
    assert send.count("sentBlack =") == 2 and send.count("blackRun =") == 1
    port = _strip_port()
    assert _statements(_block(port, "bool sentBlack()")) == \
        ["return isBlanking.load(std::memory_order_relaxed) && stripIsDark()"]
    assert _statements(_block(port, "void acknowledgeBlank()")) == ["stripBlanked.store(true)"]
    dark = _statements(_block(_code("main.cpp"), "static bool stripIsDark()"))
    assert dark == ["for (const CRGB &c : ledsOut) if (c.r | c.g | c.b) return false", "return true"], dark
    assert _src("main.cpp").count("stripBlanked.store(") == 1
    # One black frame can be cut short by the driver and still be reported sent.
    assert _define("BLANK_ACK_FRAMES") >= 2
    # Shows in the worst case: the one in flight, the frame already rendered, the black ones.
    frame_ms = 800 * 24 * 1.25e-3 + 1
    assert _define("BLANK_TIMEOUT_MS") >= 2 * (2 + _define("BLANK_ACK_FRAMES")) * frame_ms
    for name in ("ota.cpp", "flash.cpp", "handlers.cpp"):
        code = _code(name)
        blanked = code.index("blankStripForRestart();")
        assert blanked < code.index("ESP.restart();", blanked)


def test_each_effect_rescales_its_blend_from_its_own_reference_period():
    for name, prefix in (("lava.cpp", "LAVA"), ("aurora.cpp", "AURORA"), ("fireflies.cpp", "FLY")):
        code = _code(name)
        assert "frameDt(now, s_last, %s_DT_MAX)" % prefix in code
        assert "blendForDt(%s_BLEND, dt, msToSeconds(%s_REF_MS))" % (prefix, prefix) in code
        assert not re.search(r"nblend\([^;]*_BLEND\)", code), "%s: constant per-frame blend" % name
        ref = _define(prefix + "_REF_MS")
        # Render + show at the protocol's 24 ms; below that the strip cannot go.
        assert 25 <= ref < 1000 * 0.1, "%s_REF_MS must be a serial frame period under *_DT_MAX" % prefix
    assert "msToSeconds(FLY_REF_MS)" in _fn_body(_src("firefly_math.h"), "inline float flyWanderDt(float dt)")
    assert "FLY_TURN * turn * flyWanderDt(dt)" in _src("firefly_math.h")


def test_readme_home_assistant_effect_list_matches_firmware_names():
    names = re.findall(r'"([^"]+)"', re.search(r"MQTT_FX_NAMES\[\] = \{([^}]*)\}", _src("mqtt_state.h")).group(1))
    readme = (_ROOT / "README.md").read_text(encoding="utf-8")
    listed = re.search(r"an effect list \(([^)]*)\)", readme).group(1)
    assert [n.strip() for n in listed.split(",")] == names, "README HA effect list differs from MQTT_FX_NAMES"
    assert "gear icon" not in readme
