#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "../sound/Cues.h"
#include "Coil.h"

// What the vibration motor says (docs/vibration.md, "Patterns"). Every
// pattern is a short list of pulses, strength 0 is a pause. A pulse from rest
// starts with a kick at kMaxMv for the level's kick time and then holds the
// level's voltage; its strength scales both. A pulse of length kKick lasts as
// long as its kick. A pulse on coil A plays there only on a device with two
// motors; with one, every pulse plays on coil B, at the same moments. The
// motor speaks only to the person holding the device,
// and only about that device: patterns follow the own input, the own turn
// and the own result, never what the whole room sees.
//
// Names and numbers are part of the USB link (`test vibration`): never
// renumber a pattern, only add new ones at the end. Levels, kick and lengths
// come from a sweep by feel on the first rev 2 board with the coin motor
// LEADER LCM1027A2445F held by hand (docs/vibration.md, "Levels"); check
// them with the motor glued in place.
namespace vibration {

struct Pulse {
    uint8_t strength;  // 0-100 % of the level's kick time and voltage, 0 = pause
    uint16_t ms;       // kKick: as long as the kick
    Coil coil;         // the motor: B, or A on a device with two motors
    bool flip;         // starts with the coil's polarity reversed: a brake

    constexpr Pulse(uint8_t s = 0, uint16_t m = 0, Coil c = Coil::B, bool f = false)
        : strength(s), ms(m), coil(c), flip(f) {}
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

// Limits of the voltage on the motor.
static constexpr uint16_t kMaxMv = 3300;     // top of the motor's range, the kick
static constexpr uint16_t kMinRunMv = 1200;  // still felt after a kick
// The length of a pulse that lasts as long as its kick.
static constexpr uint16_t kKick = 0;

// Levels (docs/vibration.md, "Levels"): how long a pulse from rest kicks at
// kMaxMv, and the voltage it holds after the kick.
static constexpr uint8_t kLevelOff = 0;
static constexpr uint8_t kLevelMax = 3;
static constexpr uint8_t kLevelDefault = 2;
inline uint16_t kickMs(uint8_t level) {
    static const uint16_t kMs[kLevelMax + 1] = {0, 80, 120, 200};
    return level <= kLevelMax ? kMs[level] : 0;
}
inline uint16_t levelMv(uint8_t level) {
    static const uint16_t kMv[kLevelMax + 1] = {0, 1500, 2100, 3300};
    return level <= kLevelMax ? kMv[level] : 0;
}

// The kick of a pulse of this strength: the level's kick time ms scaled.
inline uint16_t kickLen(uint16_t ms, uint8_t strength) {
    return (uint16_t)((uint32_t)ms * strength / 100);
}

namespace detail {
constexpr Pulse on(uint16_t ms, uint8_t strength = 100) { return Pulse{strength, ms}; }
constexpr Pulse kick(uint8_t strength = 100) { return Pulse{strength, kKick}; }
constexpr Pulse pause(uint16_t ms) { return Pulse{0, ms}; }
// The pulse on the second motor (coil A).
constexpr Pulse onA(Pulse p) { return Pulse{p.strength, p.ms, Coil::A}; }

// Patterns of several pulses alternate: B, then A (then B again).
constexpr Pulse kTap[] = {kick()};
constexpr Pulse kDouble[] = {kick(), pause(150), onA(kick())};
constexpr Pulse kTick[] = {kick(70)};
constexpr Pulse kRight[] = {kick(), pause(150), onA(on(300))};
constexpr Pulse kWinner[] = {kick(), pause(150), onA(kick()), pause(150), on(400)};
constexpr Pulse kWrong[] = {on(300, 70)};
constexpr Pulse kLocate[] = {on(300), pause(200), onA(on(300)), pause(1200)};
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

// A pulse with its length at a level: one of length kKick lasts its kick,
// at least 1 ms.
inline Pulse pulseAt(const Pulse& p, uint8_t level) {
    if (p.strength == 0 || p.ms != kKick) return p;
    uint16_t ms = kickLen(kickMs(level), p.strength);
    return Pulse{p.strength, (uint16_t)(ms ? ms : 1), p.coil, p.flip};
}

// How long a pattern plays at a level, a looping one one round.
inline uint32_t patternMs(Pattern pat, uint8_t level) {
    const PatternDef& d = patternDef(pat);
    uint32_t ms = 0;
    for (uint8_t i = 0; i < d.count; i++) ms += pulseAt(d.pulses[i], level).ms;
    return ms;
}

// The pattern a cue of the device's own game becomes (docs/vibration.md,
// "Events"); None for the cues the room shares (round open and closed,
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
