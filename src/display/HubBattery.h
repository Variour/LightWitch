#pragma once
#include <stdint.h>

namespace display {

// The hub's own battery (owner, 2026-12-14, #597: its level at the hub,
// with the runtime left): the AXP2101's readings on both hub boards
// (HubBoard::battery) and the runtime left. The AXP2101 measures no battery
// current, so the runtime comes from how fast the fuel gauge's level falls
// on battery: the moments it reaches a new lowest percent are its steps.
// Host-testable: no Arduino.
class HubBattery {
   public:
    struct Reading {
        bool present = false;   // a cell on the battery connector
        bool usb = false;       // USB power at the board's USB-C port
        bool charging = false;  // the charger fills the cell
        uint8_t percent = 0;    // fuel gauge 0-100, with present
        uint16_t mv = 0;        // the cell's voltage, with present
    };

    // What the screen shows.
    struct State {
        bool known = false;  // a reading came in
        Reading r;
        uint16_t runtimeMin = 0;  // on battery, 0 = not known yet
    };

    // The runtime takes the steps of the last kWindowMs, at least kMinSpanMs
    // and kMinDropPct apart; a slower drain takes older steps until they
    // are.
    static constexpr uint32_t kWindowMs = 30UL * 60 * 1000;
    static constexpr uint32_t kMinSpanMs = 10UL * 60 * 1000;
    static constexpr uint8_t kMinDropPct = 2;
    static constexpr uint8_t kSteps = 32;

    // A reading at `now` (millis()).
    void feed(const Reading& r, uint32_t now) {
        _s.known = true;
        _s.r = r;
        if (!r.present || r.usb || r.charging) {
            // The cable feeds the hub: the drain starts anew on battery.
            _count = 0;
            _onBattery = false;
            _s.runtimeMin = 0;
            return;
        }
        if (!_onBattery) {
            // The level read first on battery may have held for a while:
            // the first step is the first lower level.
            _onBattery = true;
            _low = r.percent;
        } else if (r.percent < _low) {
            _low = r.percent;
            _push(now, r.percent);
        }
        _s.runtimeMin = _runtime();
    }

    const State& state() const { return _s; }

   private:
    struct Step {
        uint32_t at;
        uint8_t percent;
    };

    Step _steps[kSteps] = {};
    uint8_t _count = 0, _next = 0;
    bool _onBattery = false;
    uint8_t _low = 0;  // the lowest level since the hub went on battery
    State _s;

    void _push(uint32_t at, uint8_t percent) {
        _steps[_next] = {at, percent};
        _next = (uint8_t)((_next + 1) % kSteps);
        if (_count < kSteps) _count++;
    }

    // i = 0 is the newest step.
    const Step& _step(uint8_t i) const {
        return _steps[(uint8_t)((_next + kSteps - 1 - i) % kSteps)];
    }

    uint16_t _runtime() const {
        if (_count < 2) return 0;
        const Step& n = _step(0);
        int16_t pick = -1;
        for (uint8_t i = 1; i < _count; i++) {
            const Step& k = _step(i);
            const uint32_t span = n.at - k.at;
            const bool enough = span >= kMinSpanMs && k.percent - n.percent >= kMinDropPct;
            if (span <= kWindowMs) {
                if (enough) pick = i;  // the oldest in the window
            } else if (pick < 0 && enough) {
                pick = i;
                break;
            } else if (pick >= 0) {
                break;
            }
        }
        if (pick < 0) return 0;
        const Step& k = _step((uint8_t)pick);
        const uint64_t perPctMs = (uint64_t)(n.at - k.at) / (uint8_t)(k.percent - n.percent);
        const uint64_t min = perPctMs * _low / 60000u;
        return min > 0xFFFF ? 0xFFFF : (uint16_t)min;
    }
};

}  // namespace display
