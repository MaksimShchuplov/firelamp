#pragma once
// FX_FIRE_TONGUES' step, pure and integer-only, shared by fire_tongues.cpp and
// the native tests. Flames rise as distinct tongues from a glowing ember bed;
// no column of the base is lit on its own, so there are no vertical stripes.
// The four ideas (effects.md, "Tongues"): convection takes the row below through
// a (1, 6, 1) / 8 blur and a smooth, height-proportional sideways gust; sparks
// are three cells wide and follow a slowly drifting profile g(x) round the tube
// (TONGUE_MODES Fourier modes from TONGUE_K_LO, of random-walking amplitude); row 0 never drops
// below an ember bed, blurred into row 1; cells below TONGUE_LOW_HEAT cool faster.
// tongueSway() then shows that heat bent sideways, by bends that start at the bed
// and rise with the flames, differently round the tube.
// The native tests hold both to a frozen copy of the studied model, frame by
// frame: any change here changes how the effect looks.
#include <cstdint>
#include <cstring>
#include "config.h"
#include "fire_math.h"

// Mode k = TONGUE_K_LO + row of the profile round the tube, at each column x:
// cos / sin(2 pi k x / COLUMNS) * 127, rounded (the model's 20-entry table read
// at (k * x) % COLUMNS, laid out here so the step does no modulo).
static const int8_t TONGUE_MODE_COS[TONGUE_MODES][COLUMNS] = {
    {127, 103, 39, -39, -103, -127, -103, -39, 39, 103, 127, 103, 39, -39, -103, -127, -103, -39, 39, 103},
    {127, 75, -39, -121, -103, 0, 103, 121, 39, -75, -127, -75, 39, 121, 103, 0, -103, -121, -39, 75},
    {127, 39, -103, -103, 39, 127, 39, -103, -103, 39, 127, 39, -103, -103, 39, 127, 39, -103, -103, 39},
    {127, 0, -127, 0, 127, 0, -127, 0, 127, 0, -127, 0, 127, 0, -127, 0, 127, 0, -127, 0},
};
static const int8_t TONGUE_MODE_SIN[TONGUE_MODES][COLUMNS] = {
    {0, 75, 121, 121, 75, 0, -75, -121, -121, -75, 0, 75, 121, 121, 75, 0, -75, -121, -121, -75},
    {0, 103, 121, 39, -75, -127, -75, 39, 121, 103, 0, -103, -121, -39, 75, 127, 75, -39, -121, -103},
    {0, 121, 75, -75, -121, 0, 121, 75, -75, -121, 0, 121, 75, -75, -121, 0, 121, 75, -75, -121},
    {0, 127, 0, -127, 0, 127, 0, -127, 0, 127, 0, -127, 0, 127, 0, -127, 0, 127, 0, -127},
};

// The sway's modes m = 1, 2 round the tube: cos / sin(2 pi m x / COLUMNS) * 127, rounded.
static const int8_t TONGUE_SWAY_COS[2][COLUMNS] = {
    {127, 121, 103, 75, 39, 0, -39, -75, -103, -121, -127, -121, -103, -75, -39, 0, 39, 75, 103, 121},
    {127, 103, 39, -39, -103, -127, -103, -39, 39, 103, 127, 103, 39, -39, -103, -127, -103, -39, 39, 103},
};
static const int8_t TONGUE_SWAY_SIN[2][COLUMNS] = {
    {0, 39, 75, 103, 121, 127, 121, 103, 75, 39, 0, -39, -75, -103, -121, -127, -121, -103, -75, -39},
    {0, 75, 121, 121, 75, 0, -75, -121, -121, -75, 0, 75, 121, 121, 75, 0, -75, -121, -121, -75},
};
static_assert((TONGUE_SWAY_HISTORY & (TONGUE_SWAY_HISTORY - 1)) == 0, "TONGUE_SWAY_HISTORY must be a power of 2");
static_assert(ROWS <= TONGUE_SWAY_HISTORY, "the top row's delay must fit in the history");

// Four random bytes per xoshiro128** call, lowest first. always_inline here and
// on tongueWrap(): left to itself the compiler calls each out of line, once or
// more per cell, and spills the loop's registers around every call.
struct TongueBytes {
    Xoshiro128 x;
    uint32_t buf = 0;
    uint8_t left = 0;
    __attribute__((always_inline)) uint8_t byte() {
        if (!left) { buf = x.next(); left = 4; }
        const uint8_t b = (uint8_t)buf;
        buf >>= 8; left--;
        return b;
    }
    __attribute__((always_inline)) uint8_t scale(uint8_t lim) { return (uint8_t)((byte() * lim) >> 8); }   // 0..lim-1
};

struct TongueFireState {
    int8_t  ca[TONGUE_MODES] = {}, cb[TONGUE_MODES] = {};
    int16_t gust = 0, gustTarget = 0;
    int8_t  sway[TONGUE_SWAY_COEFS] = {};          // m = 0, m = 1 cos, sin, m = 2 cos, sin
    int16_t swayVel[TONGUE_SWAY_COEFS] = {};
    int16_t base[TONGUE_SWAY_HISTORY][COLUMNS] = {};   // b(x) of recent frames, Q8 columns
    uint8_t head = 0;
};

// A row's cooling ceiling for one draw from coolBand(Cooling): FX_FIRE's
// coolMaxFor() scaled for this step's faster cooling of cool cells.
inline uint8_t tongueCoolMaxFor(uint32_t draw) { return (uint8_t)(((draw * TONGUE_COOL_Q8) >> 8) + COOLING_ROW_BIAS); }

// Every WIND_CHANGE_INTERVAL ms: on WIND_PULSE_PROBABILITY % of them a new gust
// of either sign, in steps of 8 up to TONGUE_GUST_MAX, otherwise calm.
inline void tongueGustRetarget(TongueFireState &s, TongueBytes &rng) {
    s.gustTarget = (rng.scale(100) < WIND_PULSE_PROBABILITY) ? (int16_t)(rng.scale(2 * TONGUE_GUST_MAX / 8 + 1) * 8 - TONGUE_GUST_MAX) : 0;
}

__attribute__((always_inline)) inline int tongueWrap(int x) { return x >= COLUMNS ? x - COLUMNS : (x < 0 ? x + COLUMNS : x); }

// The eased step truncates to 0 within 9 of the target, which left a standing lean
// after every gust and swallowed the weakest ones: finish one unit at a time.
inline int16_t tongueGustEase(int16_t gust, int16_t target) {
    const int gap  = target - gust;
    const int step = (gap * TONGUE_GUST_EASE) / 256;
    return (int16_t)(gust + (step != 0 ? step : (gap > 0) - (gap < 0)));
}

// One frame. sparking is the Sparking slider as it is (0..255); coolMax[] holds
// tongueCoolMaxFor() of the per-row draws.
inline void tongueFireStep(HeatField heat, const uint8_t coolMax[ROWS], uint8_t sparking, TongueFireState &s, TongueBytes &rng) {
    for (int y = 0; y < ROWS; y++) {
        const uint8_t cmax = coolMax[y];
        uint8_t *row = heat[y];
        for (int x = 0; x < COLUMNS; x++) {
            int c = rng.scale(cmax);
            const uint8_t h = row[x];
            if (h < TONGUE_LOW_HEAT) c += (c * (TONGUE_LOW_HEAT - h) * TONGUE_LOW_GAIN) >> 8;
            row[x] = (uint8_t)(h > c ? h - c : 0);
        }
    }

    s.gust = tongueGustEase(s.gust, s.gustTarget);
    for (int y = ROWS - 1; y > 0; y--) {
        const uint8_t *r1 = heat[y - 1], *r2 = heat[y >= 2 ? y - 2 : 0];
        uint8_t s1[COLUMNS];
        for (int x = 0; x < COLUMNS; x++)
            s1[x] = (uint8_t)((r1[tongueWrap(x - 1)] + 6 * r1[x] + r1[tongueWrap(x + 1)] + 4) >> 3);
        const int w = s.gust * y / ROWS;          // Q8, |w| <= TONGUE_GUST_MAX
        const int wi = w >> 8, wf = w & 255;      // arithmetic shift: wi = -1 for a negative w
        uint8_t *out = heat[y];
        if (wf == 0) {                            // whole-column shift: the interpolation below would give the same
            for (int x = 0; x < COLUMNS; x++) { const int a = tongueWrap(x + wi); out[x] = convectHeat(s1[a], r2[a]); }
            continue;
        }
        for (int x = 0; x < COLUMNS; x++) {
            const int a = tongueWrap(x + wi), b = tongueWrap(x + wi + 1);
            const uint8_t h1 = (uint8_t)((s1[a] * (256 - wf) + s1[b] * wf) >> 8);
            const uint8_t h2 = (uint8_t)((r2[a] * (256 - wf) + r2[b] * wf) >> 8);
            out[x] = convectHeat(h1, h2);
        }
    }

    for (int k = 0; k < TONGUE_MODES; k++) {
        int8_t *cs[2] = {&s.ca[k], &s.cb[k]};
        for (int8_t *cp : cs) {
            const uint8_t r = rng.byte();
            const int mag = ((r & 0x7F) * TONGUE_COEF_STEP + 64) >> 7;
            int c = *cp + ((r & 0x80) ? -mag : mag);
            c -= c / TONGUE_COEF_DECAY;
            *cp = (int8_t)(c > TONGUE_COEF_MAX ? TONGUE_COEF_MAX : (c < -TONGUE_COEF_MAX ? -TONGUE_COEF_MAX : c));
        }
    }
    for (int x = 0; x < COLUMNS; x++) {
        int p = 0;
        for (int k = 0; k < TONGUE_MODES; k++) p += s.ca[k] * TONGUE_MODE_COS[k][x] + s.cb[k] * TONGUE_MODE_SIN[k][x];
        int g = 128 + (p >> 7);
        if (g < 0) g = 0;
        int prob = (sparking * TONGUE_SPARK_MUL * g) >> 11;
        if (prob > 255) prob = 255;
        if (rng.byte() < prob) {
            const uint8_t y = rng.scale(SPARK_BASE_ROWS);
            const uint8_t h = (uint8_t)(TONGUE_SPARK_LO + rng.scale(TONGUE_SPARK_SPAN));
            uint8_t *row = heat[y];
            row[x] = addSat8(row[x], h);
            row[tongueWrap(x - 1)] = addSat8(row[tongueWrap(x - 1)], h >> 1);
            row[tongueWrap(x + 1)] = addSat8(row[tongueWrap(x + 1)], h >> 1);
        }
    }

    const uint8_t bed = (sparking >= TONGUE_BED_HEAT / TONGUE_BED_PER_SPARK) ? TONGUE_BED_HEAT : (uint8_t)(sparking * TONGUE_BED_PER_SPARK);
    for (int x = 0; x < COLUMNS; x++) if (heat[0][x] < bed) heat[0][x] = bed;
    for (int y = 0; y < 2; y++) {
        uint8_t t[COLUMNS];
        memcpy(t, heat[y], COLUMNS);
        for (int x = 0; x < COLUMNS; x++) heat[y][x] = (uint8_t)((t[tongueWrap(x - 1)] + 6 * t[x] + t[tongueWrap(x + 1)] + 4) >> 3);
    }
}

// One frame of the sway, after tongueFireStep(): advances the oscillators, records
// this frame's b(x), and writes into shown the heat shifted sideways by
// D(y, x) = G(y) * b(x, t - y): row y bends as the bed's b did y frames ago, so a
// bend rises a row a frame, a little slower than the flames (~1.4 rows a frame,
// convectHeat()), and grows as it rises. A shift of the shown field only, never of the
// heat: the flames' transport stays tongueFireStep()'s, so the bends add no smear
// frame after frame. Row 0 (G = 0) is shown as it is.
inline void tongueSway(const HeatField heat, HeatField shown, TongueFireState &s, TongueBytes &rng) {
    for (int k = 0; k < TONGUE_SWAY_COEFS; k++) {
        const int p = s.sway[k];
        int v = s.swayVel[k] + rng.scale(2 * TONGUE_SWAY_KICK + 1) - TONGUE_SWAY_KICK - p * TONGUE_SWAY_SPRING / 256;
        v -= v / TONGUE_SWAY_DAMP;
        const int q = p + v;
        s.swayVel[k] = (int16_t)v;
        s.sway[k] = (int8_t)(q > TONGUE_SWAY_COEF_MAX ? TONGUE_SWAY_COEF_MAX : (q < -TONGUE_SWAY_COEF_MAX ? -TONGUE_SWAY_COEF_MAX : q));
    }
    s.head = (uint8_t)((s.head + 1) & (TONGUE_SWAY_HISTORY - 1));
    int16_t *now = s.base[s.head];
    for (int x = 0; x < COLUMNS; x++) {
        const int m1 = s.sway[1] * TONGUE_SWAY_COS[0][x] + s.sway[2] * TONGUE_SWAY_SIN[0][x];
        const int m2 = s.sway[3] * TONGUE_SWAY_COS[1][x] + s.sway[4] * TONGUE_SWAY_SIN[1][x];
        now[x] = (int16_t)((s.sway[0] * 127 + m1 + ((m2 * TONGUE_SWAY_M2_Q8) >> 8)) >> 7);
    }
    memcpy(shown[0], heat[0], COLUMNS);
    for (int y = 1; y < ROWS; y++) {
        const int16_t *b = s.base[(s.head - y) & (TONGUE_SWAY_HISTORY - 1)];
        const int g = (TONGUE_SWAY_GAIN_BASE * (ROWS - y) + TONGUE_SWAY_GAIN_TOP * y) / ROWS * y / ROWS;
        // The row three times over, so x + w (|w| < COLUMNS - 1) needs no wrap.
        uint8_t ring[3 * COLUMNS];
        memcpy(ring, heat[y], COLUMNS);
        memcpy(ring + COLUMNS, heat[y], COLUMNS);
        memcpy(ring + 2 * COLUMNS, heat[y], COLUMNS);
        const uint8_t *mid = ring + COLUMNS;
        uint8_t *out = shown[y];
        for (int x = 0; x < COLUMNS; x++) {
            const int w = -((b[x] * g) >> 8);                   // Q8 columns: shown x takes heat at x + w
            const uint8_t *p = mid + x + (w >> 8);
            const int wf = w & 255;
            out[x] = (uint8_t)(((p[0] << 8) + (p[1] - p[0]) * wf + 128) >> 8);
        }
    }
}
