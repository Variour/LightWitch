#pragma once
#include <stdint.h>

// What a device keeps of the settings the hub sets for it (owner,
// 2026-12-17: the devices report volume and brightness back, also when their
// own keys changed them, so the hub shows what holds). Rides at the end of
// FleetStatus (outside a session) and QuizStatus (in a session); zero from
// older firmware, which sends the frames without it.
namespace fleet {

static constexpr uint8_t kSetKnown = 1u << 0;  // the report is there
static constexpr uint8_t kSetPiezo = 1u << 1;  // the device has a piezo: volume holds

struct __attribute__((packed)) SettingsReport {
    uint8_t flags;   // kSet* bits, 0 = not reported (older firmware)
    uint8_t volume;  // 0-10 (sound::kVolumeMax) with kSetPiezo, else 0
    // Light 0's brightness 0-255 as op brightness and the keys set it,
    // before the board's scale and limit; 0 = the LEDs are off.
    uint8_t bright;
};
static_assert(sizeof(SettingsReport) == 3, "SettingsReport layout");

}  // namespace fleet
