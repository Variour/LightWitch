#pragma once
#include <stdint.h>

// When a new firmware has passed its trial (main.cpp, docs/usb-link.md,
// `fleet update`): it ran for kMinMs and everything it needs answered. One
// that lacks a part at kMaxMs goes back to the previous firmware. No WiFi, no
// SD card, no hub in reach and a low battery are no reason. Plain C++: the
// host tests use it too.
namespace upd {

// The parts of the device a firmware has to bring up.
enum Part : uint8_t {
    kPartRadio = 1u << 0,   // WiFi driver and ESP-NOW run
    kPartKeys = 1u << 1,    // every key can be read
    kPartHall = 1u << 2,    // the Hall keys answer (Buzzerboard rev 2)
    kPartScreen = 1u << 3,  // hub: a frame is on the display
    kPartTouch = 1u << 4,   // hub: the touch controller answers
};

class Trial {
   public:
    static constexpr uint32_t kMinMs = 20000;
    static constexpr uint32_t kMaxMs = 60000;
    enum class End : uint8_t { Running, Passed, Failed };

    // The parts to wait for: those that worked under the previous firmware
    // (before, 0xFF = it did not say), so a part that is broken or not
    // fitted keeps no device from its updates. expected: those the board has
    // for certain.
    static uint8_t needs(uint8_t before, uint8_t expected) {
        return before == 0xFF ? expected : before;
    }

    // Every loop. works: the parts that answer now, ms: since the start.
    End tick(uint8_t needs, uint8_t works, uint32_t ms) {
        _seen |= works;
        if (ms < kMinMs) return End::Running;
        if ((_seen & needs) == needs) return End::Passed;
        return ms < kMaxMs ? End::Running : End::Failed;
    }
    // Every part that answered so far.
    uint8_t seen() const { return _seen; }

   private:
    uint8_t _seen = 0;
};

}  // namespace upd
