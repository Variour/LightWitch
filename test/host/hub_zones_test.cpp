// Host test: the hub's three zones (docs/hub.md "Zonen",
// src/display/HubZones.h):
// - Portrait: header 40, schmal Geräte 44, Jetzt 64, Ablauf 78, 2 px
//   between; groß Jetzt 314, Geräte 294, Ablauf 328; the zones fill the
//   screen to its last row.
// - A change glides: halfway between the two layouts, at its end the new one.
// - A swipe is 30 px sideways and more sideways than up or down.
// - The Zeitstrahl starts at the Jetzt-Marke with three past rounds; a
//   swipe moves it a page, older rounds lie left, later steps right; a
//   chosen step comes whole into view.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_zones_test.cpp -o /tmp/hzt && /tmp/hzt
#include <assert.h>
#include <stdio.h>

#include "../../src/display/HubZones.h"

using namespace display;

namespace {

void checkBoxes(Zone big, int16_t g, int16_t j, int16_t a) {
    ZoneBox b[kZones];
    ZoneLayout::boxes(big, 480, b);
    assert(b[0].y == 40 && b[0].h == g);
    assert(b[1].y == 40 + g + 2 && b[1].h == j);
    assert(b[2].y == 40 + g + 2 + j + 2 && b[2].h == a);
    assert(b[2].y + b[2].h == 480);
}

}  // namespace

int main() {
    checkBoxes(Zone::Now, 44, 314, 78);
    checkBoxes(Zone::Devices, 294, 64, 78);
    checkBoxes(Zone::Flow, 44, 64, 328);

    // Gliding from Jetzt to Ablauf.
    ZoneBox m[kZones];
    ZoneLayout::morph(Zone::Now, Zone::Flow, 0, 480, m);
    assert(m[1].h == 314 && m[2].h == 78);
    ZoneLayout::morph(Zone::Now, Zone::Flow, 128, 480, m);
    assert(m[1].h == 189 && m[2].y == 277 && m[2].h == 203);
    assert(m[2].y + m[2].h == 480);
    ZoneLayout::morph(Zone::Now, Zone::Flow, 256, 480, m);
    assert(m[1].h == 64 && m[2].h == 328);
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

    printf("hub_zones_test: ok\n");
    return 0;
}
