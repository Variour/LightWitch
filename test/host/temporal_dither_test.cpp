// Host test: temporal dithering, the hue-holding clamp and the current cap
// (led/TemporalDither.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/temporal_dither_test.cpp -o /tmp/tdt
//   /tmp/tdt
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "../../src/led/TemporalDither.h"

static constexpr uint16_t kLeds = 34;

// Frames of fine value v on LED i, from the LED's start value, after warm
// frames: the mean, and whether every frame shows whole or whole + 1 and the
// pattern repeats after 2^bits frames.
static double meanOf(uint16_t v, uint16_t i, int frames) {
    uint8_t acc = dither::temporalStart(i);
    uint8_t whole = (uint8_t)(v >> 8);
    int period = 1 << dither::temporalBits(v);
    uint8_t seen[64];
    long sum = 0;
    for (int f = 0; f < frames; f++) {
        uint8_t o = dither::temporal(v, i, acc);
        if (o != whole && !(whole < 255 && o == whole + 1)) {
            fprintf(stderr, "v %u LED %u: frame %d shows %u\n", v, i, f, o);
            assert(false);
        }
        if (f < 64) seen[f] = o;
        if (f >= period && f < 64 && seen[f] != seen[f - period]) {
            fprintf(stderr, "v %u LED %u: pattern longer than %d frames\n", v, i, period);
            assert(false);
        }
        sum += o;
    }
    return (double)sum / frames;
}

static void testMeans() {
    const int frames = 8 * 32;  // whole patterns at every resolution
    for (uint32_t v = 0; v <= 65280; v += 3) {
        double want = v / 256.0;
        double quantum = 1.0 / (1 << dither::temporalBits((uint16_t)v));
        double chain = 0;
        for (uint16_t i = 0; i < kLeds; i++) {
            double m = meanOf((uint16_t)v, i, frames);
            // Each LED shows the value rounded to its resolution.
            if (fabs(m - want) > quantum + 1e-9) {
                fprintf(stderr, "v %u LED %u: mean %.4f, want %.4f\n", v, i, m, want);
                assert(false);
            }
            chain += m;
        }
        chain /= kLeds;
        // Along the chain the rounding evens out (spatial thresholds).
        if (fabs(chain - want) > quantum / 4 + 1.0 / 256) {
            fprintf(stderr, "v %u: chain mean %.4f, want %.4f\n", v, chain, want);
            assert(false);
        }
    }
}

// A value on whole steps shows steadily.
static void testWholeSteady() {
    for (uint16_t w = 0; w <= 255; w++)
        for (uint16_t i = 0; i < kLeds; i++) {
            uint8_t acc = dither::temporalStart(i);
            for (int f = 0; f < 16; f++) assert(dither::temporal((uint16_t)(w << 8), i, acc) == w);
        }
}

// In a fade, each LED's mean never falls while the value rises.
static void testMonotonic() {
    for (uint16_t i = 0; i < kLeds; i++) {
        double last = -1;
        for (uint32_t v = 0; v <= 65280; v += 5) {
            double m = meanOf((uint16_t)v, i, 8 * 8);
            if (m + 1e-9 < last) {
                fprintf(stderr, "LED %u: mean falls to %.4f at v %u\n", i, m, v);
                assert(false);
            }
            last = m;
        }
    }
}

// Below step 1 an LED flickers at no less than half the frame rate.
static void testDarkPeriod() {
    for (uint16_t v = 1; v < 256; v++) assert(dither::temporalBits(v) == 1);
    for (uint16_t v = 256; v < 512; v++) assert(dither::temporalBits(v) == 2);
    for (uint32_t v = 512; v <= 65280; v++) assert(dither::temporalBits((uint16_t)v) == 3);
}

// A value on the output grid shows as it is on every LED, and the grid keeps
// the order of the values.
static void testOnGrid() {
    uint16_t last = 0;
    for (uint32_t v = 0; v <= 65280; v++) {
        uint16_t g = dither::onGrid((uint16_t)v);
        assert(dither::onGrid(g) == g);
        assert(g >= last);
        last = g;
        double quantum = 256.0 / (1 << dither::temporalBits((uint16_t)v));
        assert(fabs((double)g - (double)v) <= quantum / 2);
    }
    for (uint32_t v = 0; v <= 65280; v += 7) {
        uint16_t g = dither::onGrid((uint16_t)v);
        for (uint16_t i = 0; i < kLeds; i++) {
            double m = meanOf(g, i, 8 * 32);
            if (fabs(m - g / 256.0) > 1e-9) {
                fprintf(stderr, "grid value %u LED %u: mean %.4f\n", g, i, m);
                assert(false);
            }
        }
    }
}

static void testClampPixel() {
    // No clamp: unchanged.
    uint16_t r = 1000, g = 30000, b = 65280;
    dither::clampPixel(r, g, b, 255, 255);
    assert(r == 1000 && g == 30000 && b == 65280);
    // Dimmed mode (limit 1): the brightest channel at one step, the hue held.
    srand(7);
    for (int n = 0; n < 20000; n++) {
        uint16_t R = (uint16_t)(rand() % 65281), G = (uint16_t)(rand() % 65281),
                 B = (uint16_t)(rand() % 65281);
        uint8_t limit = (uint8_t)(1 + rand() % 255);
        uint8_t scale = (uint8_t)(rand() % 256);
        r = R, g = G, b = B;
        dither::clampPixel(r, g, b, scale, limit);
        uint32_t cap = (uint32_t)limit << 8;
        assert(r <= cap && g <= cap && b <= cap);
        double sR = (uint32_t)R * scale / 255, sG = (uint32_t)G * scale / 255,
               sB = (uint32_t)B * scale / 255;
        double top = fmax(sR, fmax(sG, sB));
        if (top <= cap) {
            assert(r == sR && g == sG && b == sB);
            continue;
        }
        double k = cap / top;
        assert(fabs(r - sR * k) < 1 && fabs(g - sG * k) < 1 && fabs(b - sB * k) < 1);
    }
    // A blue look at limit 1: blue one step, green keeps its share.
    r = 0, g = 80 << 8, b = 255 << 8;
    dither::clampPixel(r, g, b, 255, 1);
    assert(r == 0 && b == 256 && g == 80);
}

static void testCap() {
    uint16_t v[kLeds * 3];
    for (auto& x : v) x = 200 << 8;
    uint32_t sum = (uint32_t)kLeds * 3 * (200 << 8);
    assert(dither::capFrame(v, kLeds * 3, sum) == sum);
    assert(v[0] == 200 << 8);
    uint32_t budget = sum / 3;
    uint32_t shown = dither::capFrame(v, kLeds * 3, budget);
    assert(shown <= budget && shown + kLeds * 3 >= budget);
    for (auto x : v) assert(x == v[0]);
    assert(dither::capFrame(v, kLeds * 3, 0) == 0);
    for (auto x : v) assert(x == 0);
}

int main() {
    testDarkPeriod();
    testWholeSteady();
    testMeans();
    testMonotonic();
    testOnGrid();
    testClampPixel();
    testCap();
    printf("temporal_dither_test: ok\n");
    return 0;
}
