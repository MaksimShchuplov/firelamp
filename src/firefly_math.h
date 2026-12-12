#pragma once
// Pure firefly math and renderer, shared by fireflies.cpp and the native tests.
#include <cmath>
#include <cstdint>
#include "config.h"
#include "effect_math.h"

// x in columns [0, COLUMNS), y in rows from the base, heading in radians,
// phase in seconds within the current flash cycle.
struct Firefly  { float x, y, heading, speed, phase, period, flash; };
struct FlyPal   { Rgb8 nightTop, nightBase, glow, core; };

inline FlyPal flyPalette(uint8_t theme) {
    switch (theme) {
        case 1:  return {{6, 1, 0},  {30, 6, 0},  {255, 90, 0},   {255, 200, 80}};   // Ember: drifting sparks
        case 2:  return {{6, 0, 16}, {22, 4, 34}, {220, 40, 255}, {255, 190, 255}};  // Plasma: violet
        case 3:  return {{0, 4, 18}, {0, 16, 36}, {60, 170, 255}, {210, 240, 255}};  // Ice: cold blue
        default: return {{2, 4, 20}, {8, 26, 8},  {170, 255, 30}, {255, 255, 170}};  // Fire theme: summer fireflies
    }
}

// Caps a drawn flash length to its own cycle. The period and flash ranges
// overlap, and a flash longer than its cycle is cut off when the phase wraps:
// the fade never ends and the next rise starts at once, with no ember pause.
inline float flyFlashFor(float period, float flash) {
    const float cap = period * FLY_FLASH_MAX_SHARE;
    return flash < cap ? flash : cap;
}

// Flash envelope, 0..1: a quick smooth rise, a longer fade, then the ember.
inline float flyGlow(float phase, float flash) {
    if (phase >= flash) return FLY_EMBER;
    const float rise = FLY_RISE * flash;
    float g;
    if (phase < rise) { const float u = phase / rise; g = u * u * (3.0f - 2.0f * u); }
    else              { const float u = 1.0f - (phase - rise) / (flash - rise); g = u * u; }
    return FLY_EMBER + (1.0f - FLY_EMBER) * g;
}

// The heading takes one random step per frame, so it is a random walk: steps of
// FLY_TURN * dt add up to a spread per second that grows with sqrt(dt), and the
// flies would wander less at a higher frame rate. Steps of FLY_TURN * sqrt(dt *
// ref) spread the same per second at any dt.
// At dt == ref that is dt itself, and the comparison makes it so by construction
// instead of by sqrtf(x * x) == x: that holds only for a correctly rounded
// square root, and the lamp's sqrtf is its own libm's, which the host tests do
// not run.
inline float flyWanderDt(float dt) {
    const float ref = msToSeconds(FLY_REF_MS);
    return dt == ref ? dt : sqrtf(dt * ref);
}

// Advances one fly by dt. turn is a random number in [-1, 1] supplied by the
// caller, so the motion stays deterministic for tests. Flies bounce off the
// top and bottom; round the tube they simply wrap.
inline void flyStep(Firefly &f, float dt, float turn) {
    f.heading += FLY_TURN * turn * flyWanderDt(dt);
    f.x = fmodf(f.x + cosf(f.heading) * f.speed * dt / LAVA_ASPECT + (float)COLUMNS, (float)COLUMNS);
    f.y += sinf(f.heading) * f.speed * dt;
    if (f.y < FLY_Y_MIN) { f.y = FLY_Y_MIN; f.heading = -f.heading; }
    if (f.y > FLY_Y_MAX) { f.y = FLY_Y_MAX; f.heading = -f.heading; }
    f.phase += dt;
    if (f.phase >= f.period) f.phase -= f.period;
}

// Halo falloff at distance d (row units): 1 at the centre, 0.5 at FLY_HALO.
inline float flyHalo(float d) {
    const float q = (d * d) / (FLY_HALO * FLY_HALO);
    return 1.0f / (1.0f + q * q);
}

// Night background: dim sky fading into a faintly lit meadow at the base.
inline Rgb8 flyNight(const FlyPal &p, float yNorm) {
    return mixRgb(p.nightBase, p.nightTop, yNorm < 0.35f ? yNorm / 0.35f : 1.0f);
}

// Light from one fly at intensity g (0..1): tinted glow, whitening at the core.
inline Rgb8 flyLight(const FlyPal &p, float g) {
    const Rgb8 c = mixRgb(p.glow, p.core, g * g);
    return {(uint8_t)(c.r * g), (uint8_t)(c.g * g), (uint8_t)(c.b * g)};
}

// rand16 supplies uniform 16-bit numbers: random16 on the lamp, a fixed sequence in tests.
inline void flyInit(Firefly *f, int n, uint16_t (*rand16)()) {
    for (int i = 0; i < n; i++) {
        f[i] = {randRange(0.0f, (float)COLUMNS, rand16()), randRange(FLY_Y_MIN, FLY_Y_MAX, rand16()),
                randRange(0.0f, 2.0f * (float)M_PI, rand16()), randRange(FLY_SPEED_MIN, FLY_SPEED_MAX, rand16()), 0.0f,
                randRange(FLY_PERIOD_MIN, FLY_PERIOD_MAX, rand16()), randRange(FLY_FLASH_MIN, FLY_FLASH_MAX, rand16())};
        f[i].flash = flyFlashFor(f[i].period, f[i].flash);
        f[i].phase = randRange(0.0f, f[i].period, rand16());
    }
}

// One frame for the swarm as it stands: every pixel's colour into out[NUM_LEDS], in leds[] order.
inline void flyRender(const Firefly *f, int n, uint8_t theme, Rgb8 *out) {
    const FlyPal pal = flyPalette(theme);
    for (int y = 0; y < ROWS; y++) {
        const Rgb8 night = flyNight(pal, (float)y / (float)(ROWS - 1));
        Rgb8      *row   = out + pixelIndex(0, y);
        for (int x = 0; x < COLUMNS; x++) row[x] = night;
    }
    for (int i = 0; i < n; i++) {
        const float g  = flyGlow(f[i].phase, f[i].flash);
        const int   cx = (int)lroundf(f[i].x), cy = (int)lroundf(f[i].y);
        const int   x0 = ((cx - FLY_REACH) % COLUMNS + COLUMNS) % COLUMNS;   // the window's first column, wrapped
        for (int y = cy - FLY_REACH; y <= cy + FLY_REACH; y++) {
            if (y < 0 || y >= ROWS) continue;
            Rgb8       *row = out + pixelIndex(0, y);
            const float ddy = (float)y - f[i].y;
            for (int k = 0, x = x0; k <= 2 * FLY_REACH; k++, x = x + 1 < COLUMNS ? x + 1 : 0) {
                const float dx = tubeDx((float)x, f[i].x);
                // flyHalo() squares the distance again, yet the sqrtf stays: without it the
                // rounding differs and some pixels come out one step brighter or darker.
                addSat(row[x], flyLight(pal, g * flyHalo(sqrtf(dx * dx + ddy * ddy))));
            }
        }
    }
}
