#include <Arduino.h>
#include <FastLED.h>
#include "globals.h"
#include "aurora_math.h"

// Called from fireEffect() on Core 0 only, so plain statics are safe here.
static AuroraStar s_stars[AURORA_STARS];
static bool       s_init = false;
static uint32_t   s_last = 0;
static double     s_t    = 0.0;   // double: a float clock stalls after ~5 days (see wrapPhase)

static void initStars() {
    for (int i = 0; i < AURORA_STARS; i++)
        s_stars[i] = {random8(COLUMNS), (uint8_t)random8(AURORA_STAR_MIN_Y, ROWS),
                      0.4f + (float)random8() / 255.0f, (float)random8() / 40.0f};
}

void auroraEffect() {
    const uint32_t now = millis();
    if (!s_init) { initStars(); s_init = true; s_last = now; }
    const float dt = frameDt(now, s_last, AURORA_DT_MAX);
    s_t += (double)dt;

    Rgb8 *frame = effectFrame();
    auroraRender(s_stars, AURORA_STARS, s_t, uiTheme.load(std::memory_order_relaxed), frame);
    const uint8_t blend = blendForDt(AURORA_BLEND, dt, msToSeconds(AURORA_REF_MS));
    for (int i = 0; i < NUM_LEDS; i++) nblend(leds[i], CRGB(frame[i].r, frame[i].g, frame[i].b), blend);
}
