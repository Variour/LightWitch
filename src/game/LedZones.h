#pragma once
#include <stdint.h>

#include "GameConfig.h"
#include "GameTypes.h"

// LED zones of a device for the game session (docs/game-building-blocks.md,
// "LED output"): the column, the buzzer ring, the status dot, one LED per
// physical key and the centre key's LEDs. Effects (LedEffects.h) and the
// round pictures (GameRender.h) draw on zones, not on chain indices.
namespace game {

static constexpr uint8_t kNoLed = 0xFF;
static constexpr uint8_t kMaxRingLeds = 8;
static constexpr uint8_t kMaxCentreLeds = 3;

struct LedZones {
    uint16_t count;              // LEDs in the chain
    uint8_t columnFirst;         // column LED where the fill starts in normal reading direction
    uint8_t columnCount;         // column LEDs
    uint8_t ringCount;           // ring LEDs: 4 corners (rev 1) or 8 (rev 2)
    uint8_t ring[kMaxRingLeds];  // ring LEDs clockwise from the lower left
    uint16_t ringAngle[kMaxRingLeds];  // their angles, degrees clockwise from the top
    uint8_t ringPlace[kRingPlaces];    // ring index that shows each place
    uint8_t dot;                       // status dot
    uint8_t key[kKeySlots];            // LED per physical key (Key index), kNoLed = none
    uint8_t twin;                      // shows what twinOf shows (rev 2: ENTER's second side LED)
    uint8_t twinOf;
    uint8_t centreCount;             // the centre key's LEDs: 3 (rev 2) or 1 (rev 1)
    uint8_t centre[kMaxCentreLeds];  // clockwise from the top (rev 2: twinOf, dot, twin)

    // Column LED n in reading direction (0 = where the fill starts).
    constexpr uint8_t columnLed(uint8_t n, bool reversed) const {
        return (uint8_t)(columnFirst + (reversed ? columnCount - 1 - n : n));
    }

    // LED of a physical key; kNoLed for keys without one.
    constexpr uint8_t keyLed(Key k) const {
        return (uint8_t)k < kKeySlots ? key[(uint8_t)k] : kNoLed;
    }

    // LED of ring place k (0 = the top, clockwise; GameConfig.h "LEDs").
    constexpr uint8_t ringPlaceLed(uint8_t k) const { return ring[ringPlace[k % kRingPlaces]]; }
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
    {kRingAngles[0], kRingAngles[1], kRingAngles[2], kRingAngles[3], kRingAngles[4], kRingAngles[5],
     kRingAngles[6], kRingAngles[7]},
#else
    {kRingLeds[0], kRingLeds[1], kRingLeds[2], kRingLeds[3], kNoLed, kNoLed, kNoLed, kNoLed},
    {kRingAngles[0], kRingAngles[1], kRingAngles[2], kRingAngles[3], 0, 0, 0, 0},
#endif
    {kRingPlaceLed[0], kRingPlaceLed[1], kRingPlaceLed[2], kRingPlaceLed[3], kRingPlaceLed[4],
     kRingPlaceLed[5], kRingPlaceLed[6], kRingPlaceLed[7]},
    kStatusDot,
    {kNoLed, kLedUp, kLedDown, kLedLeft, kLedRight, kLedEnter, kNoLed, kNoLed, kNoLed, kNoLed},
    kLedEnterTwin,
    kLedEnterTwin == kNoLed ? kNoLed : kLedEnter,
    kCentreCount,
#if defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2
    {kCentreLeds[0], kCentreLeds[1], kCentreLeds[2]},
#else
    {kCentreLeds[0], kNoLed, kNoLed},
#endif
};
static_assert(kBuzzerboardZones.key[(uint8_t)Key::Enter] == kLedEnter, "key LED order");
static_assert(kBuzzerboardZones.key[(uint8_t)Key::Right] == kLedRight, "key LED order");
static_assert(kRingCount <= kMaxRingLeds, "ring LEDs");
static_assert(kCentreCount <= kMaxCentreLeds && kCentreLeds[0] == kLedEnter, "centre LEDs");
static_assert(kRingPlaces == 8, "ring places");
static_assert(kScoreCount >= kColumnValues, "the column shows every place");
static_assert(kWrongRgb.r == kWrongFullRgb.r * brightness::kActive / 255 &&
                  kWrongRgb.g == kWrongFullRgb.g * brightness::kActive / 255 &&
                  kWrongRgb.b == kWrongFullRgb.b * brightness::kActive / 255,
              "kWrongRgb is kWrongFullRgb at Aktiv");

// The zone gains the brightness model uses now, kLightZones order: kZoneGain
// of this build; the brightness test picture (USB `test light`) changes them
// until it ends.
struct ZoneGains {
    uint8_t v[kLightZones];
};
inline ZoneGains& zoneGains() {
    static ZoneGains g = {{kZoneGain[0], kZoneGain[1], kZoneGain[2], kZoneGain[3], kZoneGain[4]}};
    return g;
}
static_assert(kLightZones == 5, "zoneGains() lists every zone");

// The gain of chain LED `led` now.
inline uint8_t ledGain(uint16_t led) { return zoneGains().v[(uint8_t)lightZone(led)]; }

// The twin LED takes its original's colour; call once the frame is drawn,
// unless the frame drew every centre LED itself (GameRender.h, Farbkarussell).
template <typename Px>
inline void showTwin(const LedZones& z, Px* px) {
    if (z.twin != kNoLed) px[z.twin] = px[z.twinOf];
}

}  // namespace game
