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

// A frame's dt is this of a millis() difference, and so is each effect's
// reference period (*_REF_MS): a frame exactly one reference period long gets
// the very same float, which blendForDt() and flyWanderDt() compare against.
inline float msToSeconds(uint32_t ms) { return (float)ms / 1000.0f; }

// Seconds since the previous frame, capped at dtMax so a long pause resumes
// instead of jumping. Unsigned subtraction keeps it right across the millis() wrap.
inline float frameDt(uint32_t now, uint32_t &last, float dtMax) {
    const float dt = msToSeconds(now - last);
    last = now;
    return dt > dtMax ? dtMax : dt;
}

// nblend amount for a frame dt seconds after the previous one. The effects were
// tuned as "blend perRef into leds[] every frame" at one frame per refDt; a
// shorter frame gets the amount that leaves the same share of the old picture
// after the same time, (1 - perRef/255)^(dt/refDt), so the smoothing lasts as
// long in seconds whatever the frame rate.
// A frame at or beyond refDt keeps perRef: that is what the lamp always did,
// and it keeps the first frame after a pause (dt is capped, the real gap is
// unknown) one step of a cross-fade. Scaled up, it would replace half to three
// quarters of the previous effect's picture at once. So does dt == 0, which is
// not a frame of no duration but an effect's very first one: frameDt() starts
// its clock there, and no two real frames share a millisecond (a show takes 24).
inline uint8_t blendForDt(uint8_t perRef, float dt, float refDt) {
    if (dt <= 0.0f || dt >= refDt) return perRef;
    const float keep = powf(1.0f - (float)perRef / 255.0f, dt / refDt);
    return (uint8_t)(255.0f * (1.0f - keep) + 0.5f);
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
