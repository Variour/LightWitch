#pragma once
// Which devices of the view have the hub's WiFi list (LightWitch #585): the
// count on the sheet WLAN and what to say before "Alle aktualisieren". Plain
// C++, so the host tests in test/host run it.
#include "HubView.h"
#include "HubWlan.h"

namespace display {

enum class DevWlan : uint8_t {
    Has,    // the hub's list
    Other,  // another list
    None,   // no WiFi stored
    // Firmware from before the list came over the radio: it takes none until
    // its next update; Old has some WiFi, OldNone has none for that update.
    Old,
    OldNone,
};
inline DevWlan devWlan(const HubDev& d, const HubWlanView& w) {
    if (!d.wlanReported) return d.wlanStored ? DevWlan::Old : DevWlan::OldNone;
    if (!d.wlanStored || !d.wlanTag) return DevWlan::None;
    return d.wlanTag == w.tag ? DevWlan::Has : DevWlan::Other;
}

// Every device and other hub the hub heard a FleetStatus of, also one that is
// off now: the list stays on it.
struct WlanCount {
    uint8_t all = 0, has = 0;
    uint8_t old = 0;     // of the missing ones: the firmware takes none yet
    uint8_t failed = 0;  // of those that have it: the last try found no way in
};
inline bool wlanFailed(const HubDev& d) {
    return d.wlanState == (uint8_t)fleet::WifiState::NotFound ||
           d.wlanState == (uint8_t)fleet::WifiState::Refused ||
           d.wlanState == (uint8_t)fleet::WifiState::Only5Ghz;
}
inline WlanCount wlanCount(const HubView& v, const HubWlanView& w) {
    WlanCount c;
    for (uint8_t i = 0; i < v.allCount(); i++) {
        const HubDev& d = v.all(i);
        if (!d.wlanHeard) continue;
        c.all++;
        const DevWlan k = devWlan(d, w);
        if (k == DevWlan::Has) {
            c.has++;
            if (wlanFailed(d)) c.failed++;
        } else if (k == DevWlan::Old || k == DevWlan::OldNone) {
            c.old++;
        }
    }
    return c;
}

// Before "Alle aktualisieren": the outdated devices in reach that have no
// WiFi or another list than the hub.
struct WlanWarn {
    uint8_t none = 0, other = 0;
    bool any() const { return none || other; }
};
inline bool wlanUpdates(const HubDev& d) { return d.outdated && d.state != HubDev::State::Gone; }
inline WlanWarn wlanWarn(const HubView& v, const HubWlanView& w) {
    WlanWarn c;
    for (uint8_t i = 0; i < v.allCount(); i++) {
        const HubDev& d = v.all(i);
        if (!wlanUpdates(d) || !d.wlanHeard) continue;
        const DevWlan k = devWlan(d, w);
        if (k == DevWlan::None || k == DevWlan::OldNone) c.none++;
        // Without a list of its own the hub cannot say that one is wrong.
        if (k == DevWlan::Other && w.tag) c.other++;
    }
    return c;
}

}  // namespace display
