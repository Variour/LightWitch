#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The built-in sound set of a device with a piezo sounder (Buzzerboard rev 2,
// docs/sound.md). Every cue is a short list of steps the firmware plays
// itself; the radio carries only the cue number or a few steps. Numbers and
// names are part of the USB link and the Buzzer API: never renumber a cue,
// only add new ones at the end.
//
// Pitches stay between about 1.5 and 6.3 kHz: the piezo is loud only around
// its 4 kHz resonance (Murata PKLCS1212E4001) and much quieter below 2 kHz.
// Note names: C7 2093, E7 2637, G7 3136, A7 3520, B7 3951, C8 4186, D8 4699,
// E8 5274, G8 6272 Hz.
namespace sound {

enum class StepKind : uint8_t {
    Tone = 0,   // square wave, hz gliding to toHz
    Noise = 1,  // random pitches around a centre gliding from hz to toHz
};
static constexpr uint8_t kStepKindCount = 2;

// One step of a sound, also the wire format of custom steps (QuizSoundMsg).
struct __attribute__((packed)) Step {
    uint16_t hz;      // start pitch, 0 = rest
    uint16_t toHz;    // end pitch of a glide, 0 = hz all through
    uint16_t ms;      // duration
    uint8_t level;    // 0-100 % of the device volume at the start
    uint8_t toLevel;  // 0-100 % at the end (fade); kSameLevel = level all through
    uint8_t kind;     // StepKind
};
static_assert(sizeof(Step) == 9, "Step layout");

static constexpr uint8_t kSameLevel = 0xFF;
static constexpr uint8_t kMaxSteps = 16;      // custom steps per sound
static constexpr uint16_t kMinHz = 200;       // lowest pitch played
static constexpr uint16_t kMaxHz = 12000;     // highest pitch played
static constexpr uint16_t kMaxStepMs = 5000;  // longest step

enum class Cue : uint8_t {
    None = 0,
    Lock = 1,      // answer logged in
    Unlock = 2,    // answer taken back
    Right = 3,     // right answer
    Wrong = 4,     // wrong answer, soft on purpose
    Winner = 5,    // fastest and right, winner
    Buzz = 6,      // own press in a race
    Join = 7,      // admitted to the session
    Leave = 8,     // left the session
    Start = 9,     // round open
    End = 10,      // round closed, time up
    Tick = 11,     // countdown second
    Hold = 12,     // a hold runs (its length is the hold's)
    Done = 13,     // hold complete, teacher command, orientation met
    Locate = 14,   // find this device (repeats while identify runs)
    Beat = 15,     // beat moment (games)
    Perfect = 16,  // beat rated perfect
    Good = 17,     // beat rated good
    Miss = 18,     // beat missed
    Hit = 19,      // hit
    Boom = 20,     // explosion
    Charge = 21,   // charging up
    Fail = 22,     // pushed out, failure
    Alarm = 23,    // warning
    Pop = 24,      // small plus, volume preview
};
static constexpr uint8_t kCueCount = 25;  // including None

// Precedence: a new sound of the same or a higher rank cuts the running one,
// a lower one is dropped.
enum class Rank : uint8_t { Tick = 1, Round = 2, Input = 3, Result = 4, Locate = 5 };

namespace detail {
constexpr Step tone(uint16_t hz, uint16_t ms, uint8_t level = 100, uint8_t toLevel = kSameLevel) {
    return Step{hz, 0, ms, level, toLevel, (uint8_t)StepKind::Tone};
}
constexpr Step glide(uint16_t hz, uint16_t toHz, uint16_t ms, uint8_t level = 100,
                     uint8_t toLevel = kSameLevel) {
    return Step{hz, toHz, ms, level, toLevel, (uint8_t)StepKind::Tone};
}
constexpr Step rest(uint16_t ms) { return Step{0, 0, ms, 0, kSameLevel, (uint8_t)StepKind::Tone}; }
constexpr Step noise(uint16_t hz, uint16_t toHz, uint16_t ms, uint8_t level = 100,
                     uint8_t toLevel = kSameLevel) {
    return Step{hz, toHz, ms, level, toLevel, (uint8_t)StepKind::Noise};
}

constexpr uint16_t C7 = 2093, E7 = 2637, G7 = 3136, A7 = 3520, B7 = 3951, C8 = 4186, D7 = 2349,
                   D8 = 4699, E8 = 5274, G8 = 6272, B6 = 1976, A6 = 1760, G6 = 1568;

constexpr Step kLock[] = {tone(G7, 30), tone(C8, 50)};
constexpr Step kUnlock[] = {tone(C8, 30), tone(G7, 50)};
constexpr Step kRight[] = {tone(G7, 70), tone(B7, 70), tone(D8, 180, 100, 60)};
constexpr Step kWrong[] = {tone(D7, 140, 85), rest(30), glide(B6, A6, 260, 85, 40)};
constexpr Step kWinner[] = {tone(E7, 70), tone(G7, 70), tone(C8, 70), tone(E8, 300, 100, 50)};
constexpr Step kBuzz[] = {tone(A7, 20), tone(C8, 20), tone(A7, 20), tone(C8, 20), tone(A7, 20),
                          tone(C8, 20), tone(A7, 20), tone(C8, 20), tone(A7, 20), tone(C8, 20)};
constexpr Step kJoin[] = {tone(C7, 50), tone(E7, 50), tone(G7, 50), tone(C8, 120)};
constexpr Step kLeave[] = {tone(C8, 50), tone(G7, 50), tone(E7, 50), tone(C7, 120)};
constexpr Step kStart[] = {tone(C8, 40, 80), rest(60), tone(C8, 40, 80)};
constexpr Step kEnd[] = {tone(G7, 250, 100, 15)};
constexpr Step kTick[] = {tone(C8, 15, 60)};
constexpr Step kHold[] = {glide(2000, 4500, 1000, 50)};  // stretched to the hold's length
constexpr Step kDone[] = {tone(E8, 40)};
constexpr Step kLocate[] = {tone(A7, 80), tone(E8, 80), tone(A7, 80), tone(E8, 80),
                            tone(A7, 80), tone(E8, 80), rest(400)};
constexpr Step kBeat[] = {tone(G7, 8, 40)};
constexpr Step kPerfect[] = {tone(E8, 30), tone(G8, 30)};
constexpr Step kGood[] = {tone(C8, 35)};
constexpr Step kMiss[] = {tone(G6, 60, 70)};
constexpr Step kHit[] = {noise(3500, 3500, 80, 100, 60)};
constexpr Step kBoom[] = {noise(6000, 800, 450, 100, 30)};
constexpr Step kCharge[] = {glide(1500, 5000, 300, 70, 100)};
constexpr Step kFail[] = {glide(4000, 1200, 400, 100, 50)};
constexpr Step kAlarm[] = {tone(A7, 120), tone(E7, 120), tone(A7, 120),
                           tone(E7, 120), tone(A7, 120), tone(E7, 120)};
constexpr Step kPop[] = {tone(E8, 25, 80)};
// Switched on (owner, 2026-12-15: a small, quiet, short greeting). Played by
// the device itself, no cue: it has no number and is not in the API.
constexpr Step kGreeting[] = {tone(E7, 60, 35), tone(A7, 60, 35), tone(E8, 120, 40, 10)};
}  // namespace detail

struct CueDef {
    const char* name;  // as in the Buzzer API (`sound.play` field sound)
    const Step* steps;
    uint8_t count;
    Rank rank;
    bool personal;  // tells who pressed or how it went: never in anonymous play
    bool loops;     // repeats until stopped (Locate)
};

#define LW_CUE(name, arr, rank, personal, loops) \
    CueDef { name, arr, (uint8_t)(sizeof(arr) / sizeof(arr[0])), rank, personal, loops }

// Indexed by Cue; [0] = None.
inline const CueDef& cueDef(Cue c) {
    using namespace detail;
    static const CueDef kDefs[kCueCount] = {
        CueDef{"none", nullptr, 0, Rank::Tick, false, false},
        LW_CUE("lock", kLock, Rank::Input, true, false),
        LW_CUE("unlock", kUnlock, Rank::Input, true, false),
        LW_CUE("right", kRight, Rank::Result, true, false),
        LW_CUE("wrong", kWrong, Rank::Result, true, false),
        LW_CUE("winner", kWinner, Rank::Result, true, false),
        LW_CUE("buzz", kBuzz, Rank::Input, true, false),
        LW_CUE("join", kJoin, Rank::Input, false, false),
        LW_CUE("leave", kLeave, Rank::Input, false, false),
        LW_CUE("start", kStart, Rank::Round, false, false),
        LW_CUE("end", kEnd, Rank::Round, false, false),
        LW_CUE("tick", kTick, Rank::Tick, false, false),
        LW_CUE("hold", kHold, Rank::Input, false, false),
        LW_CUE("done", kDone, Rank::Input, false, false),
        LW_CUE("locate", kLocate, Rank::Locate, false, true),
        LW_CUE("beat", kBeat, Rank::Tick, false, false),
        LW_CUE("perfect", kPerfect, Rank::Input, false, false),
        LW_CUE("good", kGood, Rank::Input, false, false),
        LW_CUE("miss", kMiss, Rank::Input, false, false),
        LW_CUE("hit", kHit, Rank::Round, false, false),
        LW_CUE("boom", kBoom, Rank::Round, false, false),
        LW_CUE("charge", kCharge, Rank::Round, false, false),
        LW_CUE("fail", kFail, Rank::Round, false, false),
        LW_CUE("alarm", kAlarm, Rank::Round, false, false),
        LW_CUE("pop", kPop, Rank::Round, false, false),
    };
    uint8_t i = (uint8_t)c;
    return kDefs[i < kCueCount ? i : 0];
}

#undef LW_CUE

inline bool validCue(uint8_t n) { return n >= 1 && n < kCueCount; }

// The cue with this name (as in cueDef), 0 = none. Reads only the names, so
// a gateway without a piezo links no steps.
inline uint8_t cueByName(const char* name) {
    static const char* const kNames[kCueCount] = {
        "none",  "lock", "unlock", "right",  "wrong", "winner", "buzz", "join",    "leave",
        "start", "end",  "tick",   "hold",   "done",  "locate", "beat", "perfect", "good",
        "miss",  "hit",  "boom",   "charge", "fail",  "alarm",  "pop",
    };
    for (uint8_t c = 1; c < kCueCount; c++)
        if (strcmp(name, kNames[c]) == 0) return c;
    return 0;
}

// Total length of a list of steps in ms.
inline uint32_t stepsMs(const Step* s, uint8_t n) {
    uint32_t ms = 0;
    for (uint8_t i = 0; i < n; i++) ms += s[i].ms;
    return ms;
}

// A step that came over the radio or the link is safe to play.
inline bool stepOk(const Step& s) {
    if (s.kind >= kStepKindCount || s.ms == 0 || s.ms > kMaxStepMs) return false;
    if (s.level > 100 || (s.toLevel > 100 && s.toLevel != kSameLevel)) return false;
    if (s.hz != 0 && (s.hz < kMinHz || s.hz > kMaxHz)) return false;
    if (s.toHz != 0 && (s.toHz < kMinHz || s.toHz > kMaxHz || s.hz == 0)) return false;
    return true;
}

}  // namespace sound
