#include <Arduino.h>
#include "globals.h"
#include "net_helpers.h"
#include "page.h"

// =============================================================================
//  PWA — installable home-screen app (manifest and icon)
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

// Home-screen and tab icon. A PNG: iOS ignores SVG apple-touch-icons, and a
// data: URI would need img-src data: in the page's CSP.
static void handleIcon() {
    server.sendHeader("Cache-Control", "public, max-age=86400");
    server.send_P(200, "image/png", reinterpret_cast<PGM_P>(ICON_PNG), sizeof(ICON_PNG));
}

void registerPwaHandlers() {
    server.on("/manifest.json", handleManifest);
    server.on("/icon.png",      handleIcon);
}
