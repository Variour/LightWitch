// Host test: the battery level on the column (fleet/FleetRender.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/fleet_render_test.cpp -o /tmp/frt
//   /tmp/frt
#include <assert.h>
#include <stdio.h>

#include "../../src/fleet/FleetRender.h"

using game::Rgb;

// Along the level from LED1, red never rises, green never falls, blue stays 0.
static void checkOrder(const Rgb* px, uint8_t n, const char* what, int lvl) {
    for (uint8_t i = 1; i < n; i++) {
        Rgb a = px[fleet::columnLedFromLed1(i - 1)];
        Rgb b = px[fleet::columnLedFromLed1(i)];
        if (b.r > a.r || b.g < a.g || b.b != 0) {
            fprintf(stderr, "%s, level %d: LED %u (%u,%u,%u) after (%u,%u,%u)\n", what, lvl,
                    (unsigned)i + 1, b.r, b.g, b.b, a.r, a.g, a.b);
            assert(false);
        }
    }
}

int main() {
    Rgb px[game::kLedCount];

    // Every brightness, at rest: charging (glow at its low point), not
    // charging, full, switched off on USB.
    for (int lvl = 1; lvl <= 255; lvl++) {
        fleet::renderLevel(100, fleet::kFlowMinMa, 0, px, (uint8_t)lvl);
        checkOrder(px, game::kScoreCount, "charging", lvl);
        fleet::renderLevel(100, 0, 0, px, (uint8_t)lvl);
        checkOrder(px, game::kScoreCount, "level", lvl);
        fleet::ChargeView full;
        full.charge = fleet::Charge::Full;
        fleet::renderCharging(full, 0, px, (uint8_t)lvl);
        checkOrder(px, game::kScoreCount, "full", lvl);
    }
    fleet::renderOffLevel(100, false, 0, px);
    checkOrder(px, game::kScoreCount, "off", fleet::kOffLevel);

    // The glow starts and ends on the resting values and peaks at the glow
    // level.
    for (int lvl = 1; lvl <= 255; lvl++) {
        Rgb rest[game::kLedCount], peak[game::kLedCount];
        fleet::renderLevel(50, fleet::kFlowMinMa, 0, rest, (uint8_t)lvl);
        fleet::renderLevel(50, fleet::kFlowMinMa, fleet::kTipGlowMs / 2, peak, (uint8_t)lvl);
        uint8_t n = fleet::columnCount(50);
        uint8_t fill = fleet::chargeFillLevel((uint8_t)lvl);
        uint8_t glow = fleet::chargeGlowLevel((uint8_t)lvl);
        for (uint8_t i = 0; i < n; i++) {
            uint8_t led = fleet::columnLedFromLed1(i);
            Rgb r = fleet::columnColor(i, fill);
            assert(rest[led].r == r.r && rest[led].g == r.g && rest[led].b == r.b);
            Rgb p = i + fleet::kChargeGlowLeds >= n ? fleet::columnColor(i, glow) : r;
            assert(peak[led].r == p.r && peak[led].g == p.g && peak[led].b == p.b);
        }
    }

    printf("fleet render: ok\n");
    return 0;
}
