// Host test: the battery level, holds, the power key and pulses on the column
// (fleet/FleetRender.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/fleet_render_test.cpp -o /tmp/frt
//   /tmp/frt
#include <assert.h>
#include <stdio.h>

#include "../../src/fleet/FleetRender.h"
#include "../../src/power/PowerReport.h"

using fleet::RgbFine;

static bool same(RgbFine a, RgbFine b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

static bool onGrid(RgbFine c) {
    return dither::onGrid(c.r) == c.r && dither::onGrid(c.g) == c.g && dither::onGrid(c.b) == c.b;
}

// Along the level from LED1, red never rises, green never falls, blue stays
// 0, every channel sits on the output grid, LED1 shows at least
// kLevelMinSteps, and a full column shows at least 22 shades.
static void checkLevel(const RgbFine* px, uint8_t n, const char* what, int lvl) {
    RgbFine first = px[fleet::columnLedFromLed1(0)];
    if (first.r < fleet::kLevelMin) {
        fprintf(stderr, "%s, level %d: LED1 red %u\n", what, lvl, first.r);
        assert(false);
    }
    int shades = 1;
    for (uint8_t i = 0; i < n; i++) {
        RgbFine b = px[fleet::columnLedFromLed1(i)];
        if (!onGrid(b) || b.b != 0) {
            fprintf(stderr, "%s, level %d: LED %u (%u,%u,%u) off the grid\n", what, lvl,
                    (unsigned)i + 1, b.r, b.g, b.b);
            assert(false);
        }
        if (i == 0) continue;
        RgbFine a = px[fleet::columnLedFromLed1(i - 1)];
        if (b.r > a.r || b.g < a.g) {
            fprintf(stderr, "%s, level %d: LED %u (%u,%u,%u) after (%u,%u,%u)\n", what, lvl,
                    (unsigned)i + 1, b.r, b.g, b.b, a.r, a.g, a.b);
            assert(false);
        }
        if (!same(a, b)) shades++;
    }
    if (n == game::kScoreCount && shades < 22) {
        fprintf(stderr, "%s, level %d: %d shades\n", what, lvl, shades);
        assert(false);
    }
}

int main() {
    RgbFine px[game::kLedCount];

    // Every brightness, at rest: charging (glow at its low point), not
    // charging, full, switched off on USB.
    for (int lvl = 1; lvl <= 255; lvl++) {
        fleet::renderLevel(100, fleet::kFlowMinMa, 0, px, (uint8_t)lvl);
        checkLevel(px, game::kScoreCount, "charging", lvl);
        fleet::renderLevel(100, 0, 0, px, (uint8_t)lvl);
        checkLevel(px, game::kScoreCount, "level", lvl);
        assert(same(px[game::kStatusDot],
                    fleet::columnFine(game::kScoreCount - 1, fleet::barLevel((uint8_t)lvl))));
        fleet::ChargeView full;
        full.charge = fleet::Charge::Full;
        fleet::renderCharging(full, 0, px, (uint8_t)lvl);
        checkLevel(px, game::kScoreCount, "full", lvl);
    }
    fleet::renderOffLevel(100, false, 0, px);
    checkLevel(px, game::kScoreCount, "off", fleet::kOffLevel);

    // A part of the level shows the same colours as the full column.
    RgbFine whole[game::kLedCount];
    for (int lvl = 1; lvl <= 255; lvl++)
        for (uint8_t b = 1; b <= 100; b++) {
            fleet::renderLevel(100, 0, 0, whole, (uint8_t)lvl);
            fleet::renderLevel(b, 0, 0, px, (uint8_t)lvl);
            uint8_t n = fleet::columnCount(b);
            checkLevel(px, n, "part", lvl);
            for (uint8_t i = 0; i < game::kScoreCount; i++) {
                uint8_t led = fleet::columnLedFromLed1(i);
                assert(same(px[led], i < n ? whole[led] : RgbFine{}));
            }
        }

    // The glow starts and ends on the resting values, peaks at the glow
    // level and stays on the grid on its way.
    for (int lvl = 1; lvl <= 255; lvl++) {
        RgbFine rest[game::kLedCount], peak[game::kLedCount];
        fleet::renderLevel(50, fleet::kFlowMinMa, 0, rest, (uint8_t)lvl);
        fleet::renderLevel(50, fleet::kFlowMinMa, fleet::kTipGlowMs / 2, peak, (uint8_t)lvl);
        uint8_t n = fleet::columnCount(50);
        uint16_t fill = fleet::chargeFillLevel((uint8_t)lvl);
        uint16_t glow = fleet::chargeGlowLevel((uint8_t)lvl);
        assert(glow >= fill + 256);
        for (uint8_t i = 0; i < n; i++) {
            uint8_t led = fleet::columnLedFromLed1(i);
            RgbFine r = fleet::columnFine(i, fill);
            assert(same(rest[led], r));
            RgbFine p = i + fleet::kChargeGlowLeds >= n ? fleet::columnFine(i, glow) : r;
            assert(same(peak[led], p));
        }
        for (uint32_t t = 0; t < fleet::kTipGlowMs; t += 37) {
            fleet::renderLevel(50, fleet::kFlowMinMa, t, px, (uint8_t)lvl);
            for (uint8_t i = 0; i < n; i++) assert(onGrid(px[fleet::columnLedFromLed1(i)]));
        }
    }

    // Switched off and charging: the last LED glows a step or more above
    // the rest, on the grid.
    for (uint32_t t = 0; t < fleet::kTipGlowMs; t += 37) {
        fleet::renderOffLevel(50, fleet::kFlowMinMa, t, px);
        uint8_t n = fleet::columnCount(50);
        checkLevel(px, (uint8_t)(n - 1), "off charging", fleet::kOffLevel);
        assert(onGrid(px[fleet::columnLedFromLed1(n - 1)]));
    }
    assert(fleet::offTipLevel() >= fleet::offLevel() + 256);

    // One rule for charging: below kFlowMinMa (on the cable, full) neither
    // view glows; unknown current counts as not charging.
    assert(fleet::charging(fleet::kFlowMinMa) && !fleet::charging(fleet::kFlowMinMa - 1));
    assert(!fleet::charging(energy::kNoCurrent));
    {
        uint8_t n = fleet::columnCount(50);
        RgbFine still[game::kLedCount];
        fleet::renderOffLevel(50, fleet::kFlowMinMa - 1, 0, still);
        for (uint32_t t = 0; t < fleet::kTipGlowMs; t += 37) {
            fleet::renderOffLevel(50, fleet::kFlowMinMa - 1, t, px);
            for (uint8_t i = 0; i < n; i++) {
                uint8_t led = fleet::columnLedFromLed1(i);
                assert(same(px[led], still[led]));
            }
            fleet::renderLevel(50, fleet::kFlowMinMa - 1, t, px, 128);
            RgbFine first[game::kLedCount];
            fleet::renderLevel(50, fleet::kFlowMinMa - 1, 0, first, 128);
            for (uint8_t i = 0; i < n; i++) {
                uint8_t led = fleet::columnLedFromLed1(i);
                assert(same(px[led], first[led]));
            }
        }
    }

    // A hold fills the column from LED1 in proportion to the time held, full
    // at the end; nothing else lights.
    {
        const uint8_t lvl = 100;
        const uint16_t top = dither::fine(lvl);
        fleet::renderHold(0, 1000, lvl, px);
        for (uint16_t i = 0; i < game::kLedCount; i++) assert(same(px[i], RgbFine{}));
        fleet::renderHold(500, 1000, lvl, px);
        for (uint8_t i = 0; i < game::kScoreCount; i++) {
            RgbFine c = px[fleet::columnLedFromLed1(i)];
            assert(c.r == c.g && c.g == c.b);
            assert(c.r == (i < game::kScoreCount / 2 ? top : 0));
        }
        fleet::renderHold(1250, 1000, lvl, px);  // past the end: full
        for (uint8_t i = 0; i < game::kScoreCount; i++)
            assert(px[fleet::columnLedFromLed1(i)].r == top);
        assert(same(px[game::kStatusDot], RgbFine{}));
        // A part of an LED: 1/48 of the time lights half of LED1.
        fleet::renderHold(1000, 48000, lvl, px);
        assert(px[fleet::columnLedFromLed1(0)].r == top / 2);
        assert(px[fleet::columnLedFromLed1(1)].r == 0);
    }

    // The power key counts down: the whole column at first, shrinking from
    // both ends to the middle in proportion to the time held, mirrored around
    // the middle, dark at the end; nothing else lights.
    {
        const uint8_t lvl = 100;
        const uint16_t top = dither::fine(lvl);
        const uint8_t n = game::kScoreCount;
        fleet::renderPowerOff(0, 3000, lvl, px);
        for (uint8_t i = 0; i < n; i++) assert(px[fleet::columnLedFromLed1(i)].r == top);
        assert(same(px[game::kStatusDot], RgbFine{}));
        fleet::renderPowerOff(1500, 3000, lvl, px);  // the middle half
        uint32_t lit = 0;
        for (uint8_t i = 0; i < n; i++) {
            RgbFine c = px[fleet::columnLedFromLed1(i)];
            assert(c.r == c.g && c.g == c.b);
            lit += c.r;
            if (i < n / 4 || i >= n - n / 4) assert(c.r < top);
            if (i >= n / 4 + 1 && i < n - n / 4 - 1) assert(c.r == top);
        }
        assert(lit >= (uint32_t)top * n / 2 - top && lit <= (uint32_t)top * n / 2 + top);
        RgbFine prev[game::kLedCount];
        fleet::renderPowerOff(0, 3000, lvl, prev);
        for (uint32_t t = 10; t < 3000; t += 10) {
            fleet::renderPowerOff(t, 3000, lvl, px);
            for (uint8_t i = 0; i < n; i++) {
                RgbFine c = px[fleet::columnLedFromLed1(i)];
                assert(same(c, px[fleet::columnLedFromLed1((uint8_t)(n - 1 - i))]));
                assert(c.r <= prev[fleet::columnLedFromLed1(i)].r);
            }
            for (uint16_t i = 0; i < game::kLedCount; i++) prev[i] = px[i];
        }
        fleet::renderPowerOff(3000, 3000, lvl, px);
        for (uint16_t i = 0; i < game::kLedCount; i++) assert(same(px[i], RgbFine{}));
        fleet::renderPowerOff(5000, 3000, lvl, px);
        for (uint16_t i = 0; i < game::kLedCount; i++) assert(same(px[i], RgbFine{}));
    }

    // One pulse shape: game::softPulse and fleet::softPulse start at lo,
    // peak at half the period, mirror around it and ease in at both ends.
    {
        const uint32_t period = 1000;
        assert(game::softPulse(0, period, 10, 200) == 10);
        assert(game::softPulse(period / 2, period, 10, 200) == 200);
        assert(fleet::softPulse(0, period, 0, 256) == 0);
        assert(fleet::softPulse(period / 2, period, 0, 256) == 256);
        for (uint32_t t = 1; t < period / 2; t++)
            assert(game::softPulse(t, period, 0, 255) == game::softPulse(period - t, period, 0, 255));
        // Gentle at the ends: the first tenth rises less than a tenth of the way.
        assert(game::softPulse(period / 10, period, 0, 255) < 255 / 10);
        assert(fleet::slowPulse(0, period, 200) == 50);
        assert(fleet::slowPulse(period / 2, period, 200) == 200);
    }

    printf("fleet render: ok\n");
    return 0;
}
