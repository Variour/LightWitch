#pragma once
#include <stdint.h>

#include "../game/GameConfig.h"
#include "../game/GameTypes.h"
#include "../game/LedZones.h"
#include "../led/Brightness.h"
#include "Config.h"

// The brightness light `index` renders at now: its brightness override when
// enabled, else its group's brightness (255 without a group).
inline uint8_t currentLightLevel(uint8_t index) {
    if (index >= MAX_LIGHTS) return 255;
    const LightHardwareConfig& l = Config::get().lights[index];
    if (l.brightnessOverrideEnabled) return l.brightnessOverride;
    const GroupConfig* g = Config::group(l.groupId);
    return g ? g->light.brightness : 255;
}

// The brightness of every Buzzerboard display, the game session's and the
// fleet's (owner, 2026-11-09): what light 0 renders at, at least
// game::kLevelShowMin, so a session, an update or the level on USB stays
// visible with the LEDs switched off.
inline uint8_t showLevel() {
    uint8_t b = currentLightLevel(0);
    return b < game::kLevelShowMin ? game::kLevelShowMin : b;
}

// A channel value designed for full brightness, scaled to `level`: at least 1
// while v is above 0.
inline uint8_t scaleToLevel(uint8_t v, uint8_t level) {
    if (v == 0) return 0;
    uint8_t s = (uint8_t)((uint16_t)v * level / 255);
    return s == 0 ? 1 : s;
}

// The brightness ladder of every zone at device brightness `level`, with
// the zone gains in use now (game::zoneGains()), into out[kLightZones].
inline void zoneLadders(uint8_t level, brightness::Ladder* out) {
    for (uint8_t z = 0; z < game::kLightZones; z++)
        out[z] = brightness::ladder(level, game::zoneGains().v[z]);
}

// A drawn colour on chain LED `led` (its stage in its brightness, GameConfig.h
// "stages") as the LED shows it, fine into out[3]: the brightness model
// (led/Brightness.h) with the LED's zone ladder from zoneLadders().
inline void stagedFine(uint16_t led, game::Rgb c, const brightness::Ladder* ladders,
                       uint16_t* out) {
    brightness::fine(c.r, c.g, c.b, ladders[(uint8_t)game::lightZone(led)], out);
}
