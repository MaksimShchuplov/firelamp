#pragma once
#include <cmath>
#include <cstdint>
#include "config.h"

// Pure fire/brightness math, free of Arduino and FastLED so the native tests
// exercise the shipped expressions instead of re-implementing them.
// Same header-only pattern as text_utils.h / ota_utils.h / mqtt_state.h.

struct Rgb8 { uint8_t r, g, b; };

// Contrast 0..100 → gamma exponent. At 50 this is 1.0 (linear).
inline float palettePower(uint8_t contrast) {
    return 1.0f + (((float)contrast - 50.0f) / 50.0f);
}

// i==0 must stay black: at contrast 0 power is 0 and powf(0,0)==1, which would
// map "no heat" to the brightest palette entry.
inline float paletteNorm(float power, int i) {
    return (i == 0) ? 0.0f : powf((float)i / 255.0f, power);
}

// Palette entry i → heatRamp input (0..191) for one contrast's power.
inline uint8_t paletteT192(float power, int i) {
    const uint16_t m = (uint16_t)(paletteNorm(power, i) * 255.0f);
    return (uint8_t)((m * 191) / 255);
}

// Both branch boundaries use `>` DELIBERATELY. Do not "normalise" them to bit
// tests, and do not make them match FastLED's HeatColor, which this palette is
// derived from. This has been changed and reverted once already.
//
// `ramp` wraps to 0 at every multiple of 0x40, so a `>` comparison sends the
// exact boundary value one branch too low with ramp==0 — collapsing that entry
// to the branch's zero-intensity colour. At contrast 50 that is palette index
// 86 (black in every theme) and 171-172 (pure red in Fire).
//
// That is a discontinuity in the LUT, and it is exactly what the lamp's tuned
// look depends on. It is NOT equivalent to randomly darkening cells: the
// affected entries are selected by heat VALUE, and the heat field is spatially
// smooth, so they land along an iso-thermal contour. Measured on the real
// model (defaults, 1000 frames): ~2.3 cells/frame hit index 86, present in 81%
// of frames, and 16% of them have an adjacent hit versus ~2% expected from a
// uniform scatter — 8x more clustered than noise.
//
// That clustering is why the effect survives at all. The temporal nblend and
// the vertical convection blend are both low-pass filters: per-cell white
// noise (like the random cooling in fireEffect) averages away invisibly, while
// a contour that drifts continuously with the flame does not. The result reads
// as thin dark filaments moving through the fire — visually, soot streaks.
//
// Replacing this with per-cell "soot" in the simulation would be a regression:
// uniformly scattered random cells are precisely the white noise the filters
// erase. Reproducing it properly would need spatially-correlated drifting
// noise, which is more machinery and a different look (coarse slow patches
// instead of fine filaments).
inline Rgb8 heatRamp(uint8_t theme, uint8_t t192) {
    const uint8_t ramp = (uint8_t)((t192 & 0x3F) << 2);
    switch (theme) {
        case 1: // Ember — deep reds, no white-hot
            if (t192 > 0x80) return {255, (uint8_t)(ramp >> 1), 0};
            if (t192 > 0x40) return {ramp, 0, 0};
            return {(uint8_t)(ramp >> 2), 0, 0};
        case 2: // Plasma — purple → magenta → white
            if (t192 > 0x80) return {255, ramp, 255};
            if (t192 > 0x40) return {ramp, 0, 255};
            return {(uint8_t)(ramp >> 2), 0, ramp};
        case 3: // Ice — dark blue → cyan → white
            if (t192 > 0x80) return {ramp, 255, 255};
            if (t192 > 0x40) return {0, ramp, 255};
            return {0, (uint8_t)(ramp >> 2), ramp};
        default: // Fire — red → orange → yellow → white
            if (t192 > 0x80) return {255, 255, ramp};
            if (t192 > 0x40) return {255, ramp, 0};
            return {ramp, 0, 0};
    }
}

// The fire's nblend amount. Blend 0 means "freeze the flames", but nblend(…, 0)
// writes nothing, so a frame the fire did not draw (boot bar, OTA bar, another
// effect) would be what freezes. framesSinceOverlay counts fire frames since
// leds[] last held such a frame. Only Blend 0 is lifted, so every other setting
// renders exactly as it always has.
inline uint8_t effectiveBlend(uint8_t ui, uint16_t framesSinceOverlay) {
    return (ui == 0 && framesSinceOverlay < FIRE_WARMUP_FRAMES) ? BLEND_DEFAULT : ui;
}

// fireEffect()'s per-frame step, kept here so the native tests run the exact
// bookkeeping the lamp does. The blend is taken before the count advances, so
// the frame right after an overlay counts as frame 0 and the warm-up lasts
// exactly FIRE_WARMUP_FRAMES frames. Saturates so the uint16 never wraps back
// into a warm-up after ~27 min of fire.
inline uint8_t fireBlendStep(uint8_t ui, uint16_t &framesSinceOverlay) {
    const uint8_t blend = effectiveBlend(ui, framesSinceOverlay);
    if (framesSinceOverlay < FIRE_WARMUP_FRAMES) framesSinceOverlay++;
    return blend;
}

// Upward convection: a cell takes ~3/5 of the cell below it and ~2/5 of the one
// under that, in Q8 fixed point (154/256 + 102/256 = 1 exactly, so a uniform
// field stays uniform and the sum cannot overflow 16 bits).
inline uint8_t convectHeat(uint8_t below, uint8_t twoBelow) {
    return (uint8_t)(((uint16_t)below * 154 + (uint16_t)twoBelow * 102) >> 8);
}

// Per-row cooling: each row draws from [lo, hi) around the Cooling setting.
// hi - lo >= COOLING_VARIANCE > 0 for every setting, so a modulo by it is safe.
struct CoolBand { uint8_t lo, hi; };
inline CoolBand coolBand(uint8_t cooling) {
    const uint8_t lo = (cooling > COOLING_VARIANCE) ? cooling - COOLING_VARIANCE : 0;
    const uint8_t hi = (uint8_t)((int)cooling + COOLING_VARIANCE > 255 ? 255 : (int)cooling + COOLING_VARIANCE);
    return {lo, hi};
}

// A row's cooling ceiling for one draw from its band: scaled down by ROWS so the
// per-frame loss stays small, plus a floor so even the lowest setting still cools.
inline uint8_t coolMaxFor(uint32_t draw) {
    return (uint8_t)((draw * COOLING_ROW_SCALE) / ROWS + COOLING_ROW_BIAS);
}

// Perceptual brightness curve. Pure, so either core may call it; appliedRaw is
// written only by Core 0, so Core-1 callers derive the value instead of reading
// that atomic.
inline uint8_t brightToRaw(uint8_t bright) {
    if (bright == 0) return 0;
    int v = (int)(powf((float)bright / 100.0f, BRIGHT_GAMMA) * 255.0f + 0.5f);
    return (uint8_t)(v < BRIGHT_FLOOR ? BRIGHT_FLOOR : v);
}
