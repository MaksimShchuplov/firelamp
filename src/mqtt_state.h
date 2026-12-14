#pragma once
#include <cstdint>
#include <cstring>
#include <cfloat>
#include <cstdio>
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

// What POST /setmqtt does with the saved password. It is kept for an empty
// field only while the broker (address and port) stays the same: kept across a
// change, the lamp would send it in the clear to whatever host the request
// named, which is how a write-only password could be read out. The username is
// not part of the rule: under another username the password still goes only to
// the broker it was saved for. "-" is the explicit clear.
enum class MqttPwAction { Keep, Store, Clear };
inline MqttPwAction mqttPasswordAction(const char *pw, bool brokerChanged) {
    if (pw[0] == '-' && pw[1] == '\0') return MqttPwAction::Clear;
    if (pw[0] != '\0')                 return MqttPwAction::Store;
    return brokerChanged ? MqttPwAction::Clear : MqttPwAction::Keep;
}

// Effect names Home Assistant shows, indexed by fx (FX_FIRE .. FX_FIRE_TONGUES);
// the same words as the web UI's buttons. No ' " or \ in a name: they go into
// JSON strings and Jinja literals unescaped.
static const char *const MQTT_FX_NAMES[] = {"Flames", "Lava", "Aurora", "Fireflies", "Tongues"};
static_assert(sizeof(MQTT_FX_NAMES) / sizeof(MQTT_FX_NAMES[0]) == FX_COUNT, "one Home Assistant effect name per effect");

// Home Assistant MQTT Discovery config for the lamp's light entity. prefix is the
// topic prefix, already JSON-escaped. Returns the length, or -1 if it does not
// fit in len (buf is then not to be published: truncated JSON on a retained
// discovery topic breaks the entity silently).
// The effect is the existing "fx" number in both directions, translated by HA:
// fx_val_tpl indexes the name list with value_json.fx, fx_cmd_tpl looks the
// chosen name up in a dict literal. Plain Jinja subscripts, no filters.
inline int mqttDiscoveryPayload(char *buf, size_t len, const char *uid, const char *prefix, const char *sw) {
    char jsonList[96], jinjaList[96], jinjaMap[112];
    size_t a = 0, b = 0, c = 0;
    for (int i = 0; i < FX_COUNT; i++) {
        const char *sep = i ? "," : "";
        int na = snprintf(jsonList + a,  sizeof(jsonList) - a,  "%s\"%s\"", sep, MQTT_FX_NAMES[i]);
        int nb = snprintf(jinjaList + b, sizeof(jinjaList) - b, "%s'%s'",   sep, MQTT_FX_NAMES[i]);
        int nc = snprintf(jinjaMap + c,  sizeof(jinjaMap) - c,  "%s'%s':%d", sep, MQTT_FX_NAMES[i], i);
        if (na < 0 || nb < 0 || nc < 0) return -1;
        a += (size_t)na; b += (size_t)nb; c += (size_t)nc;
        if (a >= sizeof(jsonList) || b >= sizeof(jinjaList) || c >= sizeof(jinjaMap)) return -1;
    }
    int n = snprintf(buf, len,
        // name:null = entity named after the device only. HA ≥ 2023.8 prepends
        // dev.name to a non-null entity name, giving "Fire Lamp Fire Lamp".
        "{\"name\":null,\"uniq_id\":\"%s\","
        "\"stat_t\":\"%s/state\",\"cmd_t\":\"%s/set\","
        "\"avty_t\":\"%s/avail\","
        "\"stat_val_tpl\":\"{{ value_json.state }}\","
        // pl_on/pl_off are used in BOTH directions by HA's default light schema:
        // published to cmd_t, and string-compared against the templated state
        // payload. They must therefore match what stat_val_tpl yields (ON/OFF),
        // or the entity never leaves "unknown".
        "\"pl_on\":\"ON\",\"pl_off\":\"OFF\","
        "\"bri_stat_t\":\"%s/state\",\"bri_val_tpl\":\"{{ value_json.b }}\","
        "\"bri_cmd_t\":\"%s/set\",\"bri_cmd_tpl\":\"{\\\"b\\\":{{ value }}}\",\"bri_scl\":100,"
        "\"fx_stat_t\":\"%s/state\",\"fx_val_tpl\":\"{{ [%s][value_json.fx] }}\","
        "\"fx_cmd_t\":\"%s/set\",\"fx_cmd_tpl\":\"{\\\"fx\\\":{{ {%s}[value] }}}\","
        "\"fx_list\":[%s],"
        "\"dev\":{\"ids\":[\"%s\"],\"name\":\"Fire Lamp\",\"mdl\":\"FireLamp ESP32-S3\","
        "\"sw\":\"%s\"}}",
        uid, prefix, prefix, prefix, prefix, prefix,
        prefix, jinjaList, prefix, jinjaMap, jsonList, uid, sw);
    return (n < 0 || (size_t)n >= len) ? -1 : n;
}

// PubSubClient refuses a publish unless its buffer holds the fixed header
// (up to 5 bytes), the 2-byte topic length, the topic and the payload, and
// reports that only through publish()'s return value.
inline size_t mqttPublishBytes(size_t topicLen, size_t payloadLen) {
    return 5 + 2 + topicLen + payloadLen;
}
