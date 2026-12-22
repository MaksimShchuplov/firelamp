#pragma once
// A frozen copy of the "tongue fire" step as the Dec 2026 study modelled it:
// variant Z's step with the sway study's two retuned constants (TF_COOL_Q8 29 -> 30,
// TF_GUST_MAX 128 -> 64), the gust easing that ends on its target (Dec 2026 fix), and the sway itself (variant S, tfSway()), written out
// plainly (tables read at (m * x) % COLUMNS, one coefficient per loop pass).
// FX_FIRE_TONGUES (src/tongue_fire.h) is held to it frame by frame. Not to be
// edited along with the shipped header: the statistics in effects.md are this code's.
#include <cstdint>
#include <cstring>
#include "../../src/config.h"
#include "../../src/fire_math.h"

namespace frozen {

constexpr uint8_t TF_BED_HEAT       = 100;  // floor of row 0: continuous ember bed (palette: red-orange)
constexpr uint8_t TF_BED_PER_SPARK  = 4;    // bed = min(TF_BED_HEAT, 4 * Sparking): Sparking 0 still goes dark
constexpr uint8_t TF_LOW_T          = 130;  // below this heat a cell cools faster: kills the red haze, sharpens tips
constexpr uint8_t TF_LOW_GAIN       = 6;    // extra cooling = c * (TF_LOW_T - h) * 6 / 256  (x4 at h = 0)
constexpr uint8_t TF_COOL_Q8        = 30;   // coolMax = (draw * 30 >> 8) + COOLING_ROW_BIAS, draw from coolBand(ui Cooling)
constexpr uint8_t TF_SPARK_MUL      = 3;    // P(spark in column x) = ui Sparking * 3 * g(x) / 2048, g mean 128
constexpr uint8_t TF_SPARK_LO       = 120;  // spark heat 120..199, both neighbours get half
constexpr uint8_t TF_SPARK_SPAN     = 80;
constexpr int     TF_K_LO = 2, TF_K_N = 4;  // base profile: Fourier modes k = 2..5 around the tube
constexpr int8_t  TF_COEF_MAX       = 60;
constexpr uint8_t TF_COEF_STEP      = 10;
constexpr int8_t  TF_COEF_DECAY     = 12;   // c -= c / 12 per frame (mean reversion)
constexpr int16_t TF_GUST_MAX       = 64;   // Q8 columns per row step at the top row (0.25 col/row)
constexpr uint8_t TF_GUST_EASE      = 26;   // Q8 per frame (~0.1, as WIND_LERP_ALPHA)

// cos/sin(2*pi*i/20) * 127
static const int8_t TF_COS[COLUMNS] = {127, 121, 103, 75, 39, 0, -39, -75, -103, -121, -127, -121, -103, -75, -39, 0, 39, 75, 103, 121};
static const int8_t TF_SIN[COLUMNS] = {0, 39, 75, 103, 121, 127, 121, 103, 75, 39, 0, -39, -75, -103, -121, -127, -121, -103, -75, -39};

// Four random bytes per xoshiro call.
struct TfBytes {
    Xoshiro128 x;
    uint32_t buf = 0;
    uint8_t left = 0;
    uint8_t byte() {
        if (!left) { buf = x.next(); left = 4; }
        const uint8_t b = (uint8_t)buf;
        buf >>= 8; left--;
        return b;
    }
    uint8_t scale(uint8_t lim) { return (uint8_t)((byte() * lim) >> 8); }   // 0..lim-1
};

// Sway: D(y, x) = G(y) * b(x, t - y frames), b = sum over m = 0, 1, 2 of
// (a_m cos + b_m sin)(2 pi m x / 20), m = 2 at 90 / 256, each coefficient a damped
// oscillator kicked by noise.
constexpr int     TF_SW_N        = 5;     // a0, a1, b1, a2, b2
constexpr int     TF_SW_KICK     = 8;
constexpr int     TF_SW_SPRING   = 18;
constexpr int     TF_SW_DAMP     = 8;
constexpr int     TF_SW_MAX      = 127;
constexpr int     TF_SW_M2       = 90;
constexpr int     TF_SW_RING     = 64;
constexpr int     TF_SW_G_BASE   = 6144, TF_SW_G_TOP = 2048;

struct TongueFireState {
    int8_t  ca[TF_K_N] = {}, cb[TF_K_N] = {};
    int16_t gust = 0, gustTarget = 0;
    int8_t  sw[TF_SW_N] = {};
    int16_t swv[TF_SW_N] = {};
    int16_t ring[TF_SW_RING][COLUMNS] = {};
    int     head = 0;
};

inline uint8_t tfCoolMax(uint32_t draw) { return (uint8_t)(((draw * TF_COOL_Q8) >> 8) + COOLING_ROW_BIAS); }

// Every WIND_CHANGE_INTERVAL ms (same timer as the shipped fire).
inline void tfWindRetarget(TongueFireState &s, TfBytes &rng) {
    s.gustTarget = (rng.scale(100) < WIND_PULSE_PROBABILITY) ? (int16_t)(rng.scale(2 * TF_GUST_MAX / 8 + 1) * 8 - TF_GUST_MAX) : 0;
}

static inline int tfWrap(int x) { return x >= COLUMNS ? x - COLUMNS : (x < 0 ? x + COLUMNS : x); }

// One frame. sparking = ui Sparking (0..255). coolMax[] as tfCoolMax() of coolBand(ui Cooling) draws.
inline void tongueFireStep(HeatField heat, const uint8_t coolMax[ROWS], uint8_t sparking, TongueFireState &s, TfBytes &rng) {
    // 1. cooling; cells below TF_LOW_T cool up to 4x faster
    for (int y = 0; y < ROWS; y++) {
        const uint8_t cmax = coolMax[y];
        uint8_t *row = heat[y];
        for (int x = 0; x < COLUMNS; x++) {
            int c = rng.scale(cmax);
            const uint8_t h = row[x];
            if (h < TF_LOW_T) c += (c * (TF_LOW_T - h) * TF_LOW_GAIN) >> 8;
            row[x] = (uint8_t)(h > c ? h - c : 0);
        }
    }

    // 2. convection: row y-1 through (1,6,1)/8, fractional sideways shift growing with height
    const int gustStep = ((s.gustTarget - s.gust) * TF_GUST_EASE) / 256;
    if (gustStep != 0)                 s.gust = (int16_t)(s.gust + gustStep);
    else if (s.gust < s.gustTarget)    s.gust++;
    else if (s.gust > s.gustTarget)    s.gust--;
    for (int y = ROWS - 1; y > 0; y--) {
        const uint8_t *r1 = heat[y - 1], *r2 = heat[y >= 2 ? y - 2 : 0];
        uint8_t s1[COLUMNS];
        for (int x = 0; x < COLUMNS; x++)
            s1[x] = (uint8_t)((r1[tfWrap(x - 1)] + 6 * r1[x] + r1[tfWrap(x + 1)] + 4) >> 3);
        const int w = s.gust * y / ROWS;          // Q8, |w| <= 128
        const int wi = w >> 8, wf = w & 255;      // arithmetic shift: wi = -1 for negative w
        uint8_t *out = heat[y];
        if (wf == 0) {                            // no sideways drift on this row: skip the interpolation
            for (int x = 0; x < COLUMNS; x++) { const int a = tfWrap(x + wi); out[x] = convectHeat(s1[a], r2[a]); }
            continue;
        }
        for (int x = 0; x < COLUMNS; x++) {
            const int a = tfWrap(x + wi), b = tfWrap(x + wi + 1);
            const uint8_t h1 = (uint8_t)((s1[a] * (256 - wf) + s1[b] * wf) >> 8);
            const uint8_t h2 = (uint8_t)((r2[a] * (256 - wf) + r2[b] * wf) >> 8);
            out[x] = convectHeat(h1, h2);
        }
    }

    // 3. base profile g(x): k = 2..5 modes whose coefficients random-walk
    for (int k = 0; k < TF_K_N; k++) {
        int8_t *cs[2] = {&s.ca[k], &s.cb[k]};
        for (int8_t *cp : cs) {
            const uint8_t r = rng.byte();
            const int mag = ((r & 0x7F) * TF_COEF_STEP + 64) >> 7;
            int c = *cp + ((r & 0x80) ? -mag : mag);
            c -= c / TF_COEF_DECAY;
            *cp = (int8_t)(c > TF_COEF_MAX ? TF_COEF_MAX : (c < -TF_COEF_MAX ? -TF_COEF_MAX : c));
        }
    }
    // 4. sparks: probability follows g(x); each spark is 3 cells wide (1/2, 1, 1/2)
    for (int x = 0; x < COLUMNS; x++) {
        int p = 0;
        for (int k = 0; k < TF_K_N; k++) {
            const int i = ((TF_K_LO + k) * x) % COLUMNS;
            p += s.ca[k] * TF_COS[i] + s.cb[k] * TF_SIN[i];
        }
        int g = 128 + (p >> 7);
        if (g < 0) g = 0;
        int prob = (sparking * TF_SPARK_MUL * g) >> 11;
        if (prob > 255) prob = 255;
        if (rng.byte() < prob) {
            const uint8_t y = rng.scale(SPARK_BASE_ROWS);
            const uint8_t h = (uint8_t)(TF_SPARK_LO + rng.scale(TF_SPARK_SPAN));
            uint8_t *row = heat[y];
            row[x] = addSat8(row[x], h);
            row[tfWrap(x - 1)] = addSat8(row[tfWrap(x - 1)], h >> 1);
            row[tfWrap(x + 1)] = addSat8(row[tfWrap(x + 1)], h >> 1);
        }
    }

    // 5. ember bed on row 0, then (1,6,1)/8 across rows 0 and 1
    const uint8_t bed = (sparking >= TF_BED_HEAT / TF_BED_PER_SPARK) ? TF_BED_HEAT : (uint8_t)(sparking * TF_BED_PER_SPARK);
    for (int x = 0; x < COLUMNS; x++) if (heat[0][x] < bed) heat[0][x] = bed;
    for (int y = 0; y < 2; y++) {
        uint8_t t[COLUMNS];
        memcpy(t, heat[y], COLUMNS);
        for (int x = 0; x < COLUMNS; x++) heat[y][x] = (uint8_t)((t[tfWrap(x - 1)] + 6 * t[x] + t[tfWrap(x + 1)] + 4) >> 3);
    }
}

// After tongueFireStep(): the shown field, the heat sampled sideways at x - D.
inline void tfSway(const HeatField heat, HeatField shown, TongueFireState &s, TfBytes &rng) {
    for (int k = 0; k < TF_SW_N; k++) {
        int v = s.swv[k];
        v += (int)rng.scale(2 * TF_SW_KICK + 1) - TF_SW_KICK;
        v -= s.sw[k] * TF_SW_SPRING / 256;
        v -= v / TF_SW_DAMP;
        int p = s.sw[k] + v;
        if (p > TF_SW_MAX) p = TF_SW_MAX;
        if (p < -TF_SW_MAX) p = -TF_SW_MAX;
        s.swv[k] = (int16_t)v;
        s.sw[k] = (int8_t)p;
    }
    s.head = (s.head + 1) % TF_SW_RING;
    for (int x = 0; x < COLUMNS; x++) {
        int o = s.sw[0] * TF_COS[0];
        for (int m = 1; m <= 2; m++) {
            const int i = (m * x) % COLUMNS;
            const int t = s.sw[2 * m - 1] * TF_COS[i] + s.sw[2 * m] * TF_SIN[i];
            o += (m == 2) ? (t * TF_SW_M2) >> 8 : t;
        }
        s.ring[s.head][x] = (int16_t)(o >> 7);
    }
    for (int y = 0; y < ROWS; y++) {
        const int G = (TF_SW_G_BASE * (ROWS - y) + TF_SW_G_TOP * y) / ROWS * y / ROWS;
        const int16_t *then = s.ring[(s.head - y + TF_SW_RING) % TF_SW_RING];
        for (int x = 0; x < COLUMNS; x++) {
            const int shift = -((then[x] * G) >> 8);
            const int whole = shift >> 8, part = shift & 255;
            const uint8_t l = heat[y][((x + whole) % COLUMNS + COLUMNS) % COLUMNS];
            const uint8_t r = heat[y][((x + whole + 1) % COLUMNS + COLUMNS) % COLUMNS];
            shown[y][x] = (uint8_t)((l * (256 - part) + r * part + 128) >> 8);
        }
    }
}
}  // namespace frozen
