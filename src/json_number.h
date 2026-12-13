#pragma once
#include <ArduinoJson.h>
#include "mqtt_state.h"

// A numeric JSON value: a number (int or float) or a string holding one.
// null, booleans, objects, arrays and non-numeric strings are "not present".
// One rule for the brightness path in mqtt.cpp and for applyJsonParams().
inline bool jsonNumber(JsonVariantConst v, float &out) {
    if (v.is<int>() || v.is<float>()) { out = v.as<float>(); return true; }
    if (v.is<const char *>()) {
        // A decoded \u0000 inside the string would end a C string early and hide
        // trailing garbage, so a string with an embedded NUL is not a number.
        const JsonString js = v.as<JsonString>();
        if (strlen(js.c_str()) != js.size()) return false;
        return mqttNumberFromText(js.c_str(), out);
    }
    return false;
}
