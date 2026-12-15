#pragma once
#include <stdint.h>

#include "GameTypes.h"

// The room colour (owner, 2026-12-10): every device that can bridge a
// session has one, from the factory out of its MAC and changeable at the
// hub. The bridge's invites carry it with the room tag; a device's invite
// ring pulses in it, a member shows it when it joins and on the centre key
// between rounds, and the hub and the console show it large. The room tag
// names the bridge device: a teacher device follows only the hub that made
// it the teacher. Plain C++.
namespace game {
namespace room {

// The colours, as game::Color values; a prime count spreads neighbouring
// MACs over different colours. White shows states and stays out.
static constexpr uint8_t kColors[] = {
    (uint8_t)Color::Cyan, (uint8_t)Color::Green,   (uint8_t)Color::Yellow, (uint8_t)Color::Orange,
    (uint8_t)Color::Red,  (uint8_t)Color::Magenta, (uint8_t)Color::Blue};
static constexpr uint8_t kCount = sizeof(kColors) / sizeof(kColors[0]);
// An invite without a colour (older bridges): the ring pulses blue as before.
static constexpr uint8_t kNone = 0;

inline bool valid(uint8_t c) {
    for (uint8_t k : kColors)
        if (k == c) return true;
    return false;
}

// The colour from the factory (owner, 2026-12-15): yellow, the colour of
// the standard session. A room of its own beside it ("Eigener Raum", a
// breakout) takes another one.
inline uint8_t factory() { return (uint8_t)Color::Yellow; }

// The session's name for people (owner, 2026-12-15): "Sitzung A" in the
// factory colour, a breakout B, C ... in the colours that follow it in the
// list (the picker's order); the session number stays internal.
inline char letter(uint8_t c) {
    uint8_t at = 0, from = 0;
    for (uint8_t i = 0; i < kCount; i++) {
        if (kColors[i] == c) at = i;
        if (kColors[i] == factory()) from = i;
    }
    if (!valid(c)) at = from;
    return (char)('A' + (at + kCount - from) % kCount);
}

// The room tag: the last two bytes of the MAC.
inline uint16_t tag(const uint8_t* mac) { return (uint16_t)(((uint16_t)mac[4] << 8) | mac[5]); }

// The colour after c in the list (the hub's picker), the first for an invalid c.
inline uint8_t next(uint8_t c) {
    for (uint8_t i = 0; i < kCount; i++)
        if (kColors[i] == c) return kColors[(i + 1) % kCount];
    return kColors[0];
}

// The colour the ring shows for c: blue without one.
inline Color shown(uint8_t c) { return valid(c) ? (Color)c : Color::Blue; }

// The colour's name on the hub's screen.
inline const char* name(uint8_t c) {
    switch ((Color)c) {
        case Color::Cyan:
            return "Türkis";
        case Color::Green:
            return "Grün";
        case Color::Yellow:
            return "Gelb";
        case Color::Orange:
            return "Orange";
        case Color::Red:
            return "Rot";
        case Color::Magenta:
            return "Pink";
        case Color::Blue:
            return "Blau";
        default:
            return "";
    }
}

// The colour's name in the Buzzer API (`color` of the session), nullptr for none.
inline const char* apiName(uint8_t c) {
    switch ((Color)c) {
        case Color::Cyan:
            return "turquoise";
        case Color::Green:
            return "green";
        case Color::Yellow:
            return "yellow";
        case Color::Orange:
            return "orange";
        case Color::Red:
            return "red";
        case Color::Magenta:
            return "pink";
        case Color::Blue:
            return "blue";
        default:
            return nullptr;
    }
}

// A colour on a screen, 0xRRGGBB (owner, 2026-12-15: one tone per colour):
// the hub draws rooms, answer keys and device marks in these tones.
static constexpr uint32_t kNoScreenRgb = 0x808080;
constexpr uint32_t screenRgb(uint8_t c) {
    switch ((Color)c) {
        case Color::Cyan:
            return 0x3FE0E8;
        case Color::Green:
            return 0x35D07F;
        case Color::Yellow:
            return 0xFFB000;
        case Color::Orange:
            return 0xFF8A2A;
        case Color::Red:
            return 0xFF5A52;
        case Color::Magenta:
            return 0xFF5FD2;
        case Color::Blue:
            return 0x4AA8FF;
        default:
            return kNoScreenRgb;
    }
}

}  // namespace room
}  // namespace game
