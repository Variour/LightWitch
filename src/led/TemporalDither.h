#pragma once
#include <stddef.h>
#include <stdint.h>

#include "Dither.h"

// Temporal dithering for slow, dark animations (owner, 2026-12-09). A driver
// that sends its frame at a fixed rate (Ws2812bDriver::startTemporalDither,
// 200 Hz on the Buzzerboard) shows a fine channel value (8.8, Dither.h) as a
// pattern of the two neighbouring LED steps whose mean over a few frames is
// the value: a first-order sigma-delta, one error accumulator per channel.
// Every LED then fades in fractions of a step, where spatial dithering
// (Dither.h) only spreads whole steps along the chain.
//
// The fraction is first rounded to the resolution the step below carries
// without visible flicker at 200 Hz: halves below step 1, quarters from step
// 1, eighths from step 2 (simulated with an eye model, 2 % ripple; report
// "LED-Ansteuerung der Buzzer: weich im Dunkeln", 2026-12-09). The pattern
// repeats after at most 2, 4 or 8 frames. Each LED rounds the fraction to
// that resolution at its own spatial threshold, so a fade still moves the
// chain's mean in small steps between the coarse ones.
namespace dither {

// Bits of the fraction a fine value v shows over time.
inline uint8_t temporalBits(uint16_t v) {
    uint8_t whole = (uint8_t)(v >> 8);
    return whole == 0 ? 1 : whole == 1 ? 2 : 3;
}

// The fine value nearest v that temporal() shows as it is on every LED: a
// fraction at the resolution of temporalBits(). A picture drawn on these
// values keeps its order from LED to LED at every brightness.
inline uint16_t onGrid(uint16_t v) {
    uint32_t q = 1u << (8 - temporalBits(v));
    uint32_t r = ((uint32_t)v + q / 2) / q * q;
    return r > 65280u ? (uint16_t)65280u : (uint16_t)r;
}

// Below this a pixel's brightest channel is weighed against its hue
// (onGridPixel): two LED steps.
static constexpr uint16_t kHueTop = 512;
// The values of the output grid up to kHueTop.
static constexpr uint16_t kGridTops[] = {128, 256, 320, 384, 448, 512};
// How much a wrong hue counts against a wrong brightness in onGridPixel(): a
// channel off by half of the brightest one weighs as much as one LED step.
static constexpr uint32_t kHueWeight = 4;

// The colour nearest a pixel that temporal() shows as it is, the same on
// every LED: all three channels on the output grid, chosen together. Below
// two LED steps the grid holds few shares of a mixed colour (at half a step
// green next to red is all or nothing), so there the brightest channel moves
// up or down to a grid value whose neighbours fit the hue. LEDs drawn in one
// colour show one colour, and a lit pixel stays lit.
inline void onGridPixel(uint16_t& r, uint16_t& g, uint16_t& b) {
    const uint32_t v[3] = {r, g, b};
    uint32_t top = v[0] > v[1] ? v[0] : v[1];
    if (v[2] > top) top = v[2];
    if (top == 0) return;
    if (top >= kHueTop) {
        r = onGrid(r);
        g = onGrid(g);
        b = onGrid(b);
        return;
    }
    uint32_t best = UINT32_MAX;
    for (uint16_t t : kGridTops) {
        uint16_t q[3];
        uint32_t off = 0;  // the largest error of a channel's share of the brightest, 1/256
        for (uint8_t c = 0; c < 3; c++) {
            uint32_t want = (v[c] * t + top / 2) / top;
            q[c] = onGrid((uint16_t)want);
            uint32_t d = (q[c] > want ? q[c] - want : want - q[c]) * 256u / t;
            if (d > off) off = d;
        }
        uint32_t step = t > top ? t - top : top - t;
        uint32_t cost = kHueWeight * off * off + step * step;
        if (cost >= best) continue;
        best = cost;
        r = q[0];
        g = q[1];
        b = q[2];
    }
}

// Start value of the error accumulators of chain LED i: the spatial
// threshold, so LEDs with the same fraction take turns.
inline uint8_t temporalStart(uint16_t i) { return threshold(i); }

// One output frame of fine channel value v on chain LED i, with the
// channel's error accumulator acc: the LED's 0-255 for this frame.
inline uint8_t temporal(uint16_t v, uint16_t i, uint8_t& acc) {
    uint8_t whole = (uint8_t)(v >> 8);
    if (whole == 255) return 255;
    uint8_t bits = temporalBits(v);
    uint8_t q = (uint8_t)(8 - bits);
    uint8_t frac = (uint8_t)v;
    uint16_t quanta = frac >> q;
    if ((uint8_t)(frac << bits) > threshold(i)) quanta++;
    uint16_t sum = (uint16_t)(acc + (quanta << q));
    if (sum >= 256) {
        acc = (uint8_t)(sum - 256);
        return (uint8_t)(whole + 1);
    }
    acc = (uint8_t)sum;
    return whole;
}

// The hardware clamp on a fine pixel: scale (255 = x1.0) on every channel,
// then the whole pixel scaled down so its brightest channel stays within
// limit (0-255). The channels keep their ratio, so the hue holds at the
// lowest limits (dimmed mode, limit 1).
inline void clampPixel(uint16_t& r, uint16_t& g, uint16_t& b, uint8_t scale, uint8_t limit) {
    uint32_t R = (uint32_t)r * scale / 255;
    uint32_t G = (uint32_t)g * scale / 255;
    uint32_t B = (uint32_t)b * scale / 255;
    uint32_t top = R > G ? R : G;
    if (B > top) top = B;
    uint32_t cap = (uint32_t)limit << 8;
    if (top > cap) {
        R = R * cap / top;
        G = G * cap / top;
        B = B * cap / top;
    }
    r = (uint16_t)R;
    g = (uint16_t)G;
    b = (uint16_t)B;
}

// Scales the n fine channel values in v by one factor so their sum stays
// within budget (fine units, 256 per LED step). Returns the sum afterwards.
inline uint32_t capFrame(uint16_t* v, size_t n, uint32_t budget) {
    uint32_t sum = 0;
    for (size_t k = 0; k < n; k++) sum += v[k];
    if (sum <= budget) return sum;
    uint32_t f = (uint32_t)((uint64_t)budget * 65536u / sum);  // < 65536
    uint32_t shown = 0;
    for (size_t k = 0; k < n; k++) {
        v[k] = (uint16_t)(((uint32_t)v[k] * f) >> 16);
        shown += v[k];
    }
    return shown;
}

}  // namespace dither
