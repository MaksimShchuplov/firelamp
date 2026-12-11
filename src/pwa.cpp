#include <Arduino.h>
#include "globals.h"
#include "net_helpers.h"
#include "page.h"

// =============================================================================
//  PWA — installable home-screen app (manifest only)
//  Public, read-only, no CSRF guard. There is no service worker: browsers
//  register one only in a secure context, and the lamp is served over HTTP.
// =============================================================================

static void handleManifest() {
    server.sendHeader("Cache-Control", "public, max-age=86400");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/manifest+json", "");
    server.sendContent_P(MANIFEST_JSON);
    server.sendContent("");
}

void registerPwaHandlers() {
    server.on("/manifest.json", handleManifest);
}
