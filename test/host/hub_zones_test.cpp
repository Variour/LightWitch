// Host test: the hub's three zones (docs/hub.md "Zonen",
// src/display/HubZones.h):
// - Portrait: header 30, schmal Geräte 44, Jetzt 64, Ablauf 78, 2 px
//   between; groß Jetzt 324, Geräte 304, Ablauf 338; the zones fill the
//   screen to its last row.
// - Landscape (Ausrichtung Querformat, 480 x 320): schmal Geräte 40, Jetzt
//   56, Ablauf 66; groß Jetzt 180, Geräte 164, Ablauf 190.
// - A change glides: halfway between the two layouts, at its end the new one.
// - A swipe is 30 px sideways and more sideways than up or down; on a
//   sheet taller than the screen the same up or down.
// - The Zeitstrahl starts at the Jetzt-Marke with three past rounds; a
//   swipe moves it a page, older rounds lie left, later steps right; a
//   chosen step comes whole into view.
// - The round in Jetzt sits as a card on the Marke, between the past rounds
//   and the steps, and comes whole into view.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_zones_test.cpp -o /tmp/hzt && /tmp/hzt
#include <assert.h>
#include <stdio.h>

#include "../../src/display/HubZones.h"

using namespace display;

namespace {

void checkBoxes(Zone big, int16_t g, int16_t j, int16_t a, int16_t screenH = 480) {
    ZoneBox b[kZones];
    ZoneLayout::boxes(big, screenH, b);
    assert(b[0].y == 30 && b[0].h == g);
    assert(b[1].y == 30 + g + 2 && b[1].h == j);
    assert(b[2].y == 30 + g + 2 + j + 2 && b[2].h == a);
    assert(b[2].y + b[2].h == screenH);
}

}  // namespace

int main() {
    checkBoxes(Zone::Now, 44, 324, 78);
    checkBoxes(Zone::Devices, 304, 64, 78);
    checkBoxes(Zone::Flow, 44, 64, 338);
    // Querformat.
    checkBoxes(Zone::Now, 40, 180, 66, 320);
    checkBoxes(Zone::Devices, 164, 56, 66, 320);
    checkBoxes(Zone::Flow, 40, 56, 190, 320);

    // Gliding from Jetzt to Ablauf.
    ZoneBox m[kZones];
    ZoneLayout::morph(Zone::Now, Zone::Flow, 0, 480, m);
    assert(m[1].h == 324 && m[2].h == 78);
    ZoneLayout::morph(Zone::Now, Zone::Flow, 128, 480, m);
    assert(m[1].h == 194 && m[2].y == 272 && m[2].h == 208);
    assert(m[2].y + m[2].h == 480);
    ZoneLayout::morph(Zone::Now, Zone::Flow, 256, 480, m);
    assert(m[1].h == 64 && m[2].h == 338);
    assert(ZoneLayout::ease(0, 300) == 0);
    assert(ZoneLayout::ease(150, 300) > 128);  // eases out
    assert(ZoneLayout::ease(300, 300) == 256 && ZoneLayout::ease(900, 300) == 256);
    for (uint32_t t = 0; t < 300; t += 10)
        assert(ZoneLayout::ease(t, 300) <= ZoneLayout::ease(t + 10, 300));

    // Swipes.
    assert(swipeStep(-40, 5) == 1);
    assert(swipeStep(40, -10) == -1);
    assert(swipeStep(-29, 0) == 0);
    assert(swipeStep(-40, 30) == 0);  // too steep
    assert(swipeStep(-60, 30) == 1);
    // Up or down on a tall sheet: the finger up shows what lies below.
    assert(swipeStepV(5, -40) == 1);
    assert(swipeStepV(-10, 40) == -1);
    assert(swipeStepV(0, -29) == 0);
    assert(swipeStepV(30, -40) == 0);  // too sideways

    // Zeitstrahl, Ablauf groß: 2 past rounds, 8 steps.
    Timeline t;
    t.s = {36, 40, 160, 132, 8};
    t.viewW = 320;
    t.past = 2;
    t.next = 8;
    assert(t.marker() == 94 && t.nextX(0) == 108 && t.nextX(1) == 276);
    assert(t.anchor() == 0 && t.maxShift() == t.end() - 308);
    assert(t.page(0, 1) == 250 && t.page(0, -1) == 0 && t.page(900, 1) == t.maxShift());
    assert(t.dots() == 5 && t.dot(0) == 0 && t.dot(250) == 1 && t.dot(t.maxShift()) == 4);
    // A chosen step comes whole into view, wherever the strip stood.
    for (uint8_t j = 0; j < t.next; j++)
        for (int16_t sh = 0; sh <= t.maxShift(); sh += 50) {
            const int16_t x = (int16_t)(t.nextX(j) - t.keep(j, sh));
            assert(x >= 8 && x + t.nextWidth(j) <= 312);
        }
    assert(t.keep(0, 0) == 0);
    // The first step brings the Marke and its + along.
    t.plusW = 32;
    for (int16_t sh = 0; sh <= t.maxShift(); sh += 50) {
        const int16_t k = t.keep(0, sh);
        assert(t.marker() - k >= 8 && t.plusX() - 16 - k >= 0);
        assert(t.nextX(0) + t.nextWidth(0) - k <= 312);
    }
    t.plusW = 0;
    // 12 past rounds: the start shows three before the Marke; older ones
    // lie to the left.
    t.past = 12;
    t.next = 1;
    assert(t.anchor() == 9 * 40 && t.marker() - t.anchor() == 10 + 3 * 40 + 4);
    assert(t.maxShift() == t.anchor() && t.page(t.anchor(), -1) == 110);
    assert(t.page(110, -1) == 0 && t.dots() == 3);
    // Nothing to page.
    t.past = 0;
    t.next = 1;
    assert(t.maxShift() == 0 && t.dots() == 1 && t.page(0, 1) == 0);

    // A round in Jetzt: its card on the Marke, the steps after it.
    t.past = 2;
    t.next = 3;
    t.nowW = 150;
    assert(t.nowX() == 10 + 2 * 40 + 4 && t.marker() == t.nowX() + 75);
    assert(t.nextX(0) == t.nowX() + 150 + 8 + 4);
    assert(t.pastX(1) + 36 <= t.nowX());
    for (int16_t sh = 0; sh <= t.maxShift(); sh += 30) {
        const int16_t x = (int16_t)(t.nowX() - t.keepNow(sh));
        assert(x >= 8 && x + 150 <= 312);
    }
    t.nowW = 0;
    assert(t.marker() == 94 && t.nextX(0) == 108);
    // Rückgängig: a gap before step 1, the steps after it move on.
    const int16_t x1 = t.nextX(1), end0 = t.end();
    t.gapAt = 1;
    t.gapW = 96;
    assert(t.gapX() == x1 && t.nextX(0) == 108 && t.nextX(1) == x1 + 96 + 8);
    assert(t.end() == end0 + 96 + 8);
    for (int16_t sh = 0; sh <= t.maxShift(); sh += 40) {
        const int16_t x = (int16_t)(t.gapX() - t.keepGap(sh));
        assert(x >= 8 && x + 96 <= 312);
    }
    // After the last step.
    t.gapAt = 3;
    assert(t.gapX() == t.nextX(2) + t.nextWidth(2) + 8 && t.end() == t.gapX() + 96);
    t.gapAt = 0xFF;
    t.gapW = 0;

    printf("hub_zones_test: ok\n");
    return 0;
}
