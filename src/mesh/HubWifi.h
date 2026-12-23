#pragma once
// When a hub tries its stored WiFi networks (owner, 2026-12-17: the hub may
// stay in WiFi, it searches in the background, often at first and then less
// often; the start never waits for it). Buzzers keep their own rule
// (ChannelManager: WiFi only without a hub or for an update). Plain C++, so
// the host tests in test/host run it.
#include <stdint.h>

namespace hubwifi {

// The first round after start, and again after a connection dropped.
static constexpr uint32_t kFirstMs = 5000;
// The pause after a round without a connection, one step further each time.
static constexpr uint32_t kGapMs[] = {30000, 30000, 60000, 120000, 300000, 600000};
static constexpr uint8_t kSteps = sizeof(kGapMs) / sizeof(kGapMs[0]);

// The hub's situation, from the caller at every call.
struct Env {
    bool connected = false;  // WiFi connected
    bool trying = false;     // a round over the networks (or an update's) runs
    // A round may start: networks stored, no game session, the radio free,
    // no better hub to follow (ChannelManager), not in standby.
    bool may = false;
};

class Retry {
   public:
    void begin(uint32_t now) {
        _at = now + kFirstMs;
        _step = 0;
        _gap = kGapMs[0];
    }

    // Whether to start a round over the stored networks now.
    bool tick(const Env& e, uint32_t now) {
        if (e.connected) {
            _step = 0;
            _gap = kGapMs[0];
            _at = now + kFirstMs;
            return false;
        }
        // The pause counts from the end of a round.
        if (e.trying) {
            _at = now + _gap;
            return false;
        }
        if (!e.may || (int32_t)(now - _at) < 0) return false;
        _gap = kGapMs[_step];
        if (_step + 1 < kSteps) _step++;
        _at = now + _gap;
        return true;
    }

   private:
    uint32_t _at = 0;
    uint32_t _gap = kGapMs[0];
    uint8_t _step = 0;
};

}  // namespace hubwifi
