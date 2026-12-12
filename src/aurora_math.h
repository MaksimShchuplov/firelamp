#pragma once
// Pure aurora math and renderer, shared by aurora.cpp and the native tests.
#include <cmath>
#include <cstdint>
#include "config.h"
#include "effect_math.h"

// sky: the night behind; fringe: thin tint at the lower hem; body: the
// curtain's main colour; top: what it fades into higher up.
struct AuroraPal { Rgb8 sky, fringe, body, top; };

// x column, y row from the base; twinkle rate in rad/s and its phase offset.
struct AuroraStar { uint8_t x, y; float rate, phase; };

// Per theme. The default is the classic oxygen-green curtain with a magenta
// fringe and violet top; the others follow the lamp's themes.
inline AuroraPal auroraPalette(uint8_t theme) {
    switch (theme) {
        case 1:  return {{8, 1, 3},  {255, 120, 0},  {200, 20, 0},  {120, 0, 40}};   // Ember: rare red aurora
        case 2:  return {{6, 1, 14}, {80, 120, 255}, {200, 30, 220}, {80, 0, 180}};   // Plasma: violet-pink
        case 3:  return {{1, 4, 16}, {170, 255, 255}, {0, 200, 190}, {20, 60, 210}};  // Ice: teal-blue
        default: return {{1, 4, 14}, {230, 40, 140}, {30, 230, 90},  {110, 30, 200}}; // Fire theme: classic
    }
}

// Curtain density for column x at time t (s), 0..1. Three waves travel round
// the tube at different speeds and directions; the smoothstep turns their sum
// into curtains with open sky between them.
// t is double and every phase goes through wrapPhase(), so the display stays
// smooth after weeks of uptime (a float clock froze the aurora after ~5 days).
// The time-only phases do not depend on the column; the renderer takes them once
// per frame (a double fmod is soft-float on the S3) and the *At() functions
// reuse them for each column. The plain (x, t) forms below wrap the same maths.
struct AuroraPhases { float c1, c2, c3, h1, h2, h3; };   // curtain and hem wave phases
inline AuroraPhases auroraPhases(double t) {
    const double s = AURORA_SPEED * t;
    return {wrapPhase(0.21 * s), wrapPhase(0.13 * s), wrapPhase(0.37 * s),
            wrapPhase(0.17 * s), wrapPhase(0.29 * s), wrapPhase(0.43 * s)};
}

inline float auroraCurtainAt(float x, const AuroraPhases &p) {
    const float k = 2.0f * (float)M_PI / COLUMNS;
    const float v = 0.55f * (0.5f + 0.5f * sinf(1.0f * k * x + p.c1))
                  + 0.30f * (0.5f + 0.5f * sinf(2.0f * k * x - p.c2 + 1.3f))
                  + 0.15f * (0.5f + 0.5f * sinf(3.0f * k * x + p.c3 + 2.1f));
    return smoothStep(AURORA_GAP_LO, AURORA_GAP_HI, v);
}
inline float auroraCurtain(float x, double t) { return auroraCurtainAt(x, auroraPhases(t)); }

// Height of the lower hem for column x, in rows from the base.
inline float auroraHemAt(float x, const AuroraPhases &p) {
    const float k = 2.0f * (float)M_PI / COLUMNS;
    // The 5- and 7-wave terms are the folds that run along the hem.
    return AURORA_HEM_Y + AURORA_HEM_AMP * (0.5f * sinf(2.0f * k * x + p.h1)
                                          + 0.3f * sinf(5.0f * k * x - p.h2 + 0.7f)
                                          + 0.2f * sinf(7.0f * k * x + p.h3 + 1.9f));
}
inline float auroraHem(float x, double t) { return auroraHemAt(x, auroraPhases(t)); }

// Vertical rays: each column shimmers at its own rate, 1 - depth .. 1.
inline float auroraRay(int x, double t) {
    const float rate = AURORA_RAY_RATE_MIN
                     + (AURORA_RAY_RATE_MAX - AURORA_RAY_RATE_MIN) * (float)((x * 37) % 11) / 10.0f;
    return 1.0f - AURORA_RAY_DEPTH * (0.5f + 0.5f * sinf(wrapPhase((double)rate * t) + (float)x * 2.4f));
}

// Surge brightening for column x, ≥ 1. Every AURORA_SURGE_PERIOD seconds a
// band of extra light sweeps once round the tube, fading in and out; each surge
// starts somewhere else and alternates direction.
// Where the band is and how strong it is now depend only on time, and that part
// is double maths (soft-float on the S3); like the phases above, the renderer
// takes it once per frame.
struct AuroraSurgeBand { float pos, gain; };   // band centre, columns; extra light at the centre
inline AuroraSurgeBand auroraSurgeBand(double t) {
    const long  n     = (long)(t / AURORA_SURGE_PERIOD);
    const float phase = (float)((t - (double)n * AURORA_SURGE_PERIOD) / AURORA_SURGE_PERIOD);   // 0..1
    const float start = (float)(((n % COLUMNS) * 7) % COLUMNS);   // reduced first: n*7 would overflow after decades
    const float trav  = ((n & 1) ? -1.0f : 1.0f) * phase * AURORA_SURGE_TRAVEL;
    return {fmodf(start + trav + 2.0f * (float)COLUMNS, (float)COLUMNS),
            AURORA_SURGE_GAIN * sinf(phase * (float)M_PI)};
}
inline float auroraSurgeAt(float x, const AuroraSurgeBand &s) {
    // Columns, short way round. Scaling by LAVA_ASPECT and back is not an exact
    // no-op in float; it stays so the surge keeps every pixel it had.
    const float d = tubeDx(x, s.pos) / LAVA_ASPECT;
    return 1.0f + s.gain * expf(-(d * d) / (AURORA_SURGE_W * AURORA_SURGE_W));
}
inline float auroraSurge(float x, double t) { return auroraSurgeAt(x, auroraSurgeBand(t)); }

// Light profile above and below the hem: a fast fade below, a long one above.
inline float auroraVertical(float y, float hem) {
    const float d = y - hem;
    return d < 0.0f ? expf(d / AURORA_HEM_SOFT) : expf(-d / AURORA_RAY_LEN);
}

inline uint8_t auroraAdd8(uint8_t a, float b) {
    const float v = (float)a + b;
    return (uint8_t)(v > 255.0f ? 255.0f : v + 0.5f);
}

// Colour of one pixel: the sky plus curtain light whose tint runs from the
// fringe at the hem through the body to the top colour higher up.
inline Rgb8 auroraColor(const AuroraPal &p, float curtain, float ray, float pulse, float y, float hem) {
    const float d     = y - hem;
    const float light = AURORA_GAIN * curtain * ray * pulse * auroraVertical(y, hem);
    const Rgb8  upper = mixRgb(p.body, p.top, smoothStep(0.0f, AURORA_RAY_LEN * 1.5f, d));
    const Rgb8  c     = mixRgb(upper, p.fringe, 0.6f * expf(-fabsf(d) / AURORA_FRINGE));
    return {auroraAdd8(p.sky.r, c.r * light), auroraAdd8(p.sky.g, c.g * light), auroraAdd8(p.sky.b, c.b * light)};
}

// One frame at time t (s): every pixel's colour into out[NUM_LEDS], in leds[] order.
inline void auroraRender(const AuroraStar *stars, int n, double t, uint8_t theme, Rgb8 *out) {
    const AuroraPhases    ph   = auroraPhases(t);       // once per frame, not per column
    const AuroraSurgeBand band = auroraSurgeBand(t);
    float curtain[COLUMNS], hem[COLUMNS], ray[COLUMNS];
    for (int x = 0; x < COLUMNS; x++) {
        curtain[x] = auroraCurtainAt((float)x, ph);
        hem[x]     = auroraHemAt((float)x, ph);
        ray[x]     = auroraRay(x, t) * auroraSurgeAt((float)x, band);
    }
    const float     pulse = 1.0f - AURORA_PULSE_DEPTH * (0.5f + 0.5f * sinf(wrapPhase(0.3 * t)));
    const AuroraPal pal   = auroraPalette(theme);

    for (int y = 0; y < ROWS; y++) {
        Rgb8 *row = out + pixelIndex(0, y);
        for (int x = 0; x < COLUMNS; x++) row[x] = auroraColor(pal, curtain[x], ray[x], pulse, (float)y, hem[x]);
    }
    // Stars twinkle in the open sky; under a curtain they are washed out anyway.
    for (int i = 0; i < n; i++) {
        const float   tw = 0.5f + 0.5f * sinf(wrapPhase((double)stars[i].rate * t) + stars[i].phase);
        const uint8_t v  = (uint8_t)(AURORA_STAR_LEVEL * tw * tw);
        addSat(out[pixelIndex(stars[i].x, stars[i].y)], {v, v, v});
    }
}
