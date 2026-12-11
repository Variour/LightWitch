#pragma once
#include <stdint.h>

#include "../game/GameConfig.h"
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

// scaleToLevel() with 8 fractional bits (0-65280 for 0-255, led/Dither.h):
// at least one whole step while v is above 0.
inline uint16_t scaleToLevelFine(uint8_t v, uint8_t level) {
    if (v == 0) return 0;
    uint32_t s = (uint32_t)v * level * 256 / 255;
    return s < 256 ? (uint16_t)256 : (uint16_t)s;
}
