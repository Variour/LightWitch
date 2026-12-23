#pragma once
#include <stdint.h>

namespace display {

// The hub nobody uses (docs/hub.md "Dim and switch off by itself"): after
// kDimMs without a touch the display goes dark but for a glimmer, after
// kOffMs a hub on its own battery switches itself off, the last kLastMs with
// a countdown. In a session it only dims, and not while a round runs. Plain
// C++, tested on the host (hub_sleep_test.cpp); the input task runs it.
class HubSleep {
   public:
    static constexpr uint32_t kDimMs = 10UL * 60 * 1000;
    static constexpr uint32_t kOffMs = 2UL * 60 * 60 * 1000;
    static constexpr uint32_t kLastMs = 60UL * 1000;

    struct In {
        bool session = false;
        bool round = false;  // in it: a round is announced or open
        // A laptop on the cable, an update, deleting, Diagnose, the USB
        // drive in use.
        bool busy = false;
        uint8_t calls = 0;  // counts help calls and calls of a Tutor-Hub
        bool usb = false;   // USB power, also while it is not known
        bool cell = false;  // a battery of its own
    };
    enum class State : uint8_t {
        Awake,
        Dim,
        Last,  // the countdown, at full brightness
        Off,
    };

    // A finger on the display, BOOT or PWR. true: the display was dimmed or
    // counted down, this touch only wakes it.
    bool touch(uint32_t now) {
        const bool woke = _state != State::Awake;
        _wake(now);
        return woke;
    }

    State tick(const In& in, uint32_t now) {
        // Whatever starts or ends counts as a touch: the two hours run from
        // the end of a session or from the cable's pull.
        const bool news = !_known || in.session != _in.session || in.round != _in.round ||
                          in.busy != _in.busy || in.calls != _in.calls || in.usb != _in.usb ||
                          in.cell != _in.cell;
        _known = true;
        _in = in;
        if (news || in.busy || (in.session && in.round) || (in.usb && in.cell)) return _wake(now);
        const uint32_t idle = now - _since;
        if (idle < kDimMs) return _state = State::Awake;
        const bool stays = in.session || in.usb || !in.cell;
        if (stays || idle < kOffMs - kLastMs) {
            // millis() wraps after 49 days: a hub that stays on stays dimmed.
            if (idle >= kOffMs) _since = now - kDimMs;
            return _state = State::Dim;
        }
        return _state = idle < kOffMs ? State::Last : State::Off;
    }

    State state() const { return _state; }
    // Seconds of the countdown left.
    uint8_t left(uint32_t now) const {
        const uint32_t idle = now - _since;
        return idle >= kOffMs ? 0 : (uint8_t)((kOffMs - idle + 999) / 1000);
    }

   private:
    State _wake(uint32_t now) {
        _since = now;
        return _state = State::Awake;
    }

    In _in;
    bool _known = false;
    uint32_t _since = 0;  // the last touch, or the last thing that kept it awake
    State _state = State::Awake;
};

}  // namespace display
