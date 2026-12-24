#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Shared enums and small helpers of the game session module. Plain C++ with
// no Arduino dependency, so the protocol and state machines build on the
// host too.
namespace game {

// Key index = bit in QuizState.keyMask and slot in keyColor (fixed v0).
enum class Key : uint8_t {
    Buzz = 0,
    Up = 1,
    Down = 2,
    Left = 3,
    Right = 4,
    Enter = 5,
    L1 = 6,
    L2 = 7,
    R1 = 8,
    R2 = 9,
    Power = 10,  // never part of a round
    None = 0xFF,
};
static constexpr uint8_t kKeySlots = 10;  // keys with a keyMask bit

// Palette index in QuizState.keyColor (fixed v0).
enum class Color : uint8_t {
    Off = 0,
    White = 1,
    Red = 2,
    Green = 3,
    Yellow = 4,
    Blue = 5,
    Magenta = 6,
    Cyan = 7,
    Orange = 8,
};
static constexpr uint8_t kColorCount = 9;
// Owner (2026-12-07): the colours of the marks in a move round
// (QuizMarksMsg), each alone first, then two of them. White shows states,
// orange sits between red and yellow; both stay out.
static constexpr uint8_t kMarkColors[] = {(uint8_t)Color::Red,     (uint8_t)Color::Green,
                                          (uint8_t)Color::Yellow,  (uint8_t)Color::Blue,
                                          (uint8_t)Color::Magenta, (uint8_t)Color::Cyan};

// Avatars (owner, 2026-12-08): a player's figure as a plain number, 0 =
// none. The application gives the numbers their names and pictures; the
// firmware only keeps each one with at most one device.
static constexpr uint8_t kNoAvatar = 0;
static constexpr uint8_t kMaxAvatar = 250;
// A pick round (link `game round` type pick): the avatars 1-count on a grid
// of cols columns, every player moves a frame over it.
static constexpr uint8_t kPickMaxCount = 100;
static constexpr uint8_t kPickMaxCols = 20;
static constexpr uint8_t kNoCursor = 0xFF;

// How a device shows an avatar on its LED column (owner, 2026-12-08:
// colours and pulsing of the figure while choosing and softly between the
// rounds): two colours run from a over b back to a along the column, the
// pattern moves the light, the tempo sets its speed.
enum class Pattern : uint8_t {
    None = 0,
    Breathe = 1,  // the column breathes slowly
    Wave = 2,     // a wave of light runs up the column
    Sparkle = 3,  // single LEDs twinkle
    Flicker = 4,  // restless flicker, as of a flame
    Hop = 5,      // a spot of light hops up the column
    Beat = 6,     // a double beat
    Shimmer = 7,  // the colours drift along the column
    Dash = 8,     // a short streak runs up the column, then rests
};
static constexpr uint8_t kPatternCount = 9;
static constexpr const char* kPatternNames[] = {"none", "breathe", "wave",    "sparkle", "flicker",
                                                "hop",  "beat",    "shimmer", "dash"};
enum class Tempo : uint8_t { Slow = 0, Medium = 1, Fast = 2 };
static constexpr uint8_t kTempoCount = 3;
static constexpr const char* kTempoNames[] = {"slow", "medium", "fast"};

// Letgo (owner, 2026-11-10, "Wer traut sich am längsten"): hold the buzzer
// before the start, let go after it; see kLetgoOff.
// Votes (owner, 2026-12-19, "Stimmen verteilen"): every player spreads
// scaleMax votes over the answer keys, several on one answer too; the value
// is the whole spread in one byte (Votes.h).
enum class RoundType : uint8_t {
    Idle = 0,
    Race = 1,
    Scale = 2,
    Choice = 3,
    Move = 4,
    Letgo = 5,
    Votes = 6,
};
static constexpr uint8_t kRoundTypeCount = 7;
// The hub and the program on its cable: which one is older where they do not
// fit (LinkFit.h).
enum class LinkFit : uint8_t { Ok, HubOld, ProgramOld };
enum class Phase : uint8_t { Announced = 0, Open = 1, Closed = 2 };
static constexpr uint8_t kPhaseCount = 3;

// The right answers of a choice round. `correct` is the one right answer
// value 1-5; with `multi` (owner, 2026-12-19, mehrere richtige) it is a mask
// of them, bit v - 1 for the answer value v. Every player still gives one
// answer, each right one counts.
inline uint8_t rightMask(uint8_t correct, bool multi) {
    if (multi) return correct & 0x1F;
    return correct >= 1 && correct <= 5 ? (uint8_t)(1u << (correct - 1)) : 0;
}
inline bool rightAnswer(uint8_t correct, bool multi, uint8_t value) {
    return value >= 1 && value <= 5 && ((rightMask(correct, multi) >> (value - 1)) & 1);
}
// The answer values of a mask, counted.
inline uint8_t maskCount(uint8_t mask) {
    uint8_t n = 0;
    for (; mask; mask &= (uint8_t)(mask - 1)) n++;
    return n;
}
// The marked answers can resolve the round from the first one (owner,
// 2026-12-19: every Quizfrage takes one or more right answers, marked
// during the question).
inline bool marksResolve(uint8_t mask) { return maskCount((uint8_t)(mask & 0x1F)) >= 1; }
// `correct` and `multi` for a mask of right answers: one answer as its
// value (every firmware reads it), several as the mask with multi.
inline uint8_t correctOfMask(uint8_t mask, bool& multi) {
    mask &= 0x1F;
    multi = maskCount(mask) > 1;
    if (multi || !mask) return mask;
    uint8_t v = 1;
    while (!(mask & 1)) {
        mask >>= 1;
        v++;
    }
    return v;
}

// QuizStatus.flags bits (fixed v0).
static constexpr uint8_t kStatusCharging = 1 << 0;
static constexpr uint8_t kStatusJoin = 1 << 1;
static constexpr uint8_t kStatusPressed = 1 << 2;
static constexpr uint8_t kStatusRejoin = 1 << 3;
// The player chose to play with the device's animal name (owner,
// 2026-11-10).
static constexpr uint8_t kStatusNamed = 1 << 4;
// Owner (2026-11-18): the teacher device, a remote for the console; it
// plays in no round and counts in no result.
static constexpr uint8_t kStatusTeacher = 1 << 5;
// The player chose to play anonymously (owner, 2026-12-04); without it the
// device plays visibly and offers the choice only when the console asks.
static constexpr uint8_t kStatusAnonymous = 1 << 6;

static constexpr uint8_t kNoValue = 0xFF;  // echo / report: no value
// Values of a letgo round: not holding (let go before the start), holding,
// let go after the start (once; its moment is the value's time).
static constexpr uint8_t kLetgoOff = 0;
static constexpr uint8_t kLetgoHolding = 1;
static constexpr uint8_t kLetgoReleased = 2;
// Echo bit 7: the value is the answer of the race device with the turn (its
// answer key), told apart from its buzz value 1.
static constexpr uint8_t kEchoAnswer = 0x80;
static constexpr uint8_t kNoKeySeq = 0;      // echo in a move round: no press passed on
static constexpr uint8_t kNoBattery = 0xFF;  // battery percent unknown

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;
};

// Firmware colour values for the palette names.
inline Rgb colorRgb(Color c) {
    switch (c) {
        case Color::White:
            return {255, 255, 255};
        case Color::Red:
            return {255, 0, 0};
        case Color::Green:
            return {0, 255, 0};
        case Color::Yellow:
            return {255, 170, 0};
        case Color::Blue:
            return {0, 0, 255};
        case Color::Magenta:
            return {255, 0, 255};
        case Color::Cyan:
            return {0, 255, 255};
        case Color::Orange:
            return {255, 70, 0};
        default:
            return {0, 0, 0};
    }
}

// owner (2026-11-10): a wrong or lost answer is no punishment: the device
// shows it in an orange red, kWrongFullRgb, one stage below the green of a
// right one (owner, 2026-12-19: "half as bright" is one stage lower), so at
// Aktiv (led/Brightness.h kActive). The green share is an LED duty: the
// SK6812MINI-E's green is more than twice as bright as its red, so 40 of 255
// looks orange red (about 605 nm by the datasheet), 80 plain orange.
static constexpr Rgb kWrongFullRgb = {255, 40, 0};
static constexpr Rgb kWrongRgb = {77, 12, 0};
// Owner (2026-11-18, SYSTEM.md v7): the ring after closing, and of a round
// without an answer at the resolution.
static constexpr Rgb kWarmWhiteRgb = {255, 170, 90};
static constexpr Rgb kNotGivenRgb = {120, 0, 255};

// The colour of hue h100 (hundredths of a degree, 0-35999) at full
// saturation, rounded per channel.
constexpr Rgb hueRgb(uint32_t h100) {
    uint8_t up = (uint8_t)((255u * (h100 % 6000u) + 3000u) / 6000u);
    uint8_t down = (uint8_t)(255u - up);
    switch (h100 / 6000u % 6u) {
        case 0:
            return {255, up, 0};
        case 1:
            return {down, 255, 0};
        case 2:
            return {0, 255, up};
        case 3:
            return {0, down, 255};
        case 4:
            return {up, 0, 255};
        default:
            return {255, 0, down};
    }
}

// Owner (2026-11-14, "LED-Leiste: Darstellung"): the default colours of a
// scale run as a rainbow from red over yellow and green to blue, hue 0-230
// degrees in even steps, k of n (k = 0 red, k = n - 1 blue).
constexpr Rgb rainbowRgb(uint8_t k, uint8_t n) {
    return hueRgb(n > 1 ? (23000u * k + (n - 1u) / 2u) / (n - 1u) : 0u);
}

// Owner (2026-11-14): the 0 of a scale from 0 is lilac unless the round
// gives it a colour (proposal 160/0/255, to check on the device).
static constexpr Rgb kZeroRgb = {160, 0, 255};

// The default colour of value idx (0 = min) of a scale of steps values
// (owner, 2026-11-14): the 0 of a scale from 0 lilac, the other values the
// rainbow red to blue.
constexpr Rgb scaleDefaultRgb(bool fromZero, uint8_t steps, uint8_t idx) {
    return fromZero && steps > 1
               ? (idx == 0 ? kZeroRgb : rainbowRgb((uint8_t)(idx - 1), (uint8_t)(steps - 1)))
               : rainbowRgb(idx, steps);
}

// owner (2026-11-10): the colours of a rainbow scale (link `game round`
// display "rainbow"), step 1 (index 0) to the last step. Owner (2026-11-14):
// the column counts 21 places on every board, so the rainbow has
// kRainbowSteps = 21 steps, red to blue (rainbowRgb()). The console's screen
// and the slides take the same values.
static constexpr uint8_t kRainbowSteps = 21;
static constexpr Rgb kRainbow[kRainbowSteps] = {
    rainbowRgb(0, 21),  rainbowRgb(1, 21),  rainbowRgb(2, 21),  rainbowRgb(3, 21),
    rainbowRgb(4, 21),  rainbowRgb(5, 21),  rainbowRgb(6, 21),  rainbowRgb(7, 21),
    rainbowRgb(8, 21),  rainbowRgb(9, 21),  rainbowRgb(10, 21), rainbowRgb(11, 21),
    rainbowRgb(12, 21), rainbowRgb(13, 21), rainbowRgb(14, 21), rainbowRgb(15, 21),
    rainbowRgb(16, 21), rainbowRgb(17, 21), rainbowRgb(18, 21), rainbowRgb(19, 21),
    rainbowRgb(20, 21),
};

// Owner (2026-11-14): the firmware raises every colour of a scale to full
// strength (its largest channel to 255); brightness comes only from the
// fixed levels. Black stays black.
constexpr Rgb fullRgb(Rgb c) {
    uint8_t m = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
    if (m == 0) return c;
    return {(uint8_t)((c.r * 255u + m / 2u) / m), (uint8_t)((c.g * 255u + m / 2u) / m),
            (uint8_t)((c.b * 255u + m / 2u) / m)};
}

inline Rgb scaleRgb(Rgb c, uint8_t level) {
    return {(uint8_t)(c.r * level / 255), (uint8_t)(c.g * level / 255),
            (uint8_t)(c.b * level / 255)};
}

// ── Names used on the USB link and for key roles ─────────────────────────────
static constexpr const char* kKeyNames[] = {"buzz", "up", "down", "left", "right", "enter",
                                            "l1",   "l2", "r1",   "r2",   "power"};
static constexpr const char* kColorNames[] = {"off",  "white",   "red",  "green", "yellow",
                                              "blue", "magenta", "cyan", "orange"};
static constexpr const char* kRoundTypeNames[] = {"idle", "race",  "scale", "choice",
                                                  "move", "letgo", "votes"};
static constexpr const char* kPhaseNames[] = {"announced", "open", "closed"};

// Maps a key role name ("buzz", "up", ..., "power") to a Key; Key::None if unknown.
inline Key keyFromName(const char* s) {
    if (!s) return Key::None;
    for (uint8_t i = 0; i < sizeof(kKeyNames) / sizeof(kKeyNames[0]); i++)
        if (strcmp(s, kKeyNames[i]) == 0) return (Key)i;
    return Key::None;
}

inline int indexOfName(const char* s, const char* const* names, uint8_t count) {
    if (!s) return -1;
    for (uint8_t i = 0; i < count; i++)
        if (strcmp(s, names[i]) == 0) return i;
    return -1;
}

// Wrap-aware "a is newer than b" for 16-bit counters (stateSeq).
inline bool seq16Newer(uint16_t a, uint16_t b) {
    uint16_t d = (uint16_t)(a - b);
    return d >= 1 && d <= 0x7FFF;
}

// Wrap-aware "a is newer than b" for valueSeq: (a - b) mod 256 in 1..127 (fixed v0).
inline bool seq8Newer(uint8_t a, uint8_t b) {
    uint8_t d = (uint8_t)(a - b);
    return d >= 1 && d <= 127;
}

// "02:00:00:00:00:11", lowercase (fixed v0). out needs 18 bytes.
inline void formatMac(const uint8_t* mac, char* out) {
    snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4],
             mac[5]);
}

inline int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// Parses "aa:bb:cc:dd:ee:ff" (either case). Returns false on any other shape.
inline bool parseMac(const char* s, uint8_t* out) {
    if (!s || strlen(s) != 17) return false;
    for (uint8_t i = 0; i < 6; i++) {
        int hi = hexNibble(s[i * 3]);
        int lo = hexNibble(s[i * 3 + 1]);
        if (hi < 0 || lo < 0) return false;
        if (i < 5 && s[i * 3 + 2] != ':') return false;
        out[i] = (uint8_t)(hi << 4 | lo);
    }
    return true;
}

static constexpr uint8_t kBroadcastMac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// The `id` a link command carried: absent, an integer, or a string of up to 16 chars.
struct ReqId {
    enum class Kind : uint8_t { None, Num, Str };
    Kind kind = Kind::None;
    long long num = 0;
    char str[17] = "";
};

}  // namespace game
