#pragma once
#include <math.h>
#include <stdint.h>

#include "GameConfig.h"
#include "GameFrames.h"
#include "Lage.h"

// The tilt of a device in direct mode (Buzzer API `direct.tilt`, 2026-12-08):
// how far the device leans from the posture it had at zeroing, to the right
// (x) and forward, away from the player (y), each -100..100 for
// kDirectTiltRangeDeg. Right is the logical right key of the orientation at
// zeroing; forward is up x right, which points out of the back of a device
// held upright and toward its top edge on one lying flat. A device leaning
// right by a reads -sin(a) on its right axis (an axis pointing up reads +1 g,
// Lage.h), so x = -asin(up . right); y likewise on the forward axis.
// Plain C++.
namespace game {

class DirectTilt {
   public:
    bool on() const { return _on; }

    // A LocalEntry for this device: each tiltGen once. The tilt starts with
    // a zero; kTiltZero zeroes a running one again.
    void apply(const LocalEntry& e) {
        if (_genValid && e.tiltGen == _gen) return;
        _gen = e.tiltGen;
        _genValid = true;
        if (e.tiltHz < kTiltHzMin || e.tiltHz > kTiltHzMax) {
            _on = false;
            return;
        }
        if (!_on || (e.flags & kTiltZero)) _zeroPending = true;
        _on = true;
        _hz = e.tiltHz;
    }

    void stop() {
        _on = false;
        _genValid = false;
    }

    // One accelerometer reading (g, sensor axes) at moment now, the
    // accepted orientation lage. True with the report to send in x, y.
    bool sample(float gx, float gy, float gz, Lage lage, uint32_t now, int8_t& x, int8_t& y) {
        if (!_on) return false;
        float n = sqrtf(gx * gx + gy * gy + gz * gz);
        if (n < kMinG) return false;  // no usable reading
        float u[3] = {gx / n, gy / n, gz / n};
        if (!_have || _zeroPending) {
            for (uint8_t i = 0; i < 3; i++) _s[i] = u[i];
            _have = true;
        } else {
            float dt = (float)(now - _at);
            float k = dt / ((float)kDirectTiltSmoothMs + dt);
            for (uint8_t i = 0; i < 3; i++) _s[i] += k * (u[i] - _s[i]);
        }
        _at = now;
        if (_zeroPending) {
            if (!_zero(lage)) return false;
            _zeroPending = false;
            _sent = false;
        }
        float m = sqrtf(_dot(_s, _s));
        if (m < kMinG) return false;
        int8_t nx = _value(_dot(_s, _r) / m), ny = _value(_dot(_s, _f) / m);
        uint32_t since = now - _sentAt;
        bool moved = _dist(nx - _x) >= kDirectTiltStep || _dist(ny - _y) >= kDirectTiltStep;
        if (_sent && since < kDirectTiltRefreshMs && !(moved && since >= 1000u / _hz)) return false;
        _x = x = nx;
        _y = y = ny;
        _sentAt = now;
        _sent = true;
        return true;
    }

   private:
    static constexpr float kMinG = 0.3f;

    bool _on = false;
    bool _genValid = false;
    uint8_t _gen = 0;
    uint8_t _hz = kTiltHzMin;
    bool _zeroPending = false;
    bool _have = false;
    float _s[3] = {};  // smoothed unit reading
    uint32_t _at = 0;
    float _r[3] = {}, _f[3] = {};  // right and forward at zeroing, unit, level
    bool _sent = false;
    int8_t _x = 0, _y = 0;
    uint32_t _sentAt = 0;

    static float _dot(const float* a, const float* b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }
    static int _dist(int v) { return v < 0 ? -v : v; }

    // The logical right key's direction in sensor axes (Lage.h: as seen
    // from the front in hochkant, +X toward the left edge, +Y toward USB-C).
    static void _rightAxis(Lage l, float* d) {
        d[0] = d[1] = d[2] = 0.0f;
        switch (effectiveLage(l)) {
            case Lage::Quer:  // turned a quarter clockwise: USB-C to the right
                d[1] = 1.0f;
                break;
            case Lage::QuerLinks:
                d[1] = -1.0f;
                break;
            default:  // hochkant, liegend
                d[0] = -1.0f;
                break;
        }
    }

    // Right and forward from the smoothed reading (up) and the orientation.
    // A right axis close to vertical (the device turned since its
    // orientation was accepted) takes the orientation of the reading itself.
    bool _zero(Lage lage) {
        float d[3];
        for (uint8_t attempt = 0; attempt < 2; attempt++) {
            _rightAxis(lage, d);
            float k = _dot(d, _s);
            for (uint8_t i = 0; i < 3; i++) _r[i] = d[i] - k * _s[i];
            float m = sqrtf(_dot(_r, _r));
            if (m >= 0.5f) {
                for (uint8_t i = 0; i < 3; i++) _r[i] /= m;
                // forward = up x right
                _f[0] = _s[1] * _r[2] - _s[2] * _r[1];
                _f[1] = _s[2] * _r[0] - _s[0] * _r[2];
                _f[2] = _s[0] * _r[1] - _s[1] * _r[0];
                return true;
            }
            lage = lageFromAccel(_s[0], _s[1], _s[2]);
            if (lage == Lage::Unknown) return false;
        }
        return false;
    }

    // -asin(c) in units of kDirectTiltRangeDeg / 100, held at +-100.
    static int8_t _value(float c) {
        if (c > 1.0f) c = 1.0f;
        if (c < -1.0f) c = -1.0f;
        float v = -asinf(c) * 57.29578f / kDirectTiltRangeDeg * 100.0f;
        if (v > 100.0f) v = 100.0f;
        if (v < -100.0f) v = -100.0f;
        return (int8_t)lroundf(v);
    }
};

}  // namespace game
