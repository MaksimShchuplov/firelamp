#pragma once
#include <cstdint>
#include <cstring>
#include <cfloat>
#include "config.h"

struct MqttBrightDelta {
    int     bright;  // new brightness to apply; -1 = no change
    uint8_t last_b;  // updated restore point
};

// MQTT "b" as read through as<float>(). Clamped as a float because as<int>()
// of a number outside int range ({"b":1e10}) returns 0, and brightness 0 is
// "off", not the maximum the sender asked for. In range it truncates (60.7 -> 60).
inline int mqttClampBright(float f) {
    return f < (float)BRIGHT_MIN ? BRIGHT_MIN : f > (float)BRIGHT_MAX ? BRIGHT_MAX : (int)f;
}

// A JSON string whose whole content is a decimal number ("50", " 60.0 ", "-5",
// "1e2", ".5") is read as that number; hex, nan, inf and trailing garbage are
// not numbers. Converted by hand rather than with strtod(), which links ~6 KB of
// newlib (hex floats, locales) into the image for this one use. The clamps keep
// only the integer part of a value in 0..255, so 18 significant digits and
// scaling by tens are exact enough; a value beyond float range saturates at
// +-FLT_MAX, as the JSON number 1e39 or 1e999 does through as<float>().
inline bool mqttNumberFromText(const char *s, float &out) {
    if (!s) return false;
    auto sp = [](char c) { return c == ' ' || (c >= '\t' && c <= '\r'); };
    auto dg = [](char c) { return c >= '0' && c <= '9'; };
    while (sp(*s)) s++;
    const bool neg = *s == '-';
    if (*s == '+' || *s == '-') s++;
    double m = 0;
    int digits = 0, sig = 0;
    long exp10 = 0;
    for (; dg(*s); s++, digits++) {
        if (sig < 18) { m = m * 10 + (*s - '0'); if (m != 0) sig++; }
        else exp10++;
    }
    if (*s == '.') {
        for (s++; dg(*s); s++, digits++) {
            if (sig < 18) { m = m * 10 + (*s - '0'); if (m != 0) sig++; exp10--; }
        }
    }
    if (!digits) return false;
    if (*s == 'e' || *s == 'E') {
        s++;
        const bool eneg = *s == '-';
        if (*s == '+' || *s == '-') s++;
        if (!dg(*s)) return false;
        long e = 0;
        for (; dg(*s); s++) if (e < 100000) e = e * 10 + (*s - '0');
        exp10 += eneg ? -e : e;
    }
    while (sp(*s)) s++;
    if (*s) return false;
    for (; m != 0 && exp10 > 0 && m <= (double)FLT_MAX; exp10--) m *= 10;
    for (; m != 0 && exp10 < 0; exp10++) m /= 10;
    if (m > (double)FLT_MAX) m = FLT_MAX;
    out = (float)(neg ? -m : m);
    return true;
}

// Pure function — resolves new brightness from an MQTT payload with optional
// "b" and/or "state" fields. Processes b before state so that a combined
// {b:N, state:"OFF"} payload saves N as the restore point (not curBright).
// Does not call setBright() or touch atomics — call site handles side effects.
inline MqttBrightDelta mqttResolveBright(
    bool hadB, bool hadState, const char *stateStr,
    int newB, uint8_t curBright, uint8_t lastB)
{
    MqttBrightDelta d{-1, lastB};

    if (hadB) {
        int bv = newB < BRIGHT_MIN ? BRIGHT_MIN : newB > BRIGHT_MAX ? BRIGHT_MAX : newB;
        d.bright = bv;
        if (bv > 0) d.last_b = (uint8_t)bv;
    }

    if (hadState) {
        if (stateStr && strcmp(stateStr, "OFF") == 0) {
            if (!hadB && curBright > 0) d.last_b = curBright;
            d.bright = 0;
        } else if (stateStr && strcmp(stateStr, "ON") == 0 && !hadB && curBright == 0) {
            d.bright = (lastB > 0 ? (int)lastB : BRIGHT_DEFAULT);
        }
    }

    return d;
}
