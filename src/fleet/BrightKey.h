#pragma once
#include <stdint.h>

#include "../game/GameTypes.h"
#include "FleetConfig.h"

// Helligkeit stellen in a game session (owner, 2026-12-17): R2 opens it on
// boards with R2 (rev 2); rev 1, without side keys, takes Links and Rechts
// held together for kBrightComboMs. While it is open, Hoch steps the
// brightness up and Runter down through kBrightnessSteps (never below the
// lowest step, the LEDs stay on in a session); the column shows the step,
// Hoch lights brighter and Runter darker. It closes after kBrightIdleMs
// without a key, with R2, or with any other key, which then goes to the
// round, and when a round opens. A round that uses a side key keeps R2 as
// its key.
//
// Plain C++: FleetManager feeds the key edges and draws the view; the host
// test runs it on its own.
namespace fleet {

static constexpr uint32_t kBrightComboMs = 2000;  // owner: Links + Rechts held 2 s (rev 1)
static constexpr uint32_t kBrightIdleMs = 3000;   // owner: closes after 3 s without a key
static constexpr uint8_t kBrightStepCount = sizeof(kBrightnessSteps);

// The index of the brightness step nearest to level, from below.
inline uint8_t brightIndex(uint8_t level) {
    uint8_t i = 0;
    while (i + 1 < kBrightStepCount && kBrightnessSteps[i + 1] <= level) i++;
    return i;
}

// The step above (dir > 0) or below (dir < 0) level, within kBrightnessSteps;
// a level between two steps goes to the next one in that direction.
inline uint8_t brightStep(uint8_t level, int dir) {
    if (dir > 0) {
        for (uint8_t v : kBrightnessSteps)
            if (v > level) return v;
        return kBrightnessSteps[kBrightStepCount - 1];
    }
    for (int i = kBrightStepCount - 1; i >= 0; i--)
        if (kBrightnessSteps[i] < level) return kBrightnessSteps[i];
    return kBrightnessSteps[0];
}

class BrightKey {
   public:
    // combo: Links + Rechts held open it (boards without R2).
    void begin(bool combo) { _combo = combo; }

    // A key edge in a session at now (millis()). sideInRound: the running
    // round uses a side key, or the device is in direct mode. True: the
    // mode took the edge; step is +1 or -1 for a brightness step, else 0.
    bool onKey(game::Key k, bool pressed, bool sideInRound, uint32_t now, int8_t& step) {
        step = 0;
        if (k == game::Key::Left) _leftDown = pressed;
        if (k == game::Key::Right) _rightDown = pressed;
        if (!(_leftDown && _rightDown)) {
            _comboSince = 0;
            _comboFired = false;
        } else if (_combo && !_open && _comboSince == 0 && !_comboFired) {
            _comboSince = now ? now : 1;
        }
        if (_open) {
            const bool own = k == game::Key::Up || k == game::Key::Down || k == game::Key::R2;
            if (!pressed) return own;
            if (k == game::Key::Up || k == game::Key::Down) {
                step = k == game::Key::Up ? 1 : -1;
                _at = now;
                return true;
            }
            _open = false;
            return k == game::Key::R2;
        }
        if (k != game::Key::R2 || _combo || sideInRound) return false;
        if (pressed) {
            _open = true;
            _at = now;
        }
        return true;
    }

    // Every loop pass: the combination's hold and the idle time.
    void tick(uint32_t now) {
        if (_open && now - _at >= kBrightIdleMs) _open = false;
        if (!_combo || _comboSince == 0 || _comboFired) return;
        if (now - _comboSince < kBrightComboMs) return;
        _comboFired = true;
        _comboSince = 0;
        _open = true;
        _at = now;
    }

    bool open() const { return _open; }
    // A round opened: it shows at once.
    void close() { _open = false; }

    // The combination held toward opening, for the column (as HelpKey::hold).
    struct Hold {
        uint32_t heldMs = 0, needMs = 0;
    };
    Hold hold(uint32_t now) const {
        if (!_combo || _comboSince == 0 || _comboFired || _open) return {};
        return {now - _comboSince, kBrightComboMs};
    }

    // Out of the session: closed, nothing held.
    void reset() {
        _open = false;
        _leftDown = _rightDown = false;
        _comboSince = 0;
        _comboFired = false;
    }

   private:
    bool _combo = false;
    bool _open = false;
    uint32_t _at = 0;
    bool _leftDown = false, _rightDown = false;
    uint32_t _comboSince = 0;
    bool _comboFired = false;
};

}  // namespace fleet
