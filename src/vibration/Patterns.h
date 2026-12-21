#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "../sound/Cues.h"

// What the vibration motor says (docs/vibration.md, "Muster"). Every pattern
// is a short list of pulses; a pulse's strength is a share of the level's
// voltage, strength 0 is a pause. The motor speaks only to the person
// holding the device, and only about that device: patterns follow the own
// input, the own turn and the own result, never what the whole room sees.
//
// Names and numbers are part of the USB link (`test vibration`): never
// renumber a pattern, only add new ones at the end. The lengths are first
// values for the coin motor LEADER LCM1027A2445F, to be tuned on the first
// rev 2 boards.
namespace vibration {

struct Pulse {
    uint8_t strength;  // 0-100 % of the level's voltage, 0 = pause
    uint16_t ms;
};

enum class Pattern : uint8_t {
    None = 0,
    Tap = 1,     // the own input went in: answer, taken back, help key, joined, switched on
    Double = 2,  // this device's turn (race, called on)
    Tick = 3,    // a countdown second while the own answer is still owed
    Right = 4,   // the own answer was right
    Winner = 5,  // fastest and right
    Wrong = 6,   // the own answer was wrong, soft on purpose
    Locate = 7,  // the hub shows the device (repeats while identify runs)
};
static constexpr uint8_t kPatternCount = 8;  // including None

// Precedence: a new pattern of the same or a higher rank cuts the running
// one, a lower one is dropped.
enum class Rank : uint8_t { Tick = 1, Input = 2, Result = 3, Locate = 4 };

static constexpr uint8_t kMaxPulses = 8;

// Levels (docs/vibration.md, "Stufen"): the motor voltage of a full pulse.
// The motor runs from 2.7 to 3.3 V (spec 2-2) and starts at 2.3 V at the
// latest (spec 4-4); Leicht sits just below its range and above the start.
static constexpr uint8_t kLevelOff = 0;
static constexpr uint8_t kLevelMax = 3;
static constexpr uint8_t kLevelDefault = 2;
inline uint16_t levelMv(uint8_t level) {
    static const uint16_t kMv[kLevelMax + 1] = {0, 2400, 3000, 3300};
    return level <= kLevelMax ? kMv[level] : 0;
}

// Limits of the voltage on the motor.
static constexpr uint16_t kMaxMv = 3300;     // top of the motor's range
static constexpr uint16_t kStartMv = 2300;   // the motor starts from rest at this voltage
static constexpr uint16_t kMinRunMv = 1800;  // a soft pulse keeps a running motor turning
// A pulse from rest starts with a kick: kKickPct of its voltage for kKickMs,
// at least kStartMv, at most kMaxMv.
static constexpr uint16_t kKickMs = 20;
static constexpr uint16_t kKickPct = 130;

namespace detail {
constexpr Pulse on(uint16_t ms, uint8_t strength = 100) { return Pulse{strength, ms}; }
constexpr Pulse pause(uint16_t ms) { return Pulse{0, ms}; }

constexpr Pulse kTap[] = {on(40)};
constexpr Pulse kDouble[] = {on(40), pause(90), on(40)};
constexpr Pulse kTick[] = {on(25, 70)};
constexpr Pulse kRight[] = {on(50), pause(70), on(150)};
constexpr Pulse kWinner[] = {on(50), pause(60), on(50), pause(60), on(250)};
constexpr Pulse kWrong[] = {on(250, 70)};
constexpr Pulse kLocate[] = {on(300), pause(200), on(300), pause(1200)};
}  // namespace detail

struct PatternDef {
    const char* name;  // as in the USB link (`test vibration` field pattern)
    const Pulse* pulses;
    uint8_t count;
    Rank rank;
    bool loops;  // repeats until stopped (Locate)
};

#define LW_PATTERN(name, arr, rank, loops) \
    PatternDef { name, arr, (uint8_t)(sizeof(arr) / sizeof(arr[0])), rank, loops }

// Indexed by Pattern; [0] = None.
inline const PatternDef& patternDef(Pattern p) {
    using namespace detail;
    static const PatternDef kDefs[kPatternCount] = {
        PatternDef{"none", nullptr, 0, Rank::Tick, false},
        LW_PATTERN("tap", kTap, Rank::Input, false),
        LW_PATTERN("double", kDouble, Rank::Input, false),
        LW_PATTERN("tick", kTick, Rank::Tick, false),
        LW_PATTERN("right", kRight, Rank::Result, false),
        LW_PATTERN("winner", kWinner, Rank::Result, false),
        LW_PATTERN("wrong", kWrong, Rank::Result, false),
        LW_PATTERN("locate", kLocate, Rank::Locate, true),
    };
    uint8_t i = (uint8_t)p;
    return kDefs[i < kPatternCount ? i : 0];
}

#undef LW_PATTERN

inline bool validPattern(uint8_t n) { return n >= 1 && n < kPatternCount; }

// The pattern with this name, 0 = none.
inline uint8_t patternByName(const char* name) {
    if (!name) return 0;
    for (uint8_t p = 1; p < kPatternCount; p++)
        if (strcmp(name, patternDef((Pattern)p).name) == 0) return p;
    return 0;
}

// Total length of a list of pulses in ms.
inline uint32_t pulsesMs(const Pulse* p, uint8_t n) {
    uint32_t ms = 0;
    for (uint8_t i = 0; i < n; i++) ms += p[i].ms;
    return ms;
}

// The pattern a cue of the device's own game becomes (docs/vibration.md,
// "Anlässe"); None for the cues the room shares (round open and closed,
// left), for a hold that runs and for the beat and its ratings in direct
// mode.
inline Pattern fromCue(sound::Cue c) {
    switch (c) {
        case sound::Cue::Lock:
        case sound::Cue::Unlock:
        case sound::Cue::Join:
        case sound::Cue::Done:
            return Pattern::Tap;
        case sound::Cue::Buzz:
            return Pattern::Double;
        case sound::Cue::Tick:
            return Pattern::Tick;
        case sound::Cue::Right:
            return Pattern::Right;
        case sound::Cue::Winner:
            return Pattern::Winner;
        case sound::Cue::Wrong:
            return Pattern::Wrong;
        default:
            return Pattern::None;
    }
}

}  // namespace vibration
