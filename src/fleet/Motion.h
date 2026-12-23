#pragma once
#include <stdint.h>

#include "FleetConfig.h"

namespace fleet {

// A movement from the accelerometer, for the dimmed mode: every reading for
// at least kMotionHoldMs differs by kMotionMg or more from the reference.
// Lifting, tilting or carrying the device holds that long; a knock on the
// table or the vibration of typing passes within one or two readings and
// leaves the reference as it is. The first reading (at least 0.5 g, so the
// sensor has a sample) is the reference, and each movement takes the reading
// that ends it as the next one.
class MotionDetect {
   public:
    void reset() {
        _valid = false;
        _away = false;
    }

    // One reading in g at now (ms); true: a movement.
    bool feed(const float g[3], uint32_t now) {
        if (!_valid) {
            if (g[0] * g[0] + g[1] * g[1] + g[2] * g[2] < 0.25f) return false;
            _take(g);
            return false;
        }
        float dx = g[0] - _ref[0], dy = g[1] - _ref[1], dz = g[2] - _ref[2];
        float lim = kMotionMg / 1000.0f;
        if (dx * dx + dy * dy + dz * dz < lim * lim) {
            _away = false;
            return false;
        }
        if (!_away) {
            _away = true;
            _awaySince = now;
            return false;
        }
        if (now - _awaySince < kMotionHoldMs) return false;
        _take(g);
        _away = false;
        return true;
    }

   private:
    bool _valid = false;
    bool _away = false;  // the readings since _awaySince all differ from _ref
    uint32_t _awaySince = 0;
    float _ref[3] = {};

    void _take(const float g[3]) {
        for (uint8_t i = 0; i < 3; i++) _ref[i] = g[i];
        _valid = true;
    }
};

}  // namespace fleet
