#pragma once
#include <stdint.h>

#include "GameConfig.h"
#include "GameTypes.h"

// LED zones of a device for the game session (docs/game-building-blocks.md,
// "LED output"): the column, the buzzer ring, the status dot and one LED per
// physical key. Effects (LedEffects.h) and the round pictures (GameRender.h)
// draw on zones, not on chain indices.
namespace game {

static constexpr uint8_t kNoLed = 0xFF;
static constexpr uint8_t kMaxRingLeds = 8;

struct LedZones {
    uint16_t count;              // LEDs in the chain
    uint8_t columnFirst;         // column LED where the fill starts in normal reading direction
    uint8_t columnCount;         // column LEDs
    uint8_t ringCount;           // ring LEDs: 4 corners (rev 1) or 8 (rev 2)
    uint8_t ring[kMaxRingLeds];  // ring LEDs clockwise from the lower left
    uint8_t ringFirstClockwise;  // ring index of the first LED clockwise from the top
    uint8_t ringUpperFirst;      // ring indices of the LEDs above the buzz key
    uint8_t ringUpperCount;
    uint8_t dot;             // status dot
    uint8_t key[kKeySlots];  // LED per physical key (Key index), kNoLed = none
    uint8_t twin;            // shows what twinOf shows (rev 2: ENTER's second side LED)
    uint8_t twinOf;

    // Column LED n in reading direction (0 = where the fill starts).
    constexpr uint8_t columnLed(uint8_t n, bool reversed) const {
        return (uint8_t)(columnFirst + (reversed ? columnCount - 1 - n : n));
    }

    // LED of a physical key; kNoLed for keys without one.
    constexpr uint8_t keyLed(Key k) const {
        return (uint8_t)k < kKeySlots ? key[(uint8_t)k] : kNoLed;
    }

    // Ring LED i clockwise from the top (i < ringCount).
    constexpr uint8_t ringClockwise(uint8_t i) const {
        return ring[(ringFirstClockwise + i) % ringCount];
    }
};

// The Buzzerboard of this build (GameConfig.h "LEDs"). The buzz key lights
// the ring zone, not a key LED.
static constexpr LedZones kBuzzerboardZones = {
    kLedCount,
    kScoreFirst,
    kScoreCount,
    kRingCount,
#if defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2
    {kRingLeds[0], kRingLeds[1], kRingLeds[2], kRingLeds[3], kRingLeds[4], kRingLeds[5],
     kRingLeds[6], kRingLeds[7]},
#else
    {kRingLeds[0], kRingLeds[1], kRingLeds[2], kRingLeds[3], kNoLed, kNoLed, kNoLed, kNoLed},
#endif
    kRingFirstClockwise,
    kRingUpperFirst,
    kRingUpperCount,
    kStatusDot,
    {kNoLed, kLedUp, kLedDown, kLedLeft, kLedRight, kLedEnter, kNoLed, kNoLed, kNoLed, kNoLed},
    kLedEnterTwin,
    kLedEnterTwin == kNoLed ? kNoLed : kLedEnter,
};
static_assert(kBuzzerboardZones.key[(uint8_t)Key::Enter] == kLedEnter, "key LED order");
static_assert(kBuzzerboardZones.key[(uint8_t)Key::Right] == kLedRight, "key LED order");
static_assert(kRingCount <= kMaxRingLeds, "ring LEDs");

// The twin LED takes its original's colour; call once the frame is drawn.
template <typename Px>
inline void showTwin(const LedZones& z, Px* px) {
    if (z.twin != kNoLed) px[z.twin] = px[z.twinOf];
}

}  // namespace game
