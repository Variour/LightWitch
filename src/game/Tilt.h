#pragma once
#include <math.h>
#include <stdint.h>

#include "GameConfig.h"

// Tilt as the source of a scale value (owner, 2026-11-10, "Tacho der
// Gruppe"): the player holds the device upright in front of them and turns
// it in its own plane like a steering wheel, -90 degrees (left) to +90
// (right), 0 = upright. The accelerometer's +X points toward the LED column
// and +Y toward USB-C (Lage.h, as seen from the front in hochkant), and an
// axis pointing up reads +1 g; turned right by a, X reads sin(a) and Y
// cos(a), so a = atan2(x, y). Z (out of the back) takes no part, so leaning
// the device back or forward does not move the value. Plain C++.
namespace game {

class TiltFilter {
   public:
    void reset() {
        _have = false;
        _step = -1;
    }

    // One accelerometer reading (g) at moment now. Returns the step,
    // 0 .. steps - 1 from left to right, or -1 while none is known.
    int feed(float x, float y, uint32_t now, uint8_t steps) {
        if (!_have) {
            _x = x;
            _y = y;
            _have = true;
        } else {
            float dt = (float)(now - _at);
            float k = dt / ((float)kTiltSmoothMs + dt);
            _x += k * (x - _x);
            _y += k * (y - _y);
        }
        _at = now;
        // Flat, or turned past 90 degrees: the step stays.
        if (steps == 0 || _y <= 0.0f || sqrtf(_x * _x + _y * _y) < kTiltMinG) return _step;
        float deg = atan2f(_x, _y) * 57.29578f;
        if (deg > kTiltRangeDeg) deg = kTiltRangeDeg;
        if (deg < -kTiltRangeDeg) deg = -kTiltRangeDeg;
        float pos = (deg + kTiltRangeDeg) / (2.0f * kTiltRangeDeg) * steps;  // 0 .. steps
        int c = (int)pos;
        if (c >= steps) c = steps - 1;
        // Detent: a new step once the angle passes the border by kTiltDetent.
        if (_step < 0 || _step >= steps)
            _step = c;
        else if (c > _step && pos >= (float)(_step + 1) + kTiltDetent)
            _step = c;
        else if (c < _step && pos <= (float)_step - kTiltDetent)
            _step = c;
        return _step;
    }

   private:
    bool _have = false;
    float _x = 0.0f, _y = 0.0f;  // smoothed reading
    uint32_t _at = 0;
    int _step = -1;
};

}  // namespace game
