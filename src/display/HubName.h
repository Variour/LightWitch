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

// Hub names from the factory, picked by the last byte of the base MAC (the
// last two digits of the old default name "light-f3c364").
static constexpr const char* kNames[] = {"Hubi",   "Hubsi",  "HubiQui", "Hubo",
                                         "Hubert", "Hubine", "Hubbel",  "Hubertine"};
static constexpr uint8_t kNameCount = sizeof(kNames) / sizeof(kNames[0]);

inline const char* factoryName(const uint8_t* mac) { return kNames[mac[5] % kNameCount]; }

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
