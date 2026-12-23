#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "../config/CapWords.h"
#include "../power/PowerReport.h"
#include "DiagReport.h"
#include "FleetConfig.h"
#include "FleetTypes.h"
#include "SettingsReport.h"
#include "Trace.h"

// Radio frames of the fleet package (fleet protocol v0): status from every
// device, commands from the bridge. Packed, no padding,
// little-endian like the ESP32 and the host. The MsgType values are mirrored
// in src/mesh/MeshTypes.h, which static_asserts that both agree.
namespace fleet {

static constexpr uint8_t kMsgFleetStatus = 44;
static constexpr uint8_t kMsgFleetCommand = 45;
static constexpr uint8_t kMsgFleetInfo = 60;
static constexpr uint8_t kMsgFleetTrace = 69;
static constexpr uint8_t kMsgFleetAside = 70;
static constexpr uint8_t kProto = 1;  // `proto` in both frames; receivers drop other values

// Device -> broadcast, every kStatusPeriodMs and at once on a change.
struct __attribute__((packed)) FleetStatusMsg {
    uint8_t type;         // kMsgFleetStatus
    uint8_t proto;        // kProto
    uint16_t number;      // device number, 0 = none
    uint8_t state;        // State
    uint8_t battery;      // percent, kNoBattery = unknown
    uint16_t vbatMv;      // 0 = unknown
    uint8_t charge;       // Charge
    uint8_t target;       // Target
    uint8_t flags;        // kFlagUsb | kFlagWifi
    uint32_t fw;          // firmware build: first 4 bytes of the app image's SHA-256
    uint8_t update;       // Update
    uint8_t updatePct;    // 0-100
    uint8_t updateError;  // UpdateError of the last fleet update
    uint16_t errors;      // kErr* bits
    // The battery's current and consumption (docs/techlog.md).
    energy::Report power;
    // The running number 1-255 of the device's last help mark while it is
    // younger than kHelpReportMs (LightWitch #603), else 0.
    uint8_t help;
    // Volume, brightness and vibration level as the device keeps them
    // (SettingsReport.h).
    SettingsReport settings;
    // The stored WiFi list (LightWitch #585, core/WifiShare.h): the tag of
    // the list a hub handed out (128-255) or a checksum of the names in a
    // list from USB or the web UI (1-127); 0: no list or not reported, see
    // kFlagWifi.
    uint8_t wifiTag;
    uint8_t wifiState;  // WifiState of the device's last try
    // Rest state and radio counters (#601, #602).
    DiagReport diag;
};
static_assert(sizeof(FleetStatusMsg) == 42, "FleetStatusMsg layout");
// The FleetStatus of 1.0 ends before wifiTag; a shorter one is not taken, and
// what is missing after it counts as not reported. A relay on 1.0 passes on
// only this much (src/mesh/MeshRoute.h).
static constexpr size_t kStatusLen10 = offsetof(FleetStatusMsg, wifiTag);
static_assert(kStatusLen10 == 36, "FleetStatusMsg of protocol 1.0");

enum class Op : uint8_t {
    Update = 1,  // arg: Source; pr: PR number for Source::Pr
    Charge = 2,  // arg: Target
    // Devices on battery enter ship mode; devices on USB ignore it. Aimed at
    // a device (the hub's Ausschalten on its card) it also reaches a device
    // in a game session; it reaches parked devices too (opReaches).
    Off = 3,
    Ap = 4,  // arg: minutes of the maintenance AP
    // arg: brightness 0-255 for light 0's brightness override; also reaches
    // devices in a game session
    Brightness = 5,
    // From the hub's device menus (owner, 2026-12-07). Identify to Info and
    // Pair also reach devices in a game session.
    Identify = 6,   // arg: seconds the device blinks, 0 = stop
    Light = 7,      // arg: 0 LEDs dark, 1 lit again
    Role = 8,       // arg: 1 teacher device, 0 player; pr: the hub's room tag (stored)
    Anonymous = 9,  // the device plays anonymously in its session
    Lage = 10,      // arg: game::Lage of the key mapping, 0 = the rounds decide
    Park = 11,      // arg: 1 parked (stored), 0 back
    Reboot = 12,
    Info = 13,  // the device answers with a FleetInfo
    Join = 14,  // pr: session, arg: channel; the device joins that session
    // arg: number of directions (1-kPairMax), 0 = stop; pr: the directions
    // after the centre key, 2 bits each from bit 0 (kPairUp...)
    Pair = 15,
    // arg: volume 0-10 of the piezo (stored, docs/sound.md), 0 = silent;
    // devices without a piezo ignore it. Also reaches devices in a game
    // session; answered with no FleetInfo.
    Volume = 16,
    AutoUpdate = 17,  // arg: 1 on, 0 off (stored)
    Equip = 18,       // arg: caps::kEquip* entry; pr: value (stored)
    // arg: power saving 0 off, 1 gentle (brightness at most kSaveLevel,
    // dimmed kSaveDimMs after the last key, movement or round, no mesh relay
    // while another way exists), 2 strong (also the LED supply off while
    // dimmed). Until USB power comes on or the device restarts; also
    // reaches devices in a game session.
    Save = 19,
    // pr: session, arg: channel. As Join, also from another session of the
    // network: a member says goodbye there and joins this one after its
    // restart (owner, 2026-12-10, a device that went to another room).
    Move = 20,
    // To listed devices only: the device leaves its session, deletes the
    // network key and restarts without one, for another kit to take it in
    // (owner, 2026-12-10). Also reaches devices in a game session.
    Forget = 21,
    // arg: vibration level 0-3 (stored, docs/vibration.md): 0 Aus, 1
    // Leicht, 2 Mittel, 3 Stark; devices without the motor's driver ignore
    // it. Also reaches devices in a game session; answered with no
    // FleetInfo (owner, 2026-12-21: set at the hub like the volume).
    Vibration = 22,
    // To listed devices only: the device sends its event memory (Trace.h) in
    // FleetTrace frames. Also reaches devices in a game session.
    Trace = 23,
};
static constexpr uint8_t kOpLast = 23;

// Whether a device acts on a fleet command with op: in a game session
// (inSession) only on brightness, the hub's ops from Identify on except Join,
// and an off aimed at it (aimed: the command lists targets); parked only on
// the hub's ops, update and off. The hub offers Ausschalten on a device's
// card also in a session and for a parked device.
inline bool opReaches(Op op, bool inSession, bool parked, bool aimed) {
    const bool hubOp = op >= Op::Identify && (uint8_t)op <= kOpLast;
    if (inSession &&
        !(op == Op::Brightness || (hubOp && op != Op::Join) || (op == Op::Off && aimed)))
        return false;
    if (parked && !hubOp && op != Op::Update && op != Op::Off) return false;
    return true;
}

// Pair: the directions of the sequence, in the device's current key mapping.
static constexpr uint8_t kPairUp = 0, kPairRight = 1, kPairDown = 2, kPairLeft = 3;
static constexpr uint8_t kPairMax = 8;
static constexpr uint8_t kPairDone = 0xFF;  // FleetInfo.pair: the whole sequence
enum class Source : uint8_t { Release = 0, Pr = 1 };

// Bridge -> broadcast, sent kCommandRepeats times with the same nonce.
// targetCount 0 addresses every device, otherwise the listed MACs.
struct __attribute__((packed)) FleetCommandMsg {
    uint8_t type;    // kMsgFleetCommand
    uint8_t proto;   // kProto
    uint32_t nonce;  // the same on every repeat; receivers act once per nonce
    uint8_t op;      // Op
    uint8_t arg;
    uint16_t pr;
    uint8_t targetCount;
    uint8_t targets[kMaxTargets][6];
};
static constexpr size_t kCommandHeadLen = offsetof(FleetCommandMsg, targets);
static_assert(kCommandHeadLen == 11, "FleetCommandMsg layout");
static_assert(sizeof(FleetCommandMsg) <= 226, "a sealed core frame holds every fleet command");

// Device -> broadcast: name, role and settings for the hub, on an Info
// command, after a hub op, on each pairing step and once after boot.
// Received directly only (no mesh relay).
struct __attribute__((packed)) FleetInfoMsg {
    uint8_t type;   // kMsgFleetInfo
    uint8_t proto;  // kProto
    uint16_t number;
    uint8_t flags;        // kInfo* bits
    uint8_t lage;         // low nibble: game::Lage it stands in; high nibble: set from the hub
    uint8_t pair;         // pairing: directions done, kPairDone = all; 0 outside pairing
    uint8_t resetReason;  // esp_reset_reason_t
    uint32_t uptimeS;
    uint16_t heapKb;  // free internal heap
    uint8_t channel;  // WiFi channel now
    int8_t txDbm;     // transmit power now
    uint8_t hops;     // mesh hops to the root, 0xFF = no route
    uint8_t battery;  // percent, kNoBattery = unknown
    uint32_t fw;
    char name[16];      // DeviceConfig::deviceName, cut, zero-padded
    caps::Ident ident;  // version, board and capabilities
};
static_assert(sizeof(FleetInfoMsg) == 53, "FleetInfoMsg layout");

// Device -> hub, sealed core frames with the flag up: the event memory in
// parts, on op Trace or with a help mark, never on its own. A relay sends
// them on without knowing them (docs/protocol.md, "Forwarding").
struct __attribute__((packed)) FleetTraceMsg {
    uint8_t type;    // kMsgFleetTrace
    uint8_t proto;   // kProto
    uint8_t mac[6];  // the device the entries are from
    uint16_t number;
    uint8_t id;    // the same in every part of one answer
    uint8_t mark;  // running number of the help mark they belong to, 0 = fetched
    uint8_t part;  // 0 to parts - 1
    uint8_t parts;
    uint32_t now;   // the device's entry time when it sent this part (TraceEntry::at)
    uint8_t flags;  // kTrace*
    uint8_t count;  // entries, or backtrace addresses in the crash part
    union __attribute__((packed)) {
        TraceEntry e[25];
        struct __attribute__((packed)) {
            uint32_t at;  // entry time of the start after the panic
            uint32_t pc;
            char reason[48];
            uint32_t bt[24];
        } crash;
    };
};
static constexpr uint8_t kTraceCrash = 1u << 0;  // this part holds the last panic
static constexpr uint8_t kTracePartEntries = 25;
static constexpr uint8_t kTraceCrashDepth = 24;
static constexpr size_t kTraceHeadLen = offsetof(FleetTraceMsg, e);
static constexpr size_t kTraceCrashHeadLen = offsetof(FleetTraceMsg, crash) + 4 + 4 + 48;
static_assert(kTraceHeadLen == 20, "FleetTraceMsg layout");
static_assert(sizeof(FleetTraceMsg) == 220, "a sealed core frame holds every part");

// FleetAside: buzzers without a session (docs/room-games.md): Feedback, Finde
// deine Gruppe, Farben-Crash. The kinds below 16 come from the hub (flag
// down), the others from the buzzers (flag up).
enum class AsideKind : uint8_t {
    // What the buzzers do: mode with id; the buzzers it lists take their
    // value. End without a list: every buzzer of that id.
    Set = 1,
    Pick = 2,  // Feedback is set up: a press takes the value `next`; e: the ones taken
    Ask = 3,   // every Feedback-Buzzer reports now
    // A Feedback-Buzzer's counts, or the answer to AsideMode::Call.
    Report = 16,
    Picked = 17,  // the Großer Knopf pressed while Pick runs
    Bump = 18,    // Farben-Crash: a shock, with the nearest buzzer of its colour
};
enum class AsideMode : uint8_t {
    End = 0,
    Feedback = 1,  // value: AsideFb
    Call = 2,      // who plays: the free buzzers answer with a Report
    Groups = 3,    // value: the group from 1
    Crash = 4,     // value: index in game::kMarkColors, | kAsideHit
    Over = 5,      // Farben-Crash is over, total: what all reached
};
// What a Feedback-Buzzer counts: one colour each, or with one buzzer all
// three on its keys (Runter red, Links yellow, Hoch green).
enum class AsideFb : uint8_t { Red = 0, Yellow = 1, Green = 2, Keys = 3 };
static constexpr uint8_t kAsideFbColors = 3;
// The colours it counts: bit 0 red, 1 yellow, 2 green.
inline uint8_t asideFbColors(uint8_t fb) {
    return fb == (uint8_t)AsideFb::Keys ? 7 : (uint8_t)(1u << fb);
}
static constexpr uint8_t kAsideHit = 0x80;  // Crash: this buzzer's bump counted just now
static constexpr uint8_t kAsideEnded =
    0x01;  // FleetAsideUpMsg flags: the last counts, back to normal
static constexpr uint8_t kAsideEntries = 28;

struct __attribute__((packed)) AsideEntry {
    uint8_t mac[6];
    uint8_t value;
};
struct __attribute__((packed)) FleetAsideMsg {
    uint8_t type;  // kMsgFleetAside
    uint8_t proto;
    uint8_t kind;    // AsideKind below 16
    uint8_t mode;    // AsideMode; Pick: AsideFb of the next one, 0xFF = all taken
    uint16_t id;     // the run, not 0
    uint8_t rev;     // Set: counts up with each new deal
    uint8_t count;   // entries
    uint16_t leftS;  // Crash: seconds left
    uint16_t total;  // Crash: bumps so far
    uint32_t start;  // Feedback: when it began (UTC, s), 0 = unknown
    AsideEntry e[kAsideEntries];
};
static constexpr size_t kAsideHeadLen = offsetof(FleetAsideMsg, e);
static_assert(kAsideHeadLen == 16, "FleetAsideMsg layout");
static_assert(sizeof(FleetAsideMsg) <= 226, "a sealed core frame holds every entry");

struct __attribute__((packed)) FleetAsideUpMsg {
    uint8_t type;  // kMsgFleetAside
    uint8_t proto;
    uint8_t kind;    // AsideKind from 16
    uint8_t mode;    // AsideMode it is in
    uint8_t mac[6];  // the sender: a relay changes the frame's source
    uint16_t id;
    uint8_t value;
    uint8_t flags;                    // kAsideEnded
    uint16_t counts[kAsideFbColors];  // Report: presses by AsideFb since the start
    uint32_t start;                   // Report: as in FleetAsideMsg
    // Bump: running number of the shock, its age when this frame left, the
    // strongest buzzer of the same colour heard directly after it (zero:
    // none) with its RSSI.
    uint8_t seq;
    uint16_t ageMs;
    uint8_t peer[6];
    int8_t rssi;
};
static_assert(sizeof(FleetAsideUpMsg) == 34, "FleetAsideUpMsg layout");

static constexpr uint8_t kInfoTeacher = 1u << 0;
static constexpr uint8_t kInfoAnonymous = 1u << 1;  // plays anonymously in its session
static constexpr uint8_t kInfoDark = 1u << 2;       // LEDs dark (op Light)
static constexpr uint8_t kInfoParked = 1u << 3;
static constexpr uint8_t kInfoSession = 1u << 4;   // in a game session as participant
static constexpr uint8_t kInfoIdentify = 1u << 5;  // blinks now (op Identify)
static constexpr uint8_t kInfoUsb = 1u << 6;
static constexpr uint8_t kInfoAutoUpdate = 1u << 7;  // auto-update on

inline bool isFleetType(uint8_t type) {
    return type == kMsgFleetStatus || type == kMsgFleetCommand;
}
// These go on over the relays as sealed frames with up or down.
inline bool isFleetPassType(uint8_t type) {
    return type == kMsgFleetTrace || type == kMsgFleetAside;
}
// Every fleet frame, FleetInfo and the isFleetPassType ones included (the
// mesh router relays the isFleetType ones).
inline bool isFleetFrameType(uint8_t type) {
    return isFleetType(type) || type == kMsgFleetInfo || isFleetPassType(type);
}
inline bool asideFromHub(uint8_t kind) { return kind < (uint8_t)AsideKind::Report; }

// Framing: the length of the part of a frame this firmware knows, 0 when
// the frame is broken. FleetStatus and FleetInfo need their size in 1.0,
// FleetCommand its head plus targetCount MACs, targetCount <= kMaxTargets,
// FleetTrace and the hub's FleetAside their head plus their entries. A frame
// may be longer: later versions
// of the module add fields at the end, and receivers skip them.
inline size_t fleetFrameNeed(const uint8_t* d, size_t len) {
    if (len < 1) return 0;
    switch (d[0]) {
        case kMsgFleetStatus:
            return kStatusLen10;
        case kMsgFleetInfo:
            return sizeof(FleetInfoMsg);
        case kMsgFleetCommand: {
            if (len < kCommandHeadLen) return 0;
            uint8_t count = d[offsetof(FleetCommandMsg, targetCount)];
            return count <= kMaxTargets ? kCommandHeadLen + (size_t)count * 6 : 0;
        }
        case kMsgFleetTrace: {
            if (len < kTraceHeadLen) return 0;
            uint8_t count = d[offsetof(FleetTraceMsg, count)];
            if (d[offsetof(FleetTraceMsg, part)] >= d[offsetof(FleetTraceMsg, parts)]) return 0;
            if (d[offsetof(FleetTraceMsg, flags)] & kTraceCrash)
                return count <= kTraceCrashDepth ? kTraceCrashHeadLen + (size_t)count * 4 : 0;
            return count <= kTracePartEntries ? kTraceHeadLen + (size_t)count * sizeof(TraceEntry)
                                              : 0;
        }
        case kMsgFleetAside: {
            if (len < kAsideHeadLen) return 0;
            if (!asideFromHub(d[offsetof(FleetAsideMsg, kind)])) return sizeof(FleetAsideUpMsg);
            uint8_t count = d[offsetof(FleetAsideMsg, count)];
            return count <= kAsideEntries ? kAsideHeadLen + (size_t)count * sizeof(AsideEntry) : 0;
        }
        default:
            return 0;
    }
}

inline bool fleetFrameLenOk(const uint8_t* d, size_t len) {
    size_t need = fleetFrameNeed(d, len);
    return need != 0 && len >= need;
}

inline size_t commandFrameLen(const FleetCommandMsg& m) {
    return kCommandHeadLen + (size_t)m.targetCount * 6;
}
inline size_t traceFrameLen(const FleetTraceMsg& m) {
    return m.flags & kTraceCrash ? kTraceCrashHeadLen + (size_t)m.count * 4
                                 : kTraceHeadLen + (size_t)m.count * sizeof(TraceEntry);
}

inline size_t asideFrameLen(const FleetAsideMsg& m) {
    return kAsideHeadLen + (size_t)m.count * sizeof(AsideEntry);
}

// Copies a validated frame of kind `type` into out, up to the size of T
// (the unused MAC slots of a FleetCommandMsg stay zero). False for another
// kind, bad framing or proto.
template <typename T>
inline bool decodeFleetFrame(const uint8_t* d, size_t len, uint8_t type, T& out) {
    if (len < 2 || d[0] != type || !fleetFrameLenOk(d, len)) return false;
    if (d[1] != kProto) return false;
    memset(&out, 0, sizeof(T));
    memcpy(&out, d, len < sizeof(T) ? len : sizeof(T));
    return true;
}

}  // namespace fleet
