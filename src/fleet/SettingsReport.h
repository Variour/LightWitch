#pragma once
#include <stdint.h>

// What a device keeps of the settings the hub sets for it (owner,
// 2026-12-17: the devices report volume and brightness back, also when their
// own keys changed them, so the hub shows what holds; 2026-12-21 the
// vibration level too). Rides at the end of FleetStatus (outside a session)
// and QuizStatus (in a session).
namespace fleet {

static constexpr uint8_t kSetKnown = 1u << 0;  // the report is there
static constexpr uint8_t kSetPiezo = 1u << 1;  // the device has a piezo: volume holds
// The device has the vibration motor's driver (docs/vibration.md): its level
// 0-3 rides in bits 3-4 of flags (owner, 2026-12-21: the hub sets it like
// the volume). Older devices leave bits 2-4 zero.
static constexpr uint8_t kSetVibe = 1u << 2;
static constexpr uint8_t kSetVibeShift = 3;
static constexpr uint8_t kSetVibeMask = 3u << kSetVibeShift;

struct __attribute__((packed)) SettingsReport {
    uint8_t flags;   // kSet* bits
    uint8_t volume;  // 0-10 (sound::kVolumeMax) with kSetPiezo, else 0
    // Light 0's brightness 0-255 as op brightness and the keys set it,
    // before the board's scale and limit; 0 = the LEDs are off.
    uint8_t bright;
};
static_assert(sizeof(SettingsReport) == 3, "SettingsReport layout");

// The vibration level of a report with kSetVibe, else 0.
inline uint8_t vibeLevel(uint8_t flags) {
    return (flags & kSetVibe) ? (uint8_t)((flags & kSetVibeMask) >> kSetVibeShift) : 0;
}
// Marks a device with the driver and its level 0-3.
inline void setVibe(SettingsReport& r, uint8_t level) {
    r.flags =
        (uint8_t)((r.flags & ~kSetVibeMask) | kSetVibe | ((level << kSetVibeShift) & kSetVibeMask));
}

}  // namespace fleet
