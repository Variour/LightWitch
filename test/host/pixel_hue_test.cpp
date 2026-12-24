// Host test: LEDs drawn in one colour show one colour, near the drawn hue,
// at every device brightness (led/TemporalDither.h onGridPixel(), the way of
// a session's picture to the LEDs: brightness::fine(), then
// LedDriver::setPixelHue(), then dither::temporal() per output frame).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/pixel_hue_test.cpp -o /tmp/pht
//   /tmp/pht
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../src/game/GameRender.h"
#include "../../src/led/Brightness.h"
#include "../../src/led/TemporalDither.h"

using namespace game;

namespace {

struct Seen {
    double r = 0, g = 0, b = 0;
    bool operator==(const Seen& o) const { return r == o.r && g == o.g && b == o.b; }
    double top() const { return fmax(r, fmax(g, b)); }
};

// What chain LED `led` shows on average for the drawn colour c at device
// brightness `level`, in LED steps.
Seen seen(uint16_t led, Rgb c, uint8_t level) {
    uint16_t q[3];
    brightness::fine(c.r, c.g, c.b, brightness::ladder(level, ledGain(led)), q);
    dither::onGridPixel(q[0], q[1], q[2]);
    double sum[3] = {};
    const int frames = 64;
    for (int k = 0; k < 3; k++) {
        uint8_t acc = dither::temporalStart(led);
        for (int f = 0; f < frames; f++) sum[k] += dither::temporal(q[k], led, acc);
    }
    return {sum[0] / frames, sum[1] / frames, sum[2] / frames};
}

// The largest error of a channel's share of the brightest channel.
double hueError(Rgb c, Seen s) {
    double top = fmax(c.r, fmax(c.g, c.b));
    return fmax(fabs(c.r / top - s.r / s.top()),
                fmax(fabs(c.g / top - s.g / s.top()), fabs(c.b / top - s.b / s.top())));
}

const uint8_t kLevels[] = {1, 2, 3, 5, 10, 20, 38, 64, 102, 128, 191, 255};

// Every colour of every scale at every stage: the whole column alike, near
// the hue.
void scales() {
    double worst = 0;
    for (uint8_t level : kLevels)
        for (uint8_t steps = 2; steps <= kColumnValues; steps++)
            for (uint8_t v = 0; v < steps; v++)
                for (uint8_t stage : {kLevelScale, kLevelBetween, kLevelSelect}) {
                    Rgb c = scaleRgb(scaleDefaultRgb(true, steps, v), stage);
                    Seen first = seen(kZones.columnLed(0, false), c, level);
                    assert(first.top() > 0);
                    for (uint8_t n = 1; n < kZones.columnCount; n++)
                        assert(seen(kZones.columnLed(n, false), c, level) == first);
                    worst = fmax(worst, hueError(c, first));
                }
    printf("  scale colours alike along the column, shares at most %.2f off\n", worst);
    assert(worst <= 0.35);
    // The dark scale stays dark: at most one LED step up to the factory
    // brightness, and the own value at least three times as bright.
    for (uint8_t level : kLevels)
        for (uint8_t v = 0; v < 10; v++) {
            Rgb c = rainbowRgb(v, 10);
            double base = seen(0, scaleRgb(c, kLevelScale), level).top();
            if (level <= brightness::kBaseKnee) assert(base <= 1.0);
            assert(seen(0, scaleRgb(c, kLevelSelect), level).top() >= 3 * base);
        }
    // The console's yellow is told apart from its red and its green.
    for (uint8_t level : kLevels) {
        Seen y = seen(0, scaleRgb(colorRgb(Color::Yellow), kLevelScale), level);
        assert(y.g > 0 && y.r > y.g && y.b == 0);
    }
}

// A wrong answer on the ring: red leads on every LED in every moment, green
// at most a third of it, no blue.
void wrong() {
    for (uint8_t level : kLevels)
        for (uint32_t t = 0; t < 2 * kWrongWaveMs; t += 20) {
            Rgb px[kLedCount];
            allOff(kZones, px);
            renderResultRing(RingResult::Wrong, t, px);
            for (uint8_t i = 0; i < kZones.ringCount; i++) {
                Seen s = seen(kZones.ring[i], px[kZones.ring[i]], level);
                assert(s.r > 0 && s.b == 0 && 3 * s.g <= s.r);
            }
        }
    printf("  a wrong answer stays orange red on every ring LED\n");
}

// The pixel lands on the output grid and stays lit; a fade rises with its
// value (one grid value of play for ties in the integer maths).
void grid() {
    srand(11);
    for (int n = 0; n < 4000; n++) {
        Rgb c{(uint8_t)(rand() % 256), (uint8_t)(rand() % 256), (uint8_t)(rand() % 256)};
        if (n % 3 == 0) c.b = 0;
        if (n % 5 == 0) c.r = 0;
        uint8_t m = c.r > c.g ? c.r : c.g;
        if (c.b > m) m = c.b;
        if (m == 0) continue;
        uint16_t last = 0;
        for (uint32_t v = 1; v <= 1200; v += 3) {
            uint16_t q[3] = {(uint16_t)(v * c.r / m), (uint16_t)(v * c.g / m),
                             (uint16_t)(v * c.b / m)};
            if (!q[0] && !q[1] && !q[2]) continue;
            dither::onGridPixel(q[0], q[1], q[2]);
            uint16_t top = 0;
            for (uint16_t x : q) {
                assert(dither::onGrid(x) == x);
                if (x > top) top = x;
            }
            assert(top >= 128);
            assert(top + (v > 256 ? 64 : 128) >= last);
            last = top;
        }
    }
    uint16_t r = 0, g = 0, b = 0;
    dither::onGridPixel(r, g, b);
    assert(r == 0 && g == 0 && b == 0);
    r = 65280, g = 65280, b = 65280;
    dither::onGridPixel(r, g, b);
    assert(r == 65280 && g == 65280 && b == 65280);
    printf("  pixels on the output grid, lit ones lit, a fade keeps its order\n");
}

}  // namespace

int main() {
    scales();
    wrong();
    grid();
    printf("pixel_hue_test: OK\n");
    return 0;
}
