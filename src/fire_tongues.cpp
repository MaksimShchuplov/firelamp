#include <Arduino.h>
#include <esp_system.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#endif
#include "globals.h"
#include "tongue_fire.h"

// FX_FIRE_TONGUES: tongueFireStep() on flames, gust and a random source of its
// own, so that nothing here moves FX_FIRE's heat or its random8() sequence; the
// palette is fed tongueSway()'s bent copy of those flames.
// Called from fireEffect() on Core 0 only, so plain statics are safe.
static HeatField       s_heat;
static HeatField       s_shown;
static TongueFireState s_state;
static TongueBytes     s_rng;
static uint32_t        s_lastGust = 0;
static bool            s_seeded = false;

const uint8_t (*fireTonguesStep(const uint8_t coolSnap[ROWS], uint8_t sparking))[COLUMNS] {
    if (!s_seeded) {
        s_rng.x = Xoshiro128::seeded(esp_random(), esp_random(), esp_random(), esp_random());
        s_seeded = true;
    }
    if (millis() - s_lastGust > WIND_CHANGE_INTERVAL) {
        tongueGustRetarget(s_state, s_rng);
        s_lastGust = millis();
    }
    tongueFireStep(s_heat, coolSnap, sparking, s_state, s_rng);
    tongueSway(s_heat, s_shown, s_state, s_rng);
    return s_shown;
}
