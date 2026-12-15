#pragma once
#include <stdint.h>

#include "../game/GameConfig.h"

// The LED chain of Buzzerboard rev 2, fed from the rev 1 picture that every
// render path draws (game::kLedCount LEDs, GameConfig.h "LEDs"), so radio
// frames, the Buzzer API and the hub keep one picture for both revisions.
// Chain order from the board (buzzerboard 729aae0, hardware/gen/buzzer.py
// ROLES, positions in buzzerboard-rev2.kicad_pcb): LED1-21 the column, bottom
// to top like rev 1's; LED22-29 the ring around the buzzer, clockwise from
// the lower left (lower left, left, upper left, top, upper right, right,
// lower right, bottom); then UP, LEFT, ENTER (switch window, side 1, side 2),
// RIGHT, DOWN.
//
// - Column: 24 picture LEDs on 21. Each chain LED takes the mean of the
//   picture over its share of the column (8/7 of a picture LED), so a fill
//   lights the same share of the column.
// - Ring: the four corners as drawn, each LED between two corners their
//   mean.
// - Status dot: ENTER's switch window. ENTER's key light: its two side LEDs
//   (Timo, 2026-11-18).
// - UP, LEFT, RIGHT, DOWN: their window LED.
namespace led {
namespace rev2 {

static constexpr uint16_t kWireLeds = 36;
static constexpr uint8_t kWireColumn = 21;  // LED1-21
static constexpr uint8_t kWireRingFirst = 21;
static constexpr uint8_t kWireRingCount = 8;  // LED22-29
static constexpr uint8_t kWireUp = 29;
static constexpr uint8_t kWireLeft = 30;
static constexpr uint8_t kWireEnterWindow = 31;
static constexpr uint8_t kWireEnterSide1 = 32;
static constexpr uint8_t kWireEnterSide2 = 33;
static constexpr uint8_t kWireRight = 34;
static constexpr uint8_t kWireDown = 35;
static_assert(kWireRingFirst + kWireRingCount == kWireUp, "rev 2 chain order");
static_assert(kWireDown + 1 == kWireLeds, "rev 2 chain order");

inline void copyLed(const uint16_t* in, uint8_t from, uint16_t* out, uint8_t to) {
    for (uint8_t c = 0; c < 3; c++) out[to * 3 + c] = in[from * 3 + c];
}

inline void meanLed(const uint16_t* in, uint8_t a, uint8_t b, uint16_t* out, uint8_t to) {
    for (uint8_t c = 0; c < 3; c++)
        out[to * 3 + c] = (uint16_t)(((uint32_t)in[a * 3 + c] + in[b * 3 + c] + 1) / 2);
}

// One picture (game::kLedCount RGB triples of fine values, 8.8, Dither.h)
// as the chain shows it (kWireLeds triples).
inline void map(const uint16_t* in, uint16_t* out) {
    using namespace game;
    // Column, in units of 1/kWireColumn of a picture LED: chain LED i covers
    // [i * kScoreCount, (i + 1) * kScoreCount), picture LED j covers
    // [j * kWireColumn, (j + 1) * kWireColumn).
    for (uint8_t i = 0; i < kWireColumn; i++) {
        const uint32_t lo = (uint32_t)i * kScoreCount, hi = lo + kScoreCount;
        uint32_t acc[3] = {0, 0, 0};
        for (uint32_t j = lo / kWireColumn; j < kScoreCount && j * kWireColumn < hi; j++) {
            const uint32_t a = j * kWireColumn > lo ? j * kWireColumn : lo;
            const uint32_t b = (j + 1) * kWireColumn < hi ? (j + 1) * kWireColumn : hi;
            for (uint8_t c = 0; c < 3; c++) acc[c] += (b - a) * in[(kScoreFirst + j) * 3 + c];
        }
        for (uint8_t c = 0; c < 3; c++)
            out[i * 3 + c] = (uint16_t)((acc[c] + kScoreCount / 2) / kScoreCount);
    }
    // Ring: picture corners lower left, upper left, upper right, lower right.
    const uint8_t ll = kRingLeds[0], ul = kRingLeds[1], ur = kRingLeds[2], lr = kRingLeds[3];
    copyLed(in, ll, out, kWireRingFirst + 0);
    meanLed(in, ll, ul, out, kWireRingFirst + 1);  // left
    copyLed(in, ul, out, kWireRingFirst + 2);
    meanLed(in, ul, ur, out, kWireRingFirst + 3);  // top
    copyLed(in, ur, out, kWireRingFirst + 4);
    meanLed(in, ur, lr, out, kWireRingFirst + 5);  // right
    copyLed(in, lr, out, kWireRingFirst + 6);
    meanLed(in, lr, ll, out, kWireRingFirst + 7);  // bottom
    copyLed(in, kLedUp, out, kWireUp);
    copyLed(in, kLedLeft, out, kWireLeft);
    copyLed(in, kStatusDot, out, kWireEnterWindow);
    copyLed(in, kLedEnter, out, kWireEnterSide1);
    copyLed(in, kLedEnter, out, kWireEnterSide2);
    copyLed(in, kLedRight, out, kWireRight);
    copyLed(in, kLedDown, out, kWireDown);
}

}  // namespace rev2
}  // namespace led
