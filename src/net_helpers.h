#pragma once
#include <Arduino.h>
#include "text_utils.h"

// =============================================================================
//  Shared HTTP utilities — implemented in handlers.cpp
// =============================================================================

// Guard of every state-changing endpoint: sends 403 and returns false unless the
// request carries X-Requested-With: firelamp AND its Host is the lamp itself.
// The header stops other sites' pages (a cross-origin request with a custom
// header fails its CORS pre-flight). It does not stop DNS rebinding, where the
// attacker's page becomes same-origin; the Host check does (isLampHost(),
// text_utils.h). Neither stops a non-browser client on the LAN, which can send
// both: this is not authentication.
[[nodiscard]] bool isWebRequest();

// The Host half alone, for read-only endpoints whose answer is worth hiding from
// a rebound page (/getmqtt, /info, /log). requireLampHost() sends the 403.
[[nodiscard]] bool hostIsLamp();
[[nodiscard]] bool requireLampHost();

// For pages (/, GET /flash): under another name, while WiFi is connected, sends a
// 302 to path at the lamp's IP and returns true.
[[nodiscard]] bool redirectedToLampIp(const char *path);

// Parses a bounded integer query arg. Returns false on failure; caller sends the error response.
[[nodiscard]] bool parseIntArg(const char *name, int lo, int hi, int &out);

// Formats current lamp state into buf as JSON {b,c,co,sp,w,bl,th,fx,upd}.
void formatState(char *buf, size_t len);

// Sends current lamp state as JSON {b,c,co,sp,w,bl,th,fx,upd}.
void sendVal();

// Writes every UI param (b,c,co,sp,bl,th,fx) plus bright_on (the MQTT ON restore point)
// to NVS via the global prefs handle. Returns true on success.
[[nodiscard]] bool flushPrefs();

// =============================================================================
//  Route registration — each module calls server.on() for its own handlers
// =============================================================================

void registerBasicHandlers();   // handlers.cpp: root, state, set*, reset, info, debug, log, resetwifi
void registerPresetHandlers();  // presets.cpp:  getpresets, savepreset, loadpreset, deletepreset
void registerOtaHandlers();     // ota.cpp:      checkupdate, update
void startAutoUpdateTask();     // ota.cpp:      launch background version-check FreeRTOS task
void registerFlashHandlers();   // flash.cpp:    /flash manual firmware upload (recovery)
void registerPwaHandlers();     // pwa.cpp:      manifest.json, icon.png
