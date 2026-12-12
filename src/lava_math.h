#pragma once
// Pure lava-lamp math and renderer, shared by lava.cpp and the native tests.
#include <cmath>
#include <cstdint>
#include "config.h"
#include "effect_math.h"

// x in columns [0, COLUMNS), y in rows counted from the base, r in rows.
struct LavaBlob   { float x, y, r; };
struct LavaPal    { Rgb8 liquid, wax, core; };
struct LavaMotion { float x, vx, phase, speed, r, breathe; };

// Advances one blob by dt seconds and returns where it is now. phase and
// breathe stay in [0, 2π): sin/cos are periodic, so wrapping changes nothing
// visible and keeps the float accumulators precise indefinitely.
inline LavaBlob lavaStep(LavaMotion &m, float dt) {
    const float twoPi = 2.0f * (float)M_PI;
    m.phase   = fmodf(m.phase   + m.speed * dt, twoPi);
    m.breathe = fmodf(m.breathe + LAVA_BREATHE_RATE * dt, twoPi);
    m.x = fmodf(m.x + m.vx * dt + (float)COLUMNS, (float)COLUMNS);
    // (1 - cos)/2 travel lingers at the base and the top, like wax that warms
    // before it rises and cools before it sinks.
    return {m.x, (float)(ROWS - 1) * 0.5f * (1.0f - cosf(m.phase)),
            m.r * (1.0f + LAVA_BREATHE_DEPTH * sinf(m.breathe))};
}

// Ripple on the bottom pool's surface for column x at time t (s). Depends only
// on the column, so the renderer computes it once per column per frame.
struct LavaWobblePhases { float a, b; };   // the two time-only terms, shared by every column
inline LavaWobblePhases lavaWobblePhases(double t) { return {wrapPhase(0.35 * t), wrapPhase(0.22 * t)}; }
inline float lavaWobbleAt(float x, const LavaWobblePhases &p) {
    const float k = 2.0f * (float)M_PI / COLUMNS;   // whole waves around the tube: no seam
    return 0.45f * sinf(3.0f * k * x + p.a) + 0.25f * sinf(5.0f * k * x - p.b);
}
inline float lavaWobble(float x, double t) { return lavaWobbleAt(x, lavaWobblePhases(t)); }

inline float lavaField(const LavaBlob *b, int n, float x, float y, float wobble) {
    const float q = LAVA_POOL_H / (y + 1.0f + wobble);   // y >= 0 and |wobble| <= 0.7: denominator > 0.3
    float f = q * q;
    for (int i = 0; i < n; i++) {
        const float dx = tubeDx(x, b[i].x), dy = y - b[i].y;
        f += (b[i].r * b[i].r) / (dx * dx + dy * dy + 0.05f);
    }
    return f;
}

inline LavaPal lavaPalette(uint8_t theme) {
    const Rgb8  d = heatRamp(theme, LAVA_T_BG);
    const float l = LAVA_BG_LEVEL / 255.0f;
    return {{mix8(0, d.r, l), mix8(0, d.g, l), mix8(0, d.b, l)},
            heatRamp(theme, LAVA_T_WAX), heatRamp(theme, LAVA_T_CORE)};
}

// lavaColor() in three parts, so the renderer does each as rarely as it can:
// the shaded wax rim is the same for the whole frame, the liquid for a whole row.
inline Rgb8 lavaRim(const LavaPal &p) {
    return mixRgb({0, 0, 0}, p.wax, LAVA_RIM_SHADE);
}

// yNorm: 0 at the base, 1 at the top. The liquid is lit from below, as in a
// real lamp, so it fades to half brightness at the top.
inline Rgb8 lavaLiquid(const LavaPal &p, float yNorm) {
    return mixRgb({0, 0, 0}, p.liquid, 1.0f - 0.5f * yNorm);
}

inline Rgb8 lavaWaxOver(const LavaPal &p, Rgb8 rim, Rgb8 liquid, float field) {
    const float edge = smoothStep(LAVA_EDGE_LO, LAVA_EDGE_HI, field);
    if (edge <= 0.0f) return liquid;   // open liquid, two thirds of the lamp: mixing in no wax returns it as it is
    const Rgb8 body = mixRgb(rim, p.wax, smoothStep(LAVA_EDGE_LO, LAVA_CORE_LO, field));
    const Rgb8 wax  = mixRgb(body, p.core, LAVA_CORE_MIX * smoothStep(LAVA_CORE_LO, LAVA_CORE_HI, field));
    return mixRgb(liquid, wax, edge);
}

inline Rgb8 lavaColor(const LavaPal &p, float field, float yNorm) {
    return lavaWaxOver(p, lavaRim(p), lavaLiquid(p, yNorm), field);
}

// rand16 supplies uniform 16-bit numbers: random16 on the lamp, a fixed sequence in tests.
inline void lavaInit(LavaMotion *m, int n, uint16_t (*rand16)()) {
    for (int i = 0; i < n; i++) {
        m[i] = {randRange(0.0f, (float)COLUMNS, rand16()), randRange(-LAVA_DRIFT_MAX, LAVA_DRIFT_MAX, rand16()),
                randRange(0.0f, 2.0f * (float)M_PI, rand16()), randRange(LAVA_SPEED_MIN, LAVA_SPEED_MAX, rand16()),
                randRange(LAVA_R_MIN, LAVA_R_MAX, rand16()), randRange(0.0f, 2.0f * (float)M_PI, rand16())};
    }
}

// One frame for blobs b at time t (s): every pixel's colour into out[NUM_LEDS], in leds[] order.
inline void lavaRender(const LavaBlob *b, int n, double t, uint8_t theme, Rgb8 *out) {
    // The time-only phases need a double fmod each (soft-float on the S3); take them
    // once per frame, not once per column.
    const LavaWobblePhases wp = lavaWobblePhases(t);
    float wobble[COLUMNS];
    for (int x = 0; x < COLUMNS; x++) wobble[x] = lavaWobbleAt((float)x, wp);

    const LavaPal pal = lavaPalette(theme);
    const Rgb8    rim = lavaRim(pal);
    for (int y = 0; y < ROWS; y++) {
        const Rgb8 liquid = lavaLiquid(pal, (float)y / (float)(ROWS - 1));
        Rgb8      *row    = out + pixelIndex(0, y);
        for (int x = 0; x < COLUMNS; x++)
            row[x] = lavaWaxOver(pal, rim, liquid, lavaField(b, n, (float)x, (float)y, wobble[x]));
    }
}
