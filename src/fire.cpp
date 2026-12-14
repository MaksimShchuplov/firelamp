#include <Arduino.h>
#include <FastLED.h>
#include <esp_system.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#endif
#include "globals.h"
#include "fire_math.h"

// =============================================================================
//  PALETTE — heat LUT (red → orange → white-hot), double-buffered
// =============================================================================

// Called from Core 1 only (network handlers / startNetwork). Not reentrant.
// Double-buffer + memw barrier make the palette flip safe to read from Core 0.
void buildHeatPalette() {
    static uint8_t lastContrast = 0xFF;   // 0xFF is out-of-range: forces rebuild on first call
    static uint8_t lastTheme    = 0xFF;
    const uint8_t contrast = uiContrast;
    const uint8_t theme    = uiTheme;
    if (contrast == lastContrast && theme == lastTheme) return;
    lastContrast = contrast;
    lastTheme    = theme;

    // Space flips one frame apart (see PALETTE_FLIP_MIN_MS). Core 1 only, so a
    // plain static is correct; blocks ≤30 ms only when two palette changes land
    // in the same serviceNetwork() pass.
    static uint32_t lastFlip = 0;
    const uint32_t  since    = millis() - lastFlip;
    if (since < PALETTE_FLIP_MIN_MS) delay(PALETTE_FLIP_MIN_MS - since);

    const uint8_t next  = (activePal.load() & 1) ^ 1;
    const float   power = palettePower(contrast);   // hoisted: one powf per entry, not two
    for (int i = 0; i < 256; i++) {
        const Rgb8 c = heatRamp(theme, paletteT192(power, i));
        heatPalette[next][i] = CRGB(c.r, c.g, c.b);
    }
    // seq_cst store + the acquire loads in fireEffect() form the release/acquire
    // pair that makes every palette store above visible to Core 0 before it can
    // observe the new index. Relying on the address dependency alone (relaxed
    // load) is an ISA assumption, not a language guarantee.
    activePal.store(next, std::memory_order_seq_cst);
    lastFlip = millis();
}

// =============================================================================
//  BRIGHTNESS
// =============================================================================

// Only records the scale: the task that shows the frame passes appliedRaw to
// FastLED.show(). FastLED's own brightness and dither state must not be written
// from here, FastLED.show() may be running in ShowTask at this moment.
void applyBrightness() {
    const uint8_t raw = brightToRaw(uiBright.load(std::memory_order_relaxed));
    if (raw != appliedRaw) appliedRaw = raw;
}

void setBright(int v) {
    v = constrain(v, BRIGHT_MIN, BRIGHT_MAX);
    if ((uint8_t)v != uiBright) {
        uiBright   = (uint8_t)v;
        markDirty();
        // applyBrightness() is called at the top of fireEffect() on Core 0,
        // so the change takes effect with the next frame (~25 ms) without
        // crossing core boundaries into FastLED's global state.
    }
}

// =============================================================================
//  FIRE SIMULATION
// =============================================================================

void updateWind() {
    if (millis() - lastWindChange > WIND_CHANGE_INTERVAL) {
        for (int y = 0; y < ROWS; y++)
            windTarget[y] = (random8(100) < WIND_PULSE_PROBABILITY)
                ? (float)((int)random8(2 * WIND_MAX_STRENGTH + 1) - WIND_MAX_STRENGTH)
                : 0.0f;
        lastWindChange = millis();
    }
    for (int y = 0; y < ROWS; y++)
        windDir[y] += (windTarget[y] - windDir[y]) * WIND_LERP_ALPHA;
}

// Called from Core 1 only (network handlers). Not reentrant.
void recalcCooling() {
    const CoolBand band = coolBand(uiCooling);   // snapshot atomic once — prevents lo/hi split if Core 1 updates mid-loop
    // The hardware RNG, not FastLED's random8(): that one updates a single global
    // seed with a plain read-modify-write, and Core 0 draws from it every frame.
    for (int y = 0; y < ROWS; y++)
        coolMax[y] = coolMaxFor(band.lo + esp_random() % (uint32_t)(band.hi - band.lo));
}

void updatePowerCalc() {
    // ledsOut[], the frame on the strip, not leds[]: that one is mid-render for
    // most of a frame. LEDTask copies into ledsOut[] without synchronisation, so
    // a reading from Core 1 may straddle two frames. Acceptable for display — do
    // NOT add a mutex here as it would stall LEDTask.
    // Derive from uiBright, not appliedRaw: Core 1 calls this immediately after
    // setBright(), one frame before Core 0 stores the new appliedRaw, so reading
    // the atomic would report the previous brightness's wattage.
    const float req = (float)calculate_unscaled_power_mW(ledsOut, NUM_LEDS)
                      * ((float)brightToRaw(uiBright.load(std::memory_order_relaxed)) / 255.0f)
                      / 1000.0f;
    const float cap = ((float)PSU_VOLTS * (float)PSU_MAX_MA) / 1000.0f;
    const float w   = (req > cap) ? cap : req;
    currentPowerMw = (uint32_t)(w * 1000.0f);  // atomic uint32 write; avoids torn float read on Core 1
    lastPowerCalc = millis();
}

// FastLED.clear() would clear ledsOut[], the frame ShowTask may be sending.
static void clearFrame() {
    fill_solid(leds, NUM_LEDS, CRGB::Black);
}

void fireEffect() {
    // Core 0 only. Reset by every frame the fire does not draw; see fireBlendStep().
    static uint16_t fireFrames = 0;

    // Checked first: a pending self-restart must win over every other render
    // mode so the strip is dark before the reset, whatever else is in flight.
    // seq_cst, unlike the other mode flags: see blankStripForRestart().
    if (isBlanking.load()) {
        fireFrames = 0;
        clearFrame();
        return;
    }

    if (isBooting.load(std::memory_order_relaxed)) {
        // Simple LED progress bar filling from bottom to top while WiFi connects
        fireFrames = 0;
        const Rgb8 c = heatRamp(uiTheme.load(std::memory_order_relaxed), BOOT_BAR_T192);
        CRGB color(c.r, c.g, c.b);
        color.fadeLightBy(beatsin8(BOOT_BAR_PULSE_BPM, 0, BOOT_BAR_PULSE_DEPTH));
        int t = millis() / BOOT_ROW_ADVANCE_MS;
        int rowsToFill = (t >= ROWS) ? ROWS : t;
        
        clearFrame();
        for (int y = 0; y < rowsToFill; y++) {
            const int base = (ROWS - 1 - y) * COLUMNS;
            for (int x = 0; x < COLUMNS; x++) {
                leds[base + x] = color;
            }
        }
        applyBrightness();
        return;
    }

    if (isUpdating.load(std::memory_order_relaxed)) {
        const uint8_t pct    = otaProgress.load(std::memory_order_relaxed);
        const uint8_t filled = (uint8_t)(((uint32_t)pct * ROWS) / 100);
        const uint8_t theme  = uiTheme.load(std::memory_order_relaxed);
        const Rgb8    f      = heatRamp(theme, OTA_BAR_FILL_T192);
        const Rgb8    t      = heatRamp(theme, OTA_BAR_TIP_T192);
        const CRGB    fill(f.r, f.g, f.b);
        fireFrames = 0;
        clearFrame();
        for (int y = 0; y < filled; y++) {
            const int base = (ROWS - 1 - y) * COLUMNS;
            for (int x = 0; x < COLUMNS; x++) leds[base + x] = fill;
        }
        if (filled < ROWS) {
            const int base = (ROWS - 1 - filled) * COLUMNS;
            CRGB tip(t.r, t.g, t.b);
            tip.fadeLightBy(beatsin8(OTA_TIP_PULSE_BPM, 0, OTA_TIP_PULSE_DEPTH));
            for (int x = 0; x < COLUMNS; x++) leds[base + x] = tip;
        }
        applyBrightness();
        return;
    }

    applyBrightness();

    // The other effects share brightness, theme and the overlays above. The fire
    // state below just pauses, so switching back resumes the same flames, and
    // every renderer nblends into leds[], which cross-fades the switch.
    const uint8_t fx = uiFx.load(std::memory_order_relaxed);
    if (fx != FX_FIRE) {
        fireFrames = 0;
        if      (fx == FX_AURORA)    auroraEffect();
        else if (fx == FX_FIREFLIES) firefliesEffect();
        else                         lavaEffect();
        if (millis() - lastPowerCalc > POWER_CALC_INTERVAL_MS)
            updatePowerCalc();
        return;
    }

    // See FIRE_RNG_STIR_MS (config.h): this restores how the fire's random
    // sequence was disturbed before recalcCooling() left random8().
    static uint32_t lastStir = 0;
    int stirAt = -1;
    if (millis() - lastStir > FIRE_RNG_STIR_MS) {
        stirAt = (int)(esp_random() % (uint32_t)(ROWS * COLUMNS));
        lastStir = millis();
    }

    // 1. Cooling — snapshot atomic array once with relaxed order to avoid 40 seq_cst loads (memw on LX7) in the inner loop
    uint8_t coolSnap[ROWS];
    for (int y = 0; y < ROWS; y++) coolSnap[y] = coolMax[y].load(std::memory_order_relaxed);
    for (int y = 0; y < ROWS; y++) {
        const uint8_t cmax = coolSnap[y];
        for (int x = 0; x < COLUMNS; x++) {
            if (y * COLUMNS + x == stirAt)
                for (int k = 0; k < FIRE_RNG_STIR_DRAWS; k++) (void)random8();
            heat[y][x] = qsub8(heat[y][x], random8(cmax));
        }
    }

    // 2. Upward convection with wind
    for (int y = ROWS - 1; y > 0; y--) {
        const int wind = (int)lroundf(windDir[y]);
        // At y==1 the source row y-2 is below the grid; clamp it to y-1 (edge-clamp
        // boundary handling). This makes row 1 a full-intensity copy of row 0, which
        // is the long-standing tuned behaviour the default cooling/sparking values
        // were dialled in against — do not "normalise" it to a partial blend without
        // re-tuning and eyeballing the base of the fire on hardware.
        const int y1   = y - 1, y2 = (y >= 2) ? y - 2 : 0;
        for (int x = 0; x < COLUMNS; x++) {
            int nx = x + wind;
            if (nx >= COLUMNS) nx -= COLUMNS;
            else if (nx < 0)   nx += COLUMNS;
            heat[y][x] = convectHeat(heat[y1][nx], heat[y2][nx]);
        }
    }

    // 3. Ignite sparks at the base
    // Snapshot atomics once — avoids 20 + 800 seq_cst loads (memw on LX7) per frame.
    const uint8_t sparking = uiSparking.load(std::memory_order_relaxed);
    for (int x = 0; x < COLUMNS; x++) {
        if (random8() < sparking) {
            uint8_t y = random8(SPARK_BASE_ROWS);
            heat[y][x] = qadd8(heat[y][x], random8(SPARK_INTENSITY - SPARK_MIN_VARIANCE, SPARK_INTENSITY));
        }
    }

    // 4. Render with temporal blend.
    // Snapshot activePal once — a mid-frame flip must not split palette reads.
    const CRGB    *pal   = heatPalette[activePal.load(std::memory_order_acquire) & 1];
    const uint8_t  blend = fireBlendStep(uiBlend.load(std::memory_order_relaxed), fireFrames);
    for (int y = 0; y < ROWS; y++) {
        const uint16_t base = (uint16_t)(ROWS - 1 - y) * COLUMNS;
        for (int x = 0; x < COLUMNS; x++)
            nblend(leds[base + x], pal[heat[y][x]], blend);
    }

    if (millis() - lastPowerCalc > POWER_CALC_INTERVAL_MS)
        updatePowerCalc();
}

// WS2812B latches its last received frame, so ESP.restart() while the OTA bar is
// lit leaves all 800 LEDs near white-hot (Fire fill is (255,255,84)) for the whole
// bootloader window — a current peak at the exact moment the ESP re-initialises.
// On a PSU sized below that draw the rail collapses, the ESP browns out, and the
// still-latched frame makes it repeat: a self-sustaining reset loop that only a
// power cycle clears. Drive the strip dark and wait until LEDTask reports
// black frames sent before handing control to ESP.restart().
//
// A fixed wait is not enough: with an effect running, the frame being sent and
// one more already rendered both go out before the first black one. LEDTask sets
// stripBlanked only after BLANK_ACK_FRAMES black frames in a row have each been
// shown to the end with nothing else in flight (two, not one: see config.h).
// The order here matters: the request first, then the reset of the
// acknowledgement. Those two stores, LEDTask's store of the acknowledgement and
// fireEffect()'s load of the request are seq_cst so that the order holds across
// the cores. A stripBlanked seen true after that reset was stored after
// the request, and the next frame LEDTask renders loads isBlanking later still,
// so the strip is dark at the acknowledgement and every frame after it is black.
// Reset first, an acknowledgement left over from a cancelled request (a failed
// portal upload, network.cpp) could slip in between and be followed by a lit frame.
void blankStripForRestart() {
    if (!ledTaskHandle) {          // LEDTask never started — safe to drive directly
        FastLED.clear(true);
        return;
    }
    isBlanking.store(true);
    stripBlanked.store(false);
    const uint32_t asked = millis();
    while (!stripBlanked.load() && millis() - asked < BLANK_TIMEOUT_MS) delay(1);
    // The acknowledgement comes when the last bit is out; the strip takes the
    // frame over only after this much quiet line, which a reset must not disturb.
    // Whatever LEDTask sends in the meantime is black as well.
    delayMicroseconds(STRIP_LATCH_US);
}
