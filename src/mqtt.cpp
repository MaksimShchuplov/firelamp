#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include "globals.h"
#include "net_helpers.h"
#include "mqtt.h"
#include "mqtt_state.h"
#include "params.h"

static WiFiClient espClient;
static PubSubClient mqttClient(espClient);

static String mqIp;
static int mqPt = 1883;
static String mqU;
static String mqP;
static String mqT = "firelamp";
static unsigned long lastReconnectAttempt = 0;
static unsigned long backoff = MQTT_RECONNECT_MIN_MS;   // grows while the broker stays unreachable

void mqttPublishState() {
    if (!mqttClient.connected() || mqT.length() == 0) return;
    char j[128];
    snprintf(j, sizeof(j), "{\"state\":\"%s\",\"b\":%d,\"c\":%d,\"co\":%d,\"sp\":%d,\"bl\":%d,\"th\":%d,\"fx\":%d}",
             uiBright > 0 ? "ON" : "OFF",
             (int)uiBright, (int)uiContrast, (int)uiCooling, (int)uiSparking, (int)uiBlend, (int)uiTheme, (int)uiFx);
    String topic = mqT + "/state";
    // Retained so an HA restart repopulates the entity immediately instead of
    // leaving it "unknown" until the next command. Safe only because the LWT in
    // serviceMqtt() overrides availability when the lamp actually dies.
    if (!mqttClient.publish(topic.c_str(), j, true)) {
        // Half-open socket (broker vanished without FIN): every publish blocks
        // for the socket timeout, which lands on every slider handler. Drop the
        // socket so the next serviceMqtt() pass takes the reconnect path. stop(),
        // not disconnect() — a DISCONNECT write would block on the same buffer.
        LOG_WARN("MQTT publish failed — dropping socket");
        espClient.stop();
    }
}

void initMqtt() {
    // A new or corrected config deserves an immediate attempt, not whatever
    // back-off the previous one had climbed to (up to MQTT_RECONNECT_MAX_MS).
    backoff = MQTT_RECONNECT_MIN_MS;
    lastReconnectAttempt = millis() - MQTT_RECONNECT_MIN_MS;
    Preferences p;
    p.begin("mqtt", true);
    mqIp = p.getString("ip", "");
    mqPt = p.getInt("pt", 1883);
    mqU = p.getString("u", "");
    mqP = p.getString("p", "");
    mqT = p.getString("t", "firelamp");
    p.end();

    if (mqIp.length() > 0) {
        // The HA discovery config is far above PubSubClient's 256 B default buffer.
        mqttClient.setBufferSize(MQTT_BUFFER_BYTES);
        // Bounds only the CONNACK wait once TCP is up (PubSubClient default is
        // 15 s). The TCP connect itself is bounded separately in serviceMqtt()
        // via the explicit-timeout WiFiClient::connect overload.
        mqttClient.setSocketTimeout(5);
        // A slow update check (fallback URLs: up to HTTP_TIMEOUT_MS per hop)
        // blocks Core 1 — and therefore mqttClient.loop(), the only PINGREQ
        // source. PubSubClient's 15 s default would let the broker drop the
        // session at 1.5x = 22.5 s and discard any firelamp/set command still
        // in the socket buffer.
        mqttClient.setKeepAlive(60);
        mqttClient.setServer(mqIp.c_str(), mqPt);
        mqttClient.setCallback([](char* topic, byte* payload, unsigned int length) {
            JsonDocument doc;
            // HA's default light schema publishes payload_on/payload_off verbatim
            // to cmd_t, so the bare ON/OFF form must be accepted alongside the
            // JSON payloads that hand-written automations send.
            if      (length == 2 && !memcmp(payload, "ON",  2)) doc["state"] = "ON";
            else if (length == 3 && !memcmp(payload, "OFF", 3)) doc["state"] = "OFF";
            else if (deserializeJson(doc, payload, length))     return;

            // A number or a numeric string ("50") counts; {"b":null}, a bool or a
            // non-numeric string is ignored, not taken as b=0 (which would switch
            // the lamp off). Floats truncate in mqttClampBright().
            float bVal    = 0;
            bool hadB     = jsonNumber(doc["b"], bVal);
            bool hadState = doc.containsKey("state");

            // Brightness is the registry's autoJson=false parameter: it goes
            // through the ON/OFF state machine and setBright()'s gamma path here,
            // not applyJsonParams().
            MqttBrightDelta bd = mqttResolveBright(
                hadB, hadState,
                hadState ? (const char *)doc["state"] : nullptr,
                hadB ? mqttClampBright(bVal) : 0,
                (uint8_t)uiBright.load(std::memory_order_relaxed), lastOnBright);
            lastOnBright = bd.last_b;
            if (bd.bright >= 0) setBright(bd.bright);

            bool changed = (hadB || hadState);
            changed |= applyJsonParams(doc);   // c/co/sp/bl/th + their side-effects

            if (changed) {
                updatePowerCalc();
                markDirty();
                mqttPublishState();
            }
        });
    }
}

// Home Assistant MQTT Discovery: a retained config message makes the lamp
// appear in HA automatically (Settings → Devices) — no configuration.yaml.
// Retained delivery also covers HA restarts without a birth-message listener.
// MAC-derived, stable across reboots. A random id would let a reconnect after a
// WiFi blip run as a second client while the broker still holds the old session,
// so the old session's will would fire AFTER the new birth message and pin a
// live lamp to "offline". A fixed id makes the broker do a session takeover,
// publishing the stale will during takeover instead.
static void deviceUid(char *out, size_t len) {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    snprintf(out, len, "firelamp_%02x%02x%02x", mac[3], mac[4], mac[5]);
}

static void discoveryTopic(char *out, size_t len) {
    char uid[20];
    deviceUid(uid, sizeof(uid));
    snprintf(out, len, "homeassistant/light/%s/config", uid);
}

static void publishDiscovery() {
    char uid[20];
    deviceUid(uid, sizeof(uid));
    char topic[64];
    discoveryTopic(topic, sizeof(topic));
    // jsonEscape prevents a malicious topic prefix from injecting into the JSON
    // discovery payload published to the Home Assistant broker.
    String te = jsonEscape(mqT);
    const char *t = te.c_str();
    char payload[MQTT_DISCOVERY_BYTES];
    const int n = mqttDiscoveryPayload(payload, sizeof(payload), uid, t, FIRMWARE_VERSION);
    // Currently unreachable — handleSetMqtt strips " and \ so jsonEscape cannot
    // expand the MQTT_TEXT_MAX-char prefix. Kept because that is an implicit
    // coupling between the sanitiser and this buffer.
    if (n < 0) {
        LOG_WARN("MQTT discovery payload too long for topic prefix — not published");
        return;
    }
    // PubSubClient's own limit is separate from the buffer above and is
    // reported only here; without the entity HA shows nothing at all.
    if (!mqttClient.publish(topic, payload, true))
        LOG_WARN("MQTT discovery not published (%d B payload, %d B packet buffer)", n, MQTT_BUFFER_BYTES);
}

void serviceMqtt() {
    if (mqIp.length() == 0 || WiFi.status() != WL_CONNECTED) return;
    
    if (!mqttClient.connected()) {
        if (millis() - lastReconnectAttempt < backoff) return;
        char clientId[24];
        deviceUid(clientId, sizeof(clientId));
        String avail = mqT + "/avail";
        // TCP connect first, with an explicit bound: the default connect() can
        // hold Core 1 for several seconds against a dead or silent broker.
        // PubSubClient::connect() reuses an already-open client, so this is
        // library-safe. Retained will: the broker publishes "offline" if the
        // lamp drops without a clean DISCONNECT (power cut), so HA stops showing
        // a dead lamp as on. Paired with the retained state publish — retaining
        // state without this would pin an unplugged lamp to its last brightness.
        const bool tcpUp = espClient.connect(mqIp.c_str(), mqPt, MQTT_CONNECT_TIMEOUT_MS);
        bool connected = tcpUp
                      && mqttClient.connect(
                             clientId,
                             mqU.length() > 0 ? mqU.c_str() : nullptr,
                             mqU.length() > 0 ? mqP.c_str() : nullptr,
                             avail.c_str(), 0, true, "offline");
        // Measured from the END of the attempt so the blocking time is not
        // charged against the back-off; with the old start-stamped 5 s gate a
        // dead broker kept Core 1 blocked ~3 s of every 5 s.
        lastReconnectAttempt = millis();

        if (connected) {
            backoff = MQTT_RECONNECT_MIN_MS;
            LOG_INFO("MQTT connected to %s:%d", mqIp.c_str(), mqPt);
            mqttClient.publish(avail.c_str(), "online", true);
            String sub = mqT + "/set";
            mqttClient.subscribe(sub.c_str());
            publishDiscovery();
            mqttPublishState();
        } else {
            backoff = min(backoff * 2, (unsigned long)MQTT_RECONNECT_MAX_MS);
            if (tcpUp) LOG_WARN("MQTT broker refused, rc=%d — next try in %lu ms", mqttClient.state(), backoff);
            else       LOG_WARN("MQTT TCP connect failed — next try in %lu ms", backoff);
        }
    } else {
        mqttClient.loop();
    }
}

static void handleSetMqtt() {
    if (!isWebRequest()) return;

    String ip = server.arg("ip");
    String u  = server.arg("u");
    String pw = server.arg("p");
    String t  = server.arg("t");
    if (t.length() == 0) t = "firelamp";

    int pt = server.arg("pt").toInt();
    if (pt <= 0 || pt > 65535) pt = 1883;

    // Clamp strings to sane lengths to avoid NVS exhaustion
    if (ip.length() > MQTT_TEXT_MAX) ip = ip.substring(0, MQTT_TEXT_MAX);
    if (u.length()  > MQTT_TEXT_MAX) u  = u.substring(0, MQTT_TEXT_MAX);
    if (pw.length() > MQTT_TEXT_MAX) pw = pw.substring(0, MQTT_TEXT_MAX);
    if (t.length()  > MQTT_TEXT_MAX) t  = t.substring(0, MQTT_TEXT_MAX);

    // Reject characters that would break MQTT topic syntax or JSON embedding.
    // MQTT wildcards (#, +) produce illegal topics; " and \ break the discovery
    // payload (jsonEscape doubles \, which can overflow the payload buffer in publishDiscovery()).
    for (int i = (int)t.length() - 1; i >= 0; i--) {
        char c = t[i];
        if (c == '#' || c == '+' || c == '"' || c == '\\' || (uint8_t)c < 0x21 || (uint8_t)c > 0x7E)
            t.remove(i, 1);
    }
    // Re-apply the default if sanitizing emptied the topic — e.g. a Cyrillic base
    // topic whose bytes are all > 0x7E gets fully stripped. An empty prefix yields
    // "/set"/"/state" and permanently silences mqttPublishState().
    if (t.length() == 0) t = "firelamp";

    Preferences p;
    p.begin("mqtt", false);
    p.putString("ip", ip);
    p.putInt("pt", pt);
    p.putString("u", u);
    // Compared with what the lamp connects to now (mqIp/mqPt mirror NVS).
    const MqttPwAction pwAction = mqttPasswordAction(pw.c_str(), ip != mqIp || pt != mqPt);
    if      (pwAction == MqttPwAction::Clear) p.remove("p");
    else if (pwAction == MqttPwAction::Store) p.putString("p", pw);
    p.putString("t", t);
    p.end();

    server.send(200, "application/json", "{\"ok\":true}");
    if (mqttClient.connected()) {
        // A clean DISCONNECT discards the will, so publish the retained offline
        // ourselves — under the OLD prefix, initMqtt() below reloads mqT.
        String avail = mqT + "/avail";
        mqttClient.publish(avail.c_str(), "offline", true);
        if (ip.length() == 0 || ip != mqIp) {
            // Disabled or broker changed: an empty retained payload deletes the
            // HA entity instead of leaving it pointing at a lamp that will never
            // publish again. A prefix-only change needs no removal — the
            // MAC-keyed discovery topic is simply overwritten on reconnect.
            char topic[64];
            discoveryTopic(topic, sizeof(topic));
            mqttClient.publish(topic, "", true);
        }
    }
    mqttClient.disconnect();
    initMqtt();
}

static void handleGetMqtt() {
    // No CSRF header (the page reads it with a plain fetch), but not for a
    // rebound page: it names the broker and the username.
    if (!requireLampHost()) return;
    // Read from in-memory module state — always consistent with the running config.
    // Password is write-only: return only whether it's set, not the value.
    // ip/u/t are <=64 raw; jsonEscape can double each, so 512 covers the worst case.
    char buf[512];
    snprintf(buf, sizeof(buf), "{\"ip\":\"%s\",\"pt\":%d,\"u\":\"%s\",\"p_set\":%s,\"t\":\"%s\"}",
             jsonEscape(mqIp).c_str(), mqPt, jsonEscape(mqU).c_str(),
             mqP.length() > 0 ? "true" : "false", jsonEscape(mqT).c_str());
    server.send(200, "application/json", buf);
}

void registerMqttHandlers() {
    server.on("/setmqtt", HTTP_POST, handleSetMqtt);
    server.on("/getmqtt", HTTP_GET, handleGetMqtt);
}
