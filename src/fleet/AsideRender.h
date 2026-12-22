#pragma once
#include <stdint.h>

#include "../game/LedZones.h"
#include "AsideBuzzer.h"
#include "FleetRender.h"

// The light of a buzzer without a session (docs/room-games.md): Feedback,
// Finde deine Gruppe, Farben-Crash. Plain C++; lvl: the device's brightness.
namespace fleet {

static constexpr uint32_t kAsideBreathMs = 5000;  // the glow
static constexpr uint32_t kAsidePulseMs = 1200;   // set up, called, the last seconds
// Nobody near: the glow at this share of the brightness.
static constexpr uint8_t kAsideCalmPercent = 35;
// The Säule tells the three colours apart as well: LEDs for red, yellow, green.
static constexpr uint8_t kAsideFbBar[kAsideFbColors] = {
    game::kScoreCount / 3, game::kScoreCount * 2 / 3, game::kScoreCount};
static constexpr uint8_t kAsideGroupsMax = 6;

inline Rgb asideFbRgb(uint8_t c) {
    return game::colorRgb(c == (uint8_t)AsideFb::Red      ? game::Color::Red
                          : c == (uint8_t)AsideFb::Yellow ? game::Color::Yellow
                                                          : game::Color::Green);
}
inline Rgb asideMarkRgb(uint8_t i) {
    return game::colorRgb((game::Color)game::kMarkColors[i % sizeof(game::kMarkColors)]);
}
inline RgbFine asideAt(Rgb c, uint16_t fine) {
    return {dither::scale(c.r, fine), dither::scale(c.g, fine), dither::scale(c.b, fine)};
}

// The Säule in blocks from LED1 up: as many as the group's number.
inline void asideBlocks(uint8_t n, RgbFine c, RgbFine* px) {
    constexpr uint8_t step = game::kScoreCount / kAsideGroupsMax;
    for (uint8_t b = 0; b < n && b < kAsideGroupsMax; b++)
        for (uint8_t i = 0; i + 1 < step; i++) px[columnLedFromLed1((uint8_t)(b * step + i))] = c;
}

inline void renderAside(const AsideLook& l, uint32_t now, uint8_t lvl, RgbFine* px) {
    using W = AsideLook::What;
    const game::LedZones& z = game::kBuzzerboardZones;
    for (uint16_t i = 0; i < game::kLedCount; i++) px[i] = RgbFine{};
    const uint16_t full = dither::fine(lvl);
    auto ring = [&](RgbFine c) {
        for (uint8_t i = 0; i < z.ringCount; i++) px[z.ring[i]] = c;
    };
    auto column = [&](uint8_t n, RgbFine c) {
        for (uint8_t i = 0; i < n && i < game::kScoreCount; i++) px[columnLedFromLed1(i)] = c;
    };
    auto key = [&](game::Key k, RgbFine c) {
        if (z.keyLed(k) != game::kNoLed) px[z.keyLed(k)] = c;
    };
    // One buzzer for all three: each key in its colour.
    auto keys = [&](uint16_t v) {
        key(game::Key::Down, asideAt(asideFbRgb(0), v));
        key(game::Key::Left, asideAt(asideFbRgb(1), v));
        key(game::Key::Up, asideAt(asideFbRgb(2), v));
    };
    const Rgb white = game::colorRgb(game::Color::White);
    const uint16_t pulse = softPulse(now, kAsidePulseMs, (uint16_t)(full / 6), full);
    switch (l.what) {
        case W::None:
            return;
        case W::Pick:
            if (l.value == (uint8_t)AsideFb::Keys)
                keys(pulse);
            else
                ring(asideAt(asideFbRgb(l.value), pulse));
            return;
        case W::Glow: {
            const uint16_t top =
                l.calm ? (uint16_t)((uint32_t)full * kAsideCalmPercent / 100) : full;
            const uint16_t v =
                softPulse(now, kAsideBreathMs, (uint16_t)((uint32_t)top * 7 / 10), top);
            if (l.value == (uint8_t)AsideFb::Keys) {
                keys(v);
                ring(asideAt(white, (uint16_t)(v / 6)));
                return;
            }
            const RgbFine c = asideAt(asideFbRgb(l.value), v);
            ring(c);
            column(kAsideFbBar[l.value % kAsideFbColors], c);
            return;
        }
        case W::Thanks: {
            // The whole buzzer goes up in white, then stands in its colour.
            const RgbFine c = asideAt(asideFbRgb(l.value), full), w = asideAt(white, full);
            constexpr uint32_t kRise = 350;
            const uint32_t n = l.ms * game::kScoreCount / kRise;
            if (n < game::kScoreCount) {
                column((uint8_t)n, w);
                ring(w);
                return;
            }
            const uint32_t past = l.ms - kRise, rest = kAsideThanksMs - kRise;
            const uint16_t v =
                past < rest ? (uint16_t)(full - (uint32_t)full * 6 / 10 * past / rest) : full;
            column(game::kScoreCount, asideAt(asideFbRgb(l.value), v));
            ring(c);
            return;
        }
        case W::Call:
            ring(asideAt(white, pulse));
            return;
        case W::Group: {
            const RgbFine c = asideAt(asideMarkRgb((uint8_t)(l.value - 1)), full);
            ring(c);
            asideBlocks(l.value, c, px);
            return;
        }
        case W::Crash: {
            const RgbFine c = asideAt(asideMarkRgb(l.value), l.last ? pulse : full);
            ring(c);
            column(game::kScoreCount, c);
            return;
        }
        case W::Hit:
        case W::Over: {
            // All colours at once: run up the Säule, or stand and turn.
            for (uint8_t i = 0; i < game::kScoreCount; i++) {
                const uint8_t at = (uint8_t)((i / 3 + l.ms / 90) % sizeof(game::kMarkColors));
                px[columnLedFromLed1(i)] = asideAt(asideMarkRgb(at), full);
            }
            ring(asideAt(white, l.what == W::Hit ? full : pulse));
            return;
        }
    }
}

}  // namespace fleet
