#pragma once
#include <stdint.h>

// The brightness model of the Buzzerboard (owner, 2026-12-19, report
// "LED-Helligkeiten in LightWitch: Prüfung"): one place that turns a drawn
// colour into what an LED shows, for the session, the fleet's displays and
// the brightness test picture.
//
// Three layers:
// 1. Zone gain: how bright "100 %" looks differs per zone of a board (the
//    column behind light channels, the keys under their caps, the ring under
//    the big button). Each LED gets its zone's gain (255 = x1.0), set by eye
//    once per board revision (GameConfig.h, kZoneGain).
// 2. Four stages, the same in every zone: Aus, Grund (about 5 %), Aktiv
//    (about 30 %) and Highlight (full). A drawing names a stage by the
//    brightness of its colour: a colour at full strength scaled to kBase,
//    kActive or kHighlight. Pulses and waves run between two neighbouring
//    stages; "half as bright" is one stage lower.
// 3. The device brightness (level 0-255) moves Aktiv and Highlight in
//    proportion. Grund follows it up to kBaseKnee and its square root above
//    (owner, 2026-12-17), so it stays dark on a bright device. Every stage
//    keeps a floor per pixel, never per channel, so the stages stay apart
//    at the lowest brightness and a colour keeps its hue: Grund at least
//    half an LED step, Aktiv at least one step and twice Grund, Highlight
//    at least three steps and three times Aktiv.
//
// Values with 8 fractional bits (256 = one LED step) go to
// LedDriver::setPixelFine; the driver shows the fractions over time
// (TemporalDither.h). The driver's clamps (Dämmerstufe, saving) and its
// current cap stay on top.
namespace brightness {

// The stages, as the brightness of a drawn colour.
static constexpr uint8_t kOff = 0;
static constexpr uint8_t kBase = 13;        // Grund, about 5 %
static constexpr uint8_t kActive = 77;      // Aktiv, about 30 %
static constexpr uint8_t kHighlight = 255;  // Highlight, full

// Grund follows the device brightness up to kBaseKnee (4 %, the factory
// step) and its square root above: from 4 % to 100 % Highlight gets 25 times
// brighter, Grund 5 times.
static constexpr uint8_t kBaseKnee = 10;

// Floors, fine (256 = one LED step).
static constexpr uint32_t kBaseMin = 128;       // half a step
static constexpr uint32_t kActiveMin = 256;     // one step
static constexpr uint32_t kHighlightMin = 768;  // three steps
static constexpr uint32_t kFineMax = 65280;     // 255 steps

// The device brightness Grund uses at `level`.
inline uint8_t baseLevel(uint8_t level) {
    if (level <= kBaseKnee) return level;
    uint16_t x = (uint16_t)level * kBaseKnee;
    uint8_t r = kBaseKnee;
    while ((uint16_t)(r + 1) * (r + 1) <= x) r++;
    return r;
}

// Grund, Aktiv and Highlight of one zone at one device brightness, fine.
struct Ladder {
    uint32_t base = 0;
    uint32_t active = 0;
    uint32_t highlight = 0;
};

// The ladder at device brightness `level` in a zone with `gain` (255 = x1.0).
// Level 0 is dark.
inline Ladder ladder(uint8_t level, uint8_t gain) {
    Ladder l;
    if (level == 0) return l;
    uint32_t g = gain;
    l.highlight = (uint32_t)level * g * 256u / 255u;
    l.active = (uint32_t)kActive * level * g * 256u / (255u * 255u);
    l.base = (uint32_t)kBase * baseLevel(level) * g * 256u / (255u * 255u);
    if (l.base < kBaseMin) l.base = kBaseMin;
    if (l.active < kActiveMin) l.active = kActiveMin;
    if (l.active < 2 * l.base) l.active = 2 * l.base;
    if (l.highlight < kHighlightMin) l.highlight = kHighlightMin;
    if (l.highlight < 3 * l.active) l.highlight = 3 * l.active;
    if (l.highlight > kFineMax) l.highlight = kFineMax;
    if (l.active > l.highlight) l.active = l.highlight;
    if (l.base > l.active) l.base = l.active;
    return l;
}

// The fine value of a drawn brightness m (0-255): the stages at their
// ladder values, straight lines between them. Every lit pixel shows at
// least Grund's floor.
inline uint32_t shown(uint8_t m, const Ladder& l) {
    if (m == 0) return 0;
    uint32_t v;
    if (m <= kBase) {
        v = l.base * m / kBase;
    } else if (m <= kActive) {
        v = l.base + (l.active - l.base) * (uint32_t)(m - kBase) / (kActive - kBase);
    } else {
        v = l.active + (l.highlight - l.active) * (uint32_t)(m - kActive) / (kHighlight - kActive);
    }
    return v < kBaseMin ? kBaseMin : v;
}

// A drawn colour (r, g, b, its brightest channel the stage) as the fine
// values an LED shows, into out[3]: its brightest channel at shown(), the
// others in proportion, so the hue holds.
inline void fine(uint8_t r, uint8_t g, uint8_t b, const Ladder& l, uint16_t* out) {
    uint8_t m = r > g ? r : g;
    if (b > m) m = b;
    if (m == 0) {
        out[0] = out[1] = out[2] = 0;
        return;
    }
    uint32_t v = shown(m, l);
    out[0] = (uint16_t)(v * r / m);
    out[1] = (uint16_t)(v * g / m);
    out[2] = (uint16_t)(v * b / m);
}

// A fine colour drawn for the device brightness (the fleet's displays) in a
// zone with `gain` (255 = x1.0): scaled in proportion, a lit pixel at least
// Grund's floor, keeping its hue.
inline void gainFine(uint16_t& r, uint16_t& g, uint16_t& b, uint8_t gain) {
    if (gain == 255) return;
    uint32_t o = r > g ? r : g;
    if (b > o) o = b;
    if (o == 0) return;
    uint32_t m = o * gain / 255u;
    uint32_t low = o < kBaseMin ? o : kBaseMin;
    if (m < low) m = low;
    r = (uint16_t)((uint32_t)r * m / o);
    g = (uint16_t)((uint32_t)g * m / o);
    b = (uint16_t)((uint32_t)b * m / o);
}

}  // namespace brightness
