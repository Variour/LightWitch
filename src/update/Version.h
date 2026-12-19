#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Firmware versions (docs/protocol.md, "Versions and updates"). Plain C++,
// no Arduino: the host tests and the hub use it too.
//
//   1.2.3              release (tag v1.2.3)
//   1.2.3-pr.522.1234  build of PR 522, CI run 1234
//   1.2.3-dev          local build
//   2026.06.22.0       date form before 1.0 (legacy)
namespace fwver {

enum class Channel : uint8_t { Release = 0, Pr = 1, Local = 2, Legacy = 3 };

struct __attribute__((packed)) Version {
    uint8_t major;
    uint8_t minor;
    uint8_t patch;
    uint8_t channel;  // Channel
    uint16_t pr;      // PR number of a PR build, else 0
    uint32_t run;     // CI run number of a PR build, else 0
};
static_assert(sizeof(Version) == 10, "fwver::Version layout");

inline Channel channelOf(const Version& v) {
    return v.channel <= (uint8_t)Channel::Legacy ? (Channel)v.channel : Channel::Legacy;
}

inline bool _num(const char*& p, uint32_t max, uint32_t& out) {
    if (*p < '0' || *p > '9') return false;
    uint32_t n = 0;
    while (*p >= '0' && *p <= '9') {
        n = n * 10 + (uint32_t)(*p - '0');
        if (n > max) return false;
        p++;
    }
    out = n;
    return true;
}

// Parses s (an optional leading 'v' is skipped). The date form and anything
// whose major is 2000 or more is Legacy with 0.0.0. False for text that is
// neither.
inline bool parse(const char* s, Version& out) {
    memset(&out, 0, sizeof(out));
    if (!s) return false;
    if (*s == 'v') s++;
    const char* p = s;
    uint32_t a = 0, b = 0, c = 0;
    if (!_num(p, 0xFFFFFFFFu / 10, a) || *p++ != '.') return false;
    if (!_num(p, 0xFFFFFFFFu / 10, b) || *p++ != '.') return false;
    if (!_num(p, 0xFFFFFFFFu / 10, c)) return false;
    if (a >= 2000) {
        out.channel = (uint8_t)Channel::Legacy;
        return true;
    }
    if (a > 255 || b > 255 || c > 255) return false;
    out.major = (uint8_t)a;
    out.minor = (uint8_t)b;
    out.patch = (uint8_t)c;
    if (*p == 0) {
        out.channel = (uint8_t)Channel::Release;
        return true;
    }
    if (strcmp(p, "-dev") == 0) {
        out.channel = (uint8_t)Channel::Local;
        return true;
    }
    if (strncmp(p, "-pr.", 4) == 0) {
        p += 4;
        uint32_t pr = 0, run = 0;
        if (!_num(p, 0xFFFF, pr) || *p++ != '.') return false;
        if (!_num(p, 0xFFFFFFFFu / 10, run) || *p != 0) return false;
        out.channel = (uint8_t)Channel::Pr;
        out.pr = (uint16_t)pr;
        out.run = run;
        return true;
    }
    return false;
}

// <0 if a is older than b, 0 if equal in order, >0 if newer. Legacy is older
// than every other version. Within one major.minor.patch: local and PR
// builds are older than the release; PR builds compare by CI run (the run
// number counts across every PR); a local build counts as older than any
// PR build.
inline int compare(const Version& a, const Version& b) {
    Channel ca = channelOf(a), cb = channelOf(b);
    if (ca == Channel::Legacy || cb == Channel::Legacy)
        return (ca == Channel::Legacy ? 0 : 1) - (cb == Channel::Legacy ? 0 : 1);
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    auto rank = [](Channel c) { return c == Channel::Release ? 2 : c == Channel::Pr ? 1 : 0; };
    int ra = rank(ca), rb = rank(cb);
    if (ra != rb) return ra < rb ? -1 : 1;
    if (ca == Channel::Pr && a.run != b.run) return a.run < b.run ? -1 : 1;
    return 0;
}

// Writes the version as text ("1.2.3", "1.2.3-pr.522.1234", "1.2.3-dev",
// "legacy"); returns out.
inline char* format(const Version& v, char* out, size_t len) {
    switch (channelOf(v)) {
        case Channel::Release:
            snprintf(out, len, "%u.%u.%u", v.major, v.minor, v.patch);
            break;
        case Channel::Pr:
            snprintf(out, len, "%u.%u.%u-pr.%u.%lu", v.major, v.minor, v.patch, v.pr,
                     (unsigned long)v.run);
            break;
        case Channel::Local:
            snprintf(out, len, "%u.%u.%u-dev", v.major, v.minor, v.patch);
            break;
        default:
            snprintf(out, len, "legacy");
            break;
    }
    return out;
}

}  // namespace fwver
