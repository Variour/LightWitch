#pragma once
#include <stdint.h>

#include "GameConfig.h"
#include "GameTypes.h"

// Buzzer teilen (owner, 2026-12-21, docs/shared-buzzers.md): the option for
// more people than buzzers. While the bridge has it on, a player sets at the
// buzzer how many people share it (1-4), and in a choice, scale or votes
// round each of them answers in turn: answer, pass on. The ring splits into
// one part per person. Every other round takes the buzzer as one team.
//
// Each person is a player of their own: person 1 has the buzzer's number,
// persons 2-4 have the numbers personNumber() from kPersonBase + 1 on, so
// reports, echo and results work per person without a frame of their own.
namespace game {
namespace share {

static constexpr uint8_t kMaxPeople = 4;
// The numbers above this one are the persons 2-4 while the option is on.
static constexpr uint16_t kPersonBase = 500;
// The highest number of a buzzer that can be shared.
static constexpr uint16_t kMaxDevice = (kMaxNumber - kPersonBase) / (kMaxPeople - 1);

enum class Mode : uint8_t {
    Off = 0,
    On = 1,
    Ask = 2,  // on, and the players set the number of people at the buzzer
};
static constexpr uint8_t kModeCount = 3;

inline bool canShare(uint16_t n) { return n >= 1 && n <= kMaxDevice; }

// The player number of person 1-4 at buzzer n.
inline uint16_t personNumber(uint16_t n, uint8_t person) {
    if (person <= 1) return n;
    return (uint16_t)(kPersonBase + (n - 1) * (kMaxPeople - 1) + (person - 1));
}
// Whether number p can be a person 2-4, their buzzer and which one they are.
inline bool isPerson(uint16_t p) {
    return p > kPersonBase && p <= kPersonBase + kMaxDevice * (kMaxPeople - 1);
}
inline uint16_t deviceOf(uint16_t p) {
    return isPerson(p) ? (uint16_t)((p - kPersonBase - 1) / (kMaxPeople - 1) + 1) : p;
}
inline uint8_t personOf(uint16_t p) {
    return isPerson(p) ? (uint8_t)((p - kPersonBase - 1) % (kMaxPeople - 1) + 2) : 1;
}

// The rounds in which every person answers; tilt: a scale set by tilting.
inline bool perPerson(RoundType t, bool tilt) {
    return t == RoundType::Choice || t == RoundType::Votes || (t == RoundType::Scale && !tilt);
}

// QuizStatus header flags: bits 2-4, the people at the buzzer (1-4), 0 = not
// said: the option is off, not heard of yet, or the firmware is older.
static constexpr uint8_t kStatusPeopleShift = 2;
static constexpr uint8_t kStatusPeople = 7 << kStatusPeopleShift;
inline uint8_t peopleBits(uint8_t people) {
    return (uint8_t)((people << kStatusPeopleShift) & kStatusPeople);
}
inline uint8_t peopleOf(uint8_t headerFlags) {
    const uint8_t n = (uint8_t)((headerFlags & kStatusPeople) >> kStatusPeopleShift);
    return n <= kMaxPeople ? n : 0;
}

// The ring places (kRingPlaces, clockwise from the top) of person 1-4 with
// people sharing: two people take a side each, person 1 the right one, with
// the top and the bottom place dark between them; three and four take a
// quarter each, person 1 from the top to the upper right. Bit i = place i.
inline uint8_t ringPart(uint8_t people, uint8_t person) {
    if (person < 1 || person > people) return 0;
    if (people <= 1) return 0xFF;
    if (people == 2) return person == 1 ? 0x0E : 0xE0;
    return (uint8_t)(0x03 << (2 * (person - 1)));
}

// The colours of the persons on the ring, on the hub and on the console's
// screens: none of them is an answer colour. An anonymous round shows every
// part in white.
inline Rgb personRgb(uint8_t person) {
    switch (person) {
        case 1:
            return colorRgb(Color::Cyan);
        case 2:
            return colorRgb(Color::Magenta);
        case 3:
            return colorRgb(Color::White);
        default:
            return colorRgb(Color::Orange);
    }
}

// The same colours on a screen, 0xRRGGBB: the hub's and the console's marks
// of a person.
inline uint32_t personScreen(uint8_t person) {
    static constexpr uint32_t kCol[kMaxPeople] = {0x2fc6e0, 0xf062b8, 0xf4f6fb, 0xff9a3c};
    return kCol[person >= 1 && person <= kMaxPeople ? person - 1 : 0];
}

}  // namespace share
}  // namespace game
