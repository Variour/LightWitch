#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

// A key that moves a magnet toward a Hall sensor (Buzzerboard rev 2, L1 and
// L2; docs/hall-keys.md). Plain C++: the host tests use it.
//
// The calibration holds the sensor's mean reading with the key released
// (rest) and fully pressed. The travel is the reading projected onto the
// line from rest to pressed: 0 at rest, 255 fully pressed, in field, not in
// millimetres. The key goes down at pressPct of that span and up again at
// releasePct (hysteresis). Without a calibration the key stays up.
namespace hall {

static constexpr uint8_t kCalVersion = 1;
static constexpr uint8_t kDefaultPressPct = 55;
static constexpr uint8_t kDefaultReleasePct = 35;

// A calibration is usable when rest and pressed lie at least this far apart,
// and the span is at least kMinSpanNoise times the noise along it.
static constexpr float kMinSpanMt = 1.0f;
static constexpr float kMinSpanNoise = 20.0f;
// The hysteresis band (pressPct - releasePct) at least this wide.
static constexpr uint8_t kMinBandPct = 10;

struct __attribute__((packed)) Calibration {
    uint8_t version = kCalVersion;
    int16_t rest[3] = {};     // raw X, Y, Z, key released
    int16_t pressed[3] = {};  // raw X, Y, Z, key fully pressed
    uint8_t pressPct = kDefaultPressPct;
    uint8_t releasePct = kDefaultReleasePct;
};
static_assert(sizeof(Calibration) == 15, "hall::Calibration layout (NVS blob)");

enum class Check : uint8_t { Ok, Span, Noise, Thresholds, Version };

inline const char* checkName(Check c) {
    switch (c) {
        case Check::Ok:
            return "ok";
        case Check::Span:
            return "cal_span";
        case Check::Noise:
            return "cal_noise";
        case Check::Thresholds:
            return "cal_thresholds";
        default:
            return "cal_version";
    }
}

// Rest to pressed in raw counts.
inline float spanCounts(const Calibration& c) {
    float d2 = 0;
    for (uint8_t i = 0; i < 3; i++) {
        float d = (float)c.pressed[i] - (float)c.rest[i];
        d2 += d * d;
    }
    return sqrtf(d2);
}

// Noise along the span from per-axis variances (counts²), axes independent.
inline float noiseAlong(const Calibration& c, const float var[3]) {
    float span = spanCounts(c);
    if (span <= 0) return 0;
    float v = 0;
    for (uint8_t i = 0; i < 3; i++) {
        float u = ((float)c.pressed[i] - (float)c.rest[i]) / span;
        v += var[i] * u * u;
    }
    return sqrtf(v);
}

// Whether c can be stored. countsPerMt: the sensor's scale; noise: the
// larger of the rest and pressed noise along the span, in counts.
inline Check check(const Calibration& c, float countsPerMt, float noise) {
    if (c.version != kCalVersion) return Check::Version;
    float span = spanCounts(c);
    if (countsPerMt <= 0 || span < kMinSpanMt * countsPerMt) return Check::Span;
    if (span < kMinSpanNoise * noise) return Check::Noise;
    if (c.pressPct > 95 || c.releasePct < 5 || c.pressPct < c.releasePct + kMinBandPct)
        return Check::Thresholds;
    return Check::Ok;
}

// Travel 0-255 of one reading.
inline uint8_t travel(const Calibration& c, const int16_t raw[3]) {
    float dd = 0, dot = 0;
    for (uint8_t i = 0; i < 3; i++) {
        float d = (float)c.pressed[i] - (float)c.rest[i];
        dd += d * d;
        dot += ((float)raw[i] - (float)c.rest[i]) * d;
    }
    if (dd <= 0) return 0;
    float t = dot / dd;
    if (t <= 0) return 0;
    if (t >= 1) return 255;
    return (uint8_t)lroundf(t * 255.0f);
}

inline uint8_t pctToTravel(uint8_t pct) { return (uint8_t)(((uint16_t)pct * 255 + 50) / 100); }

class HallKey {
   public:
    // nullptr = no calibration: the key stays up.
    void setCalibration(const Calibration* c) {
        _valid = c != nullptr;
        if (c) _cal = *c;
        _travel = 0;
        _down = false;
    }
    bool calibrated() const { return _valid; }
    const Calibration& calibration() const { return _cal; }

    // One reading; true if the key went down or up with it.
    bool update(const int16_t raw[3]) {
        if (!_valid) return false;
        _travel = hall::travel(_cal, raw);
        bool down =
            _down ? _travel > pctToTravel(_cal.releasePct) : _travel >= pctToTravel(_cal.pressPct);
        if (down == _down) return false;
        _down = down;
        return true;
    }

    bool down() const { return _down; }
    uint8_t travel() const { return _travel; }

   private:
    Calibration _cal;
    bool _valid = false;
    bool _down = false;
    uint8_t _travel = 0;
};

// Mean and per-axis variance of readings (Welford).
class Average {
   public:
    void reset() { *this = Average{}; }
    void add(const int16_t raw[3]) {
        _n++;
        for (uint8_t i = 0; i < 3; i++) {
            double d = (double)raw[i] - _mean[i];
            _mean[i] += d / _n;
            _m2[i] += d * ((double)raw[i] - _mean[i]);
        }
    }
    uint16_t count() const { return _n; }
    void mean(int16_t out[3]) const {
        for (uint8_t i = 0; i < 3; i++) out[i] = (int16_t)lround(_mean[i]);
    }
    void variance(float out[3]) const {
        for (uint8_t i = 0; i < 3; i++) out[i] = _n > 1 ? (float)(_m2[i] / (_n - 1)) : 0.0f;
    }

   private:
    uint16_t _n = 0;
    double _mean[3] = {};
    double _m2[3] = {};
};

}  // namespace hall
