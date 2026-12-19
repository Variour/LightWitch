#pragma once
#include <stdint.h>
#include <string.h>

#include "../update/Version.h"

// Boards, capability words and the identity a device reports
// (docs/compatibility.md, "Boards" and "Capability words"). Plain C++, no
// Arduino: the bridge, the hub and the host tests use it too.
namespace caps {

// Board ids, the byte on the radio.
static constexpr uint8_t kBoardUnknown = 0;
static constexpr uint8_t kBoardBuzzerRev1 = 1;
static constexpr uint8_t kBoardBuzzerRev2 = 2;
static constexpr uint8_t kBoardHubC5 = 3;
static constexpr uint8_t kBoardHubS3 = 4;
static constexpr uint8_t kBoardCount = 5;

inline const char* boardName(uint8_t id) {
    static const char* const kNames[kBoardCount] = {
        "unknown", "buzzerboard-rev1", "buzzerboard-rev2", "hub-c5-lcd35", "hub-s3-lcd35"};
    return id < kBoardCount ? kNames[id] : kNames[0];
}

// Capability bits.
static constexpr uint32_t kKeys = 1u << 0;
static constexpr uint32_t kBuzz = 1u << 1;
static constexpr uint32_t kSide = 1u << 2;
static constexpr uint32_t kHall = 1u << 3;
static constexpr uint32_t kTilt = 1u << 4;
static constexpr uint32_t kRing = 1u << 5;
static constexpr uint32_t kColumn = 1u << 6;
static constexpr uint32_t kDot = 1u << 7;
static constexpr uint32_t kDisplay = 1u << 8;
static constexpr uint32_t kTouch = 1u << 9;
static constexpr uint32_t kSound = 1u << 10;
static constexpr uint32_t kBattery = 1u << 11;
static constexpr uint32_t kVibration = 1u << 12;
static constexpr uint32_t kMotor = 1u << 13;
// The device marks a problem or calls for help (owner, 2026-12-15, #603):
// R1 on rev 2, Up + Down held on rev 1.
static constexpr uint32_t kHelp = 1u << 14;
// The device shows several right answers of a choice (owner, 2026-12-19,
// QuizState kState2Multi); a device without it reads one right answer.
static constexpr uint32_t kMulti = 1u << 15;
// The device plays Stimmen verteilen (owner, 2026-12-19, RoundType::Votes);
// a device without it sits the round out.
static constexpr uint32_t kVotes = 1u << 16;
static constexpr uint8_t kWordCount = 17;

inline const char* word(uint8_t bit) {
    static const char* const kWords[kWordCount] = {
        "keys",  "buzz",  "side",    "hall",      "tilt",  "ring", "column", "dot",  "display",
        "touch", "sound", "battery", "vibration", "motor", "help", "multi",  "votes"};
    return bit < kWordCount ? kWords[bit] : nullptr;
}

// The bit of a word, -1 for an unknown word.
inline int bitOf(const char* w) {
    for (uint8_t i = 0; i < kWordCount; i++)
        if (strcmp(word(i), w) == 0) return i;
    return -1;
}

// Equipment of one device (docs/protocol.md, "Capabilities and equipment").
struct Equipment {
    bool side = false;  // rev 1: side keys fitted
};

// Equipment entries of the fleet op `equip` (arg).
static constexpr uint8_t kEquipSide = 1;

// The capabilities of a board with this equipment. touch: the hub's touch
// chip answered.
inline uint32_t maskFor(uint8_t board, const Equipment& e, bool touch) {
    const uint32_t buzzer =
        kKeys | kBuzz | kTilt | kRing | kColumn | kDot | kBattery | kHelp | kMulti | kVotes;
    switch (board) {
        case kBoardBuzzerRev1:
            return buzzer | (e.side ? kSide : 0);
        case kBoardBuzzerRev2:
            return buzzer | kSide | kHall | kSound;
        case kBoardHubC5:
            return kDisplay | (touch ? kTouch : 0);
        case kBoardHubS3:
            return kDisplay | (touch ? kTouch : 0) | kBattery;
        default:
            return 0;
    }
}

// What a device reports about itself: firmware version, board and
// capabilities. All zero = not heard yet.
struct __attribute__((packed)) Ident {
    fwver::Version fw;
    uint8_t board;
    uint32_t caps;
};
static_assert(sizeof(Ident) == 15, "caps::Ident layout");

inline bool known(const Ident& i) {
    static const Ident zero{};
    return memcmp(&i, &zero, sizeof(i)) != 0;
}

// A device that reported its capabilities without cap (an older firmware).
inline bool lacks(const Ident& i, uint32_t cap) { return known(i) && !(i.caps & cap); }

}  // namespace caps
