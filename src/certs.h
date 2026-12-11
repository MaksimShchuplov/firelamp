#pragma once

// ESP-IDF certificate bundle — ~150 root CAs maintained by Espressif.
// Linked automatically when CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y (default in arduino-esp32).
// Bundle is refreshed each time the arduino-esp32 framework package is upgraded,
// so OTA and version-check TLS work across CA migrations without hardcoded certs.
// Needs CONFIG_MBEDTLS_CERTIFICATE_BUNDLE in the Arduino core that platformio.ini builds against.
extern const uint8_t x509_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t x509_crt_bundle_end[]   asm("_binary_x509_crt_bundle_end");
