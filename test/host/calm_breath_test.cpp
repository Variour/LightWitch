// Host test: the calm idle breath (fleet/FleetRender.h, CalmBreath).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/calm_breath_test.cpp -o /tmp/cbt
//   /tmp/cbt
#include <assert.h>
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>

#include "../../src/fleet/FleetRender.h"

using game::Rgb;

static const Rgb kA{0, 48, 255};   // a device's colour at the column's ends
static const Rgb kB{0, 155, 255};  // and in its middle

static bool lit(const Rgb& c) { return c.r || c.g || c.b; }

// Lit column LEDs; every lit LED inside the column, a contiguous run around
// the middle.
static uint8_t litRun(const Rgb* px) {
    for (uint16_t i = 0; i < game::kLedCount; i++) {
        bool column = i >= game::kScoreFirst && i < game::kScoreFirst + game::kScoreCount;
        if (!column) assert(!lit(px[i]));
    }
    int first = -1, last = -1;
    for (uint8_t i = 0; i < game::kScoreCount; i++)
        if (lit(px[fleet::columnLedFromLed1(i)])) {
            if (first < 0) first = i;
            last = i;
        }
    if (first < 0) return 0;
    for (int i = first; i <= last; i++) assert(lit(px[fleet::columnLedFromLed1((uint8_t)i)]));
    // Centred: as many LEDs below the middle as above, give or take one.
    int below = 12 - first, above = last + 1 - 12;
    assert(abs(below - above) <= 1);
    return (uint8_t)(last - first + 1);
}

static uint32_t sumColumn(const Rgb* px) {
    uint32_t s = 0;
    for (uint8_t i = 0; i < game::kScoreCount; i++) {
        const Rgb& c = px[fleet::columnLedFromLed1(i)];
        s += c.r + c.g + c.b;
    }
    return s;
}

// Peak of a breath: the frame half a breath after its start.
static void peakFrame(uint8_t battery, uint8_t lvl, Rgb* px) {
    fleet::CalmBreath c;
    c.restart(1000, 42);
    c.frame(kA, kB, battery, lvl, 1000, px);
    c.frame(kA, kB, battery, lvl, 1000 + c.period() / 2, px);
}

int main() {
    Rgb px[game::kLedCount];
    const uint8_t steps[] = {3, 5, 10, 20, 38, 64, 102, 128, 191, 255};

    // Width follows the brightness: kCalmWidthMinLeds at the lowest step,
    // the whole column at 100 %, never narrower at a higher step.
    uint8_t prev = 0;
    for (uint8_t lvl : steps) {
        peakFrame(100, lvl, px);
        uint8_t n = litRun(px);
        assert(n >= prev);
        prev = n;
        if (lvl == steps[0]) assert(n >= fleet::kCalmWidthMinLeds && n <= fleet::kCalmWidthMinLeds + 2);
    }
    assert(prev == game::kScoreCount);

    // A full cell is brighter at its peak than an empty one, and breathes
    // faster.
    for (uint8_t lvl : steps) {
        Rgb full[game::kLedCount], empty[game::kLedCount];
        peakFrame(100, lvl, full);
        peakFrame(0, lvl, empty);
        assert(sumColumn(full) >= sumColumn(empty));
    }
    {
        fleet::CalmBreath full, empty;
        full.restart(0, 7);
        empty.restart(0, 7);
        full.frame(kA, kB, 100, 255, 0, px);
        empty.frame(kA, kB, 0, 255, 0, px);
        assert(full.period() < empty.period());
        uint32_t jitter = fleet::kCalmPeriodFullMs * fleet::kCalmJitterPercent / 100 + 1;
        assert(full.period() + jitter >= fleet::kCalmPeriodFullMs &&
               full.period() <= fleet::kCalmPeriodFullMs + jitter);
    }

    // At 4 % the darkest point of a breath stays at kCalmLowMinSteps in the
    // middle of the bar.
    {
        fleet::CalmBreath c;
        c.restart(0, 5);
        c.frame(kA, kB, 100, 10, 0, px);
        assert(px[fleet::columnLedFromLed1(11)].b >= fleet::kCalmLowMinSteps);
        assert(px[fleet::columnLedFromLed1(12)].b >= fleet::kCalmLowMinSteps);
    }

    // Colours stay between the device's two colours.
    {
        fleet::CalmBreath c;
        c.restart(0, 3);
        for (uint32_t t = 0; t < 60000; t += 10) {
            c.frame(kA, kB, 100, 255, t, px);
            for (uint8_t i = 0; i < game::kScoreCount; i++) {
                const Rgb& p = px[fleet::columnLedFromLed1(i)];
                if (!lit(p)) continue;
                assert(p.r == 0);
                // g / b within kA..kB, give or take one step of rounding.
                assert(p.g * 255 + 255 >= kA.g * p.b && p.g * 255 <= kB.g * p.b + 255);
            }
        }
    }

    // Smooth: from frame to frame (10 ms) no lit LED moves more than a few
    // steps, also when the battery changes. An LED switches on and off with
    // at least kCalmEdgeMinSteps, below kCalmSoftEdgeLevel at the bar's level.
    for (uint8_t lvl : {(uint8_t)10, (uint8_t)255}) {
        fleet::CalmBreath c;
        c.restart(0, 9);
        Rgb last[game::kLedCount];
        c.frame(kA, kB, 100, lvl, 0, last);
        for (uint32_t t = 10; t < 120000; t += 10) {
            uint8_t battery = t < 30000 ? 100 : t < 60000 ? 50 : t < 90000 ? 5 : fleet::kNoBattery;
            c.frame(kA, kB, battery, lvl, t, px);
            for (uint8_t i = 0; i < game::kScoreCount; i++) {
                uint8_t led = fleet::columnLedFromLed1(i);
                if (px[led].b) assert(px[led].b >= fleet::kCalmEdgeMinSteps);
                // Hard edges below kCalmSoftEdgeLevel: every lit LED at the
                // bar's level, at least the empty cell's peak.
                if (px[led].b && lvl < fleet::kCalmSoftEdgeLevel)
                    assert(px[led].b >= lvl * fleet::kCalmPeakEmptyPercent / 100);
                int d = abs((int)px[led].b - (int)last[led].b);
                if (px[led].b && last[led].b && d > 1 + lvl / 40) {
                    fprintf(stderr, "level %u, t %u, LED %u: %u -> %u\n", lvl, t, i + 1,
                            last[led].b, px[led].b);
                    assert(false);
                }
                last[led] = px[led];
            }
        }
    }

    // Two devices with other seeds do not show the same frames.
    {
        fleet::CalmBreath a, b;
        a.restart(0, 1);
        b.restart(0, 2);
        Rgb pa[game::kLedCount], pb[game::kLedCount];
        bool differ = false;
        for (uint32_t t = 0; t < 20000 && !differ; t += 10) {
            a.frame(kA, kB, 100, 255, t, pa);
            b.frame(kA, kB, 100, 255, t, pb);
            for (uint8_t i = 0; i < game::kLedCount; i++)
                if (pa[i].g != pb[i].g || pa[i].b != pb[i].b) differ = true;
        }
        assert(differ);
    }

    printf("calm breath: ok\n");
    return 0;
}
