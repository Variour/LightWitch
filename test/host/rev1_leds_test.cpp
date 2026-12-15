// Host test: the LED picture of Buzzerboard rev 1 (GameConfig.h "LEDs") is
// the picture of rev 2 (rev2_leds_test.cpp) on rev 1's LEDs: the ring's 8
// places on its 4 corners, moving light by the corners' angles, the column's
// 21 places spread over its 24 LEDs.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/rev1_leds_test.cpp -o /tmp/r1 && /tmp/r1

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/fleet/FleetRender.h"
#include "../../src/game/GameRender.h"

using namespace game;

namespace {

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool dark(Rgb a) { return same(a, Rgb{}); }

void clear(Rgb* px) {
    for (uint16_t i = 0; i < kLedCount; i++) px[i] = Rgb{};
}

// Chain indices: corners LED25 lower left, LED26 upper left, LED27 upper
// right, LED28 lower right.
constexpr uint8_t kLL = 24, kUL = 25, kUR = 26, kLR = 27;

uint8_t brightest(const Rgb* px) {
    uint8_t best = kZones.ring[0];
    for (uint8_t i = 0; i < kZones.ringCount; i++) {
        const Rgb& c = px[kZones.ring[i]];
        const Rgb& b = px[best];
        if (c.r + c.g + c.b > b.r + b.g + b.b) best = kZones.ring[i];
    }
    return best;
}

// Each corner shows two places, clockwise from the upper right (SYSTEM.md v7).
void places() {
    static_assert(kLedCount == 34 && kScoreCount == 24 && kRingCount == 4, "rev 1 chain");
    const uint8_t want[8] = {kUR, kUR, kLR, kLR, kLL, kLL, kUL, kUL};
    for (uint8_t k = 0; k < 8; k++) assert(kZones.ringPlaceLed(k) == want[k]);
    assert(kZones.ringAngle[0] == 221 && kZones.ringAngle[1] == 326);
    assert(kZones.ringAngle[2] == 34 && kZones.ringAngle[3] == 139);
    printf("  each corner shows two of the 8 places\n");
}

// The clock: ceil(8 * left / duration) places, so ceil(4 * left / duration)
// corners from the upper right, as before.
void clock() {
    Rgb px[kLedCount];
    Rgb c{10, 20, 30};
    const uint8_t order[4] = {kUR, kLR, kLL, kUL};
    for (uint8_t lit = 0; lit <= 8; lit++) {
        clear(px);
        ringClock(kZones, px, lit, c);
        for (uint8_t i = 0; i < 4; i++) assert(same(px[order[i]], c) == (i < (lit + 1) / 2));
    }
    for (int32_t left = 1; left <= 1000; left += 7) {
        uint8_t corners = (uint8_t)((4 * left + 999) / 1000);
        assert((ringClockPlaces(left, 1000) + 1) / 2 == corners);
    }
    printf("  the clock lights ceil(4 * left / duration) corners\n");
}

// A mark: A on the upper right and lower left corner, B on the other two.
void mark() {
    Rgb px[kLedCount];
    clear(px);
    renderMark(3, kLevelBright, px);
    Rgb a = colorRgb(markColorA(3)), b = colorRgb(markColorB(3));
    assert(same(px[kUR], a) && same(px[kLL], a) && same(px[kUL], b) && same(px[kLR], b));
    printf("  a mark shows A and B in opposite corners\n");
}

// Moving light by angle: on a corner's angle that corner, halfway between
// two corners both at half.
void waves() {
    Rgb px[kLedCount];
    Rgb base{0, 10, 0}, peak{0, 210, 0};
    clear(px);
    ringWave(kZones, px, 34.0f, 1, base, peak);
    assert(same(px[kUR], peak) && same(px[kLR], base) && same(px[kUL], base));
    clear(px);
    ringWave(kZones, px, 86.5f, 1, base, peak);  // halfway from 34 to 139 degrees
    assert(px[kUR].g == px[kLR].g && px[kUR].g > 100 && px[kUR].g < 120);
    clear(px);
    ringWave(kZones, px, 0.0f, 1, base, peak);  // between upper left and upper right
    assert(px[kUL].g == px[kUR].g && same(px[kLL], base));

    // Right turns clockwise: from the upper right to the lower right.
    const uint32_t t0 = 2 * kRightWaveMs;
    clear(px);
    renderResultRing(RingResult::Right, t0 + kRightWaveMs * 34 / 360, px);
    assert(brightest(px) == kUR || brightest(px) == kLL);
    clear(px);
    renderResultRing(RingResult::Right, t0 + kRightWaveMs * 139 / 360, px);
    assert(brightest(px) == kLR || brightest(px) == kUL);
    // Wrong turns counterclockwise: from the upper left to the lower left.
    clear(px);
    renderResultRing(RingResult::Wrong, kWrongWaveMs + kWrongWaveMs * 34 / 360, px);
    assert(brightest(px) == kUL);
    clear(px);
    renderResultRing(RingResult::Wrong, kWrongWaveMs + kWrongWaveMs * 139 / 360, px);
    assert(brightest(px) == kLL);
    clear(px);
    renderResultRing(RingResult::None, kNoneWaveMs + kNoneWaveMs * 139 / 360, px);
    assert(brightest(px) == kLL);
    printf("  waves follow the corners' angles in the result's direction\n");
}

// The column's 21 places spread over 24 LEDs with the same rule as on rev 2.
void column() {
    for (uint8_t steps = 2; steps <= kZones.columnCount; steps++)
        for (bool zero : {false, true}) {
            uint8_t end = 0;
            for (uint8_t v = 0; v < steps; v++) {
                ColumnSpan g = scaleGroup(steps, zero, v);
                assert(g.first == end && g.end > g.first);
                end = g.end;
            }
            assert(end == 24);
        }
    // A scale 0-10: the 0 alone on LED1, 10 values on 23 LEDs.
    assert(scaleGroup(11, true, 0).end == 1);
    for (uint8_t v = 1; v < 11; v++) {
        ColumnSpan g = scaleGroup(11, true, v);
        assert(g.end - g.first == 2 || g.end - g.first == 3);
    }
    // The rainbow's 21 steps: groups of 1 and 2, every LED in a step.
    uint8_t doubles = 0;
    for (uint8_t v = 0; v < kRainbowSteps; v++) {
        ColumnSpan g = scaleGroup(kRainbowSteps, false, v);
        assert(g.end - g.first == 1 || g.end - g.first == 2);
        doubles += g.end - g.first == 2;
    }
    assert(doubles == 3);

    // Direct mode: place i on its group, the ring's places mean per corner.
    uint8_t d[kDirectPixels][3] = {};
    for (uint8_t i = 0; i < kDirectColumn; i++) d[i][0] = (uint8_t)(10 + i);
    d[kDirectColumn + 0][1] = 100;  // place 0 and 1: upper right
    d[kDirectColumn + 1][1] = 200;
    d[kDirectColumn + 4][1] = 60;  // place 4 alone: lower left
    Rgb px[kLedCount];
    clear(px);
    renderDirectColumn(&d[0][0], px);
    renderDirectRing(&d[kDirectColumn][0], px);
    assert(px[0].r == 10 && px[23].r == 30);
    for (uint8_t n = 1; n < 24; n++) assert(px[n].r == px[n - 1].r || px[n].r == px[n - 1].r + 1);
    assert(px[kUR].g == 150 && px[kLL].g == 30 && px[kLR].g == 0);
    printf("  21 places spread over the 24 column LEDs\n");
}

// The update chase turns once per 8 * kRingChaseMs over all 4 corners.
void fleetFrames() {
    Rgb px[kLedCount];
    bool seen[kLedCount] = {};
    for (uint32_t t = 0; t < 8 * fleet::kRingChaseMs; t += fleet::kRingChaseMs / 3) {
        fleet::renderUpdate(0, t, px, 255);
        for (uint8_t i = 24; i < 28; i++)
            if (!dark(px[i])) seen[i] = true;
        for (uint8_t i = 0; i < 24; i++) assert(dark(px[i]));
    }
    for (uint8_t i = 24; i < 28; i++) assert(seen[i]);
    printf("  the update chase runs over the corners\n");
}

}  // namespace

int main() {
    printf("rev1_leds_test\n");
    places();
    clock();
    mark();
    waves();
    column();
    fleetFrames();
    printf("ok\n");
    return 0;
}
