#pragma once
#include <stdint.h>

#include "Patterns.h"

// When the motor runs (docs/vibration.md, "Regeln"). Pure logic: the
// VibrationPlayer asks it for every pattern, the host checks test it.
// Independent of the session's Töne: a quiet room keeps its vibration.
// Anonymity is the game's part (GameSounds.h): an anonymous player feels
// the own input go in, never a result.
namespace vibration {

enum class Source : uint8_t {
    Game,    // the device's own game (src/game/GameSounds.h), help key, switched on
    Locate,  // the hub shows the device (fleet identify)
};

struct Context {
    bool motor = false;     // the board has the driver (VibrationPins.h)
    uint8_t level = 0;      // 0-3, 0 = off
    bool bridge = false;    // the console's gateway: it plays no game patterns
    bool dimmed = false;    // the fleet's dimmed mode (src/fleet/FleetConfig.h kDimMs)
    bool charging = false;  // charging mode: the device lies on the cable
};

// Whether a pattern from src may play now.
inline bool mayVibrate(Source src, const Context& c) {
    if (!c.motor || c.level == kLevelOff || c.level > kLevelMax) return false;
    if (src == Source::Locate) return true;
    if (c.charging || c.bridge || c.dimmed) return false;
    return true;
}

}  // namespace vibration
