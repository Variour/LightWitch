#pragma once
#include <stdint.h>
#include <string.h>

#include <new>

#include "../fleet/FleetConfig.h"
#include "../power/PowerReport.h"

namespace display {

// The hub's view of each device's battery (owner, 2026-12-08: battery in %
// and the runtime left, learned from the devices' own reports): per MAC the
// last energy::Report, a running mean of the discharge current, the usable
// capacity learned from the charge used since the last full charge, and
// what the technical log (HubTechLog) writes for the minute. Host-testable:
// no Arduino.
class HubEnergy {
   public:
    static constexpr uint8_t kMax = 64;
    // Usable capacity until a device's own count gives one: two 2500 mAh
    // cells in parallel, 90 % of them between full and the 3.3 V cut-off.
    static constexpr uint16_t kDefaultCapMah = 4500;
    // The discharge current's running mean covers about this long.
    static constexpr uint32_t kMeanS = 600;
    // The capacity is learned once this much is used and the battery reads
    // at least kLearnDropPct below where the last full charge left it.
    static constexpr uint16_t kLearnMah = 300;
    static constexpr uint8_t kLearnDropPct = 15;
    static constexpr uint16_t kCapMinMah = 500, kCapMaxMah = 20000;
    // Below this mean drain no runtime is given (a device asleep).
    static constexpr uint16_t kMinDrainMa = 5;
    // Drain in a session until a device has reported one (docs/techlog.md:
    // an open round at 4 % brightness, estimated from data sheets).
    static constexpr uint16_t kDefaultSessionMa = 170;
    // Share of the usable capacity the store target (4.05 V) charges to,
    // against the event target (4.20 V); BatteryMonitor reads 4.05 V as 82 %.
    static constexpr uint8_t kStoreSharePct = 80;

    // Where the last full charge left the battery, in percent of a full
    // charge to the event target.
    static uint8_t fullPct(uint8_t mode) {
        return (mode & energy::kModeEvent) ? 100 : kStoreSharePct;
    }

    struct Entry {
        bool used;
        uint8_t mac[6];
        uint32_t at;  // hub time of the last report
        energy::Report last;
        // The last report's mean covers cable time only: it and the report
        // before it came on USB power (cableCharging()).
        bool cableSpan;
        uint8_t battery;     // percent with the last report, 0xFF = unknown
        int32_t drainX16;    // running mean of the discharge current in mA * 16, -1 = none yet
        int32_t sessionX16;  // the same over the reports from a session only
        uint16_t capMah;     // learned usable capacity, 0 = none yet
        // The minute's sums for the log.
        int32_t sumMaS;  // current * seconds of the reports since the last take
        uint32_t sumS;
        uint8_t reports;
        uint32_t latSum;
        uint16_t latCount;
        uint16_t latMax;
    };

    ~HubEnergy() { delete[] _e; }

    bool allocate() {
        if (!_e) _e = new (std::nothrow) Entry[kMax]();
        return _e != nullptr;
    }

    // A device's report, `at` = when the hub received it. A report counts
    // once: one with the last report's seq, or received before it (a device
    // list still holding an older one), is skipped.
    void feed(const uint8_t* mac, const energy::Report& r, uint8_t battery, uint32_t at) {
        if (r.seq == 0) return;
        uint32_t now = at ? at : 1;
        if (const Entry* f = find(mac))
            if (f->last.seq == r.seq || (int32_t)(now - f->at) < 0) return;
        Entry* e = _slot(mac);
        if (!e) return;
        e->cableSpan =
            e->last.seq && (e->last.mode & energy::kModeUsb) && (r.mode & energy::kModeUsb);
        e->at = now;
        e->last = r;
        e->battery = battery;
        if (r.ibatMa != energy::kNoCurrent && r.spanS > 0) {
            e->sumMaS += (int32_t)r.ibatMa * r.spanS;
            e->sumS += r.spanS;
            e->reports++;
            // The drain only on battery: on USB the charger feeds the device.
            if (!(r.mode & energy::kModeUsb) && r.ibatMa <= 0) {
                int32_t x16 = (int32_t)(-r.ibatMa) * 16;
                _mean(e->drainX16, x16, r.spanS);
                if (r.mode & energy::kModeSession) _mean(e->sessionX16, x16, r.spanS);
            }
        }
        uint8_t top = fullPct(r.mode);
        if (r.usedMah != energy::kNoUsed && r.usedMah >= kLearnMah && battery <= 100 &&
            battery + kLearnDropPct <= top && !(r.mode & energy::kModeUsb)) {
            uint32_t est = (uint32_t)r.usedMah * 100 / (top - battery);
            if (est >= kCapMinMah && est <= kCapMaxMah)
                e->capMah = e->capMah ? (uint16_t)((e->capMah * 7u + est) / 8u) : (uint16_t)est;
        }
    }

    // Current flows into the battery of a device on the cable
    // (fleet::charging, owner 2026-12-15), outside a session: by the last
    // report's mean once it covers cable time only. The report sent on
    // plugging in still averages the time on battery: until the next one
    // its charger's own state says (FleetStatus charge, chargerCharging).
    static bool cableCharging(const Entry& e, bool chargerCharging) {
        if (!e.cableSpan || e.last.ibatMa == energy::kNoCurrent) return chargerCharging;
        return fleet::charging(e.last.ibatMa);
    }

    // Time from a press to its arrival at the bridge.
    void latency(const uint8_t* mac, uint32_t ms) {
        Entry* e = _slot(mac);
        if (!e) return;
        e->latSum += ms;
        e->latCount++;
        if (ms > e->latMax) e->latMax = ms > 0xFFFF ? 0xFFFF : (uint16_t)ms;
    }

    // The runtime left in minutes, 0 = unknown (no report, no battery
    // reading, on USB or too little drain to tell).
    uint16_t runtimeMin(const uint8_t* mac, uint8_t battery) const {
        const Entry* e = find(mac);
        if (!e || e->drainX16 < (int32_t)kMinDrainMa * 16 || battery > 100) return 0;
        if (e->last.mode & energy::kModeUsb) return 0;
        uint32_t remain = remainingMah(*e, battery);
        uint32_t min = remain * 60u * 16u / (uint32_t)e->drainX16;
        return min == 0 ? 1 : (min > 0xFFFE ? 0xFFFE : (uint16_t)min);
    }

    // The charge left: from the learned capacity minus what was used since
    // the last full charge, or the battery reading of it, whichever is less;
    // the default capacity until one is learned.
    static uint32_t remainingMah(const Entry& e, uint8_t battery) {
        uint32_t cap = e.capMah ? e.capMah : kDefaultCapMah;
        uint32_t byPct = cap * battery / 100u;
        if (!e.capMah || e.last.usedMah == energy::kNoUsed) return byPct;
        uint32_t top = cap * fullPct(e.last.mode) / 100u;
        uint32_t byCount = e.last.usedMah >= top ? 0 : top - e.last.usedMah;
        return byCount < byPct ? byCount : byPct;
    }

    // Minutes a full charge to `target` (fleet::Target: 0 store, 1 event)
    // lasts in a session: the device's session drain, else the fleet's
    // (fleetSessionMa), else kDefaultSessionMa; its learned capacity, else
    // kDefaultCapMah.
    uint16_t fullRuntimeMin(const uint8_t* mac, uint8_t target, uint16_t fleetMa) const {
        const Entry* e = find(mac);
        uint32_t cap = e && e->capMah ? e->capMah : kDefaultCapMah;
        if (target == 0) cap = cap * kStoreSharePct / 100u;
        uint32_t x16 = e && e->sessionX16 >= (int32_t)kMinDrainMa * 16 ? (uint32_t)e->sessionX16
                       : fleetMa                                       ? (uint32_t)fleetMa * 16u
                                                                       : kDefaultSessionMa * 16u;
        uint32_t min = cap * 60u * 16u / x16;
        return min > 0xFFFE ? 0xFFFE : (uint16_t)min;
    }

    // The mean session drain over the devices that reported one, 0 = none.
    uint16_t fleetSessionMa() const {
        if (!_e) return 0;
        uint32_t sum = 0, n = 0;
        for (uint8_t i = 0; i < kMax; i++)
            if (_e[i].used && _e[i].sessionX16 >= (int32_t)kMinDrainMa * 16) {
                sum += (uint32_t)_e[i].sessionX16;
                n++;
            }
        return n ? (uint16_t)((sum / n + 8) / 16) : 0;
    }

    // Mean discharge current in mA, 0 = none yet.
    uint16_t drainMa(const uint8_t* mac) const {
        const Entry* e = find(mac);
        return e && e->drainX16 > 0 ? (uint16_t)((e->drainX16 + 8) / 16) : 0;
    }

    const Entry* find(const uint8_t* mac) const {
        if (!_e) return nullptr;
        for (uint8_t i = 0; i < kMax; i++)
            if (_e[i].used && memcmp(_e[i].mac, mac, 6) == 0) return &_e[i];
        return nullptr;
    }

    // For the log: the minute's sums of a device, cleared.
    struct Minute {
        bool hasCurrent;
        int16_t meanMa;
        uint16_t spanS;
        uint8_t reports;
        uint16_t latCount;
        uint16_t latMeanMs;
        uint16_t latMaxMs;
    };
    Minute takeMinute(const uint8_t* mac) {
        Minute m{};
        Entry* e = const_cast<Entry*>(find(mac));
        if (!e) return m;
        if (e->sumS) {
            m.hasCurrent = true;
            m.meanMa = (int16_t)(e->sumMaS / (int32_t)e->sumS);
            m.spanS = e->sumS > 0xFFFF ? 0xFFFF : (uint16_t)e->sumS;
        }
        m.reports = e->reports;
        m.latCount = e->latCount;
        if (e->latCount) m.latMeanMs = (uint16_t)(e->latSum / e->latCount);
        m.latMaxMs = e->latMax;
        e->sumMaS = 0;
        e->sumS = 0;
        e->reports = 0;
        e->latSum = 0;
        e->latCount = 0;
        e->latMax = 0;
        return m;
    }

   private:
    Entry* _e = nullptr;

    Entry* _slot(const uint8_t* mac) {
        if (!_e) return nullptr;
        if (const Entry* f = find(mac)) return const_cast<Entry*>(f);
        Entry* pick = nullptr;
        for (uint8_t i = 0; i < kMax && !pick; i++)
            if (!_e[i].used) pick = &_e[i];
        if (!pick) {
            // Full: the entry heard from longest ago goes.
            pick = &_e[0];
            for (uint8_t i = 1; i < kMax; i++)
                if (_e[i].at < pick->at) pick = &_e[i];
        }
        *pick = Entry{};
        pick->used = true;
        memcpy(pick->mac, mac, 6);
        pick->battery = 0xFF;
        pick->drainX16 = -1;
        pick->sessionX16 = -1;
        return pick;
    }

    // Running mean over about kMeanS, weighted by the report's span.
    static void _mean(int32_t& x16, int32_t sample, uint32_t span) {
        if (x16 < 0)
            x16 = sample;
        else
            x16 += (int32_t)((int64_t)(sample - x16) * span / (kMeanS + span));
    }
};

}  // namespace display
