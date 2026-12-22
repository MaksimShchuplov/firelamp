#pragma once

// ---- Strip geometry --------------------------------------------------------
#define LED_PIN             5
#define COLUMNS             20
#define ROWS                40
#define NUM_LEDS            (COLUMNS * ROWS)
#define LED_COLOR_ORDER     GRB     // change to RGB/BRG if base shows wrong color
#define COLOR_TEST          0       // 1 = solid-red boot test for 1 s

// ---- Fire algorithm --------------------------------------------------------
#define SPARK_INTENSITY         240
#define WIND_CHANGE_INTERVAL    2000
#define WIND_MAX_STRENGTH       3
#define WIND_PULSE_PROBABILITY  50
// Temporal blend 0..255: lower = smoother glow-up. At 50 a fresh spark needs
// ~10 frames (~250 ms at 40 FPS) to reach 90% of target — reads as ember catching.
#define BLEND_DEFAULT           50
#define THEME_DEFAULT           0       // 0=Fire 1=Ember 2=Plasma 3=Ice
#define PRESET_COUNT            8

// ---- Power -----------------------------------------------------------------
#define PSU_VOLTS           5
#define PSU_MAX_MA          20000   // empirically tuned on hardware: above PSU rating on purpose —
                                    // strip voltage drop keeps real draw in check; a 12 A "datasheet"
                                    // cap clips max brightness. Do not lower without re-measuring.

// ---- Brightness ------------------------------------------------------------
#define BRIGHT_DEFAULT      100     // 0..100, until UI / NVS overrides
#define CONTRAST_DEFAULT    50
#define COOLING_DEFAULT     46
#define SPARKING_DEFAULT    26
#define BRIGHT_GAMMA        2.2f    // perceptual curve on the slider
#define BRIGHT_FLOOR        4       // min stable raw PWM on WS2812B
// The brightness scale at power-up: appliedRaw starts at it (every frame is shown
// at appliedRaw, and the first frames come before the saved brightness is
// loaded), and setup() sets FastLED's own scale to the same value. A lamp saved
// at 0 once booted at FastLED's default scale of 255.
#define BRIGHT_RAW_BOOT     0

// ---- UI parameter ranges ---------------------------------------------------
// Single source of truth for the HTTP handlers, the MQTT callback, and the NVS
// sanity-clamp. Keep these in sync or the three control paths diverge silently.
// Theme range is [0, THEME_COUNT-1] (see Themes section).
#define BRIGHT_MIN          0
#define BRIGHT_MAX          100
#define CONTRAST_MIN        0
#define CONTRAST_MAX        100
#define COOLING_MIN         20
#define COOLING_MAX         150
#define SPARKING_MIN        0
#define SPARKING_MAX        255
#define BLEND_MIN           0
#define BLEND_MAX           255

// ---- Task / system ---------------------------------------------------------
// LEDTask renders, and calls FastLED.show() itself for the fire, the bars and
// the blank. Its deepest call chains in the linked image (frame sizes summed
// along the call graph, ledTask()'s own 288 B included; computed, not measured
// on the lamp): the renderers ~1.5 KB, FastLED.show() ~1.2 KB down to the
// FreeRTOS blocking path. Every task carries ~0.5 KB more for an interrupt
// frame and the coprocessor save area. The worst case is a path that should
// never run: the IDF logs an error from under rmt_set_gpio() for an invalid pin
// or channel, and that print (esp_log_write → vprintf → _vfprintf_r, whose own
// frame is 784 B) brings the show chain to ~2.8 KB, ~3.9 KB if stdout is
// unbuffered (newlib then runs a second _vfprintf_r under __sbprintf; whether
// it is, is not known), ~4.4 KB with the interrupt frame. LED_PIN is a
// compile-time constant, so the message is not expected, but it must not turn
// into a stack overflow. A use of ~3.2 KB was measured in June 2026, on an
// older build whose LEDTask also rendered and called FastLED.show() itself; the
// chains above add up to only ~2 KB for that path, so the count misses ~1.2 KB
// for reasons not known and the worst case may be nearer 5.6 KB of the 8192.
// /debug led_stack_free reports the real headroom.
#define LEDTASK_STACK_BYTES     8192
// Both LED tasks are pinned to Core 0. ShowTask must outrank LEDTask: a frame
// handed over starts at once, and while ShowTask has a frame LEDTask runs only
// when ShowTask is blocked inside the driver. LEDTask calls FastLED itself only
// for the frames it does not hand over, once it has awaited the one it did
// (FrameHandOff, frame_stats.h), so the two are never inside FastLED or
// ledsOut[] together.
#define LEDTASK_PRIORITY        1
#define SHOWTASK_PRIORITY       2
// ShowTask only runs FastLED.show(), for lava, aurora and fireflies frames: the
// same chain as LEDTask's above under a 32 B frame instead of 288 B. ~1.0 KB
// normally; with the IDF's error print ~2.5 KB, ~3.6 KB if stdout is unbuffered,
// ~4.1 KB with the interrupt frame. Computed, not measured on the lamp: /debug
// show_stack_free reports the real headroom once one of those effects has run.
#define SHOWTASK_STACK_BYTES    6144
// WS2812B takes a frame over only after the line has been low this long (280 µs
// in the current datasheet, 50 µs in the first). With LEDTask rendering during
// the transmission, the next frame can be ready the moment the last bit is out,
// so the task that shows it keeps this gap after such a frame; FastLED's own
// guard is 50 µs. A frame that follows a serial one is not held: it follows the
// previous show by the tick delay and its render, exactly as before, and holding
// a fire frame past the next tick would lengthen its period by 1 ms.
#define STRIP_LATCH_US          300
// Frame timing reported by /debug (frame_stats.h). At ~40 FPS the averages
// settle within a second or two and a slow frame stays in the peak for 6.5–13 s.
#define FRAME_EMA_SHIFT         4       // each frame weighs 1/16 in the moving averages
#define FRAME_PEAK_WINDOW       256     // frames per peak bucket; the reported peak spans the last one to two buckets
#define POWER_CALC_INTERVAL_MS  3000

// ---- Themes / presets ------------------------------------------------------
#define THEME_COUNT             4       // Fire / Ember / Plasma / Ice

// ---- Effects ------------------------------------------------------------------
#define FX_FIRE                 0
#define FX_LAVA                 1
#define FX_AURORA               2
#define FX_FIREFLIES            3
// A second fire on flames of its own (fire_tongues.cpp, step in tongue_fire.h):
// flames rise as distinct tongues from a glowing ember bed, with no vertical
// stripes. Every random draw from Xoshiro128, so FX_FIRE stays bit for bit as it is.
#define FX_FIRE_TONGUES         4
#define FX_COUNT                5
#define FX_DEFAULT              FX_FIRE

// ---- Tongues (FX_FIRE_TONGUES; tongue_fire.h, effects.md) ----------------------
// Tuned on the model against FX_FIRE at the defaults (study "variant Z", Dec 2026,
// and its sway, "variant S"): same brightness and flame height, no column comb at
// the base. Changing any of these changes how the effect looks.
#define TONGUE_BED_HEAT         100     // floor of row 0: a continuous ember bed (palette: red-orange)
#define TONGUE_BED_PER_SPARK    4       // bed = min(TONGUE_BED_HEAT, 4 * Sparking): Sparking 0 still goes dark
#define TONGUE_LOW_HEAT         130     // below this heat a cell cools faster: no red haze, sharper tips
#define TONGUE_LOW_GAIN         6       // extra cooling = c * (TONGUE_LOW_HEAT - h) * 6 / 256 (x4 at h = 0)
#define TONGUE_COOL_Q8          30      // a row's cooling ceiling = (draw * 30 >> 8) + COOLING_ROW_BIAS, draw from coolBand(Cooling)
#define TONGUE_SPARK_MUL        3       // P(spark in column x) = Sparking * 3 * g(x) / 2048, g averaging 128
#define TONGUE_SPARK_LO         120     // spark heat 120..199; both neighbours get half
#define TONGUE_SPARK_SPAN       80
#define TONGUE_K_LO             2       // base profile: Fourier modes k = 2..5 round the tube
#define TONGUE_MODES            4
#define TONGUE_COEF_MAX         60
#define TONGUE_COEF_STEP        10
#define TONGUE_COEF_DECAY       12      // c -= c / 12 per frame: the profile drifts back towards even
#define TONGUE_GUST_MAX         64      // Q8 columns per row step at the top row (1/4 column per row; the sway does the rest)
#define TONGUE_GUST_EASE        26      // Q8 per frame (~0.1, as WIND_LERP_ALPHA)
// Sway (tongueSway()): the shown field is the heat shifted sideways by
// D(y, x) = G(y) * b(x, t - y frames), b a sum of modes m = 0, 1, 2 round the tube
// whose coefficients are noise-driven damped oscillators (period ~24 frames).
#define TONGUE_SWAY_COEFS       5       // m = 0; m = 1 cos, sin; m = 2 cos, sin
#define TONGUE_SWAY_KICK        8       // velocity += uniform -8..8 per frame
#define TONGUE_SWAY_SPRING      18      // velocity -= coef * 18 / 256: period 2 pi / sqrt(18 / 256) ~ 24 frames (~0.6 s)
#define TONGUE_SWAY_DAMP        8       // velocity -= velocity / 8
#define TONGUE_SWAY_COEF_MAX    127     // |coef| clamp (~6 sd): keeps |D| under 15 columns, so one wrap suffices
#define TONGUE_SWAY_M2_Q8       90      // weight of the m = 2 modes: more would tear tongues apart where D changes along x
#define TONGUE_SWAY_HISTORY     64      // frames of b kept (row y reads y frames back); a power of 2, >= ROWS
#define TONGUE_SWAY_GAIN_BASE   6144    // G(y) = (6144 (ROWS - y) + 2048 y) / ROWS * y / ROWS, Q8: 0 at the bed, ~8 from mid-height up
#define TONGUE_SWAY_GAIN_TOP    2048

// ---- Lava lamp (lava.cpp, lava_math.h) ----------------------------------------
// Metaballs on the cylinder: each blob's field is r²/d², the wax surface sits
// where the summed field crosses ~1, and blobs merge where their fields add.
#define LAVA_BLOBS              6
// Column pitch / row pitch. Columns are ~20 mm apart around the 125 mm tube;
// the row spacing depends on how the strip was wound. Lower this if blobs look
// tall and thin on the lamp, raise it if they look squat. 1.6 (the first
// estimate) gave visibly upright ovals on the real lamp; 1.3 corrects that.
// Also shapes firefly halos and drift, so they stay round too.
#define LAVA_ASPECT             1.3f
#define LAVA_R_MIN              2.4f    // blob radius range, in rows (was 3.0-4.6: read as too big on the lamp)
#define LAVA_R_MAX              3.6f
#define LAVA_SPEED_MIN          0.12f   // rad/s of the rise-and-sink cycle: one full cycle takes 21-52 s
#define LAVA_SPEED_MAX          0.30f
#define LAVA_DRIFT_MAX          0.25f   // sideways drift, columns/s
#define LAVA_BREATHE_RATE       0.7f    // rad/s of the slow radius swell
#define LAVA_BREATHE_DEPTH      0.08f   // ±8 % radius swell
#define LAVA_POOL_H             2.6f    // bottom pool field = (H/(y+1+wobble))²: surface about 1.5 rows up
#define LAVA_EDGE_LO            0.8f    // field where the wax edge starts...
#define LAVA_EDGE_HI            1.2f    // ...and where it is solid wax
#define LAVA_CORE_LO            2.0f    // field where the hotter core tint starts...
#define LAVA_CORE_HI            6.0f    // ...and where it peaks
#define LAVA_CORE_MIX           0.75f   // peak share of the core colour in the wax
#define LAVA_RIM_SHADE          0.55f   // wax brightness at its edge, rising to full by LAVA_CORE_LO: reads as volume
#define LAVA_BG_LEVEL           40      // liquid brightness at the base, /255 of the theme's dark tone
#define LAVA_BLEND              48      // nblend per LAVA_REF_MS: smooths motion and cross-fades effect switches
// The frame period the lava ran at when the values above were tuned by eye:
// ~6.1 ms render + ~24.6 ms FastLED.show(), which the 1-tick vTaskDelay rounded
// up to whole milliseconds. An estimate from the instruction-count model, not a
// measurement; ARCHITECTURE.md (Effects) says how to refine it from /debug.
// The per-frame amounts (LAVA_BLEND here, AURORA_BLEND, FLY_BLEND and the
// fireflies' heading wander) are rescaled from this period to the actual one, so
// a faster frame rate does not change how the effect moves per second.
#define LAVA_REF_MS             31
#define LAVA_DT_MAX             0.1f    // s; caps a frame step so a long pause resumes instead of jumping
// heatRamp() inputs for the liquid, wax and core tones. Kept off the 0x40
// multiples, where heatRamp has its deliberate seams (ARCHITECTURE.md), so the
// lava has no dark rings; independent of contrast, which only shapes the fire.
#define LAVA_T_BG               0x30
#define LAVA_T_WAX              0x68
#define LAVA_T_CORE             0x84

// ---- Fireflies (fireflies.cpp, firefly_math.h) -------------------------------
// Glowing points wander around the tube and flash: a quick rise, a slower
// fade, then a pause at a faint ember glow (FLY_EMBER), each on its own
// rhythm, over a dim night meadow.
#define FLY_COUNT               48
#define FLY_SPEED_MIN           0.6f    // rows/s
#define FLY_SPEED_MAX           1.6f
#define FLY_TURN                2.2f    // rad/s: how quickly a heading wanders
#define FLY_Y_MIN               1.5f    // rows: keep clear of the base...
#define FLY_Y_MAX               37.5f   // ...and of the top edge
#define FLY_PERIOD_MIN          2.2f    // s: one flash cycle
#define FLY_PERIOD_MAX          4.5f
#define FLY_FLASH_MIN           1.4f    // s: lit part of the cycle
#define FLY_FLASH_MAX           2.6f
#define FLY_RISE                0.25f   // share of the flash spent brightening
#define FLY_FLASH_MAX_SHARE     0.9f    // a flash never exceeds this share of its cycle, so the ember pause always happens
#define FLY_EMBER               0.22f   // faint glow left between flashes, so a fly never fully vanishes
#define FLY_HALO                1.7f    // rows: glow radius (half brightness)
#define FLY_REACH               4       // rows/cols scanned around each fly; the halo is negligible beyond
#define FLY_BLEND               96      // nblend per FLY_REF_MS: flashes are quick, keep them crisp
#define FLY_REF_MS              32      // tuned-at frame period (~7.0 ms render), see LAVA_REF_MS; also scales FLY_TURN's wander
#define FLY_DT_MAX              0.1f    // s; caps a frame step after a pause

// ---- Aurora (aurora.cpp, aurora_math.h) ---------------------------------------
// Curtains of light hang above a waving lower hem and fade upward into rays.
// Waves travel around the tube in whole periods, so the strip join is seamless.
#define AURORA_HEM_Y            7.0f    // mean height of the curtain's lower hem, rows from the base
#define AURORA_HEM_AMP          3.5f    // how far the hem swings up and down
#define AURORA_HEM_SOFT         1.6f    // rows: how fast light dies below the hem
#define AURORA_RAY_LEN          24.0f   // rows: how far the curtain fades upward (1/e)
#define AURORA_FRINGE           0.8f    // rows: width of the tinted fringe at the hem
#define AURORA_GAP_LO           0.28f   // curtain density below this is open sky...
#define AURORA_GAP_HI           0.72f   // ...and above this is full curtain
#define AURORA_RAY_DEPTH        0.30f   // per-column shimmer depth of the vertical rays
#define AURORA_PULSE_DEPTH      0.15f   // slow overall breathing of the display
// Light gain before clipping. At 1.0 the display averaged 19/255 per pixel and
// 4.6 % of full white, which read as minimum brightness on the lamp.
#define AURORA_GAIN             2.0f
// Motion. The first version drifted with 17-48 s periods; on the lamp that read
// as frozen light (0.5 s frame change 6.9/255 against the lava lamp's 15).
#define AURORA_SPEED            3.2f    // multiplier on every wave's angular speed
#define AURORA_RAY_RATE_MIN     2.0f    // rad/s: per-column ray shimmer
#define AURORA_RAY_RATE_MAX     4.5f
// Surges: a brightening band sweeps round the curtains, as on an active aurora.
#define AURORA_SURGE_PERIOD     6.0f    // s between surges
#define AURORA_SURGE_TRAVEL     20.0f   // columns a surge travels (one full turn)
#define AURORA_SURGE_W          2.5f    // columns: half-width of the bright band
#define AURORA_SURGE_GAIN       0.9f    // peak extra light, ×(1 + gain)
#define AURORA_STARS            14      // faint twinkling stars in the open sky
#define AURORA_STAR_MIN_Y       6       // stars only above this row
#define AURORA_STAR_LEVEL       26      // star peak brightness, /255
#define AURORA_BLEND            40      // nblend per AURORA_REF_MS
#define AURORA_REF_MS           29      // tuned-at frame period (~3.9 ms render), see LAVA_REF_MS
#define AURORA_DT_MAX           0.1f    // s; caps a frame step after a pause
#define PRESET_NAME_MAX_LEN     15
// Parameter count lives in params.cpp (PARAM_COUNT) — derived from the PARAMS[] registry.

// ---- Network ---------------------------------------------------------------
#define WIFI_PORTAL_SSID        "FireLamp-Setup"
#define WIFI_PORTAL_TIMEOUT_S   120     // portal closes this long after its last page load; fire runs throughout
#define WIFI_CONNECT_TIMEOUT_S  10      // per boot join attempt
#define WIFI_CONNECT_RETRIES    2       // boot join attempts (≈22 s in all) before the late-join loop takes over
#define WIFI_RETRY_MS           15000
#define WIFI_PORTAL_FALLBACK_MS 600000  // this long without a link reopens the portal: the recovery route for stale credentials
#define HTTP_TIMEOUT_MS         15000   // per-request timeout for the release lookup and version.json (firmware stream: OTA_DOWNLOAD_TIMEOUT_MS); the fallback URLs' redirect alone took ~11 s in Nov 2026
#define CRASH_BT_FRAMES         12      // backtrace addresses of a core dump shown in /log (the dump holds up to 16); 12 fit one LOG_BUF_WIDTH line
#define TLS_HANDSHAKE_TIMEOUT_S  (HTTP_TIMEOUT_MS / 1000)   // per GitHub connection; the core's default is 120 s. A handshake that takes longer fails the fetch
#define MDNS_NAME               "firelamp"   // → http://firelamp.local
#define NVS_COMMIT_DELAY_MS     2500    // defer NVS writes to spare flash endurance
#define NVS_WRITE_MAX_RETRIES   5       // consecutive flush failures before giving up until next change
#define RELEASE_API_URL "https://api.github.com/repos/MaksimShchuplov/firelamp/releases/tags/latest"
// Fallbacks, used only when the release API refuses the lookup or an asset GET (e.g. its 60 requests/hour unauthenticated limit).
#define FIRMWARE_URL  "https://github.com/MaksimShchuplov/firelamp/releases/latest/download/firmware.bin"
#define VERSION_URL   "https://github.com/MaksimShchuplov/firelamp/releases/latest/download/version.json"
#ifndef FIRMWARE_VERSION
  #define FIRMWARE_VERSION "dev"
#endif
#ifndef BUILD_N
  #define BUILD_N 0
#endif

// ---- MQTT -------------------------------------------------------------------
#define MQTT_CONNECT_TIMEOUT_MS 1500    // TCP connect bound (explicit overload — core-version units do not matter)
#define MQTT_RECONNECT_MIN_MS   5000    // back-off base: the first attempt is immediate, and the waits after failures are 2x, 4x, ... this, up to MAX
#define MQTT_RECONNECT_MAX_MS   60000   // exponential back-off ceiling while the broker stays down
#define MQTT_TEXT_MAX           64      // longest broker address, username, password and topic prefix /setmqtt stores
#define MQTT_DISCOVERY_BYTES    1280    // discovery payload buffer: 1107 B with a 64-character prefix and a 7-character version, 1116 B with a 16-character one, 715 B with "firelamp" and 7 (test_mqtt_discovery_fits_the_buffers)
#define MQTT_BUFFER_BYTES       1536    // PubSubClient's packet buffer; the discovery publish is the largest packet and needs payload + topic + 7

// ---- Fire algorithm tuning constants (magic numbers extracted) -------------
#define SPARK_MIN_VARIANCE      40      // random range width for spark heat: [SPARK_INTENSITY-SPARK_MIN_VARIANCE .. SPARK_INTENSITY-1] (random8 excludes its upper bound)
#define WIND_LERP_ALPHA         0.1f    // exponential smoothing coefficient for wind direction
#define COOLING_VARIANCE        10      // ±window around uiCooling for per-row randomisation
#define COOLING_ROW_SCALE       10      // maps cooling units to heat-per-row
#define COOLING_ROW_BIAS        2       // minimum cooling applied regardless of uiCooling

// ---- OTA / update check ----------------------------------------------------
#define VERSION_CACHE_MS        60000   // re-fetch version.json at most once per minute
#define OTA_CHECK_DELAY_MS      8000    // delay after WiFi connect before background OTA check
// Uptime after which this firmware counts as good and the crash counter is
// cleared. Chosen to outlast the first UpdChk TLS fetch (8 s delay + handshake),
// the first MQTT connect and the first HTTP handlers — a crash in any of those
// used to go uncounted because markBootSuccess() ran at the end of setup().
// It is plain uptime, not "WiFi up" time: if the WiFi join takes most of this
// window, the counter is cleared before those paths have run.
#define BOOT_STABLE_MS          90000
#define UPDCHK_STACK_BYTES      12288   // autoUpdateCheck: TLS handshake + HTTPClient needs ~10 KB stack
#define OTA_CHECK_RETRY_MAX_MS  1800000 // back-off ceiling for the boot-time version check (8 s → 32 s → 128 s → 512 s → 30 min)
#define OTA_CHECK_MAX_TRIES     6       // then give up: a lamp with no internet must not pin the 12 KB stack forever
#define OTA_DOWNLOAD_TIMEOUT_MS 60000   // firmware download: connect/header timeout, and the idle deadline handleUpdate() keeps itself (no byte for this long ends it); version.json uses HTTP_TIMEOUT_MS
// /flash upload socket keepalive. The core's multipart reader waits for the next
// byte with no time bound while the socket looks connected, and lwIP's default
// keepalive (2 h idle + 9 x 75 s) is the only thing that notices an uploader
// that vanished without a FIN: until then loop(), MQTT and the web UI are stuck.
// These make it give up ~25 s after the last byte (idle + count x interval).
#define FLASH_KEEPALIVE_IDLE_S  10
#define FLASH_KEEPALIVE_INTVL_S 5
#define FLASH_KEEPALIVE_COUNT   3
// An uploader that is still there but sends nothing answers the keepalive probes,
// so the wait above has no end. After this long without the next 1436-byte chunk
// (HTTP_UPLOAD_BUFLEN) the socket is shut down and the upload fails as aborted.
// Flash erase and write time does not count.
#define FLASH_STALL_TIMEOUT_MS  30000
#define FLASH_STALL_CHECK_MS    1000    // how often the timer looks

// ---- Boot animation (Core 0, isBooting render path) ------------------------
// Bar colours are heatRamp() inputs (t192, 0..191), not palette indices: palette
// entries follow the contrast curve and land on the 0x40/0x80 seams at some
// settings (Ember went black at contrast 69-70 / 80-82). Keep these off the 0x40
// multiples. Values are what indices 192/200/240 gave at contrast 50, so the bars
// look unchanged at the default.
#define BOOT_BAR_T192           0x8F
#define BOOT_BAR_PULSE_BPM      45      // beatsin8 speed for the gentle boot-bar flicker
#define BOOT_BAR_PULSE_DEPTH    160     // beatsin8 high end (0 = unaffected, 255 = black)
#define BOOT_ROW_ADVANCE_MS     100     // one row added to the bar every N ms

// ---- OTA progress animation (Core 0, isUpdating render path) ---------------
#define OTA_BAR_FILL_T192       0x95    // heatRamp input for fully-filled bar segments
#define OTA_BAR_TIP_T192        0xB3    // heatRamp input for the glowing leading edge
#define OTA_TIP_PULSE_BPM       80      // beatsin8 speed for the tip fade shimmer
#define OTA_TIP_PULSE_DEPTH     150     // beatsin8 high end

// ---- Fire warm-up after an overlay or another effect -------------------------
// nblend(…, 0) is a no-op, so at Blend 0 the flames would never replace a boot
// bar, OTA bar or another effect's last frame. For this many frames after one,
// the fire renders at BLEND_DEFAULT instead, then freezes. ~2 s at 40 FPS: an
// empty heat field reaches the top row in ~40 frames, and FastLED's blend8 at
// 50 takes ~15 more to bring a full-scale channel within 8 of the flames and
// ~21 to land on them exactly.
#define FIRE_WARMUP_FRAMES      80

// ---- Palette double-buffer ---------------------------------------------------
// Core 0 snapshots activePal once per frame and reads that buffer for the
// whole frame. Two flips inside one frame (HTTP and MQTT both changing the
// palette in one serviceNetwork() pass) would overwrite the buffer it is still
// reading, so buildHeatPalette() spaces flips at least one ~25 ms frame apart.
#define PALETTE_FLIP_MIN_MS     30

// ---- Restart blanking -------------------------------------------------------
// blankStripForRestart() returns once LEDTask reports this many black frames in
// a row, each sent to the end. Two, because one can be cut short without anyone
// noticing: FastLED's RMT interrupt ends a frame early when a refill comes more
// than half a refill late (fillNext() in idf4_rmt_impl.cpp), FastLED.show() still
// returns normally, and the pixels past that point keep their last colours. The
// next frame reaches them. The fixed 80 ms wait this replaced usually sent two.
#define BLANK_ACK_FRAMES        2
// Bounds that wait, so a restart always proceeds. Worst case when the request
// lands just after an effect frame started rendering: the frame still being sent
// (≤ 25 ms), that new frame (25 ms), then the black ones (25 ms each, a tick
// between them), ~100 ms. The rest is room for the WiFi and lwIP tasks, which
// run above both LED tasks on Core 0.
#define BLANK_TIMEOUT_MS        250
// Pause after a black frame that safeBootCheck() sent itself (FastLED.clear(true)
// returns when the last bit is out), before the restart or deep sleep: the strip
// needs STRIP_LATCH_US of quiet line to take the frame over.
#define BLANK_SETTLE_MS         80

// ---- Spark base rows --------------------------------------------------------
#define SPARK_BASE_ROWS         3       // sparks can ignite in any of the bottom N rows

// ---- Cooling recalculation interval ----------------------------------------
// coolMax[] is refreshed on this period from Core 1 so per-row cooling caps
// vary over time rather than staying frozen at the values set on last param change.
#define COOLING_RECALC_INTERVAL_MS  5000
// The fire's random8() is a 16-bit LCG. Until Dec 2026 Core 1's recalcCooling()
// drew its 40 values from it every 5 s, which knocked the fire's sequence along
// at an unpredictable point. Without that, a model of the fire (real math, exact
// FastLED random8) came out ~2 % brighter, leaned more to one side of the tube,
// and with perfectly even 26 ms frames repeated itself every ~111 s. Core 0 now
// discards the same number of draws at a hardware-random cell on the same
// period; in the model that matched the old statistics. Changing either value
// changes how the fire looks.
#define FIRE_RNG_STIR_MS            5000
#define FIRE_RNG_STIR_DRAWS         40
