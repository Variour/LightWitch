#pragma once
#include <stdint.h>

#include "../game/GameTypes.h"

// To another hub (owner, 2026-12-22, #586): Großer Knopf and Mitte held
// together for kMoveHoldMs outside a session, on every board. In a session
// the same keys leave it after game::kLeaveComboMs, so each means one step
// further out; keys still down from there, or from switching on, count only
// after both were up. Any other key ends the hold.
//
// Plain C++: FleetManager feeds the key edges; what follows is
// core::move::Device (src/core/CoreMove.h).
namespace fleet {

static constexpr uint32_t kMoveHoldMs = 5000;  // owner: held about 5 s

class MoveKey {
   public:
    // A key edge at now (millis()). fresh: not down since the start.
    void onKey(game::Key k, bool pressed, bool fresh, uint32_t now) {
        if (k == game::Key::None) return;
        const uint16_t bit = (uint16_t)(1u << (uint8_t)k);
        if (!pressed) {
            _down &= (uint16_t)~bit;
            if (!_down) _spoilt = false;
            _since = 0;
            return;
        }
        _down |= bit;
        if (!fresh || (_down & ~kBoth)) _spoilt = true;
        _since = _down == kBoth && !_spoilt ? (now ? now : 1) : 0;
    }

    // Every loop pass. counts: the device may move now (outside a session,
    // awake, no test). True once per hold that lasted.
    bool tick(bool counts, uint32_t now) {
        if (!counts && _down) {
            _spoilt = true;
            _since = 0;
        }
        if (!_since || heldMs(now) < kMoveHoldMs) return false;
        _since = 0;
        _spoilt = true;
        return true;
    }

    // Both are down and count: how long, 0 = no hold.
    uint32_t heldMs(uint32_t now) const {
        if (!_since) return 0;
        // The edge can be younger than the loop's now.
        const int32_t ms = (int32_t)(now - _since);
        return ms > 0 ? (uint32_t)ms : 1;
    }

   private:
    static constexpr uint16_t kBoth =
        (uint16_t)((1u << (uint8_t)game::Key::Buzz) | (1u << (uint8_t)game::Key::Enter));
    uint16_t _down = 0;    // bit per game::Key
    bool _spoilt = false;  // this hold does not count, until every key is up
    uint32_t _since = 0;
};

}  // namespace fleet
