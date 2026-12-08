#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "GameConfig.h"
#include "GameTypes.h"

// Radio frames of the game session (gateway protocol v0, "Abbildung auf die
// Funk-Nachrichten"). Packed, no padding, little-endian like the ESP32 and the
// host. The MsgType values are mirrored in src/mesh/MeshTypes.h, which
// static_asserts that both agree. All frames stay at or below 250 bytes.
namespace game {

static constexpr uint8_t kMsgQuizInvite = 37;
static constexpr uint8_t kMsgQuizState = 38;
static constexpr uint8_t kMsgQuizReport = 39;
static constexpr uint8_t kMsgQuizStatus = 40;
static constexpr uint8_t kMsgQuizAdmit = 41;
static constexpr uint8_t kMsgQuizRelease = 42;
static constexpr uint8_t kMsgQuizChannel = 43;
// 44 and 45 are the fleet frames (src/fleet/FleetFrames.h).
static constexpr uint8_t kMsgQuizKeys = 46;
static constexpr uint8_t kMsgQuizRules = 47;
static constexpr uint8_t kMsgQuizTeacher = 48;
static constexpr uint8_t kMsgQuizLive = 49;
// 50-53 are the mesh frames (src/mesh/MeshRoute.h), 60 FleetInfo; 54-59 and 61
// are taken by the direct mode frames.
static constexpr uint8_t kMsgQuizMarks = 62;
static constexpr uint8_t kMsgQuizLooks = 63;

struct __attribute__((packed)) QuizHeader {
    uint8_t type;
    uint8_t proto;    // kProto
    uint16_t fleet;   // invite filter only; 0 = all
    uint16_t origin;  // 0 = bridge, kNoNumber = device without number
    uint16_t msgId;   // per-origin counter, +1 per transmission
    uint8_t ttl;      // always 0 in v0
    uint8_t hops;     // always 0 in v0
    uint8_t dist;     // 0 bridge, 1 device
    uint8_t flags;    // QuizState: kStateFirstOnly | kStateWinnerWrong | kStateRainbow |
                      // kStateAnonymous | kStateEnded | kStateReview | kStateTilt |
                      // kStateStart; else 0
};
static_assert(sizeof(QuizHeader) == 12, "QuizHeader layout");

// QuizState header flag: only the first answer of each device counts (link
// `game round` field firstOnly). Receivers before this flag ignore it.
static constexpr uint8_t kStateFirstOnly = 1 << 0;
// QuizState header flag: the quizmaster rated the race winner's answer wrong
// (link `game round` field verdict).
static constexpr uint8_t kStateWinnerWrong = 1 << 1;
// QuizState header flag: a scale of 24 steps shown as the rainbow (link
// `game round` field display "rainbow"); `correct` is then the right step.
static constexpr uint8_t kStateRainbow = 1 << 2;
// QuizState header flag: an anonymous round (link `game round` field
// anonymous): devices show no result colours after the resolution.
static constexpr uint8_t kStateAnonymous = 1 << 3;
// QuizState header flag: an idle state after a block of the quiz ended (link
// `game round` field ended): the devices show "Runde beendet".
static constexpr uint8_t kStateEnded = 1 << 4;
// QuizState header flag: the quizmaster released the answer review (link
// `game review`); it belongs to the session, not to the round.
static constexpr uint8_t kStateReview = 1 << 5;
// QuizState header flag: a scale whose value comes from the device's tilt
// (link `game round` field via "tilt"); keyMask is then 0.
static constexpr uint8_t kStateTilt = 1 << 6;
// QuizState header flag: a zone scale with keys whose value stands at its
// start before the first tap (link `game round` field start); `correct`
// carries the start value.
static constexpr uint8_t kStateStart = 1 << 7;

// QuizInvite flag: the console asks every player to choose name or
// anonymous now (owner, 2026-12-04); a member offers the choice only then.
static constexpr uint8_t kInviteAskChoice = 1 << 0;
// QuizInvite flag: the hub asks the devices that play anonymously whether
// they play with their name from now on (owner, 2026-12-07); only those
// offer the choice, and only the press on the device makes it visible.
static constexpr uint8_t kInviteAskAnon = 1 << 1;

struct __attribute__((packed)) QuizInviteMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t channel;
    uint8_t inviteFlags;  // kInviteAskChoice | kInviteAskAnon
};
static_assert(sizeof(QuizInviteMsg) == 16, "QuizInviteMsg layout");

struct __attribute__((packed)) QuizStateMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t roundId;     // 0 = idle after session start
    uint16_t stateSeq;    // +1 per content change
    uint8_t roundType;    // RoundType
    uint8_t phase;        // Phase; Closed for idle
    uint16_t keyMask;     // bit per free key (Key index)
    uint8_t keyColor[5];  // 4-bit Color per key: byte k = key 2k low nibble, 2k+1 high nibble
    uint8_t scaleMin;
    uint8_t scaleMax;
    uint8_t redMax;
    uint8_t greenMin;
    int32_t openOffsetMs;  // time since round start at send; negative = opens in; 0 while announced
    uint16_t winner;       // race winner number, 0 = none
    uint8_t correct;       // choice answer 1-4 or rainbow step 1-24, 0 = none;
                           // with kStateStart the zone scale's start value
    uint8_t hold;          // Hold in the low nibble, allowed Lage bits in the high one (Lage.h)
    // The number that has the turn, 0 = none: only its keys take input
    // (race: the device that answers, link `game answering`).
    uint16_t turn;
    uint16_t turnMs;      // its time
    uint16_t turnLeftMs;  // of that left at send, 0 = over
    uint16_t echoFirst;   // first number covered by echo
    uint8_t echoCount;    // entries in echo, at most kEchoPageSize
    // Per number: the value the bridge holds (kNoValue = none); in a move
    // round the last key press counter (kseq) it passed on (kNoKeySeq = none).
    uint8_t echo[kEchoPageSize];
};
static constexpr size_t kQuizStateHeadLen = offsetof(QuizStateMsg, echo);
static_assert(kQuizStateHeadLen == 48, "QuizStateMsg layout");
static_assert(sizeof(QuizStateMsg) == 248, "QuizStateMsg layout");

struct __attribute__((packed)) QuizReportMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t roundId;
    uint8_t valueSeq;
    uint8_t value;
    int32_t pressOffsetMs;  // input moment since local round start
    uint8_t battery;        // percent, kNoBattery = unknown
    int8_t rssi;            // last bridge frame at the device
    uint8_t lage;           // Lage the input was read in, 0 = unknown
};
static_assert(sizeof(QuizReportMsg) == 25, "QuizReportMsg layout");

struct __attribute__((packed)) QuizStatusMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t mac[6];
    uint32_t fwBuild;
    uint8_t battery;
    uint8_t flags;  // kStatusCharging | kStatusJoin | kStatusPressed | kStatusRejoin | kStatusNamed
                    // | kStatusTeacher
    int8_t rssi;
    uint16_t lastRoundId;
    uint16_t lastStateSeq;
    // Low nibble: accepted Lage, 0 = unknown; high nibble: the Lage of the key
    // mapping in use (firmware from 2026-12-07, 0 before).
    uint8_t lage;
};
static_assert(sizeof(QuizStatusMsg) == 32, "QuizStatusMsg layout");

struct __attribute__((packed)) QuizAdmitMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t mac[6];
    uint16_t number;
};
static_assert(sizeof(QuizAdmitMsg) == 22, "QuizAdmitMsg layout");

struct __attribute__((packed)) QuizReleaseMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t mac[6];  // ff:ff:ff:ff:ff:ff = all
};
static_assert(sizeof(QuizReleaseMsg) == 20, "QuizReleaseMsg layout");

struct __attribute__((packed)) QuizChannelMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t channel;
    uint16_t switchInMs;
};
static_assert(sizeof(QuizChannelMsg) == 17, "QuizChannelMsg layout");

// One key press of a move round.
struct __attribute__((packed)) QuizKey {
    uint8_t kseq;  // press counter, per device and round: 1-255, after 255 comes 1
    uint8_t key;   // a Key of the round's keyMask; directions logical with lage, else physical
    uint8_t lage;  // Lage the press was read in, 0 = unknown
};
static_assert(sizeof(QuizKey) == 3, "QuizKey layout");

// Device -> bridge in a move round: every unacknowledged press, oldest first.
struct __attribute__((packed)) QuizKeysMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t roundId;
    uint8_t count;  // 1 to kKeyLogDepth
    QuizKey keys[kKeyLogDepth];
};
static constexpr size_t kQuizKeysHeadLen = offsetof(QuizKeysMsg, keys);
static_assert(kQuizKeysHeadLen == 17, "QuizKeysMsg layout");
static_assert(sizeof(QuizKeysMsg) <= 250, "ESP-NOW v1 payload limit");

// QuizRules flags.
static constexpr uint8_t kRuleFirstOnly = 1 << 0;
static constexpr uint8_t kRuleRepeat = 1 << 1;
// Enter releases the value given (InputRule::release).
static constexpr uint8_t kRuleRelease = 1 << 2;

// Bridge -> devices, right after each QuizState of a round with link field
// `input` (docs/game-building-blocks.md): the round's input rule (InputRule.h).
struct __attribute__((packed)) QuizRulesMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t roundId;
    uint8_t mode;          // InputMode
    uint8_t flags;         // kRuleFirstOnly | kRuleRepeat | kRuleRelease
    uint8_t keyValue[10];  // per Key slot, 0 = no value
    uint8_t upKey;         // Key, 0xFF = none
    uint8_t downKey;
    uint8_t confirmKey;
    uint8_t min, max, firstUp, firstDown;
    uint16_t sendDelayMs;
};
static_assert(sizeof(QuizRulesMsg) == 37, "QuizRulesMsg layout");
static_assert(sizeof(((QuizRulesMsg*)nullptr)->keyValue) == kKeySlots, "one value per key slot");

// Teacher device to bridge: a key of the teacher device (owner, 2026-11-18).
// Each command goes out kTeacherRepeats times with the same seq; the bridge
// passes each seq on once.
struct __attribute__((packed)) QuizTeacherMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t key;   // Key (physical)
    uint8_t hold;  // 0 short press, 1 held kTeacherHoldMs
    uint8_t seq;   // per command, 1-255
};
static_assert(sizeof(QuizTeacherMsg) == 17, "QuizTeacherMsg layout");

// Device to bridge while login is open and no round runs (owner, 2026-11-28):
// the keys held now and the orientation, sent on every change, for the
// console's live view of the devices. Never during a round.
struct __attribute__((packed)) QuizLiveMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t keys;  // physical keys held now, bit = (uint8_t)Key
    uint8_t lage;   // Lage whose key mapping applies now, 0 = unknown (hochkant)
    uint8_t pose;   // Lage the device stands in (accepted), 0 = none
};
static_assert(sizeof(QuizLiveMsg) == 18, "QuizLiveMsg layout");

// The colour mark of a device in a move round (owner, 2026-12-07): the ring
// of a device that plays under a pseudonym lights in it, and the console
// draws the pill of that pseudonym in the same colours. Low nibble colour A,
// high nibble colour B (a Color; Off = colour A alone); kNoMark = none.
static constexpr uint8_t kNoMark = 0;
inline Color markColorA(uint8_t mark) { return (Color)(mark & 0x0F); }
inline Color markColorB(uint8_t mark) {
    uint8_t b = (uint8_t)(mark >> 4);
    return b == 0 ? markColorA(mark) : (Color)b;
}

// Bridge -> devices, right after each QuizState page of a move round in which
// any device has a mark: the marks of the numbers that page covers.
struct __attribute__((packed)) QuizMarksMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t roundId;
    uint16_t first;               // first number covered by mark
    uint8_t count;                // entries in mark, at most kEchoPageSize
    uint8_t mark[kEchoPageSize];  // per number, kNoMark = none
};
static constexpr size_t kQuizMarksHeadLen = offsetof(QuizMarksMsg, mark);
static_assert(kQuizMarksHeadLen == 19, "QuizMarksMsg layout");

// The look a device shows for an avatar (owner, 2026-12-08), as the bridge
// sends it: colours a and b, and in style the Pattern (bits 0-3), the Tempo
// (bits 4-5) and what the look is to the device now (bits 6-7). Style 0:
// no look.
struct __attribute__((packed)) QuizLook {
    uint8_t a[3];  // r, g, b
    uint8_t b[3];
    uint8_t style;
};
static_assert(sizeof(QuizLook) == 7, "QuizLook layout");
// QuizLook style bits 6-7: the avatar under the device's frame in a pick
// round, not its own (a preview), or the device's own avatar.
static constexpr uint8_t kLookPreview = 1 << 6;
static constexpr uint8_t kLookOwn = 1 << 7;
inline Pattern lookPattern(uint8_t style) {
    uint8_t p = style & 0x0F;
    return p < kPatternCount ? (Pattern)p : Pattern::None;
}
inline Tempo lookTempo(uint8_t style) {
    uint8_t t = (style >> 4) & 0x03;
    return t < kTempoCount ? (Tempo)t : Tempo::Medium;
}

// Bridge -> devices, right after each QuizState page of an idle state or a
// pick round in which any device has a look: the look each number of that
// page shows now.
static constexpr uint8_t kLooksPerFrame = 32;
struct __attribute__((packed)) QuizLooksMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t roundId;
    uint16_t first;  // first number covered by look
    uint8_t count;   // entries in look, at most kLooksPerFrame
    QuizLook look[kLooksPerFrame];
};
static constexpr size_t kQuizLooksHeadLen = offsetof(QuizLooksMsg, look);
static_assert(kQuizLooksHeadLen == 19, "QuizLooksMsg layout");

static constexpr size_t kMaxFrameLen = sizeof(QuizStateMsg);
static_assert(kMaxFrameLen <= 250, "ESP-NOW v1 payload limit");
static_assert(sizeof(QuizKeysMsg) <= kMaxFrameLen, "RxRing slots hold every quiz frame");
static_assert(sizeof(QuizMarksMsg) <= kMaxFrameLen, "RxRing slots hold every quiz frame");
static_assert(sizeof(QuizLooksMsg) <= kMaxFrameLen, "RxRing slots hold every quiz frame");

inline bool isQuizType(uint8_t type) {
    return (type >= kMsgQuizInvite && type <= kMsgQuizChannel) || type == kMsgQuizKeys ||
           type == kMsgQuizRules || type == kMsgQuizTeacher || type == kMsgQuizLive ||
           type == kMsgQuizMarks || type == kMsgQuizLooks;
}

// Strict framing: fixed frames need their exact size, QuizState needs its
// head plus exactly echoCount echo bytes, echoCount <= kEchoPageSize,
// QuizMarks likewise with count, and QuizKeys its head plus exactly count
// presses, count 1 to kKeyLogDepth.
inline bool quizFrameLenOk(const uint8_t* d, size_t len) {
    if (len < 1) return false;
    switch (d[0]) {
        case kMsgQuizInvite:
            return len == sizeof(QuizInviteMsg);
        case kMsgQuizState: {
            if (len < kQuizStateHeadLen) return false;
            uint8_t count = d[offsetof(QuizStateMsg, echoCount)];
            return count <= kEchoPageSize && len == kQuizStateHeadLen + count;
        }
        case kMsgQuizReport:
            return len == sizeof(QuizReportMsg);
        case kMsgQuizStatus:
            return len == sizeof(QuizStatusMsg);
        case kMsgQuizAdmit:
            return len == sizeof(QuizAdmitMsg);
        case kMsgQuizRelease:
            return len == sizeof(QuizReleaseMsg);
        case kMsgQuizChannel:
            return len == sizeof(QuizChannelMsg);
        case kMsgQuizRules:
            return len == sizeof(QuizRulesMsg);
        case kMsgQuizTeacher:
            return len == sizeof(QuizTeacherMsg);
        case kMsgQuizLive:
            return len == sizeof(QuizLiveMsg);
        case kMsgQuizMarks: {
            if (len < kQuizMarksHeadLen) return false;
            uint8_t count = d[offsetof(QuizMarksMsg, count)];
            return count <= kEchoPageSize && len == kQuizMarksHeadLen + count;
        }
        case kMsgQuizLooks: {
            if (len < kQuizLooksHeadLen) return false;
            uint8_t count = d[offsetof(QuizLooksMsg, count)];
            return count <= kLooksPerFrame &&
                   len == kQuizLooksHeadLen + (size_t)count * sizeof(QuizLook);
        }
        case kMsgQuizKeys: {
            if (len < kQuizKeysHeadLen) return false;
            uint8_t count = d[offsetof(QuizKeysMsg, count)];
            return count >= 1 && count <= kKeyLogDepth &&
                   len == kQuizKeysHeadLen + (size_t)count * sizeof(QuizKey);
        }
        default:
            return false;
    }
}

// Copies a validated frame into its struct; the tail of QuizStateMsg.echo past
// echoCount, of QuizMarksMsg.mark and of QuizKeysMsg.keys past count stays
// zero. Returns false if the frame is not of type T's kind.
template <typename T>
inline bool decodeFrame(const uint8_t* d, size_t len, uint8_t type, T& out) {
    if (len < 1 || d[0] != type || !quizFrameLenOk(d, len) || len > sizeof(T)) return false;
    memset(&out, 0, sizeof(T));
    memcpy(&out, d, len);
    return true;
}

// On-air length of an encoded frame.
inline size_t stateFrameLen(const QuizStateMsg& m) { return kQuizStateHeadLen + m.echoCount; }
inline size_t keysFrameLen(const QuizKeysMsg& m) {
    return kQuizKeysHeadLen + (size_t)m.count * sizeof(QuizKey);
}

inline void setKeyColor(uint8_t* keyColor, uint8_t key, uint8_t color) {
    uint8_t& b = keyColor[key / 2];
    if (key % 2 == 0)
        b = (uint8_t)((b & 0xF0) | (color & 0x0F));
    else
        b = (uint8_t)((b & 0x0F) | ((color & 0x0F) << 4));
}

inline uint8_t getKeyColor(const uint8_t* keyColor, uint8_t key) {
    uint8_t b = keyColor[key / 2];
    return key % 2 == 0 ? (b & 0x0F) : (b >> 4);
}

}  // namespace game
