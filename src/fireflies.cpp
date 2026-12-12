#include <Arduino.h>
#include <FastLED.h>
#include "globals.h"
#include "firefly_math.h"

// Called from fireEffect() on Core 0 only, so plain statics are safe here.
static Firefly  s_f[FLY_COUNT];
static bool     s_init = false;
static uint32_t s_last = 0;

void firefliesEffect() {
    const uint32_t now = millis();
    if (!s_init) { flyInit(s_f, FLY_COUNT, random16); s_init = true; s_last = now; }
    const float dt = frameDt(now, s_last, FLY_DT_MAX);
    for (Firefly &f : s_f) flyStep(f, dt, randRange(-1.0f, 1.0f, random16()));

    Rgb8 *frame = effectFrame();
    flyRender(s_f, FLY_COUNT, uiTheme.load(std::memory_order_relaxed), frame);
    const uint8_t blend = blendForDt(FLY_BLEND, dt, msToSeconds(FLY_REF_MS));
    for (int i = 0; i < NUM_LEDS; i++) nblend(leds[i], CRGB(frame[i].r, frame[i].g, frame[i].b), blend);
}
