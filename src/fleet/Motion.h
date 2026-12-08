#pragma once
#include <stdint.h>

#include "FleetConfig.h"

namespace fleet {

// A movement from the accelerometer, for the dimmed mode: the acceleration
// moved more than kMotionMg from the reading at the last movement. The first
// reading (at least 0.5 g, so the sensor has a sample) is the reference.
class MotionDetect {
   public:
    void reset() { _valid = false; }

    // One reading in g; true: a movement.
    bool feed(const float g[3]) {
        if (!_valid) {
            if (g[0] * g[0] + g[1] * g[1] + g[2] * g[2] < 0.25f) return false;
            _take(g);
            return false;
        }
        float dx = g[0] - _ref[0], dy = g[1] - _ref[1], dz = g[2] - _ref[2];
        float lim = kMotionMg / 1000.0f;
        if (dx * dx + dy * dy + dz * dz < lim * lim) return false;
        _take(g);
        return true;
    }

   private:
    bool _valid = false;
    float _ref[3] = {};

    void _take(const float g[3]) {
        for (uint8_t i = 0; i < 3; i++) _ref[i] = g[i];
        _valid = true;
    }
};

}  // namespace fleet
