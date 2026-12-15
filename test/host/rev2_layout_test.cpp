// Host test: the rev 1 picture on the Buzzerboard rev 2 chain
// (led/Rev2Layout.h). Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/rev2_layout_test.cpp -o /tmp/r2t
//   /tmp/r2t
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/led/Rev2Layout.h"

using namespace game;
namespace r2 = led::rev2;

static constexpr uint16_t kFull = 65280;  // 255 as a fine value

static uint16_t in[kLedCount * 3];
static uint16_t out[r2::kWireLeds * 3];

static void setLed(uint8_t i, uint16_t r, uint16_t g, uint16_t b) {
    in[i * 3] = r;
    in[i * 3 + 1] = g;
    in[i * 3 + 2] = b;
}

static uint16_t red(uint8_t wire) { return out[wire * 3]; }

static void clear() { memset(in, 0, sizeof(in)); }

int main() {
    // One colour everywhere stays that colour on every chain LED.
    clear();
    for (uint8_t i = 0; i < kLedCount; i++) setLed(i, 1234, 40000, kFull);
    r2::map(in, out);
    for (uint8_t i = 0; i < r2::kWireLeds; i++) {
        assert(out[i * 3] == 1234);
        assert(out[i * 3 + 1] == 40000);
        assert(out[i * 3 + 2] == kFull);
    }

    // A column filled to n of 24 lights n/24 of the 21 chain LEDs, rounded
    // by the half-lit LED at the edge.
    for (uint8_t n = 0; n <= kScoreCount; n++) {
        clear();
        for (uint8_t i = 0; i < n; i++) setLed(kScoreFirst + i, kFull, 0, 0);
        r2::map(in, out);
        uint32_t sum = 0;
        for (uint8_t i = 0; i < r2::kWireColumn; i++) sum += red(i);
        uint32_t want = (uint32_t)kFull * n * r2::kWireColumn / kScoreCount;
        assert(sum + r2::kWireColumn >= want && sum <= want + r2::kWireColumn);
        // Below the edge full, above it dark.
        for (uint8_t i = 0; i < r2::kWireColumn; i++) {
            if ((uint32_t)(i + 1) * kScoreCount <= (uint32_t)n * r2::kWireColumn)
                assert(red(i) == kFull);
            if ((uint32_t)i * kScoreCount >= (uint32_t)n * r2::kWireColumn) assert(red(i) == 0);
        }
    }

    // The column keeps its direction: the bottom picture LED lights the
    // bottom chain LED, the top one the top chain LED.
    clear();
    setLed(kScoreFirst, kFull, 0, 0);
    r2::map(in, out);
    assert(red(0) > 0 && red(1) == 0);
    clear();
    setLed(kScoreFirst + kScoreCount - 1, kFull, 0, 0);
    r2::map(in, out);
    assert(red(r2::kWireColumn - 1) > 0 && red(r2::kWireColumn - 2) == 0);

    // Every picture column LED shows on at least one chain LED.
    for (uint8_t j = 0; j < kScoreCount; j++) {
        clear();
        setLed(kScoreFirst + j, kFull, 0, 0);
        r2::map(in, out);
        uint16_t most = 0;
        for (uint8_t i = 0; i < r2::kWireColumn; i++)
            if (red(i) > most) most = red(i);
        assert(most >= kFull / 2);
    }

    // Ring: corners as drawn, the LED between two corners their mean.
    clear();
    setLed(kRingLeds[0], 100, 0, 0);   // lower left
    setLed(kRingLeds[1], 300, 0, 0);   // upper left
    setLed(kRingLeds[2], 1000, 0, 0);  // upper right
    setLed(kRingLeds[3], 3000, 0, 0);  // lower right
    r2::map(in, out);
    const uint8_t f = r2::kWireRingFirst;
    assert(red(f + 0) == 100);   // lower left
    assert(red(f + 1) == 200);   // left
    assert(red(f + 2) == 300);   // upper left
    assert(red(f + 3) == 650);   // top
    assert(red(f + 4) == 1000);  // upper right
    assert(red(f + 5) == 2000);  // right
    assert(red(f + 6) == 3000);  // lower right
    assert(red(f + 7) == 1550);  // bottom

    // Status dot on ENTER's window, ENTER on both side LEDs, the other keys
    // on their own LED.
    clear();
    setLed(kStatusDot, 11, 0, 0);
    setLed(kLedEnter, 22, 0, 0);
    setLed(kLedUp, 33, 0, 0);
    setLed(kLedLeft, 44, 0, 0);
    setLed(kLedRight, 55, 0, 0);
    setLed(kLedDown, 66, 0, 0);
    r2::map(in, out);
    assert(red(r2::kWireEnterWindow) == 11);
    assert(red(r2::kWireEnterSide1) == 22 && red(r2::kWireEnterSide2) == 22);
    assert(red(r2::kWireUp) == 33);
    assert(red(r2::kWireLeft) == 44);
    assert(red(r2::kWireRight) == 55);
    assert(red(r2::kWireDown) == 66);
    for (uint8_t i = 0; i < r2::kWireColumn; i++) assert(red(i) == 0);

    printf("rev2_layout_test: ok\n");
    return 0;
}
