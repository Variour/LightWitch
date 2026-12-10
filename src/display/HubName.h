#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The hub's name (owner, 2026-12-08: friendlier than "light-f3c364"). It is
// DeviceConfig::deviceName: the hub shows it, the other hubs show it
// (HubSync), and its host name in the WLAN comes from it
// (src/config/HostName.h). Plain C++.
namespace display {
namespace hubname {

// Bytes of UTF-8 a name may have: HubSync and FleetInfo carry 16 with the
// terminating zero.
static constexpr size_t kMax = 15;

// Hub names from the factory (factoryName). A prime count of them spreads
// hubs with neighbouring MACs over different names; Hubi and Hubert stay
// where the first two hubs found them.
static constexpr const char* kNames[] = {
    "Hubi",         "Hubbel",    "HubiQui",  "Hubo",   "Hubsi",   "Hubine",
    "Hubertus",     "Hubertine", "Hubix",    "Hubbo",  "Hubsala", "Hubert",
    "Hubschrauber", "Hubraum",   "Hubwagen", "Hubble", "Hubelino"};
static constexpr uint8_t kNameCount = sizeof(kNames) / sizeof(kNames[0]);

// The last three bytes of the base MAC as one number, modulo the names
// (owner, 2026-12-10: two hubs should hardly ever share a name).
inline const char* factoryName(const uint8_t* mac) {
    uint32_t nic = ((uint32_t)mac[3] << 16) | ((uint32_t)mac[4] << 8) | mac[5];
    return kNames[nic % kNameCount];
}

// The factory name of the firmware from 2026-12-08 to 2026-12-10: the last
// byte of the MAC over eight names (startName).
inline const char* firstFactoryName(const uint8_t* mac) {
    static constexpr const char* kFirst[] = {"Hubi",   "Hubsi",  "HubiQui", "Hubo",
                                             "Hubert", "Hubine", "Hubbel",  "Hubertine"};
    return kFirst[mac[5] % 8];
}

// The name a hub takes at its start in place of stored, or nullptr to keep
// stored: the factory name in place of the default "light-" name (def);
// with renew (once per hub) also in place of the first factory name. A name
// given by hand stays.
inline const char* startName(const char* stored, const char* def, const uint8_t* mac, bool renew) {
    const char* name = factoryName(mac);
    if (strcmp(stored, name) == 0) return nullptr;
    if (strcmp(stored, def) == 0) return name;
    if (renew && strcmp(stored, firstFactoryName(mac)) == 0) return name;
    return nullptr;
}

// A name the hub takes: 1 to kMax bytes, no control character, no space at
// either end.
inline bool valid(const char* name) {
    size_t len = strlen(name);
    if (!len || len > kMax || name[0] == ' ' || name[len - 1] == ' ') return false;
    for (size_t i = 0; i < len; i++)
        if ((uint8_t)name[i] < 0x20 || name[i] == 0x7F) return false;
    return true;
}

}  // namespace hubname
}  // namespace display
