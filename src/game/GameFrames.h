#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "../config/CapWords.h"
#include "../fleet/DiagReport.h"
#include "../fleet/SettingsReport.h"
#include "../power/PowerReport.h"
#include "../sound/Cues.h"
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
// 50-53 are the mesh frames (src/mesh/MeshRoute.h). Scenes and direct mode
// (Buzzer API levels 2 and 3):
static constexpr uint8_t kMsgQuizShow = 54;
static constexpr uint8_t kMsgQuizScene = 55;
static constexpr uint8_t kMsgQuizEffect = 56;
static constexpr uint8_t kMsgQuizDirect = 57;
static constexpr uint8_t kMsgQuizLeds = 58;
static constexpr uint8_t kMsgQuizRaw = 59;
// 60 is the fleet's device info. Beat, hold and tilt in direct mode:
static constexpr uint8_t kMsgQuizLocal = 61;
// Colour marks of a move round:
static constexpr uint8_t kMsgQuizMarks = 62;
static constexpr uint8_t kMsgQuizSound = 63;
static constexpr uint8_t kMsgQuizLooks = 64;
// A device's tilt in direct mode:
static constexpr uint8_t kMsgQuizTilt = 65;
// Several hubs on one mesh (HubSync*Msg below):
static constexpr uint8_t kMsgHubSync = 66;
// The colours of a scale round with colours of its own:
static constexpr uint8_t kMsgQuizPalette = 67;
// The LED colours of the answer keys (the hub's design, stil.json "tasten"):
static constexpr uint8_t kMsgQuizKeyColors = 68;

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
                      // kStateStart; QuizStatus: kByeOff | kByeLeave |
                      // share::kStatusPeople; else 0
};
static_assert(sizeof(QuizHeader) == 12, "QuizHeader layout");

// QuizState header flag: only the first answer of each device counts (link
// `game round` field firstOnly). Receivers before this flag ignore it.
static constexpr uint8_t kStateFirstOnly = 1 << 0;
// QuizState header flag: the quizmaster rated the race winner's answer wrong
// (link `game round` field verdict).
static constexpr uint8_t kStateWinnerWrong = 1 << 1;
// QuizState header flag: a scale of 21 steps shown as the rainbow (link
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

// QuizState flags2:
// kState2Raise: a race round is Melden (owner, 2026-12-15): the big button
// raises the hand, the centre key held takes it down, the echo carries each
// raised hand's place in line (1 = next) and the device with the turn
// (`turn`) is called on, its hand goes down.
static constexpr uint8_t kState2Raise = 1 << 0;
// kState2Tones, bits 1-2: Töne of the session (owner, 2026-12-16), which
// game sounds the members play (GameSounds).
static constexpr uint8_t kState2TonesShift = 1;
static constexpr uint8_t kState2Tones = 3 << kState2TonesShift;
// kState2Multi: a choice with several right answers (owner, 2026-12-19):
// `correct` is a mask, bit v - 1 for the answer value v (game::rightMask).
static constexpr uint8_t kState2Multi = 1 << 3;
// kState2Pause: the session pauses (owner, 2026-12-21, docs/glossary.md
// "Pause"): the clocks stand still, no key answers, the members show their
// keys for trying out and report held keys and orientation (QuizLive).
static constexpr uint8_t kState2Pause = 1 << 4;
// Buzzer teilen (owner, 2026-12-21, Share.h). kState2Share: several people may
// share one buzzer. kState2ShareAsk, between rounds: the players set the
// number of people at the buzzer.
static constexpr uint8_t kState2Share = 1 << 5;
static constexpr uint8_t kState2ShareAsk = 1 << 6;
enum class Tones : uint8_t {
    All = 0,      // every game sound
    Winners = 1,  // Nur Sieger: right and winner only
    Off = 2,      // none
};
static constexpr uint8_t kTonesCount = 3;
inline Tones tonesOf(uint8_t flags2) {
    uint8_t t = (uint8_t)((flags2 & kState2Tones) >> kState2TonesShift);
    return t < kTonesCount ? (Tones)t : Tones::All;
}
inline uint8_t tonesBits(Tones t) {
    return (uint8_t)(((uint8_t)t << kState2TonesShift) & kState2Tones);
}
// Places in line the echo carries in a Melden round; later places read as
// the last one.
static constexpr uint8_t kRaisePlaceMax = 126;

// QuizState scaleLook (owner, 2026-11-14, "LED-Leiste: Darstellung"): how
// the column shows a scale. kScaleMark: only the own value lights (else
// every value up to it, "fill"). kScaleGaps: the first LED of each group of
// two or more stays dark. kScaleOwnColors: the round has colours of its own
// (QuizPalette); until they arrive the device shows the default colours.
// kScaleMiddle (owner, 2026-12-21): the middle value glows brighter than the
// others, so the own value is counted from it; a device from before leaves
// it out.
static constexpr uint8_t kScaleMark = 1 << 0;
static constexpr uint8_t kScaleGaps = 1 << 1;
static constexpr uint8_t kScaleOwnColors = 1 << 2;
static constexpr uint8_t kScaleMiddle = 1 << 3;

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
    // The bridge's room colour (src/game/RoomColor.h; game::Color,
    // room::kNone = none) and its room tag (0 = none).
    uint8_t color;
    uint16_t room;
};
static_assert(sizeof(QuizInviteMsg) == 19, "QuizInviteMsg layout");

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
    uint8_t scaleLook;     // kScaleMark | kScaleGaps | kScaleOwnColors
    uint8_t flags2;        // kState2* bits
    int32_t openOffsetMs;  // time since round start at send; negative = opens in; 0 while announced
    uint16_t winner;       // race winner number, 0 = none
    uint8_t correct;       // choice answer 1-4 or rainbow step 1-21, 0 = none;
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
static_assert(sizeof(QuizStateMsg) == 226, "QuizStateMsg layout");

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

// QuizStatus header flags (owner, 2026-12-10): a member says goodbye.
// kByeOff: switched off with the power key (or fleet `off`); it keeps its
// session and comes back with it when switched on. kByeLeave: it left the
// session at the device (leave combination) and does not come back by itself.
static constexpr uint8_t kByeOff = 1 << 0;
static constexpr uint8_t kByeLeave = 1 << 1;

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
    // mapping in use.
    uint8_t lage;
    // Version, board and capabilities.
    caps::Ident ident;
    // The battery's current and consumption (docs/techlog.md).
    energy::Report power;
    // The running number 1-255 of the device's last help mark while it is
    // younger than fleet::kHelpReportMs (LightWitch #603), else 0.
    uint8_t help;
    // Volume and brightness as the device keeps them
    // (fleet/SettingsReport.h); R2 changes the brightness in a session.
    fleet::SettingsReport settings;
    // After 1.0, always the last field: rest state and radio counters.
    fleet::DiagReport diag;
};
static_assert(sizeof(QuizStatusMsg) == 67, "QuizStatusMsg layout");
static constexpr size_t kQuizStatusMin = 63;  // the length in 1.0, taken from here on

struct __attribute__((packed)) QuizAdmitMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t mac[6];
    uint16_t number;
    // The bridge's room colour (src/game/RoomColor.h), also for a device the
    // hub fetched while login is closed.
    uint8_t color;
};
static_assert(sizeof(QuizAdmitMsg) == 23, "QuizAdmitMsg layout");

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
// ── Scenes and direct mode (Buzzer API levels 2 and 3, 2026-12-07) ───────────
// A round's display rules (link `show` in `game round`): per device state up
// to kShowLayersMax layers, drawn bottom to top over a dark device. A state
// without layers shows the house style of the round type.
enum class ShowState : uint8_t { Announced, Open, Chosen, Closed, Right, Wrong, Turn };
static constexpr uint8_t kShowStates = 7;
enum class ShowZone : uint8_t { All, Column, Ring, Dot, Keys };
static constexpr uint8_t kShowZones = 5;
enum class ShowPattern : uint8_t { Off, Fill, Pulse, Blink, Bar, Run, Timer };
static constexpr uint8_t kShowPatterns = 7;
// Where a layer's colour comes from: its rgb, the direction colour of the own
// choice (`$choice`), or each key in its direction colour (`$key`, zone keys).
enum class ShowInk : uint8_t { Rgb, Choice, Key };
static constexpr uint8_t kShowInks = 3;
static constexpr uint8_t kShowLayersMax = 4;    // per state, and per scene look
static constexpr uint8_t kShowOwnValue = 0xFF;  // ShowLayer.level of a bar: the own value

struct __attribute__((packed)) ShowLayer {
    uint8_t zone;     // ShowZone
    uint8_t pattern;  // ShowPattern
    uint8_t ink;      // ShowInk
    uint8_t rgb[3];   // ShowInk::Rgb
    uint8_t level;    // bar: 0-254 for 0-1, or kShowOwnValue; else 0
};
static_assert(sizeof(ShowLayer) == 7, "ShowLayer layout");

// The keys with an LED, in the order of QuizLeds, of the link's direct-mode
// layout and of the zone keys.
static constexpr Key kLitKeys[5] = {Key::Up, Key::Right, Key::Down, Key::Left, Key::Enter};

// A layer the devices draw: bar and run on the column, timer on the column or
// the ring, $key only on the keys. A scene look at rest (inRound false) takes
// no $choice, $key or $value.
inline bool showLayerOk(const ShowLayer& l, bool inRound) {
    if (l.zone >= kShowZones || l.pattern >= kShowPatterns || l.ink >= kShowInks) return false;
    ShowZone z = (ShowZone)l.zone;
    ShowPattern p = (ShowPattern)l.pattern;
    if ((p == ShowPattern::Bar || p == ShowPattern::Run) && z != ShowZone::Column) return false;
    if (p == ShowPattern::Timer && z != ShowZone::Column && z != ShowZone::Ring) return false;
    if ((ShowInk)l.ink == ShowInk::Key && z != ShowZone::Keys) return false;
    return inRound || (l.ink == (uint8_t)ShowInk::Rgb && l.level != kShowOwnValue);
}

// Bridge -> devices, right after each QuizState of a round with link field
// `show`: the round's display rules, by state, bottom to top.
struct __attribute__((packed)) QuizShowMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t roundId;
    uint8_t count[kShowStates];  // layers per ShowState, 0 = house style
    ShowLayer layers[kShowStates * kShowLayersMax];
};
static constexpr size_t kQuizShowHeadLen = offsetof(QuizShowMsg, layers);
static_assert(kQuizShowHeadLen == 23, "QuizShowMsg layout");
static_assert(sizeof(QuizShowMsg) == 219, "QuizShowMsg layout");

// Bridge -> devices, right after each QuizState of a scale with colours of
// its own (link `game round` field colors): one colour per value, min first,
// each raised to full strength (fullRgb()).
struct __attribute__((packed)) QuizPaletteMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t roundId;
    uint8_t count;  // values, at most kScaleMaxSteps
    uint8_t rgb[kScaleMaxSteps][3];
};
static constexpr size_t kQuizPaletteHeadLen = offsetof(QuizPaletteMsg, rgb);
static_assert(kQuizPaletteHeadLen == 17, "QuizPaletteMsg layout");
static_assert(sizeof(QuizPaletteMsg) == 140, "QuizPaletteMsg layout");

inline size_t paletteFrameLen(const QuizPaletteMsg& m) {
    return kQuizPaletteHeadLen + (size_t)(m.count <= kScaleMaxSteps ? m.count : kScaleMaxSteps) * 3;
}

// Bridge -> devices, with the companions of each QuizState while the bridge
// has key colours (Bridge::setKeyColors; the hub takes them from stil.json
// "tasten"): the LED colour of each answer key in the order up, right, down,
// left, enter (kKeyColorOrder). A device shows the built-in colours
// (directionRgb()) until they arrive and again after the session.
static constexpr uint8_t kKeyColorCount = 5;
struct __attribute__((packed)) QuizKeyColorsMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t rgb[kKeyColorCount][3];
};
static_assert(sizeof(QuizKeyColorsMsg) == 29, "QuizKeyColorsMsg layout");

inline uint8_t showLayerCount(const uint8_t* count) {
    uint8_t n = 0;
    for (uint8_t s = 0; s < kShowStates; s++) n = (uint8_t)(n + count[s]);
    return n;
}

// Targets of QuizScene and QuizEffect: kTargetAll, or bit n % 8 of byte n / 8
// for number n.
static constexpr uint8_t kTargetBytes = (kMaxNumber + 8) / 8;
static constexpr uint8_t kTargetAll = 1 << 0;  // every device but the teacher device

inline bool targetHas(const uint8_t* map, uint8_t mapBytes, uint16_t n) {
    return n / 8 < mapBytes && (map[n / 8] >> (n % 8) & 1);
}

// Bridge -> devices, after each QuizState while no round runs: one scene look
// (link `game scene`) and the devices it is for. A device takes the look with
// the newest gen that names it.
struct __attribute__((packed)) QuizSceneMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t roundId;  // the bridge's round at send, an idle one
    uint16_t gen;      // +1 per `game scene`
    uint8_t flags;     // kTargetAll
    uint8_t count;     // layers, 0 = back to rest
    ShowLayer layers[kShowLayersMax];
    uint8_t mapBytes;  // bytes of targets that follow, 0 with kTargetAll
    uint8_t targets[kTargetBytes];
};
static constexpr size_t kQuizSceneHeadLen = offsetof(QuizSceneMsg, targets);
static_assert(kQuizSceneHeadLen == 49, "QuizSceneMsg layout");
static_assert(sizeof(QuizSceneMsg) == 174, "QuizSceneMsg layout");

static constexpr uint8_t kEffectFlash = 1;

// Bridge -> devices: a flash over whatever the device shows (link `game
// effect`), kEffectRepeats times with one seq.
struct __attribute__((packed)) QuizEffectMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t seq;     // per effect, 1-255
    uint8_t effect;  // kEffectFlash
    uint8_t rgb[3];
    uint16_t ms;    // flash time left at send
    uint8_t flags;  // kTargetAll
    uint8_t mapBytes;
    uint8_t targets[kTargetBytes];
};
static constexpr size_t kQuizEffectHeadLen = offsetof(QuizEffectMsg, targets);
static_assert(kQuizEffectHeadLen == 23, "QuizEffectMsg layout");
static_assert(sizeof(QuizEffectMsg) == 148, "QuizEffectMsg layout");

// Bridge -> devices, after each QuizState once a device was in direct mode
// in the session: every device in direct mode now (link `game direct`), as
// a target map (targetHas).
struct __attribute__((packed)) QuizDirectMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t mapBytes;  // bytes of targets that follow, 0 = nobody
    uint8_t targets[kTargetBytes];
};
static constexpr size_t kQuizDirectHeadLen = offsetof(QuizDirectMsg, targets);
static_assert(kQuizDirectHeadLen == 15, "QuizDirectMsg layout");
static_assert(sizeof(QuizDirectMsg) == 140, "QuizDirectMsg layout");

// Pixels of QuizLeds, in the device's own frame, the same on every board
// (owner, 2026-11-14): the column's 21 places from the bottom, the ring's 8
// places from the top clockwise, the status dot, then the keys of kLitKeys.
// Each board shows the places on its own LEDs (GameRender.h renderDirect()).
static constexpr uint8_t kDirectColumn = 21;
static constexpr uint8_t kDirectRing = 8;
static constexpr uint8_t kDirectPixels = kDirectColumn + kDirectRing + 1 + 5;

// Bridge -> one device in direct mode: its picture (link `game leds`), at
// once and after each QuizState.
struct __attribute__((packed)) QuizLedsMsg {
    QuizHeader h;
    uint16_t session;
    uint16_t number;
    uint8_t rgb[kDirectPixels][3];
};
static_assert(sizeof(QuizLedsMsg) == 121, "QuizLedsMsg layout");

// What a QuizRawEvent reports: a key edge, an orientation change, a press
// rated against the beat (QuizLocal), or the number of presses the device
// counted (QuizLocal list entry counting).
enum class RawKind : uint8_t { Key, Lage, Beat, Count };
static constexpr uint8_t kRawKinds = 4;

// The rating of a press of the beat: within `perfect` or `good` of its full
// moment, further off, or a further press of the same full moment.
enum class BeatRating : uint8_t { Perfect, Good, Miss, Double };
static constexpr uint8_t kBeatRatings = 4;

struct __attribute__((packed)) QuizRawEvent {
    uint8_t seq;      // per device, on across direct modes: 1-255, after 255 comes 1
    uint8_t kind;     // RawKind
    uint8_t key;      // Key (physical) of an edge, a press or counted presses; 0 for Lage
    uint8_t value;    // Key: 1 down, 0 up; Lage: the accepted Lage; Beat: BeatRating;
                      // Count: the presses since the last report, 1-255
    int16_t offset;   // Beat: ms from its full moment, negative = early; else 0
    uint16_t beat;    // Beat: that full moment, from 1 since the beat (re)started; else 0
    uint16_t period;  // Beat: ms of the period that ended in that full moment; else 0
};
static_assert(sizeof(QuizRawEvent) == 10, "QuizRawEvent layout");

// Device in direct mode -> bridge: its newest key edges, orientation
// changes and rated presses, oldest first, sent with each new one: once
// toward a parent that confirms frames, else kRawRepeats times.
struct __attribute__((packed)) QuizRawMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t count;  // 1-kRawDepth
    QuizRawEvent events[kRawDepth];
};
static constexpr size_t kQuizRawHeadLen = offsetof(QuizRawMsg, events);
static_assert(kQuizRawHeadLen == 15, "QuizRawMsg layout");

// The beat, the hold and the tilt of one device in direct mode (link `game
// beat`, `game hold` and `game tilt`).
static constexpr uint8_t kBeatRestart = 1 << 0;  // LocalEntry.flags: the beat starts anew
static constexpr uint8_t kTiltZero = 1 << 1;     // LocalEntry.flags: the posture now is zero
static constexpr uint8_t kBeatCenter = 1 << 2;   // LocalEntry.flags: fill to the middle
// LocalEntry.flags bits 3-7: the base of the beat, the share of the column
// that stays lit, in 1/kBeatBaseMax; each period fills from it to full.
static constexpr uint8_t kBeatBaseShift = 3;
static constexpr uint8_t kBeatBaseMax = 31;
static constexpr uint8_t kNoHoldKey = 0xFF;  // LocalEntry.holdKey: no hold

struct __attribute__((packed)) LocalEntry {
    uint16_t number;
    uint8_t beatGen;     // the bridge's count of `game beat` for this device; each counts once
    uint8_t flags;       // kBeatRestart, kTiltZero, kBeatCenter, the base (bits 3-7)
    uint16_t period;     // ms, kBeatPeriodMinMs-kBeatPeriodMaxMs; 0 = no beat
    uint16_t perfect;    // half window around the full moment, ms
    uint16_t good;       // half window, ms, perfect to period / 2
    uint8_t beatRgb[3];  // the filling column
    uint16_t beatKeys;   // keys that count, bit = (uint8_t)Key
    uint8_t holdKey;     // Key, or kNoHoldKey
    uint16_t holdMs;     // kHoldMinMs-kHoldMaxMs
    uint8_t holdRgb[3];
    uint8_t tiltGen;  // the bridge's count of `game tilt` for this device; each counts once
    uint8_t tiltHz;   // kTiltHzMin-kTiltHzMax; 0 = no tilt
};
static_assert(sizeof(LocalEntry) == 23, "LocalEntry layout");

static constexpr uint8_t kLocalPerFrame = 9;

// After the entries of QuizLocal comes a list of `type`, `len`, value
// (docs/protocol.md, "Modules"); receivers skip types they do not know.
// counting: a uint16_t, bit i = the device of entries[i] counts the presses
// of its buzz key (link `game count`, kCountReportMs). A frame without it:
// nobody counts.
static constexpr uint8_t kLocalListCounting = 1;
static constexpr size_t kLocalCountingLen = 4;  // type, len and the value

// Bridge -> devices in direct mode: beats, holds, tilts and counting, a new
// one at once (kLocalRepeats times), every one after each QuizState.
struct __attribute__((packed)) QuizLocalMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t count;  // 1-kLocalPerFrame
    LocalEntry entries[kLocalPerFrame];
    uint8_t list[kLocalCountingLen];  // room for the list after a full frame
};
static constexpr size_t kQuizLocalHeadLen = offsetof(QuizLocalMsg, entries);
static_assert(kQuizLocalHeadLen == 15, "QuizLocalMsg layout");
static_assert(sizeof(QuizLocalMsg) == 226, "QuizLocalMsg layout");

// Device in direct mode with tilt -> bridge: how far it leans from its zero
// posture, once per report (a lost one is replaced by the next).
struct __attribute__((packed)) QuizTiltMsg {
    QuizHeader h;  // origin = the device's number
    uint16_t session;
    int8_t x;  // to the right, -100..100 for kDirectTiltRangeDeg
    int8_t y;  // forward, away from the player
};
static_assert(sizeof(QuizTiltMsg) == 16, "QuizTiltMsg layout");

// Bridge -> devices: a sound (link `game sound`, docs/sound.md). Goes out
// kSoundRepeats times, kSoundRepeatMs apart, with one seq; a device plays
// each seq once. A device with a piezo that the targets name plays it
// (kTargetAll: every device but the teacher device), every other device
// ignores the frame. After the head come mapBytes target bytes (as in
// QuizEffect), then count steps. Either cue (a sound::Cue) or the steps
// (cue 0). Receivers take longer frames and read the fields they know.
struct __attribute__((packed)) QuizSoundMsg {
    QuizHeader h;
    uint16_t session;
    uint8_t seq;        // per sound, 1-255
    uint8_t cue;        // sound::Cue, 0 = the steps
    uint8_t count;      // steps after the targets, 0 with a cue
    uint8_t flags;      // kTargetAll
    uint8_t mapBytes;   // target bytes that follow, 0 with kTargetAll
    uint8_t data[207];  // the targets, then the steps (sound::Step)
};
static constexpr size_t kQuizSoundHeadLen = offsetof(QuizSoundMsg, data);
static_assert(kQuizSoundHeadLen == 19, "QuizSoundMsg layout");
static_assert(sizeof(QuizSoundMsg) == sizeof(QuizStateMsg), "QuizSoundMsg layout");

// On-air length of a QuizSound with mapBytes target bytes and count steps.
inline size_t soundFrameLen(uint8_t mapBytes, uint8_t count) {
    return kQuizSoundHeadLen + mapBytes + (size_t)count * sizeof(sound::Step);
}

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
static constexpr uint8_t kLooksPerFrame = 29;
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

// ── Several hubs (owner, 2026-12-08) ────────────────────────────────────────
// One main hub runs the session and the mesh analysis. A tutor hub shows the
// main hub's session live and sends the actions of its touch screen to the
// main hub, which carries them out (docs/hub.md, "Several hubs"). One frame
// type, the kind after the session. State, members and text leave the main
// hub as its bridge's own frames (origin 0, the bridge's msgId), so the mesh
// carries them down the tree in order with the session; announce and request
// go upward (origin kNoNumber), to the root when there is a route. Receivers
// take frames longer than they know and ignore the rest.
enum class HubSyncKind : uint8_t {
    Announce = 1,  // every hub, every few seconds: role, name, its session
    State = 2,     // main hub in its session: session and round
    Members = 3,   // main hub in its session: a page of the members
    Text = 4,      // main hub in its session: a part of the round's question
    Request = 5,   // tutor hub -> main hub: an action of its touch screen
    Flow = 6,      // main hub in its own session: its Ablauf (#593)
};
static constexpr uint8_t kHubRoleMain = 0;
static constexpr uint8_t kHubRoleTutor = 1;

struct __attribute__((packed)) HubSyncHead {
    QuizHeader h;
    uint16_t session;  // the main hub's session, 0 = none
    uint8_t kind;      // HubSyncKind
    uint8_t hub[6];    // the hub that sends it
};
static_assert(sizeof(HubSyncHead) == 21, "HubSyncHead layout");

// HubAnnounceMsg flags.
static constexpr uint8_t kHubAnnConsole = 1 << 0;  // a console is connected
// A main hub that keeps its own room beside other main hubs (owner,
// 2026-12-10): it leads its session while they lead theirs.
static constexpr uint8_t kHubAnnOwnRoom = 1 << 1;

struct __attribute__((packed)) HubAnnounceMsg {
    HubSyncHead s;
    uint8_t role;  // kHubRoleMain | kHubRoleTutor
    uint8_t flags;
    char name[16];  // device name, cut, zero-padded
    // The room colour (game::room, src/game/RoomColor.h; a tutor hub's is
    // its main hub's), 0 = none.
    uint8_t color;
};
static_assert(sizeof(HubAnnounceMsg) == 40, "HubAnnounceMsg layout");

// HubStateMsg flags.
static constexpr uint8_t kHubStLogin = 1 << 0;
static constexpr uint8_t kHubStSecret = 1 << 1;  // anonymity "secret", else "hidden"
static constexpr uint8_t kHubStAsk = 1 << 2;
static constexpr uint8_t kHubStConsole = 1 << 3;
static constexpr uint8_t kHubStOpened = 1 << 4;
static constexpr uint8_t kHubStAnonymous = 1 << 5;
static constexpr uint8_t kHubStRainbow = 1 << 6;
static constexpr uint8_t kHubStWinnerWrong = 1 << 7;
// HubStateMsg flags2.
static constexpr uint8_t kHubSt2Verdict = 1 << 0;  // race: the winner was rated right
static constexpr uint8_t kHubSt2Quiz = 1 << 1;     // the main hub's quiz mode is on
static constexpr uint8_t kHubSt2Asking = 1 << 2;   // the round asks the quiz question
static constexpr uint8_t kHubSt2Pick = 1 << 3;     // a pick round
// Bedienen (#573): display::HubOperate in bits 4-5, operators can act now.
static constexpr uint8_t kHubSt2OperateShift = 4;
static constexpr uint8_t kHubSt2Operate = 3 << kHubSt2OperateShift;
static constexpr uint8_t kHubSt2Operating = 1 << 6;
// The round takes several right answers (owner, 2026-12-19): correct is a
// mask, bit v - 1 for the answer value v; kHubCorrectMarks set while the
// answers are only marked, not resolved.
static constexpr uint8_t kHubSt2Multi = 1 << 7;
static constexpr uint8_t kHubCorrectMarks = 1 << 7;
// HubStateMsg set: the settings line of the hub's rounds
// (display::HubView anonLevel, timeIdx, share) and its round.
static constexpr uint8_t kHubSetAnon = 0x03;  // anonLevel 0-2
static constexpr uint8_t kHubSetTimeShift = 2;
static constexpr uint8_t kHubSetTime = 3 << kHubSetTimeShift;  // timeIdx 0-3
static constexpr uint8_t kHubSetHubShare = 1 << 4;             // Auflösung nur am Hub
static constexpr uint8_t kHubSetQuiz = 1 << 5;     // the round asks for its right answer
static constexpr uint8_t kHubSetHubOnly = 1 << 6;  // correct is set at the hub only
static constexpr uint8_t kHubSetPoll = 1 << 7;     // the console's round is an Abstimmung
// HubStateMsg set2: Töne of the hub's session, a game::Tones in bits 0-1
// plus one (0 = not sent).
static constexpr uint8_t kHubSet2Tones = 0x03;
// Since 2026-12-17, for the Presenter-Zeile of a Tutor-Hub
// (display::PresenterCtx): what Buzz of the Presenter-Buzzer starts while
// ready in bits 2-3 (display::PresenterReady), more than one step in Ablauf
// in bit 4, the kind of round offered in bits 5-7 (display::HubPreset).
static constexpr uint8_t kHubSet2ReadyShift = 2;
static constexpr uint8_t kHubSet2Ready = 3 << kHubSet2ReadyShift;
static constexpr uint8_t kHubSet2FlowMore = 1 << 4;
static constexpr uint8_t kHubSet2OfferShift = 5;
static constexpr uint8_t kHubSet2Offer = 7 << kHubSet2OfferShift;

// HubStateMsg pause: the session pauses, who started it (Bridge::PauseBy) in
// bits 0-1; the first press counts (display::HubView::firstOnly); a
// program's game runs (display::HubView::direct).
static constexpr uint8_t kHubPauseBy = 0x03;
// Buzzer teilen (Share.h): the share::Mode in bits 2-3.
static constexpr uint8_t kHubShareShift = 2;
static constexpr uint8_t kHubShare = 3 << kHubShareShift;
static constexpr uint8_t kHubPauseFirstOnly = 1 << 5;
static constexpr uint8_t kHubPauseGame = 1 << 6;
static constexpr uint8_t kHubPause = 1 << 7;

static constexpr uint8_t kHubOrder = 8;    // race: arrivals listed
static constexpr uint8_t kHubValues = 25;  // counts per value 0-24

// What the main hub's screen shows of its session and round: counts and
// numbers only, never who answered what.
struct __attribute__((packed)) HubStateMsg {
    HubSyncHead s;
    uint8_t flags;
    uint8_t flags2;
    uint8_t channel;
    uint8_t type;   // RoundType
    uint8_t phase;  // Phase
    // Choice: the right key value 1-5; while open the answer the main hub
    // marked ahead, 0 = none. With kHubSt2Multi a mask (kHubCorrectMarks).
    uint8_t correct;
    uint16_t round;
    uint16_t roundNo;
    uint32_t sessionMs;
    uint32_t countdownMs;
    uint32_t remainingMs;  // at the moment of sending
    uint16_t keyMask;
    uint16_t members, present, answered, answering, winner;
    uint8_t min, max;
    uint8_t roundSeconds;
    uint16_t quizNo;
    uint8_t pickCount, pickCols;
    uint16_t picked;
    uint32_t valueSum;
    uint16_t valueCount;
    uint8_t orderCount;
    uint16_t order[kHubOrder];
    uint16_t counts[kHubValues];
    // Members out of reach that gave an answer in the round
    // (HubView::answeredAway).
    uint16_t answeredAway;
    // kHubSet* and the hub's round as its HubPreset + 1 (0 = not the hub's).
    uint8_t set;
    uint8_t preset;
    uint8_t set2;  // kHubSet2*
    // Since 2026-12-21, absent from an older hub. For the Pausenblatt of a
    // Tutor-Hub: how the round is held (holdByte), kHubPause* and kHubShare.
    uint8_t hold;
    uint8_t pause;
    // Corrections (#589). Schnellrunde: the verdict on each arrival of order,
    // two bits each (display::packVerdicts).
    uint16_t verdicts;
    // One corrected earlier round as it stands now, each in turn: its id, 0 =
    // none; its right answers (the low bits) with kHubFixStruck; its verdicts.
    uint16_t fixRound;
    uint8_t fixRights;
    uint16_t fixVerdicts;
    // The hub's own round (owner, 2026-12-21): the seconds its time runs once
    // "Zeit starten" starts it, 0 = it does not wait; kHubRound*.
    uint8_t clockWait;
    uint8_t own;
};
static constexpr uint8_t kHubFixStruck = 1 << 7;
// HubStateMsg own: seconds until the round closes by itself (0 = it does
// not), the Proberunde, the setting "nach dem Vorlesen", a Kennenlernfrage.
static constexpr uint8_t kHubRoundCloses = 0x07;
static constexpr uint8_t kHubRoundPractice = 1 << 3;
static constexpr uint8_t kHubRoundReadFirst = 1 << 4;
static constexpr uint8_t kHubRoundMeet = 1 << 5;
static constexpr size_t kHubStateMinLen = offsetof(HubStateMsg, hold);
static_assert(kHubStateMinLen == 142 && offsetof(HubStateMsg, verdicts) == 144 &&
                  offsetof(HubStateMsg, clockWait) == 151 && sizeof(HubStateMsg) == 153,
              "HubStateMsg layout");

// HubMember flags.
static constexpr uint8_t kHubMbTeacher = 1 << 0;
static constexpr uint8_t kHubMbAnonymous = 1 << 1;
static constexpr uint8_t kHubMbDark = 1 << 2;
static constexpr uint8_t kHubMbAnswered = 1 << 3;
static constexpr uint8_t kHubMbUsb = 1 << 4;
static constexpr uint8_t kHubMbOutdated = 1 << 5;
static constexpr uint8_t kHubMbCharging = 1 << 6;  // since 2026-12-15
static constexpr uint8_t kHubMbOperator = 1 << 7;  // since #573
// HubMember outcome: the outcome in the low bits, the Lage the device is
// held in (0 = unknown) in bits 2-4 (since 2026-12-21), kHubMbKid on top (#573).
static constexpr uint8_t kHubMbOutcome = 0x03;
static constexpr uint8_t kHubMbLageShift = 2;
static constexpr uint8_t kHubMbLage = 7 << kHubMbLageShift;
static constexpr uint8_t kHubMbKid = 1 << 7;

struct __attribute__((packed)) HubMember {
    uint8_t mac[6];
    uint16_t n;
    uint16_t pseudo;
    uint16_t nameNo;
    uint8_t state;    // display::HubDev::State
    uint8_t flags;    // kHubMb*
    uint8_t outcome;  // kHubMbOutcome: 0 none, 1 right, 2 wrong, 3 no answer; kHubMbKid
    uint8_t avatar;
    uint8_t battery;
    int8_t rssi;
    char name[12];  // display name, cut, zero-padded; empty for an anonymous device
    // display::HubDev value (0 for an anonymous device) and score.
    uint8_t value;
    uint8_t score;
};
static_assert(sizeof(HubMember) == 32, "HubMember layout");

static constexpr uint8_t kHubMembersPerFrame = 6;
struct __attribute__((packed)) HubMembersMsg {
    HubSyncHead s;
    uint8_t total;  // members in the list
    uint8_t first;  // index of member[0] in the list
    uint8_t count;  // entries in member
    HubMember member[kHubMembersPerFrame];
};
static constexpr size_t kHubMembersHeadLen = offsetof(HubMembersMsg, member);
static_assert(kHubMembersHeadLen == 24, "HubMembersMsg layout");

// The round's question as text: category, question, answers 1-4 and the
// solution, each ended by 0x1F, cut into parts.
static constexpr uint8_t kHubTextPart = 176;
static constexpr uint8_t kHubTextParts = 5;
static constexpr char kHubTextSep = 0x1F;
struct __attribute__((packed)) HubTextMsg {
    HubSyncHead s;
    uint16_t round;  // the round the question belongs to
    uint16_t hash;   // of the whole text: the parts of one text share it
    uint8_t part;    // 0 to parts - 1
    uint8_t parts;
    uint8_t count;    // answers 0-4
    uint8_t correct;  // the right answer 1-4, 0 = none
    uint8_t len;      // bytes in text
    char text[kHubTextPart];
};
static constexpr size_t kHubTextHeadLen = offsetof(HubTextMsg, text);
static_assert(kHubTextHeadLen == 30, "HubTextMsg layout");

// An action of a tutor hub's touch screen. cmd is the display::HubCmd::Kind
// value (its values travel on the radio: append only).
struct __attribute__((packed)) HubRequestMsg {
    HubSyncHead s;   // hub: the tutor; session: the main hub's session it showed
    uint16_t seq;    // per tutor, +1 per action; its repeats carry the same
    uint16_t round;  // the round the tutor showed, 0 = none
    uint8_t cmd;
    uint8_t a;
    uint16_t b;
    uint8_t mac[6];
};
static_assert(sizeof(HubRequestMsg) == 35, "HubRequestMsg layout");

// The Ablauf of the main hub's own session for its Tutor-Hubs (#593), in
// three parts (HubFlowHead part). Sent when it changes, repeated slowly.
enum class HubFlowPart : uint8_t {
    List = 0,      // every step in order (HubFlowMsg)
    Word = 1,      // one word of the list (HubFlowWordMsg)
    Question = 2,  // a part of the question offered next, once a Tutor-Hub
                   // asked for it (HubFlowTextMsg)
    // The Ablauf a client on the main hub's cable leads (display::HubCards).
    Cards = 3,       // the order, and a hash of everything else (HubCardsMsg)
    CardData = 4,    // the content of some cards (HubCardsPackMsg)
    CardLabels = 5,  // a part of a list to choose from (HubCardsLabelsMsg)
    CardWords = 6,   // title, undo and why, or a note (HubCardsWordsMsg)
    CardText = 7,    // a part of the question a Tutor-Hub opened
                     // (HubFlowTextMsg with offer = the card's key, correct 0)
};
struct __attribute__((packed)) HubFlowHead {
    HubSyncHead s;
    uint8_t part;  // HubFlowPart
};
// A step: its id, what it is and its settings (display::Flow).
struct __attribute__((packed)) HubFlowStep {
    uint8_t id;
    uint8_t step;
    uint8_t set;
    uint16_t by;  // display::flowHub of the Tutor-Hub that changed it last, 0 = the main hub
};
// The last action of a Tutor-Hub the main hub took up for the Ablauf.
struct __attribute__((packed)) HubFlowAck {
    uint16_t hub;  // display::flowHub, 0 = none
    uint16_t seq;  // HubRequestMsg seq
};
static constexpr uint8_t kHubFlowSteps = 24;
static constexpr uint8_t kHubFlowAcks = 4;
struct __attribute__((packed)) HubFlowMsg {
    HubFlowHead f;
    uint8_t flags;    // kHubFlow*
    uint8_t catalog;  // bits 0-1 HubQuiz::State, bits 2-4 the level
    uint8_t cat;      // the allowed Kategorie, 0xFF = every one
    uint16_t open;    // questions of it not played yet
    uint16_t offer;   // names the question offered next, 0 = none
    uint8_t max;      // steps the list takes
    uint8_t count;    // steps in step
    uint8_t each;     // bytes per step; a later version appends to each
    HubFlowAck ack[kHubFlowAcks];
    HubFlowStep step[kHubFlowSteps];
};
static constexpr uint8_t kHubFlowQuiz = 1 << 0;   // a Zufallsquiz goes on after the steps
static constexpr uint8_t kHubFlowEmpty = 1 << 1;  // no question left for it
static constexpr size_t kHubFlowHeadLen = offsetof(HubFlowMsg, step);
static_assert(kHubFlowHeadLen == 48 && sizeof(HubFlowStep) == 5, "HubFlowMsg layout");

struct __attribute__((packed)) HubFlowWordMsg {
    HubFlowHead f;
    uint8_t what;  // 0 the name of the allowed Kategorie, 1 the category of
                   // the question offered next
    uint16_t of;   // HubFlowMsg cat or offer: the one it belongs to
    uint8_t len;   // bytes in text
    char text[48];
};
static constexpr size_t kHubFlowWordHeadLen = offsetof(HubFlowWordMsg, text);

// The question offered next as text, cut as in HubTextMsg.
struct __attribute__((packed)) HubFlowTextMsg {
    HubFlowHead f;
    uint16_t offer;  // HubFlowMsg offer
    uint8_t part;    // 0 to parts - 1
    uint8_t parts;
    uint8_t count;    // answers 0-4
    uint8_t correct;  // the right answer 1-4, 0 = none
    uint8_t len;      // bytes in text
    char text[kHubTextPart];
};
static constexpr size_t kHubFlowTextHeadLen = offsetof(HubFlowTextMsg, text);

// The client's Ablauf (#593). The hashes let a Tutor-Hub know what of it is
// still to come.
static constexpr uint8_t kHubCards = 12;
static constexpr uint8_t kHubCardLists = 4;
struct __attribute__((packed)) HubCardsEntry {
    uint8_t key;
    uint16_t hash;  // of the card's content
};
struct __attribute__((packed)) HubCardsMsg {
    HubFlowHead f;
    uint8_t flags;  // kHubCards*
    uint8_t more;
    uint16_t words;                  // hash of title, undo and why
    uint16_t labels[kHubCardLists];  // of each list to choose from
    HubFlowAck ack[kHubFlowAcks];    // the last action the client answered
    uint8_t count;                   // entries in card
    uint8_t each;                    // bytes per entry; a later version appends to each
    HubCardsEntry card[kHubCards];
};
static constexpr uint8_t kHubCardsOn = 1 << 0;
static constexpr uint8_t kHubCardsAdd = 1 << 1;
static constexpr uint8_t kHubCardsFree = 1 << 2;
static constexpr size_t kHubCardsHeadLen = offsetof(HubCardsMsg, card);
static_assert(kHubCardsHeadLen == 52 && sizeof(HubCardsEntry) == 3, "HubCardsMsg layout");

// Cards one after the other: this head, the title, the line.
struct __attribute__((packed)) HubCardHead {
    uint8_t key;
    uint8_t kind;   // display::HubCard::Kind
    uint8_t flags;  // HubCard::kNow, kLocked, kAfter
    uint8_t can;    // a bit per display::CardDo
    uint8_t category, style;
    uint32_t styles;
    uint8_t title, line;  // bytes of each
};
static_assert(sizeof(HubCardHead) == 12, "HubCardHead layout");
static constexpr size_t kHubCardsPack = 206 - sizeof(HubFlowHead) - 1;
struct __attribute__((packed)) HubCardsPackMsg {
    HubFlowHead f;
    uint8_t len;  // bytes in data
    uint8_t data[kHubCardsPack];
};
// Labels one after the other, each its length and its text.
struct __attribute__((packed)) HubCardsLabelsMsg {
    HubFlowHead f;
    uint8_t list;   // display::CardList
    uint16_t hash;  // HubCardsMsg labels: the parts of one list share it
    uint8_t n;      // labels of the whole list
    uint8_t from;   // the first one here
    uint8_t len;    // bytes in data
    uint8_t data[kHubCardsPack - 5];
};
struct __attribute__((packed)) HubCardsWordsMsg {
    HubFlowHead f;
    uint16_t hub, seq;  // the note on this action (HubFlowAck); 0 = the words
    uint8_t len;        // bytes in data: the texts, each ended by kHubTextSep
    char data[kHubCardsPack - 4];
};
// What the mesh carries of a HubSync frame.
static_assert(sizeof(HubFlowMsg) <= 206 && sizeof(HubFlowTextMsg) <= 206, "HubFlow frames");
static_assert(sizeof(HubCardsMsg) <= 206 && sizeof(HubCardsPackMsg) <= 206 &&
                  sizeof(HubCardsLabelsMsg) <= 206 && sizeof(HubCardsWordsMsg) <= 206,
              "HubCards frames");

// The fixed head each kind needs at least.
inline size_t hubSyncMinLen(uint8_t kind) {
    switch ((HubSyncKind)kind) {
        case HubSyncKind::Announce:
            return sizeof(HubAnnounceMsg);
        case HubSyncKind::State:
            return kHubStateMinLen;
        case HubSyncKind::Members:
            return kHubMembersHeadLen;
        case HubSyncKind::Text:
            return kHubTextHeadLen;
        case HubSyncKind::Request:
            return sizeof(HubRequestMsg);
        case HubSyncKind::Flow:
            return sizeof(HubFlowHead);
    }
    // A later kind: passed on in the mesh, HubSync leaves it.
    return sizeof(HubSyncHead);
}

// The longest module message: the body of a sealed core frame holds at most
// 226 bytes (core::kBodyMaxSealed, docs/protocol.md).
static constexpr size_t kMaxFrameLen = sizeof(QuizStateMsg);
static_assert(kMaxFrameLen <= 226, "a sealed core frame holds every quiz frame");
static_assert(sizeof(QuizKeysMsg) <= kMaxFrameLen, "RxRing slots hold every quiz frame");
static_assert(sizeof(QuizShowMsg) <= kMaxFrameLen && sizeof(QuizSceneMsg) <= kMaxFrameLen &&
                  sizeof(QuizEffectMsg) <= kMaxFrameLen && sizeof(QuizLedsMsg) <= kMaxFrameLen &&
                  sizeof(QuizDirectMsg) <= kMaxFrameLen && sizeof(QuizRawMsg) <= kMaxFrameLen &&
                  sizeof(QuizLocalMsg) <= kMaxFrameLen && sizeof(QuizMarksMsg) <= kMaxFrameLen &&
                  sizeof(QuizLooksMsg) <= kMaxFrameLen && sizeof(QuizTiltMsg) <= kMaxFrameLen &&
                  sizeof(QuizPaletteMsg) <= kMaxFrameLen &&
                  sizeof(QuizKeyColorsMsg) <= kMaxFrameLen,
              "RxRing slots hold every quiz frame");
static_assert(sizeof(QuizSoundMsg) <= kMaxFrameLen, "RxRing slots hold every quiz frame");
static_assert(sizeof(HubStateMsg) <= kMaxFrameLen && sizeof(HubMembersMsg) <= kMaxFrameLen &&
                  sizeof(HubTextMsg) <= kMaxFrameLen && sizeof(HubAnnounceMsg) <= kMaxFrameLen,
              "RxRing slots hold every quiz frame");

inline bool isQuizType(uint8_t type) {
    return (type >= kMsgQuizInvite && type <= kMsgQuizChannel) || type == kMsgQuizKeys ||
           type == kMsgQuizRules || type == kMsgQuizTeacher || type == kMsgQuizLive ||
           (type >= kMsgQuizShow && type <= kMsgQuizRaw) || type == kMsgQuizLocal ||
           type == kMsgQuizMarks || type == kMsgQuizSound || type == kMsgQuizLooks ||
           type == kMsgQuizTilt || type == kMsgHubSync || type == kMsgQuizPalette ||
           type == kMsgQuizKeyColors;
}

// Framing: the length of the part of a frame this firmware knows, 0 when
// the frame is broken. Fixed frames need their size, QuizState its head plus
// echoCount echo bytes, echoCount <= kEchoPageSize, QuizMarks likewise with
// count, QuizKeys its head plus count presses (1 to kKeyLogDepth), QuizShow
// its head plus the layers of its counts (each at most kShowLayersMax),
// QuizScene, QuizEffect and QuizDirect their head plus mapBytes target bytes,
// QuizRaw its head plus count events (1 to kRawDepth), QuizLocal its head
// plus count entries (1 to kLocalPerFrame), QuizTilt x and y within
// -100..100, HubSync the head of its kind (hubSyncMinLen), QuizPalette its
// head plus 3 bytes per value (count at most kScaleMaxSteps). A frame may be
// longer: later versions of the module add fields at the end
// (docs/protocol.md, "Modules"), and receivers skip them.
inline size_t quizFrameNeed(const uint8_t* d, size_t len) {
    if (len < 1) return 0;
    switch (d[0]) {
        case kMsgQuizInvite:
            return sizeof(QuizInviteMsg);
        case kMsgQuizState: {
            if (len < kQuizStateHeadLen) return 0;
            uint8_t count = d[offsetof(QuizStateMsg, echoCount)];
            return count <= kEchoPageSize ? kQuizStateHeadLen + count : 0;
        }
        case kMsgQuizReport:
            return sizeof(QuizReportMsg);
        case kMsgQuizStatus:
            return kQuizStatusMin;
        case kMsgQuizAdmit:
            return sizeof(QuizAdmitMsg);
        case kMsgQuizRelease:
            return sizeof(QuizReleaseMsg);
        case kMsgQuizChannel:
            return sizeof(QuizChannelMsg);
        case kMsgQuizRules:
            return sizeof(QuizRulesMsg);
        case kMsgQuizTeacher:
            return sizeof(QuizTeacherMsg);
        case kMsgQuizLive:
            return sizeof(QuizLiveMsg);
        case kMsgQuizMarks: {
            if (len < kQuizMarksHeadLen) return 0;
            uint8_t count = d[offsetof(QuizMarksMsg, count)];
            return count <= kEchoPageSize ? kQuizMarksHeadLen + count : 0;
        }
        case kMsgQuizSound: {
            if (len < kQuizSoundHeadLen) return 0;
            uint8_t count = d[offsetof(QuizSoundMsg, count)];
            uint8_t mapBytes = d[offsetof(QuizSoundMsg, mapBytes)];
            size_t need = soundFrameLen(mapBytes, count);
            return count <= sound::kMaxSteps && mapBytes <= kTargetBytes &&
                           need <= sizeof(QuizSoundMsg)
                       ? need
                       : 0;
        }
        case kMsgQuizLooks: {
            if (len < kQuizLooksHeadLen) return 0;
            uint8_t count = d[offsetof(QuizLooksMsg, count)];
            return count <= kLooksPerFrame ? kQuizLooksHeadLen + (size_t)count * sizeof(QuizLook)
                                           : 0;
        }
        case kMsgQuizKeys: {
            if (len < kQuizKeysHeadLen) return 0;
            uint8_t count = d[offsetof(QuizKeysMsg, count)];
            return count >= 1 && count <= kKeyLogDepth
                       ? kQuizKeysHeadLen + (size_t)count * sizeof(QuizKey)
                       : 0;
        }
        case kMsgQuizShow: {
            if (len < kQuizShowHeadLen) return 0;
            const uint8_t* count = d + offsetof(QuizShowMsg, count);
            for (uint8_t s = 0; s < kShowStates; s++)
                if (count[s] > kShowLayersMax) return 0;
            return kQuizShowHeadLen + (size_t)showLayerCount(count) * sizeof(ShowLayer);
        }
        case kMsgQuizScene:
            return len >= kQuizSceneHeadLen && d[offsetof(QuizSceneMsg, count)] <= kShowLayersMax &&
                           d[offsetof(QuizSceneMsg, mapBytes)] <= kTargetBytes
                       ? kQuizSceneHeadLen + d[offsetof(QuizSceneMsg, mapBytes)]
                       : 0;
        case kMsgQuizEffect:
            return len >= kQuizEffectHeadLen && d[offsetof(QuizEffectMsg, mapBytes)] <= kTargetBytes
                       ? kQuizEffectHeadLen + d[offsetof(QuizEffectMsg, mapBytes)]
                       : 0;
        case kMsgQuizDirect:
            return len >= kQuizDirectHeadLen && d[offsetof(QuizDirectMsg, mapBytes)] <= kTargetBytes
                       ? kQuizDirectHeadLen + d[offsetof(QuizDirectMsg, mapBytes)]
                       : 0;
        case kMsgQuizLeds:
            return sizeof(QuizLedsMsg);
        case kMsgQuizRaw: {
            if (len < kQuizRawHeadLen) return 0;
            uint8_t count = d[offsetof(QuizRawMsg, count)];
            return count >= 1 && count <= kRawDepth
                       ? kQuizRawHeadLen + (size_t)count * sizeof(QuizRawEvent)
                       : 0;
        }
        case kMsgQuizLocal: {
            if (len < kQuizLocalHeadLen) return 0;
            uint8_t count = d[offsetof(QuizLocalMsg, count)];
            return count >= 1 && count <= kLocalPerFrame
                       ? kQuizLocalHeadLen + (size_t)count * sizeof(LocalEntry)
                       : 0;
        }
        case kMsgHubSync:
            return len >= sizeof(HubSyncHead) ? hubSyncMinLen(d[offsetof(HubSyncHead, kind)]) : 0;
        case kMsgQuizPalette: {
            if (len < kQuizPaletteHeadLen) return 0;
            uint8_t count = d[offsetof(QuizPaletteMsg, count)];
            return count <= kScaleMaxSteps ? kQuizPaletteHeadLen + (size_t)count * 3 : 0;
        }
        case kMsgQuizKeyColors:
            return sizeof(QuizKeyColorsMsg);
        case kMsgQuizTilt: {
            if (len < sizeof(QuizTiltMsg)) return 0;
            int8_t x = (int8_t)d[offsetof(QuizTiltMsg, x)], y = (int8_t)d[offsetof(QuizTiltMsg, y)];
            return x >= -100 && x <= 100 && y >= -100 && y <= 100 ? sizeof(QuizTiltMsg) : 0;
        }
        default:
            return 0;
    }
}

inline bool quizFrameLenOk(const uint8_t* d, size_t len) {
    size_t need = quizFrameNeed(d, len);
    return need != 0 && len >= need;
}

// Copies the known part of a validated frame into its struct; the tail of
// QuizStateMsg.echo past echoCount, of QuizMarksMsg.mark and of
// QuizKeysMsg.keys past count stays zero, and what a QuizStatus of 1.0 does
// not have yet. Returns false if the frame is not of type T's kind.
template <typename T>
inline bool decodeFrame(const uint8_t* d, size_t len, uint8_t type, T& out) {
    if (len < 1 || d[0] != type || !quizFrameLenOk(d, len)) return false;
    size_t need = quizFrameNeed(d, len);
    if (need > sizeof(T)) return false;
    if (type == kMsgQuizStatus) need = len < sizeof(T) ? len : sizeof(T);
    memset(&out, 0, sizeof(T));
    memcpy(&out, d, need);
    return true;
}

// On-air length of an encoded frame.
inline size_t stateFrameLen(const QuizStateMsg& m) { return kQuizStateHeadLen + m.echoCount; }
inline size_t keysFrameLen(const QuizKeysMsg& m) {
    return kQuizKeysHeadLen + (size_t)m.count * sizeof(QuizKey);
}
inline size_t showFrameLen(const QuizShowMsg& m) {
    return kQuizShowHeadLen + (size_t)showLayerCount(m.count) * sizeof(ShowLayer);
}
inline size_t rawFrameLen(const QuizRawMsg& m) {
    return kQuizRawHeadLen + (size_t)m.count * sizeof(QuizRawEvent);
}
inline size_t localFrameLen(const QuizLocalMsg& m) {
    return kQuizLocalHeadLen + (size_t)m.count * sizeof(LocalEntry);
}

// Writes the list entry counting after the entries of m when a bit is set;
// returns the frame's length on air.
inline size_t localFrameWithCounting(QuizLocalMsg& m, uint16_t counting) {
    size_t len = localFrameLen(m);
    if (!counting) return len;
    uint8_t* p = (uint8_t*)&m + len;
    p[0] = kLocalListCounting;
    p[1] = sizeof(counting);
    memcpy(p + 2, &counting, sizeof(counting));
    return len + kLocalCountingLen;
}

// The list entry counting of a valid QuizLocal frame d of len bytes; 0
// without one.
inline uint16_t localCounting(const uint8_t* d, size_t len) {
    size_t at = kQuizLocalHeadLen + (size_t)d[offsetof(QuizLocalMsg, count)] * sizeof(LocalEntry);
    while (at + 2 <= len && at + 2 + d[at + 1] <= len) {
        if (d[at] == kLocalListCounting && d[at + 1] >= 2) {
            uint16_t bits;
            memcpy(&bits, d + at + 2, sizeof(bits));
            return bits;
        }
        at += 2 + (size_t)d[at + 1];
    }
    return 0;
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
