#pragma once
#include <math.h>
#include <stdint.h>

#include "GameConfig.h"
#include "GameTypes.h"
#include "LedZones.h"

// LED effect primitives on zones (docs/game-building-blocks.md, "LED
// output"): off, fill, bar, pulse, blink, run and timer. Plain C++, no
// driver access. Nothing blinks faster than 3 Hz, pulses are soft.
namespace game {

// ── Levels over time ─────────────────────────────────────────────────────────

// The one pulse shape of the firmware (owner, 2026-12-15: every pulse runs
// smooth): a raised cosine from 0 at the start of each period up to 1 in the
// middle and back, gentle at both ends.
inline float pulseWave(uint32_t now, uint32_t periodMs) {
    float x = (float)(now % periodMs) / (float)periodMs;
    return 0.5f - 0.5f * cosf(6.2831853f * x);
}

// pulseWave between lo and hi, one cycle per periodMs.
inline uint8_t softPulse(uint32_t now, uint32_t periodMs, uint8_t lo, uint8_t hi) {
    return (uint8_t)(lo + lroundf((float)(hi - lo) * pulseWave(now, periodMs)));
}

// softPulse between kLevelDimmed and kLevelBright, one cycle per kPulsePeriodMs.
inline uint8_t pulseLevel(uint32_t now) {
    return softPulse(now, kPulsePeriodMs, kLevelDimmed, kLevelBright);
}

// On for the first half of each kBlinkPeriodMs (1 Hz).
inline bool blinkOn(uint32_t now) { return now % kBlinkPeriodMs < kBlinkPeriodMs / 2; }

// a toward b by t/255.
inline Rgb blendRgb(Rgb a, Rgb b, uint8_t t) {
    return {(uint8_t)(a.r + ((int)b.r - a.r) * t / 255),
            (uint8_t)(a.g + ((int)b.g - a.g) * t / 255),
            (uint8_t)(a.b + ((int)b.b - a.b) * t / 255)};
}

// ── Zone effects ─────────────────────────────────────────────────────────────

// All LEDs of the chain off.
inline void allOff(const LedZones& z, Rgb* px) {
    for (uint16_t i = 0; i < z.count; i++) px[i] = Rgb{};
}

inline void fillRing(const LedZones& z, Rgb* px, Rgb c) {
    for (uint8_t i = 0; i < z.ringCount; i++) px[z.ring[i]] = c;
}

// ── Ring (GameConfig.h "LEDs": places and angles) ───────────────────────────

// The ring places in mask (bit k = place k) in c. An LED lights when one of
// its places does (rev 1: a corner for either of its two).
inline void ringPlaces(const LedZones& z, Rgb* px, uint8_t mask, Rgb c) {
    for (uint8_t k = 0; k < kRingPlaces; k++)
        if (mask & (1u << k)) px[z.ringPlaceLed(k)] = c;
}

// The first lit places clockwise from the top in c: the round's clock and
// the timer (SYSTEM.md v7; rev 1 thus lights ceil(lit / 2) corners).
inline void ringClock(const LedZones& z, Rgb* px, uint8_t lit, Rgb c) {
    ringPlaces(z, px, lit >= kRingPlaces ? 0xFF : (uint8_t)((1u << lit) - 1), c);
}

// Places of the clock for left of dur: ceil(kRingPlaces * left / dur). The
// hub draws its ring with the same count.
inline uint8_t ringClockPlaces(int32_t left, uint32_t dur) {
    if (dur == 0) return kRingPlaces;
    if (left <= 0) return 0;
    if ((uint32_t)left >= dur) return kRingPlaces;
    return (uint8_t)((kRingPlaces * (uint32_t)left + dur - 1) / dur);
}

// Adds a light at angle a (degrees clockwise from the top) to w, one share
// per ring LED: it spreads over the two LEDs around its angle and fades from
// one to the other, so it keeps its speed by angle on both boards (owner,
// 2026-11-14).
inline void ringShare(const LedZones& z, float a, float* w) {
    a = fmodf(a, 360.0f);
    if (a < 0.0f) a += 360.0f;
    for (uint8_t i = 0; i < z.ringCount; i++) {
        uint8_t j = (uint8_t)((i + 1) % z.ringCount);
        float from = (float)z.ringAngle[i];
        float span = fmodf((float)z.ringAngle[j] - from + 360.0f, 360.0f);
        float d = fmodf(a - from + 360.0f, 360.0f);
        if (d < span) {
            w[i] += 1.0f - d / span;
            w[j] += d / span;
            return;
        }
    }
}

// Wave (owner, 2026-11-14 "Welle"): the ring in base, heads brighter spots
// in peak evenly around it, the first at angle a.
inline void ringWave(const LedZones& z, Rgb* px, float a, uint8_t heads, Rgb base, Rgb peak) {
    float w[kMaxRingLeds] = {};
    for (uint8_t h = 0; h < heads; h++) ringShare(z, a + 360.0f * h / heads, w);
    for (uint8_t i = 0; i < z.ringCount; i++)
        px[z.ring[i]] = blendRgb(base, peak, (uint8_t)(255.0f * (w[i] < 1.0f ? w[i] : 1.0f)));
}

// ── Column ───────────────────────────────────────────────────────────────────

// The column LEDs [first, end) in reading direction that show one value.
struct ColumnSpan {
    uint8_t first;
    uint8_t end;
};

// LEDs of value v (0 = the first) of values values on a column of count LEDs
// (owner, 2026-11-14, "Werte verteilen"): every LED shows a value, the groups
// differ by at most one LED and the larger ones spread evenly. With
// zeroAlone (a scale from 0) the first value has the first LED to itself and
// the others share the rest. values <= count.
inline ColumnSpan columnGroup(uint8_t count, uint8_t values, bool zeroAlone, uint8_t v) {
    if (zeroAlone && values > 1) {
        if (v == 0) return {0, 1};
        ColumnSpan s =
            columnGroup((uint8_t)(count - 1), (uint8_t)(values - 1), false, (uint8_t)(v - 1));
        return {(uint8_t)(s.first + 1), (uint8_t)(s.end + 1)};
    }
    auto edge = [&](uint32_t k) { return (uint8_t)((2u * k * count + values) / (2u * values)); };
    return {edge(v), edge(v + 1u)};
}

// The value that column LED n shows (columnGroup()).
inline uint8_t columnValueAt(uint8_t count, uint8_t values, bool zeroAlone, uint8_t n) {
    for (uint8_t v = 0; v + 1 < values; v++)
        if (n < columnGroup(count, values, zeroAlone, v).end) return v;
    return values ? (uint8_t)(values - 1) : 0;
}

// The column LEDs of s in c, in reading direction.
inline void fillGroup(const LedZones& z, Rgb* px, ColumnSpan s, Rgb c, bool reversed) {
    for (uint8_t n = s.first; n < s.end && n < z.columnCount; n++) px[z.columnLed(n, reversed)] = c;
}

// Bar: the first count column LEDs in reading direction.
inline void fillColumn(const LedZones& z, Rgb* px, uint8_t count, Rgb c, bool reversed = false) {
    for (uint8_t i = 0; i < count && i < z.columnCount; i++) px[z.columnLed(i, reversed)] = c;
}

// Timer bar: lit column LEDs in reading direction, the last one partly lit
// by its fraction. Draws nothing for lit <= 0.
inline void columnLevel(const LedZones& z, Rgb* px, float lit, Rgb c, bool reversed) {
    for (uint8_t n = 0; n < z.columnCount; n++) {
        float on = lit - (float)n;
        if (on >= 1.0f)
            px[z.columnLed(n, reversed)] = c;
        else if (on > 0.0f)
            px[z.columnLed(n, reversed)] = scaleRgb(c, (uint8_t)(255.0f * on));
    }
}

// Head of a run: a head in colour head runs up the column in reading
// direction once per runMs, from 2 LEDs before the column to 2 past its end
// in 80 % of a run, over what the column shows. t is the time since the
// effect began.
inline void columnHead(const LedZones& z, Rgb* px, uint32_t t, uint32_t runMs, Rgb head,
                       bool reversed) {
    uint32_t run = t % runMs;
    uint32_t sweep = runMs * 4 / 5;
    if (run >= sweep) return;
    float pos = (float)run * (z.columnCount + 4) / (float)sweep - 2.0f;
    for (uint8_t n = 0; n < z.columnCount; n++) {
        float a = fabsf(pos - (float)n);
        Rgb& c = px[z.columnLed(n, reversed)];
        if (a < 2.5f) c = blendRgb(c, head, (uint8_t)(255.0f * (1.0f - a / 2.5f)));
    }
}

// Run: columnHead; behind the head the column takes trail. After the first
// run the whole column holds trail.
inline void columnRun(const LedZones& z, Rgb* px, uint32_t t, uint32_t runMs, Rgb trail, Rgb head,
                      bool reversed) {
    uint32_t run = t % runMs;
    uint32_t sweep = runMs * 4 / 5;
    float pos = run < sweep ? (float)run * (z.columnCount + 4) / (float)sweep - 2.0f : 100.0f;
    for (uint8_t n = 0; n < z.columnCount; n++)
        px[z.columnLed(n, reversed)] = pos - (float)n >= 0.0f || t >= runMs ? trail : Rgb{};
    columnHead(z, px, t, runMs, head, reversed);
}

}  // namespace game
