#pragma once
#include <math.h>
#include <stdint.h>

// From a step's loudness (0-1000) and the device volume (0-10) to the pulse
// width of the piezo's drive (PiezoDriver.h).
//
// Each period, pin P is high for w ticks of 1024 from its start and pin N for
// w ticks from its middle. The piezo sees +3.3 V, 0, -3.3 V, 0: never a DC
// level. The fundamental's amplitude grows with sin(pi * w / 1024): 511 is
// the loudest (almost a full square wave across the piezo), 0 is silent.
//
// The piezo is much louder at its 4 kHz resonance than elsewhere: kEq lowers
// the pitches near it so that every cue sounds about as loud as the others.
// The table is an estimate from the Murata PKLCS1212E4001 curve; calibrate it
// on the first rev 2 device (docs/sound.md).
namespace sound {

static constexpr uint8_t kVolumeMax = 10;
// Owner, 2026-12-16: quieter by default (was 6).
static constexpr uint8_t kVolumeDefault = 2;
static constexpr uint16_t kPhaseTicks = 1024;  // one period at 10-bit resolution
static constexpr uint16_t kPhaseMax = 511;     // pulse width of the loudest sound

struct EqPoint {
    uint16_t hz;
    uint16_t permille;  // loudness kept at this pitch
};

static constexpr EqPoint kEq[] = {
    {1500, 1000}, {2000, 1000}, {2500, 891}, {3000, 708}, {3500, 596},
    {4000, 501},  {4500, 531},  {5000, 596}, {6000, 668}, {7000, 750},
};
static constexpr uint8_t kEqCount = sizeof(kEq) / sizeof(kEq[0]);

// The share (0-1000) kept at this pitch, linear between the table points.
inline uint16_t eqPermille(uint16_t hz) {
    if (hz <= kEq[0].hz) return kEq[0].permille;
    for (uint8_t i = 1; i < kEqCount; i++) {
        if (hz <= kEq[i].hz) {
            const EqPoint& a = kEq[i - 1];
            const EqPoint& b = kEq[i];
            int32_t d = (int32_t)b.permille - (int32_t)a.permille;
            return (uint16_t)((int32_t)a.permille +
                              d * (int32_t)(hz - a.hz) / (int32_t)(b.hz - a.hz));
        }
    }
    return kEq[kEqCount - 1].permille;
}

// The share (0-1000) of the full amplitude at a volume: 3 dB per step, 10 =
// full, 0 = silent.
inline uint16_t volumePermille(uint8_t volume) {
    static constexpr uint16_t kSteps[kVolumeMax + 1] = {0,   45,  63,  89,  126, 178,
                                                        251, 355, 501, 708, 1000};
    return kSteps[volume > kVolumeMax ? kVolumeMax : volume];
}

// Pulse width in ticks (0-kPhaseMax) for a pitch, a step loudness (0-1000)
// and the device volume (0-10). eq = false leaves out kEq (`test sound`,
// to measure the piezo's own curve).
inline uint16_t phaseTicks(uint16_t hz, uint16_t amp, uint8_t volume, bool eq = true) {
    if (hz == 0 || amp == 0 || volume == 0) return 0;
    uint32_t a = (uint32_t)amp * volumePermille(volume) / 1000;
    if (eq) a = a * eqPermille(hz) / 1000;
    if (a == 0) return 0;
    if (a >= 1000) return kPhaseMax;
    // sin(pi * t / 1024) = a / 1000
    float t = asinf((float)a / 1000.0f) * (float)kPhaseTicks / (float)M_PI;
    uint16_t ticks = (uint16_t)(t + 0.5f);
    if (ticks == 0) ticks = 1;
    return ticks > kPhaseMax ? kPhaseMax : ticks;
}

}  // namespace sound
