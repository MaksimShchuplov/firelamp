#pragma once
// The fire as the lamp runs it, for the native tests: the shipped fire_math.h
// (windRetarget, windEase, fireStep, fireBlendStep, the palette) around a model
// of what the firmware supplies: time, the per-row cooling profile Core 1 redraws,
// the stir cell and the temporal blend. FX_FIRE is FireModel<Lcg8>; FX_FIRE_TONGUES
// is TongueModel, the shipped tongue_fire.h around the same supplies.
#include <cmath>
#include <cstdint>
#include "../../src/config.h"
#include "../../src/fire_math.h"
#include "../../src/tongue_fire.h"

// FastLED 3.9.4's random8(), random8(lim) and random8(min, lim) (lib8tion/random8.h).
struct FastLedRandom {
    uint16_t seed = 1337;   // RAND16_SEED
    uint8_t random8() {
        seed = (uint16_t)(seed * 2053 + 13849);
        return (uint8_t)((uint8_t)(seed & 0xFF) + (uint8_t)(seed >> 8));
    }
    uint8_t random8(uint8_t lim) { return (uint8_t)((random8() * lim) >> 8); }
    uint8_t random8(uint8_t min, uint8_t lim) { return (uint8_t)(random8((uint8_t)(lim - min)) + min); }
};

// fire.cpp's Lcg8, on the copy above instead of FastLED's global seed.
struct Lcg8 {
    FastLedRandom &fl;
    uint8_t byte()                          { return fl.random8(); }
    uint8_t below(uint8_t lim)              { return fl.random8(lim); }
    uint8_t between(uint8_t lo, uint8_t hi) { return fl.random8(lo, hi); }
};

// FastLED 3.9.4 nblend for one channel: 0 returns at once, 255 copies.
inline uint8_t nblendChannel(uint8_t a, uint8_t b, uint8_t amt) {
    if (amt == 0)   return a;
    if (amt == 255) return b;
    return (uint8_t)(((int)a * 256 + b + ((int)b - (int)a) * amt) >> 8);
}

constexpr uint32_t FIRE_MODEL_FRAME_MS = 26;   // the fire's period on the lamp: render + show, rounded up to the tick (estimated)

template <typename Rng>
struct FireModel {
    Rng       &rng;
    Xoshiro128 hw;            // stands in for esp_random(): cooling profile, stir cell, a late tick
    bool       stirred;
    uint8_t    cooling  = COOLING_DEFAULT;
    uint8_t    sparking = SPARKING_DEFAULT;
    uint8_t    blend    = BLEND_DEFAULT;
    HeatField  heat = {};
    float      windDir[ROWS] = {}, windTarget[ROWS] = {};
    uint8_t    coolMax[ROWS];
    uint32_t   ms = 0, lastWind = 0, lastCool = 0, lastStir = 0;
    uint16_t   frames = 0;
    Rgb8       pal[256];
    Rgb8       rgb[ROWS][COLUMNS] = {};

    FireModel(Rng &source, uint32_t hwSeed, bool stir)
        : rng(source), hw(Xoshiro128::seeded(hwSeed, 0x9E3779B9u, 0x85EBCA6Bu, 0xC2B2AE35u)), stirred(stir) {
        const float power = palettePower(CONTRAST_DEFAULT);
        for (int i = 0; i < 256; i++) pal[i] = heatRamp(THEME_DEFAULT, paletteT192(power, i));
        recalcCooling();
    }

    void recalcCooling() {
        const CoolBand band = coolBand(cooling);
        for (int y = 0; y < ROWS; y++) coolMax[y] = coolMaxFor(band.lo + hw.next() % (uint32_t)(band.hi - band.lo));
    }

    void frame() {
        if (ms - lastCool > COOLING_RECALC_INTERVAL_MS) { recalcCooling(); lastCool = ms; }
        if (ms - lastWind > WIND_CHANGE_INTERVAL) { windRetarget(windTarget, rng); lastWind = ms; }
        windEase(windDir, windTarget);
        int stirAt = FIRE_NO_STIR;
        if (stirred && ms - lastStir > FIRE_RNG_STIR_MS) {
            stirAt = (int)(hw.next() % (uint32_t)(ROWS * COLUMNS));
            lastStir = ms;
        }
        fireStep(heat, coolMax, windDir, sparking, stirAt, rng);
        const uint8_t b = fireBlendStep(blend, frames);
        for (int y = 0; y < ROWS; y++)
            for (int x = 0; x < COLUMNS; x++) {
                const Rgb8 c = pal[heat[y][x]];
                Rgb8 &px = rgb[y][x];
                px = {nblendChannel(px.r, c.r, b), nblendChannel(px.g, c.g, b), nblendChannel(px.b, c.b, b)};
            }
        // One frame in ~77 runs a tick late, so the timers do not stay in step with the frames.
        ms += FIRE_MODEL_FRAME_MS + (hw.next() % 77 == 0);
    }
};

// FX_FIRE_TONGUES: fire_tongues.cpp's frame (gust timer, tongueFireStep(), tongueSway()) with
// the cooling ceilings recalcCooling() gives it, and the same palette and blend.
// The per-row draws come from hw, as FireModel's do; the step's own source is a
// separate generator, as on the lamp.
struct TongueModel {
    Xoshiro128      hw;
    TongueBytes     rng;
    TongueFireState state;
    uint8_t    cooling  = COOLING_DEFAULT;
    uint8_t    sparking = SPARKING_DEFAULT;
    uint8_t    blend    = BLEND_DEFAULT;
    HeatField  heat = {}, shown = {};
    uint8_t    coolMax[ROWS];
    uint32_t   ms = 0, lastGust = 0, lastCool = 0;
    uint16_t   frames = 0;
    Rgb8       pal[256];
    Rgb8       rgb[ROWS][COLUMNS] = {};

    TongueModel(Xoshiro128 source, uint32_t hwSeed)
        : hw(Xoshiro128::seeded(hwSeed, 0x9E3779B9u, 0x85EBCA6Bu, 0xC2B2AE35u)) {
        rng.x = source;
        const float power = palettePower(CONTRAST_DEFAULT);
        for (int i = 0; i < 256; i++) pal[i] = heatRamp(THEME_DEFAULT, paletteT192(power, i));
        recalcCooling();
    }

    void recalcCooling() {
        const CoolBand band = coolBand(cooling);
        for (int y = 0; y < ROWS; y++) coolMax[y] = tongueCoolMaxFor(band.lo + hw.next() % (uint32_t)(band.hi - band.lo));
    }

    void frame() {
        if (ms - lastCool > COOLING_RECALC_INTERVAL_MS) { recalcCooling(); lastCool = ms; }
        if (ms - lastGust > WIND_CHANGE_INTERVAL) { tongueGustRetarget(state, rng); lastGust = ms; }
        tongueFireStep(heat, coolMax, sparking, state, rng);
        tongueSway(heat, shown, state, rng);
        const uint8_t b = fireBlendStep(blend, frames);
        for (int y = 0; y < ROWS; y++)
            for (int x = 0; x < COLUMNS; x++) {
                const Rgb8 c = pal[shown[y][x]];
                Rgb8 &px = rgb[y][x];
                px = {nblendChannel(px.r, c.r, b), nblendChannel(px.g, c.g, b), nblendChannel(px.b, c.b, b)};
            }
        ms += FIRE_MODEL_FRAME_MS + (hw.next() % 77 == 0);
    }
};

// What a run of the model looked like, on luminance (Rec. 709 weights of the
// blended frame), after a warm-up.
struct FireLook {
    double mean = 0;            // average luminance, 0..255
    double columnSpread = 0;    // (brightest - dimmest column average) / mean
    double nyquist = 0;         // alternating columns: |mean over x of L·(-1)^x| per row and frame, averaged
    double checker = 0;         // checkerboard: |mean over the frame of L·(-1)^(x+y)|, averaged over frames
    double nyquistBase = 0;     // the same two over the bottom FIRE_LOOK_BASE_ROWS rows
    double checkerBase = 0;
    double nyquistFixed = 0;    // the part that stays put: the per-row mean taken over the run before the |…|
    double checkerFixed = 0;
    double change = 0;          // average |ΔL| of a pixel from one frame to the next
    double rough = 0;           // vertical stripes: average |L(x) - L(x+1)| round the tube
    double roughBase = 0;       // the same over the bottom FIRE_LOOK_BASE_ROWS rows
    double height = 0;          // flame height: per column, rows up to the top cell at FIRE_LOOK_FLAME_L or more
    double combBed = 0;         // nyquist over the bottom FIRE_LOOK_BED_ROWS rows: the column comb at the base
    double darkBed = 0;         // share of the bottom FIRE_LOOK_BED_ROWS rows' pixels below FIRE_LOOK_DARK_L
};

constexpr int    FIRE_LOOK_BASE_ROWS = 10;
constexpr double FIRE_LOOK_FLAME_L   = 32.0;
constexpr int    FIRE_LOOK_BED_ROWS  = 5;
constexpr double FIRE_LOOK_DARK_L    = 8.0;

inline double fireLuma(Rgb8 c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }

template <typename Model>
inline FireLook fireLook(Model &m, long warmUp, long frames) {
    for (long f = 0; f < warmUp; f++) m.frame();
    FireLook look;
    double column[COLUMNS] = {}, rowAlt[ROWS] = {}, checkAll = 0;
    static double prev[ROWS][COLUMNS];
    for (int y = 0; y < ROWS; y++) for (int x = 0; x < COLUMNS; x++) prev[y][x] = fireLuma(m.rgb[y][x]);
    for (long f = 0; f < frames; f++) {
        m.frame();
        double frameCheck = 0, frameCheckBase = 0;
        for (int y = 0; y < ROWS; y++) {
            double alt = 0;
            for (int x = 0; x < COLUMNS; x++) {
                const double l = fireLuma(m.rgb[y][x]);
                const double d = fabs(l - fireLuma(m.rgb[y][(x + 1) % COLUMNS]));
                look.rough += d;
                if (y < FIRE_LOOK_BASE_ROWS) look.roughBase += d;
                look.mean += l;
                column[x] += l;
                if (y < FIRE_LOOK_BED_ROWS && l < FIRE_LOOK_DARK_L) look.darkBed += 1;
                look.change += fabs(l - prev[y][x]);
                prev[y][x] = l;
                alt += (x & 1) ? -l : l;
            }
            alt /= COLUMNS;
            rowAlt[y] += alt;
            look.nyquist += fabs(alt);
            if (y < FIRE_LOOK_BASE_ROWS) look.nyquistBase += fabs(alt);
            if (y < FIRE_LOOK_BED_ROWS) look.combBed += fabs(alt);
            frameCheck += (y & 1) ? -alt : alt;
            if (y < FIRE_LOOK_BASE_ROWS) frameCheckBase += (y & 1) ? -alt : alt;
        }
        for (int x = 0; x < COLUMNS; x++) {
            int top = 0;
            for (int y = ROWS - 1; y >= 0; y--)
                if (fireLuma(m.rgb[y][x]) >= FIRE_LOOK_FLAME_L) { top = y + 1; break; }
            look.height += top;
        }
        look.checker     += fabs(frameCheck / ROWS);
        look.checkerBase += fabs(frameCheckBase / FIRE_LOOK_BASE_ROWS);
        checkAll += frameCheck / ROWS;
    }
    const double n = (double)frames;
    look.mean        /= n * ROWS * COLUMNS;
    look.change      /= n * ROWS * COLUMNS;
    look.nyquist     /= n * ROWS;
    look.nyquistBase /= n * FIRE_LOOK_BASE_ROWS;
    look.checker     /= n;
    look.rough       /= n * ROWS * COLUMNS;
    look.roughBase   /= n * FIRE_LOOK_BASE_ROWS * COLUMNS;
    look.height      /= n * COLUMNS;
    look.checkerBase /= n;
    look.combBed     /= n * FIRE_LOOK_BED_ROWS;
    look.darkBed     /= n * FIRE_LOOK_BED_ROWS * COLUMNS;
    for (int y = 0; y < ROWS; y++) look.nyquistFixed += fabs(rowAlt[y] / n) / ROWS;
    look.checkerFixed = fabs(checkAll / n);
    double lo = column[0], hi = column[0];
    for (int x = 1; x < COLUMNS; x++) { if (column[x] < lo) lo = column[x]; if (column[x] > hi) hi = column[x]; }
    look.columnSpread = (hi - lo) / (n * ROWS) / look.mean;
    return look;
}
