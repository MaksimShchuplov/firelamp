#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <ArduinoJson.h>
#include "globals.h"

// =============================================================================
//  PARAMETER REGISTRY — single source of truth for every UI parameter
// =============================================================================
// Each parameter used to be described by its range in config.h, clamped
// independently in handlers.cpp / mqtt.cpp / presets.cpp / network.cpp, and
// listed across five parallel arrays in presets.cpp. The registry collapses the
// JSON/MQTT key, NVS key, live atomic, default, range and change side-effect into
// one table, which drives presets, MQTT, flushPrefs() and loadSettings(). The HTTP
// set handlers and the UI mirrors are still written by hand.
//
// autoJson = false marks parameters whose JSON handling is NOT a plain clamp
// (brightness goes through setBright()/gamma and the MQTT ON/OFF state machine),
// so applyJsonParams() skips them and the callers apply them explicitly.

struct ParamDesc {
    const char           *key;       // preset NVS key suffix, JSON field, MQTT field
    const char           *nvsKey;    // key in the "lamp" namespace; saved settings live under it, so never rename
    std::atomic<uint8_t> *value;     // live cross-core value
    uint8_t               def;       // factory default
    uint8_t               lo, hi;    // inclusive clamp range
    void                (*onChange)();  // buildHeatPalette / recalcCooling / nullptr
    bool                  autoJson;  // false = caller applies it (brightness)
};

extern const ParamDesc PARAMS[];
extern const size_t     PARAM_COUNT;

// Applies every present, numeric (integer or float), autoJson parameter from a parsed JSON document,
// clamping to range and firing each parameter's side-effect. Returns true if any
// parameter changed. Brightness (autoJson=false) is left to the caller.
//
// Defined inline so the symbol never crosses a translation-unit boundary:
// ArduinoJson's JsonDocument lives in a config-encoded versioned namespace, and a
// cross-TU definition can mangle to a different name than the caller expects
// (an ODR/link mismatch). Inlining sidesteps that entirely — PARAMS/PARAM_COUNT
// stay extern (plain data, namespace-independent).
inline bool applyJsonParams(JsonDocument &doc) {
    bool changed = false;
    // Collect each distinct side-effect and run it once AFTER all values are
    // stored. buildHeatPalette() is only safe against a single palette-buffer
    // flip per Core-0 render frame; a payload that changes both contrast and
    // theme (e.g. MQTT {"c":90,"th":2}) has two params whose onChange is
    // buildHeatPalette, and firing it twice back-to-back would overwrite the
    // buffer Core 0 is mid-read of. 8 comfortably exceeds the registry size.
    void (*pending[8])() = {};
    size_t np = 0;
    for (size_t i = 0; i < PARAM_COUNT; i++) {
        const ParamDesc &p = PARAMS[i];
        // ArduinoJson stores 60.0 as a float, and is<int>() is false for it; Home
        // Assistant templates render input_number states as "60.0", so accept
        // floats and truncate, as the brightness path in mqtt.cpp does.
        if (!p.autoJson || !(doc[p.key].is<int>() || doc[p.key].is<float>())) continue;
        // Clamp as float: as<int>() of a number outside int range (1e10) returns 0,
        // which would land on the minimum instead of the maximum.
        const float f = doc[p.key].as<float>();
        const int   v = f < (float)p.lo ? (int)p.lo : f > (float)p.hi ? (int)p.hi : (int)f;
        p.value->store((uint8_t)v, std::memory_order_relaxed);
        changed = true;
        if (!p.onChange) continue;
        bool seen = false;
        for (size_t k = 0; k < np; k++) if (pending[k] == p.onChange) { seen = true; break; }
        if (!seen && np < 8) pending[np++] = p.onChange;
    }
    for (size_t k = 0; k < np; k++) pending[k]();
    return changed;
}
