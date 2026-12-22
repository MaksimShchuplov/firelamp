#pragma once
// String must be provided by the includer before this header.
// FIRMWARE_VERSION and BUILD_N are injected by get_version.py in firmware builds;
// unit tests define them before including this header.
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "dev"
#endif
#ifndef BUILD_N
#define BUILD_N 0
#endif

inline bool isValidMd5(const String &s) {
    if (s.length() != 32) return false;
    for (unsigned i = 0; i < 32; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}

// Uses BUILD_N for monotonic comparison when both sides are CI builds (build_n > 0);
// falls back to SHA string inequality when either side is a local dev build.
[[nodiscard]] inline bool isNewerBuild(uint32_t remoteBuildN, const String &remoteVer) {
    return (remoteBuildN > 0 && BUILD_N > 0) ? (remoteBuildN > BUILD_N)
                                              : (remoteVer != String(FIRMWARE_VERSION));
}

// What the badge and /checkupdate offer: a newer build, except the one this lamp
// rolled back from after a crash loop and anything older than that one.
// rolledBackN == 0: no record (a local build that crashed records none).
[[nodiscard]] inline bool isOfferedBuild(uint32_t remoteBuildN, const String &remoteVer, uint32_t rolledBackN) {
    if (remoteBuildN > 0 && remoteBuildN <= rolledBackN) return false;
    return isNewerBuild(remoteBuildN, remoteVer);
}

// ---- First boots after a rollback (boot.cpp) --------------------------------
// The rollback stores a tag of the image it restores (the start of its ELF hash)
// and RB_PENDING. The tag names the image, not its slot: after a halt the owner
// re-flashes the same slot over USB, and that image was not rolled back to.
enum : uint8_t {
    RB_DONE      = 0,
    RB_PENDING   = 1,   // the rollback has not been reported yet
    RB_REPORTING = 2,   // the report has started; still set at boot = it did not finish
};

struct RollbackBoot {
    bool restored;    // running the image the last rollback restored
    bool report;      // first boot since: say so and read the core dump
    bool skipDump;    // reading the dump took the last boot down: once only, never again
    bool forget;      // another image runs now: drop the record
};

[[nodiscard]] inline RollbackBoot rollbackBoot(uint32_t tag, uint8_t state, uint32_t runningTag) {
    const bool restored = tag != 0 && tag == runningTag;
    return { restored, restored && state == RB_PENDING, restored && state == RB_REPORTING, tag != 0 && !restored };
}

// ---- Upload stall watch (flash.cpp) -----------------------------------------
// Armed only while the core waits for the uploader's next bytes. Not thread-safe:
// flash.cpp holds a mutex around every call.
struct StallWatch {
    int      fd    = -1;
    uint32_t since = 0;

    void arm(int socket, uint32_t now) { fd = socket; since = now; }
    void disarm() { fd = -1; }

    // The socket to shut down, once; -1 while there is nothing to do.
    int takeStalled(uint32_t now, uint32_t limitMs) {
        if (fd < 0 || now - since < limitMs) return -1;
        const int stalled = fd;
        fd = -1;
        return stalled;
    }
};
