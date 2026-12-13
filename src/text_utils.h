#pragma once
// String and uint8_t must be provided by the includer before this header.
// In firmware builds Arduino.h supplies them; in native unit tests use arduino_stub.h.

[[nodiscard]] inline String jsonEscape(const String &s) {
    String r;
    r.reserve(s.length() + 8);
    for (unsigned i = 0; i < s.length(); i++) {
        char c = s[i];
        if      (c == '"')           r += "\\\"";
        else if (c == '\\')          r += "\\\\";
        else if (c == '\n')          r += "\\n";
        else if (c == '\r')          r += "\\r";
        else if (c == '\t')          r += "\\t";
        else if ((uint8_t)c < 0x20)  { /* skip control characters */ }
        else                         r += c;
    }
    return r;
}

// Truncates s in-place to at most maxChars Unicode codepoints without splitting
// multibyte UTF-8 sequences. Continuation bytes (0x80–0xBF) count as 1 unit.
inline void truncateUtf8(String &s, int maxChars) {
    if ((int)s.length() <= maxChars) return;
    int bytePos = 0, chars = 0;
    while (bytePos < (int)s.length() && chars < maxChars) {
        uint8_t c   = (uint8_t)s[bytePos];
        int seqLen  = (c < 0x80) ? 1 : (c < 0xC0) ? 1 : (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
        if (bytePos + seqLen > (int)s.length()) break;
        bytePos += seqLen; chars++;
    }
    s = s.substring(0, bytePos);
}

// DNS-rebinding guard. A page on attacker.example can point that name at the
// lamp's address: the browser then treats its requests as same-origin, so the
// X-Requested-With header proves nothing, but the Host header still carries the
// attacker's name. Only the lamp's own names pass: mdnsName, mdnsName.local and
// the address literals it currently has (a rebound name is never an address
// literal). No suffix match: "firelamp.xyz" can be registered by anyone.
// ":80" and one trailing dot (the FQDN form) are tolerated; any other port, an
// IPv6 literal or an empty Host is refused. An empty or 0.0.0.0 candidate
// address (interface down) matches nothing.
[[nodiscard]] inline bool isLampHost(const char *host, const char *mdnsName, const char *staIp, const char *apIp) {
    if (!host) return false;
    size_t n = 0;
    while (host[n]) n++;
    if (n >= 3 && host[n - 3] == ':' && host[n - 2] == '8' && host[n - 1] == '0') n -= 3;
    if (n > 0 && host[n - 1] == '.') n--;
    if (n == 0) return false;
    auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; };
    // Host[0..n) equals a + b, ignoring ASCII case.
    auto same = [&](const char *a, const char *b) {
        size_t i = 0;
        for (const char *part : {a, b})
            for (; part && *part; part++, i++)
                if (i >= n || lower(host[i]) != lower(*part)) return false;
        return i == n;
    };
    auto usable = [](const char *ip) {
        return ip && *ip && !(ip[0] == '0' && ip[1] == '.' && ip[2] == '0' && ip[3] == '.'
                              && ip[4] == '0' && ip[5] == '.' && ip[6] == '0' && ip[7] == '\0');
    };
    if (mdnsName && *mdnsName && (same(mdnsName, "") || same(mdnsName, ".local"))) return true;
    return (usable(staIp) && same(staIp, "")) || (usable(apIp) && same(apIp, ""));
}
