#pragma once
// Helpers shared by the lava, aurora and firefly effects and the native tests.
#include <cmath>
#include <cstdint>
#include "config.h"
#include "fire_math.h"   // Rgb8

// Reduces a phase accumulated in double to [-2π, 2π] before it is narrowed to
// float. Effect clocks run for weeks: a float clock stops advancing outright once
// the frame step drops below half its ulp (~5 days at 25 ms: 2^19 s), and sinf()
// of a large float argument loses all precision long before that.
inline float wrapPhase(double radians) {
    return (float)fmod(radians, 2.0 * M_PI);
}

// Seconds since the previous frame, capped at dtMax so a long pause resumes
// instead of jumping. Unsigned subtraction keeps it right across the millis() wrap.
inline float frameDt(uint32_t now, uint32_t &last, float dtMax) {
    const float dt = (float)(now - last) / 1000.0f;
    last = now;
    return dt > dtMax ? dtMax : dt;
}

// A uniform 16-bit random number mapped onto [lo, hi]. The caller supplies the
// number (random16() on the lamp), so the effects' start-up is testable.
inline float randRange(float lo, float hi, uint16_t r16) {
    return lo + (hi - lo) * ((float)r16 / 65535.0f);
}

// leds[] index of column x in row y. Rows count from the base; the strip starts at the top.
inline int pixelIndex(int x, int y) { return (ROWS - 1 - y) * COLUMNS + x; }

// One frame of colours in leds[] order, shared by the effects: only one of them
// renders per frame (Core 0 only) and each overwrites it whole. Static, not on
// the stack: 2.4 KB is about half of what LEDTask has free (LEDTASK_STACK_BYTES).
inline Rgb8 *effectFrame() {
    static Rgb8 frame[NUM_LEDS];
    return frame;
}

inline uint8_t addSat8(uint8_t a, uint8_t b) {
    const unsigned v = (unsigned)a + b;
    return (uint8_t)(v > 255 ? 255 : v);
}

inline void addSat(Rgb8 &px, Rgb8 c) {
    px = {addSat8(px.r, c.r), addSat8(px.g, c.g), addSat8(px.b, c.b)};
}

inline float smoothStep(float e0, float e1, float v) {
    float t = (v - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

inline uint8_t mix8(uint8_t a, uint8_t b, float t) {
    return (uint8_t)((float)a + ((float)b - (float)a) * t + 0.5f);
}

inline Rgb8 mixRgb(Rgb8 a, Rgb8 b, float t) {
    return {mix8(a.r, b.r, t), mix8(a.g, b.g, t), mix8(a.b, b.b, t)};
}

// Horizontal distance on the cylinder, the short way round, in row units
// (LAVA_ASPECT is the column pitch / row pitch of the whole lamp).
inline float tubeDx(float a, float b) {
    float d = fabsf(a - b);
    if (d > COLUMNS * 0.5f) d = COLUMNS - d;
    return d * LAVA_ASPECT;
}
