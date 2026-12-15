#pragma once
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// What a device's battery does, for the hub's technical log and its runtime
// estimate (owner, 2026-12-08: learn the devices' consumption and forecast
// how long they last per use case). The device measures the battery current
// with the charger's ADC (PowerManager, every 2 s), averages it between two
// reports and counts the charge taken out since the last full charge. The
// Report rides at the end of FleetStatus (outside a session) and QuizStatus
// (in a session); docs/techlog.md describes the fields.
namespace energy {

static constexpr int16_t kNoCurrent = INT16_MIN;
static constexpr uint16_t kNoUsed = 0xFFFF;

// Report::mode: what the device did when it sent the report.
static constexpr uint8_t kModeSession = 1u << 0;  // member of a game session
static constexpr uint8_t kModeRound = 1u << 1;    // a round is open
static constexpr uint8_t kModeDimmed = 1u << 2;   // dimmed (FleetConfig.h kDimMs)
static constexpr uint8_t kModeRailOff = 1u << 3;  // LED supply off (standby)
static constexpr uint8_t kModeStandby = 1u << 4;
static constexpr uint8_t kModeUsb = 1u << 5;    // USB power present
static constexpr uint8_t kModeHost = 1u << 6;   // USB data connection to a computer
static constexpr uint8_t kModeEvent = 1u << 7;  // charge target event (full), else store

struct __attribute__((packed)) Report {
    uint8_t seq;     // counts the reports 1-255, 0 = no report (older firmware)
    int16_t ibatMa;  // mean battery current over spanS, + charging, kNoCurrent = unknown
    uint16_t spanS;  // seconds the mean covers
    // Charge taken out since the last full charge, charging counted back,
    // kNoUsed = not full since the device lost its count (cold start).
    uint16_t usedMah;
    uint16_t vbatMv;  // battery voltage at the report, 0 = unknown
    uint8_t level;    // LED brightness 0-255 (light 0)
    uint8_t mode;     // kMode* bits
    uint8_t save;     // power saving level 0-2 (fleet op save)
};
static_assert(sizeof(Report) == 12, "energy::Report layout");

// Sums the ADC's battery current between two reports and counts the charge
// since the last full charge. Host-testable: no Arduino.
class Meter {
   public:
    // A sample gap above this counts as this long (a missed ADC reading, or
    // a deep sleep, where the device draws well under 1 mA).
    static constexpr uint32_t kMaxGapMs = 10000;

    // The count, to keep it over a deep sleep (RTC memory).
    struct __attribute__((packed)) Saved {
        uint32_t magic;
        uint32_t usedUah;  // µAh taken out since full
        uint8_t known;
        uint8_t seq;
        uint32_t check;
    };
    static constexpr uint32_t kMagic = 0x504D3031;  // "PM01"

    // One ADC result: battery current (+ charging), valid = the conversion
    // was not aborted, full = the charger reports the cell full.
    void sample(uint32_t now, int16_t ibatMa, bool valid, bool full) {
        if (full) {
            _usedUah = 0;
            _known = true;
        }
        if (!valid) {
            _lastAt = 0;
            return;
        }
        _sumMa += ibatMa;
        _count++;
        if (_lastAt != 0) {
            uint32_t dt = now - _lastAt;
            if (dt > kMaxGapMs) dt = kMaxGapMs;
            // mA * ms / 3600 = µAh; the mean of both ends.
            int32_t ma = ((int32_t)_lastMa + ibatMa) / 2;
            int64_t uah = (int64_t)(-ma) * (int64_t)dt / 3600;
            int64_t used = (int64_t)_usedUah + uah;
            if (used < 0) used = 0;
            if (used > (int64_t)kMaxUah) used = kMaxUah;
            _usedUah = (uint32_t)used;
        }
        _lastAt = now ? now : 1;
        _lastMa = ibatMa;
    }

    // The report since the last take(); starts the next mean.
    Report take(uint32_t now, uint16_t vbatMv, uint8_t level, uint8_t mode, uint8_t save = 0) {
        Report r{};
        _seq = (uint8_t)(_seq == 255 ? 1 : _seq + 1);
        r.seq = _seq;
        r.ibatMa = _count ? (int16_t)(_sumMa / (int32_t)_count) : kNoCurrent;
        uint32_t span = _spanStart ? (now - _spanStart) / 1000 : 0;
        r.spanS = span > 0xFFFF ? 0xFFFF : (uint16_t)span;
        r.usedMah = _known ? (uint16_t)(_usedUah / 1000 < kNoUsed ? _usedUah / 1000 : kNoUsed - 1)
                           : kNoUsed;
        r.vbatMv = vbatMv;
        r.level = level;
        r.mode = mode;
        r.save = save;
        _sumMa = 0;
        _count = 0;
        _spanStart = now ? now : 1;
        return r;
    }

    bool known() const { return _known; }
    uint32_t usedUah() const { return _usedUah; }

    void save(Saved& s) const {
        s.magic = kMagic;
        s.usedUah = _usedUah;
        s.known = _known ? 1 : 0;
        s.seq = _seq;
        s.check = _check(s);
    }
    // False (and nothing taken) for memory that holds no count.
    bool restore(const Saved& s) {
        if (s.magic != kMagic || s.check != _check(s) || s.known > 1) return false;
        _usedUah = s.usedUah;
        _known = s.known != 0;
        _seq = s.seq;
        return true;
    }

   private:
    static constexpr uint32_t kMaxUah = 65000u * 1000u;

    int32_t _sumMa = 0;
    uint32_t _count = 0;
    uint32_t _spanStart = 0;
    uint32_t _lastAt = 0;
    int16_t _lastMa = 0;
    uint32_t _usedUah = 0;
    bool _known = false;
    uint8_t _seq = 0;

    static uint32_t _check(const Saved& s) {
        uint32_t h = 2166136261u;
        const uint8_t* p = (const uint8_t*)&s;
        for (size_t i = 0; i < offsetof(Saved, check); i++) h = (h ^ p[i]) * 16777619u;
        return h;
    }
};

}  // namespace energy
