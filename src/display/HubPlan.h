#pragma once
#include <stdint.h>

#include "HubEnergy.h"
#include "HubView.h"

namespace display {

// Battery planning on the hub's device list (docs/techlog.md, owner
// 2026-12-08: the weakest device's runtime against what the event still
// needs, "!" at the devices that will not make it, the weakest ones to
// bring for charging). Host-testable: no Arduino.

// A device the planning counts: no teacher, heard and usable, in a session
// only its members.
inline bool plannedDev(const HubView& v, const HubDev& h) {
    if (h.teacher) return false;
    if (h.state != HubDev::State::Playing && h.state != HubDev::State::Nearby) return false;
    return !v.session || h.inSession;
}

// The power saving level the hub offers a device with "!" (owner,
// 2026-12-08: gentle first, strong only when gentle does not reach the
// need): 1 when level 1 lasts needMin (or no need is set, or no estimate
// yet), else 2; 0 for a device without "!" or already at level 2.
inline uint8_t saveOffer(const HubDev& h, uint16_t needMin) {
    if (!h.warn || h.save >= 2) return 0;
    if (h.save == 0 && (!needMin || !h.saveMin[0] || h.saveMin[0] >= needMin)) return 1;
    return 2;
}

// "!" (HubDev::warn): the runtime left below needMin (0 = not set), or a
// learned capacity below 75 % of the median of the devices with one (from
// three on). Counts the devices below the need in v.shortCount.
inline void markWarnings(HubView& v, uint16_t needMin) {
    uint16_t caps[HubView::kMaxDevs];
    uint8_t nc = 0;
    for (uint8_t i = 0; i < v.devCount; i++) {
        const HubDev& h = v.dev[i];
        if (!h.capMah || h.state == HubDev::State::Gone) continue;
        uint8_t at = nc++;
        while (at > 0 && caps[at - 1] > h.capMah) {
            caps[at] = caps[at - 1];
            at--;
        }
        caps[at] = h.capMah;
    }
    uint32_t median = nc >= 3 ? caps[nc / 2] : 0;
    v.shortCount = 0;
    for (uint8_t i = 0; i < v.devCount; i++) {
        HubDev& h = v.dev[i];
        if (h.state == HubDev::State::Gone) continue;
        if (median && h.capMah && (uint32_t)h.capMah * 100u < median * 75u)
            h.warn |= HubDev::kWarnWeakCell;
        if (needMin && h.runtimeMin && h.runtimeMin < needMin && plannedDev(v, h)) {
            h.warn |= HubDev::kWarnNeed;
            v.shortCount++;
        }
        h.saveOffer = saveOffer(h, needMin);
    }
}

// What power saving takes off the drain per level (docs/techlog.md, from
// the data sheets at 4 % brightness in a quiz, half the time a round open).
static constexpr uint8_t kSaveGainMa[3] = {0, 16, 46};

// The runtime left at power saving `level` for a device that runs
// `runtimeMin` at `drainMa` on level `now`; 0 = unknown.
inline uint16_t savedRuntimeMin(uint16_t runtimeMin, uint16_t drainMa, uint8_t now, uint8_t level) {
    if (!runtimeMin || !drainMa || now > 2 || level > 2) return 0;
    int32_t gain = (int32_t)kSaveGainMa[level] - kSaveGainMa[now];
    if (gain <= 0) return runtimeMin;
    int32_t after = (int32_t)drainMa - gain;
    if (after < (int32_t)drainMa / 3) after = drainMa / 3;  // a drain this low was not measured
    uint32_t min = (uint32_t)runtimeMin * drainMa / (uint32_t)after;
    return min > 0xFFFE ? 0xFFFE : (uint16_t)min;
}

// The indices in v.dev of up to `count` devices on battery that run out
// first, fewest minutes first, into pick; returns how many. A device
// without a runtime yet ranks by its battery percent with the default
// capacity and session drain (HubEnergy).
inline uint8_t weakestDevs(const HubView& v, uint8_t count, uint8_t* pick) {
    uint32_t key[HubView::kMaxDevs];
    if (count > HubView::kMaxDevs) count = HubView::kMaxDevs;
    uint8_t n = 0;
    for (uint8_t i = 0; i < v.devCount && count; i++) {
        const HubDev& h = v.dev[i];
        if (!plannedDev(v, h) || h.usb || h.usbData) continue;
        uint32_t k;
        if (h.runtimeMin)
            k = h.runtimeMin;
        else if (h.battery <= 100)
            k = (uint32_t)h.battery * HubEnergy::kDefaultCapMah * 60u /
                (100u * HubEnergy::kDefaultSessionMa);
        else
            continue;
        // Insert in order, keeping the `count` smallest.
        uint8_t at = n;
        while (at > 0 && key[at - 1] > k) at--;
        if (at >= count) continue;
        uint8_t last = n < count ? n : (uint8_t)(count - 1);
        for (uint8_t j = last; j > at; j--) {
            pick[j] = pick[j - 1];
            key[j] = key[j - 1];
        }
        pick[at] = i;
        key[at] = k;
        if (n < count) n++;
    }
    return n;
}

}  // namespace display
