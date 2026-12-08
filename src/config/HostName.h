#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The device's host name for mDNS and OTA, from DeviceConfig::deviceName,
// which may hold any UTF-8 ("Hübi", "Löwe"). Plain C++.
namespace hostname {

// The host name for mDNS and OTA: lower-case letters, digits and "-"; ä, ö,
// ü and ß become ae, oe, ue and ss, a space, "_" or "." a "-", anything else
// goes. "lightwitch" when nothing is left.
inline void fromName(const char* name, char* out, size_t len) {
    if (!len) return;
    size_t n = 0;
    auto put = [&](char c) {
        if (c == '-' && (n == 0 || out[n - 1] == '-')) return;
        if (n + 1 < len) out[n++] = c;
    };
    for (const uint8_t* p = (const uint8_t*)name; *p;) {
        uint8_t c = *p;
        if (c < 0x80) {
            if (c >= 'A' && c <= 'Z')
                put((char)(c - 'A' + 'a'));
            else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                put((char)c);
            else if (c == ' ' || c == '_' || c == '.' || c == '-')
                put('-');
            p++;
            continue;
        }
        // Two-byte UTF-8 (U+0080-U+07FF): the German letters; any other
        // sequence goes whole.
        if ((c & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
            uint16_t cp = (uint16_t)(((c & 0x1F) << 6) | (p[1] & 0x3F));
            const char* s = cp == 0xE4 || cp == 0xC4   ? "ae"
                            : cp == 0xF6 || cp == 0xD6 ? "oe"
                            : cp == 0xFC || cp == 0xDC ? "ue"
                            : cp == 0xDF               ? "ss"
                                                       : "";
            for (; *s; s++) put(*s);
            p += 2;
            continue;
        }
        p++;
        while ((*p & 0xC0) == 0x80) p++;
    }
    while (n && out[n - 1] == '-') n--;
    out[n] = 0;
    if (!n) {
        const char* d = "lightwitch";
        size_t m = strlen(d) < len - 1 ? strlen(d) : len - 1;
        memcpy(out, d, m);
        out[m] = 0;
    }
}

}  // namespace hostname
