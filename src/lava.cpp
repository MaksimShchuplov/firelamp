#include <Arduino.h>
#include <FastLED.h>
#include "globals.h"
#include "lava_math.h"

// Called from fireEffect() on Core 0 only, so plain statics are safe here.
static LavaMotion s_m[LAVA_BLOBS];
static bool       s_init = false;
static uint32_t   s_last = 0;
static double     s_t    = 0.0;    // double: a float clock stalls after ~5 days (see wrapPhase)

void lavaEffect() {
    const uint32_t now = millis();
    if (!s_init) { lavaInit(s_m, LAVA_BLOBS, random16); s_init = true; s_last = now; }
    const float dt = frameDt(now, s_last, LAVA_DT_MAX);
    s_t += (double)dt;

    LavaBlob b[LAVA_BLOBS];
    for (int i = 0; i < LAVA_BLOBS; i++) b[i] = lavaStep(s_m[i], dt);

    Rgb8 *frame = effectFrame();
    lavaRender(b, LAVA_BLOBS, s_t, uiTheme.load(std::memory_order_relaxed), frame);
    const uint8_t blend = blendForDt(LAVA_BLEND, dt, msToSeconds(LAVA_REF_MS));
    for (int i = 0; i < NUM_LEDS; i++) nblend(leds[i], CRGB(frame[i].r, frame[i].g, frame[i].b), blend);
}
