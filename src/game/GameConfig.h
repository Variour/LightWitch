#pragma once
#include <stdint.h>

#include "../led/Brightness.h"

// Every tunable of the game session module in one place. Values marked
// "fixed v0" come from the round format's "Feste Werte in v0" list or the
// gateway protocol; "proposal N" refers to item N of the round format's
// list of decisions for the owner (implemented with its proposed default);
// "firmware" values are not set by the contract docs and were chosen here.
namespace game {

// The two hold times of every key hold (owner, 2026-12-15): short for the
// centre key taking an answer back, a teacher device's command and R2
// bringing the brightness back; long for leaving the session, the
// maintenance AP and switching off. Each hold fills the column while held.
static constexpr uint32_t kShortHoldMs = 1000;
static constexpr uint32_t kLongHoldMs = 3000;

// ── Radio protocol ───────────────────────────────────────────────────────────
// `proto` in every frame header: 1 in v0, 2 since QuizState carries the
// race's answering device (owner, 2026-11-10).
static constexpr uint8_t kProto = 2;
static constexpr uint16_t kMaxNumber = 999;    // fixed v0: device numbers 1-999, 0 = bridge
static constexpr uint16_t kNoNumber = 0xFFFF;  // fixed v0: `origin` of a device without number
static constexpr uint8_t kEchoPageSize = 178;  // fixed v0: echo entries per QuizState frame
static constexpr uint8_t kMinChannel = 1;      // fixed v0: 2.4 GHz channels 1-13 only
static constexpr uint8_t kMaxChannel = 13;
// firmware: v0 defines no way to store a device fleet, so every device is in
// fleet 0 and sees invites for fleet 0 ("all devices") only.
static constexpr uint16_t kDeviceFleet = 0;

// ── Bridge (gateway) radio timing ────────────────────────────────────────────
static constexpr uint32_t kStateRepeat1Ms = 50;           // fixed v0: repeat after 50 ms
static constexpr uint32_t kStateRepeat2Ms = 150;          // fixed v0: and after 150 ms
static constexpr uint32_t kStatePeriodOpenMs = 250;       // fixed v0: then every 250 ms while open
static constexpr uint32_t kStatePeriodIdleMs = 1000;      // fixed v0: otherwise every second
static constexpr uint32_t kStateMinGapMs = 50;            // fixed v0: coalesce faster changes
static constexpr uint32_t kInviteSessionPeriodMs = 1000;  // fixed v0: 1x/s on the session channel
static constexpr uint32_t kInviteHopPeriodMs =
    300;                                           // proposal 13: next foreign channel every 300 ms
static constexpr uint32_t kInviteHopDwellMs = 30;  // proposal 13: back after about 30 ms
static constexpr uint8_t kInvitesPerHop = 2;       // proposal 13: two invites per foreign channel
static constexpr uint32_t kEndReleaseMs = 5000;    // fixed v0: release to all for 5 s
static constexpr uint32_t kReleaseOneMs = 2000;    // fixed v0: single release for 2 s
static constexpr uint32_t kAdmitRepeatMs = 250;    // fixed v0: admit every 250 ms
static constexpr uint32_t kAdmitTimeoutMs = 5000;  // fixed v0: at most 5 s
static constexpr uint32_t kChannelAnnounceMs = 2000;  // fixed v0: announce a channel change 2 s
// Owner (2026-12-10): login may stay open for the whole session. While a
// round is open or a device is in direct mode, the bridge visits the next
// foreign channel only this often (about 1 % of the time off its channel);
// on its own channel it invites every second as before.
static constexpr uint32_t kInviteHopBusyPeriodMs = 3000;
// firmware: what goes with a QuizState and changes only with the round (rules,
// display rules, scene looks, colour marks, avatar looks) goes with every
// state of a burst and then with one state every kCompanionRefreshMs.
static constexpr uint32_t kCompanionRefreshMs = 2000;
// firmware: repeat interval inside the release and channel-change bursts.
static constexpr uint32_t kBurstRepeatMs = 250;
// firmware: pending admits the bridge tracks at once.
static constexpr uint16_t kMaxPendingAdmits = 128;
// firmware: concurrent single releases.
static constexpr uint8_t kMaxPendingReleases = 16;

// ── Bridge USB link ──────────────────────────────────────────────────────────
// Bytes per line to the device: 512 in v0, 2048 since scenes (2026-12-07), so
// a `game round` with `show` and a `game scene` with its targets fit. Lines
// from the device stay below kEventLineMax.
static constexpr uint16_t kLineMax = 2048;
static constexpr uint8_t kLooksPerLine = 6;        // `game looks`: looks per line
static constexpr uint8_t kEventQueueLines = 32;    // fixed v0: queued event lines
static constexpr uint32_t kLinkTimeoutMs = 10000;  // fixed v0: link ends after 10 s of silence
static constexpr uint32_t kRoundFlushMaxMs = 200;  // fixed v0: flush old values before a new round
static constexpr uint8_t kLinkVersion = 0;         // fixed v0: namespace `link` version
static constexpr uint8_t kGameVersion = 0;         // fixed v0: namespace `game` version
static constexpr uint8_t kIdMaxLen = 16;           // fixed v0: string `id` length
static constexpr uint16_t kUsbTxBufferBytes = 4096;  // fixed v0: USB send buffer of about 4 KB
// firmware: USB receive buffer, two full lines.
static constexpr uint16_t kUsbRxBufferBytes = 2 * kLineMax;
// firmware: longest queued event line. The hub's `link hello` reply is the
// longest (about 455 bytes with all its namespaces and caps); keep it at
// least 64 bytes below (test/host/link_hello_test.cpp).
static constexpr uint16_t kEventLineMax = 576;
// owner (2026-12-04): a device that plays anonymously by its own choice gives
// no value under its number. In choice and scale the link reports the sums of
// these devices, and only while at least this many take part.
static constexpr uint16_t kSelfAnonMin = 3;
// owner (2026-12-04): in race and move such a device appears under a number of
// this range, drawn anew for every round.
static constexpr uint16_t kPseudonymMin = 1000;
static constexpr uint16_t kPseudonymMax = 9999;

// ── Radio receive queue ──────────────────────────────────────────────────────
static constexpr uint8_t kRxQueueBridge = 64;       // fixed v0: 64 frames on the bridge
static constexpr uint8_t kRxQueueParticipant = 16;  // firmware: participants hear only the bridge

// ── Participant timing ───────────────────────────────────────────────────────
static constexpr uint32_t kScaleSendDelayMs = 150;  // fixed v0: send 150 ms after the last tap
// firmware: in a round with firstOnly a scale value goes out, and stays,
// this long after the last tap, so a few taps set it.
static constexpr uint32_t kScaleCommitMs = 1000;
// owner (2026-11-10): holding Up or Down in a scale round steps on, after
// kScaleRepeatDelayMs once per kScaleRepeatMs.
static constexpr uint32_t kScaleRepeatDelayMs = 400;
static constexpr uint32_t kScaleRepeatMs = 120;
// Owner (2026-11-14, "LED-Leiste: eine Logik für beide Boards"): the column
// counts kColumnValues places (0-20), on every board. Rev 2 shows them one per
// LED; rev 1 spreads them over its 24 column LEDs (columnGroup(),
// LedEffects.h).
static constexpr uint8_t kColumnValues = 21;
// Owner (2026-11-14, "LED-Leiste: Werte verteilen"): a scale has at most 41
// values (max - min + 1). Up to the column's LED count each value lights its
// group of LEDs; with more, a value between two LEDs lights the nearer one
// and the other one at kLevelBetween (scaleSpot(), GameRender.h).
static constexpr uint8_t kScaleMaxSteps = 41;
static constexpr uint32_t kRetryMinMs = 300;  // fixed v0: resend after 300-600 ms
static constexpr uint32_t kRetryMaxMs = 600;
static constexpr uint32_t kRetryCapMs = 2000;      // fixed v0: doubling up to 2 s
static constexpr uint32_t kJoinRepeatMinMs = 300;  // fixed v0: join request every 300-600 ms
static constexpr uint32_t kJoinRepeatMaxMs = 600;
static constexpr uint32_t kJoinTimeoutMs = 30000;    // fixed v0: give up joining after 30 s
static constexpr uint32_t kInviteVisibleMs = 10000;  // fixed v0: invite shown 10 s after the last
// Owner (2026-12-10): with invites of several sessions a buzz press joins the
// nearest room: invites heard within this time count, straight from the
// bridge before relayed ones, then the strongest. A teacher device bound to
// no hub waits this long after the first invite.
static constexpr uint32_t kInviteCollectMs = 2500;
// A member shows its room colour this long when it joins and on the centre
// key between rounds.
static constexpr uint32_t kRoomFlashMs = 1500;
static constexpr uint32_t kRejoinListenMs = 10000;     // fixed v0 / proposal 15: wait 10 s at boot
static constexpr uint32_t kNoGatewayWarnMs = 3000;     // fixed v0: "no connection" after 3 s
static constexpr uint32_t kNoGatewaySearchMs = 10000;  // fixed v0: channel search after 10 s
// Owner (2026-12-09): a device whose session goes silent falls back to
// normal by itself and joins the next session like any device. The gateway
// sends its session at least every second while the hub runs.
static constexpr uint32_t kAutoReleaseMs = 60000;     // leave after 60 s without the session
static constexpr uint32_t kForeignSessionMs = 10000;  // leave on a foreign invite after 10 s
static constexpr uint32_t kSearchDwellMs = 600;       // mesh concept: about 0.6 s per channel
static constexpr uint32_t kStatusPeriodMs = 15000;    // fixed v0: status about every 15 s
// firmware: the status interval is drawn from kStatusPeriodMs +- kStatusJitterMs.
static constexpr uint32_t kStatusJitterMs = 1500;
static constexpr uint32_t kAdmittedShowMs = 2000;       // fixed v0: ring green for 2 s
static constexpr uint32_t kLeaveComboMs = kLongHoldMs;  // proposal 14: BUZZ + ENTER held
// The help key (owner, 2026-12-15, #603, src/fleet/HelpKey.h): the status
// carries a mark's running number this long; in a session a member sends a
// QuizStatus at once and kHelpRepeats more, kHelpRepeatMs apart.
static constexpr uint32_t kHelpReportMs = 60000;
static constexpr uint8_t kHelpRepeats = 2;
static constexpr uint32_t kHelpRepeatMs = 400;
// Owner (2026-12-10): a member switched off or leaving with the combination
// says goodbye with this many statuses at once (kByeOff, kByeLeave).
static constexpr uint8_t kByeRepeats = 3;
// firmware: a member treats login as open while invites arrived this recently
// (the bridge sends one per second on the session channel).
static constexpr uint32_t kLoginOpenHoldMs = 2500;
// firmware: delay between "all LEDs off" and the restart, so the LEDs update.
static constexpr uint32_t kLeaveRestartDelayMs = 200;
// proposal 11: the scale column pulses until the echo matches (the keys
// follow kLevelFree instead).
static constexpr bool kPulseUntilConfirmed = true;

// ── Orientation and move rounds (firmware spec "Lage v0") ────────────────────
static constexpr uint32_t kLageSettleMs = 2000;  // decided: a new orientation counts after 2 s
// owner (2026-12-11, "Voll automatisch"): with hold auto a new orientation
// counts after 1 s; the other holds keep kLageSettleMs.
static constexpr uint32_t kLageAutoSettleMs = 1000;
// owner (2026-11-28): the orientation comes from the accelerometer, read every
// kLagePollMs in a session (Lage.h lageFromAccel). It counts only when clear:
// at least kLageTiltMinG of gravity in the front's plane (30 degrees out of
// flat) within 30 degrees of one edge's axis (cos 30 = kLageAxisCos); flat
// front up is |z| above kLageFlatG.
static constexpr uint32_t kLagePollMs = 100;
static constexpr float kLageTiltMinG = 0.5f;
static constexpr float kLageAxisCos = 0.866f;
static constexpr float kLageFlatG = 0.8f;
// owner (2026-11-28, since 2026-12-07 only with hold waehlen): a new
// orientation does not switch by itself: one white light runs around the ring
// once per kLageOfferRunMs (toward the turn) and Enter pulses; Enter takes it.
static constexpr uint32_t kLageOfferRunMs = 1400;
// firmware: a device that comes to meet a required hold shows a green ring
// this long.
static constexpr uint32_t kLageFulfilledShowMs = 1000;
// owner (2026-12-07): the centre key takes an answer back only when held this
// long; a tap does nothing to it.
static constexpr uint32_t kReleaseHoldMs = kShortHoldMs;
static constexpr uint8_t kKeyLogDepth = 8;  // decided: unacknowledged presses a device keeps
// firmware: accepted presses the bridge holds until their USB line is written.
static constexpr uint8_t kKeyQueueBridge = 64;
// firmware: live views (QuizLive) the bridge holds until their USB line is written.
static constexpr uint8_t kLiveQueueBridge = 32;
// firmware: a device sends each new live view kLiveRepeats more times, the
// first kLiveRepeatGapMs later, each next one a gap longer (0, 150, 450 ms):
// one of them misses the bridge's invite hop (kInviteHopDwellMs).
static constexpr uint8_t kLiveRepeats = 2;
static constexpr uint32_t kLiveRepeatGapMs = 150;
// firmware: change animation. The direction colours move one key per step,
// below 3 changes per second; then one LED runs through the column.
static constexpr uint32_t kLageAnimStepMs = 350;
static constexpr uint32_t kLageAnimColumnMs = 720;
// firmware: status dot pulse while the device does not meet a required hold
// (0.5 Hz).
static constexpr uint32_t kLockPulseMs = 2000;
// owner (2026-12-11, LightWitch #575): a device that does not stand in the
// orientation a round or pause requires shows the turn: one white light runs
// around the ring toward it, once per kLageOfferRunMs, like an offered
// orientation; to or from flat the ring pulses white once per kLockPulseMs.
// Once it stands in it between rounds, Enter pulses white until it is
// pressed (the console's turn message takes the centre key as the
// confirmation).

// ── Scenes and direct mode (Buzzer API levels 2 and 3, 2026-12-07) ───────────
// firmware: different scene looks the bridge keeps at once; each goes out as
// its own QuizScene frame after every QuizState.
static constexpr uint8_t kSceneLooks = 8;
// firmware: numbers a `game scene` or `game effect` line lists at most, so
// its reply fits an event line; null reaches every device.
static constexpr uint8_t kTargetsMax = 60;
// firmware: a flash goes out kEffectRepeats times, kEffectRepeatMs apart,
// with one seq.
static constexpr uint8_t kEffectRepeats = 3;
static constexpr uint32_t kEffectRepeatMs = 50;
// firmware: a sound goes out kSoundRepeats times, kSoundRepeatMs apart, with
// one seq (docs/sound.md).
static constexpr uint8_t kSoundRepeats = 2;
static constexpr uint32_t kSoundRepeatMs = 30;
// LedEffects rule (nothing blinks faster than 3 Hz): a flash starts at most
// once per kFlashMinGapMs.
static constexpr uint32_t kFlashMinGapMs = 333;
// Buzzer API: devices in direct mode at once (a game on up to 60 buzzers,
// 2026-12-07; 10 before).
static constexpr uint8_t kDirectMax = 60;
// firmware: pictures of devices in direct mode the bridge repeats after each
// QuizState, in turn; a new picture goes out at once.
static constexpr uint8_t kLedsPerState = 10;
// firmware: the list form of `game direct` names at most this many devices
// it could not switch, so its reply stays one short line.
static constexpr uint8_t kDirectFailedMax = 8;
// firmware: a device leaves direct mode once no QuizDirect named it for this
// long (the bridge sends one after every QuizState).
static constexpr uint32_t kDirectHoldMs = 5000;
// firmware: a device in direct mode keeps its newest kRawDepth key edges and
// orientation changes and sends them with every new one: once while its
// radio confirms frames to its parent (MeshRoute::upAcked; an unconfirmed
// frame goes out again as a broadcast), else kRawRepeats times kRawRepeatMs
// apart.
static constexpr uint8_t kRawDepth = 4;
static constexpr uint8_t kRawRepeats = 3;
static constexpr uint32_t kRawRepeatMs = 40;
// firmware: raw events (QuizRaw) the bridge holds until their USB line is written.
static constexpr uint8_t kRawQueueBridge = 64;
// Buzzer API: counting in direct mode (direct.set count, link `game count`,
// owner 2026-12-18): the first press of the buzz key goes out at once as its
// key edges, the buzzer counts the presses after it and sends their number
// every kCountReportMs, until a report time passes without a press. A
// spamming player then sends 2 frames a second instead of one per edge.
static constexpr uint32_t kCountReportMs = 500;
// ── Beat and hold in direct mode (Buzzer API direct.beat, direct.hold) ──────
// Buzzer API: period of a beat, 3 per second (the fastest anything blinks)
// to one per 2 s.
static constexpr uint16_t kBeatPeriodMinMs = 333;
static constexpr uint16_t kBeatPeriodMaxMs = 2000;
// Buzzer API: the beat's click on a sounder lasts this long from each full
// moment; the ring shows a press's rating this long after it.
static constexpr uint32_t kBeatFullMs = 90;
static constexpr uint32_t kBeatRatedMs = 220;
// Buzzer API: time a hold takes to fill the column; once full the column is
// white for kHoldDoneMs (the house way of showing a hold; owner, 2026-12-07:
// every hold shows at once how far it is, see renderHold in GameRender.h).
static constexpr uint16_t kHoldMinMs = 200;
static constexpr uint16_t kHoldMaxMs = 5000;
static constexpr uint32_t kHoldDoneMs = 300;
// firmware: a new beat or hold goes out at once, kLocalRepeats times
// kLocalRepeatMs apart; every one again after each QuizState (4 times a
// second while a round is open).
static constexpr uint8_t kLocalRepeats = 1;
static constexpr uint32_t kLocalRepeatMs = 40;
// Buzzer API: tilt in direct mode, reports per second; at most
// kTiltDevicesMax devices at once.
static constexpr uint8_t kTiltHzMin = 5;
static constexpr uint8_t kTiltHzMax = 20;
static constexpr uint8_t kTiltDevicesMax = 12;
// Buzzer API: 100 = kDirectTiltRangeDeg from the zero posture; a device
// sends a change of at least kDirectTiltStep, and its tilt at least every
// kDirectTiltRefreshMs.
static constexpr float kDirectTiltRangeDeg = 45.0f;
static constexpr uint8_t kDirectTiltStep = 2;
static constexpr uint32_t kDirectTiltRefreshMs = 1000;
// firmware: the accelerometer is read every kTiltReadMs and smoothed over
// kDirectTiltSmoothMs; the gateway writes one `tilt` line per kTiltLineMs.
static constexpr uint32_t kDirectTiltSmoothMs = 50;
static constexpr uint32_t kTiltLineMs = 50;
// firmware: layer pattern run, one run up the column per kShowRunMs.
static constexpr uint32_t kShowRunMs = 1000;

// ── LEDs ─────────────────────────────────────────────────────────────────────
// The Buzzerboard's LED chain, one SK6812MINI-E chain per board; chain index
// = LEDn - 1. The column runs from LED1 at the bottom to the USB-C edge, the
// ring runs clockwise from its lower left.
//
// Owner (2026-11-14, "Buzzer-Ring"; SYSTEM.md v7): every board draws the ring
// as kRingPlaces places, 45 degrees apart, place 0 at the top (the USB-C
// edge), clockwise seen from the front. Rev 2 has one LED per place. On rev 1
// each corner shows two places, clockwise from the upper right: upper right
// 0 and 1, lower right 2 and 3, lower left 4 and 5, upper left 6 and 7.
// Moving light (a point, a wave) follows the angle of the LEDs
// (kRingAngles) and spreads over the two LEDs around it.
static constexpr uint8_t kRingPlaces = 8;
#if defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2
// Rev 2: 36 LEDs. Verified against buzzerboard 729aae0
// (buzzerboard-rev2.kicad_pcb positions, gen/place_rev2.py ENTER_LEDS).
static constexpr uint16_t kLedCount = 36;
static constexpr uint8_t kScoreFirst = 0;  // LED1-21: score column, bottom to top
static constexpr uint8_t kScoreCount = 21;
// LED22-29: buzzer ring, lower left, left, upper left, top, upper right,
// right, lower right, bottom.
static constexpr uint8_t kRingCount = 8;
static constexpr uint8_t kRingLeds[kRingCount] = {21, 22, 23, 24, 25, 26, 27, 28};
// Angle of each ring LED in kRingLeds order, degrees clockwise from the top.
static constexpr uint16_t kRingAngles[kRingCount] = {225, 270, 315, 0, 45, 90, 135, 180};
// The ring LED (index into kRingLeds) of each place, from place 0.
static constexpr uint8_t kRingPlaceLed[kRingPlaces] = {3, 4, 5, 6, 7, 0, 1, 2};
static constexpr uint8_t kLedUp = 29;         // LED30
static constexpr uint8_t kLedLeft = 30;       // LED31
static constexpr uint8_t kStatusDot = 31;     // LED32: ENTER's window, the status dot
static constexpr uint8_t kLedEnter = 32;      // LED33: ENTER's side LEDs, LED33 and
static constexpr uint8_t kLedEnterTwin = 33;  // LED34, show the same
static constexpr uint8_t kLedRight = 34;      // LED35
static constexpr uint8_t kLedDown = 35;       // LED36
// The centre key's LEDs, a triangle under its cap, clockwise from the top as
// the player sees the board: the side LED above (LED33), the window (LED32,
// the status dot) and the side LED below (LED34).
static constexpr uint8_t kCentreCount = 3;
static constexpr uint8_t kCentreLeds[kCentreCount] = {kLedEnter, kStatusDot, kLedEnterTwin};
#else
// Rev 1 (rev A0): 34 LEDs. Verified against the routed board
// (buzzerboard.kicad_pcb: LEDn DIN = LED_D(n-1), positions) and
// hardware/gen/buzzer.py ROLES.
static constexpr uint16_t kLedCount = 34;
static constexpr uint8_t kScoreFirst = 0;  // LED1-24: score column, bottom to top
static constexpr uint8_t kScoreCount = 24;
// LED25-28: buzzer ring corners (lower left, upper left, upper right, lower right).
static constexpr uint8_t kRingCount = 4;
static constexpr uint8_t kRingLeds[kRingCount] = {24, 25, 26, 27};
// Angle of each corner in kRingLeds order, degrees clockwise from the top
// (owner, 2026-11-14: 34 degrees beside the vertical at the top, 139 at the
// bottom).
static constexpr uint16_t kRingAngles[kRingCount] = {221, 326, 34, 139};
// The corner (index into kRingLeds) of each place, from place 0.
static constexpr uint8_t kRingPlaceLed[kRingPlaces] = {2, 2, 3, 3, 0, 0, 1, 1};
static constexpr uint8_t kStatusDot = 28;       // LED29: switch window, the status dot
static constexpr uint8_t kLedUp = 29;           // LED30
static constexpr uint8_t kLedLeft = 30;         // LED31
static constexpr uint8_t kLedEnter = 31;        // LED32
static constexpr uint8_t kLedEnterTwin = 0xFF;  // none
static constexpr uint8_t kLedRight = 32;        // LED33
static constexpr uint8_t kLedDown = 33;         // LED34
// The centre key's LEDs: one.
static constexpr uint8_t kCentreCount = 1;
static constexpr uint8_t kCentreLeds[kCentreCount] = {kLedEnter};
#endif

// Zones of the brightness model (led/Brightness.h): the column, the ring,
// the four direction keys, the centre key's LEDs and the status dot (rev 1:
// the window LED in the big button).
enum class LightZone : uint8_t { Column, Ring, Directions, Centre, Dot };
static constexpr uint8_t kLightZones = 5;
// Their names on the USB link (docs/glossary.md, Lichtzone).
static constexpr const char* kLightZoneNames[kLightZones] = {"column", "ring", "directions",
                                                             "enter", "dot"};

// The zone of chain LED `led`.
constexpr LightZone lightZone(uint16_t led) {
    return led >= kScoreFirst && led < kScoreFirst + kScoreCount ? LightZone::Column
           : led == kStatusDot                                   ? LightZone::Dot
           : led == kLedEnter || led == kLedEnterTwin            ? LightZone::Centre
           : led == kLedUp || led == kLedDown || led == kLedLeft || led == kLedRight
               ? LightZone::Directions
               : LightZone::Ring;
}

// Zone gains, kLightZones order (255 = x1.0): how bright each zone shows the
// same stage, so a stage looks alike in every zone. Set by eye once per
// revision in its case with the brightness test picture (USB `test light`,
// docs/usb-link.md); the zone that looks darkest at full brightness keeps
// 255. Not measured yet: every zone 255. Rev 2 has no case yet and takes rev
// 1's values (owner, 2026-12-17: the decisions of V1 hold roughly).
#if defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2
static constexpr uint8_t kZoneGain[kLightZones] = {255, 255, 255, 255, 255};
#else
static constexpr uint8_t kZoneGain[kLightZones] = {255, 255, 255, 255, 255};
#endif

// The stages of every drawing (owner, 2026-12-19, led/Brightness.h): Aus,
// Grund, Aktiv, Highlight. Each role below is one of them; a pulse or wave
// runs between two neighbouring stages, and "half as bright" is one stage
// lower. The device brightness, the zone gains and the floors of each stage
// apply at the output (GameManager, LightLevel.h). The light's brightness
// clamp and the driver's current budget still apply on top.
static constexpr uint8_t kLevelBright = brightness::kHighlight;
static constexpr uint8_t kLevelDimmed = brightness::kActive;
static constexpr uint8_t kLevelFaint = brightness::kBase;
// owner (2026-11-14, farben-standard "Aufglimmen"): a dark key pressed, or the
// buzz key while the ring is dark, glows white at kLevelGlow (Aktiv) for
// kGlowMs and goes dark again; the press counts for nothing. The device shows
// it is on and that the key does nothing right now.
static constexpr uint8_t kLevelGlow = brightness::kActive;
static constexpr uint32_t kGlowMs = 350;
// owner (2026-12-15, Video begleiten): in a scene round of presses (link
// `show` over the move rule `log`) the device is in state `chosen` for
// kPressShownMs after each own press, so the buzzer confirms a press by itself.
static constexpr uint32_t kPressShownMs = 600;
// owner (2026-11-09): the session scales these to the brightness light 0
// renders at (its brightness override, else its group's brightness), so
// kLevelBright shows at that brightness. At least kLevelShowMin, so a
// session stays visible with the LEDs switched off. The fleet's displays use
// the same brightness (showLevel(), config/LightLevel.h).
static constexpr uint8_t kLevelShowMin = 2;
// owner (2026-11-10): in an open round the keys that take an answer glow
// white at kLevelFree (Aktiv): the choice answers, Up and Down of a scale,
// the buzzer ring of a race. The chosen answer shows steady white at
// kLevelBright until the bridge confirms it, then pulses once per
// kPulsePeriodMs between white and its direction colour, while the other
// answer keys stay at kLevelFree (dark once a firstOnly round has the
// answer). Confirmed, the ring glows steadily in the answer's colour:
// direction colour, the scale value's zone colour, blue for a race. The
// result of a closed round shows as before. GameManager shows every stage
// at the brightness with its floor (led/Brightness.h), so kLevelFree stays
// visible at the lowest brightness.
static constexpr uint8_t kLevelFree = brightness::kActive;
static constexpr uint32_t kPulsePeriodMs = 1000;  // firmware: one pulse per second
// owner (2026-11-10): a right answer at the resolution (choice with
// correct) and the race winner celebrate for kCelebrateMs: a bright head
// runs up the column once per kCelebrateRunMs and fills it green, the ring
// pulses softly between green and white; then the result shows as before. A
// race winner whose answer the quizmaster rated wrong (link `verdict`) shows
// the column red instead.
static constexpr uint32_t kCelebrateMs = 2000;
static constexpr uint32_t kCelebrateRunMs = 1000;
// owner (2026-11-28): a block of the quiz ended (idle with kStateEnded): the
// column fills once in white over kEndedFillMs and goes dark, the ring stays
// steady white at kLevelDimmed until the next state.
static constexpr uint32_t kEndedFillMs = 1500;
// Owner, 2026-12-08: the frame of a pick round took an avatar: the ring is
// green for kLookTakenRingMs, the column shows the avatar's look at full
// brightness for kLookTakenShowMs.
static constexpr uint32_t kLookTakenRingMs = 1000;
static constexpr uint32_t kLookTakenShowMs = 1500;
// owner (2026-11-10): the race device that answers (link `game answering`)
// shows its answer time: the first half the full column and the ring green,
// pulsing softly; the second half the column runs down evenly and turns
// from green to kWrongRgb, the ring in the same colour. In a race with
// answer keys its free answer keys glow white at kLevelFree. Time over: ring
// and column in kWrongRgb for kAnswerOverMs, then the column alone. An
// answer time of 0 has no limit: the first half's pulse stays.
static constexpr uint32_t kAnswerOverMs = 600;
// owner (2026-11-10): the first half of the answer time warns instead of
// running down: the green pulses softly down to kLevelTurnLow and back.
static constexpr uint8_t kLevelTurnLow = brightness::kActive;
// owner (2026-11-10): the answer review. Once the console releases it (link
// `game review`), a participant that holds the centre key while no round is
// open sees on its column its last questions with a right answer, one LED
// each, the oldest where the column starts in reading direction: green
// right, kWrongRgb wrong, white at kLevelFaint not answered. A rainbow
// estimate counts as right up to kReviewScaleSteps steps off (it scores
// points there: 3 exact, 2 one step off, 1 two steps off). The device keeps
// the newest kScoreCount in RAM, from the join on.
static constexpr uint8_t kReviewScaleSteps = 2;
// owner (2026-11-10): tilt as the source of a scale value (link `via`
// "tilt", Tilt.h). In an open tilt round the device reads the accelerometer
// every kTiltReadMs (the orientation detection runs it at 26 Hz anyway),
// smooths over kTiltSmoothMs, maps -kTiltRangeDeg (left) .. +kTiltRangeDeg
// (right) onto the round's steps, changes the step once the angle passes
// its border by kTiltDetent of a step, keeps the step while less than
// kTiltMinG lies in the device's plane (flat) or it is turned past 90
// degrees, and reports a new step at most once per kTiltReportMs: 3 per
// second, so 50 devices stay at 150 reports per second together.
static constexpr uint32_t kTiltReadMs = 40;
static constexpr uint32_t kTiltSmoothMs = 150;
static constexpr float kTiltRangeDeg = 90.0f;
static constexpr float kTiltDetent = 0.25f;
static constexpr float kTiltMinG = 0.5f;
static constexpr uint32_t kTiltReportMs = 333;
static constexpr uint32_t kBlinkPeriodMs = 1000;  // fixed v0: status dot blinks at 1 Hz

// Choice rounds (owner, 2026-11-18, gestaltung-buzzer/SYSTEM.md "Entscheidungen
// v7"; colours owner 2026-11-28): one press gives the answer, Enter releases
// it. Every answer key shows its direction colour (directionRgb): free at
// kLevelFree, the given key at kLevelGiven, the other keys off; the centre
// key shows the Farbkarussell (below), then the answer's colour. The ring is
// the round's clock: lit corners = ceil(4 * left / duration) while the
// console's countdown runs, else all four; white before the answer, in the
// answer's colour after.
// Closed: the given key at kLevelDimmed, the ring warm white for
// kClosedShowMs. Resolution (owner, 2026-12-24: other colours beside the
// orange red of a wrong answer mislead): a lit key shows the result, not its
// direction. The own key pulses green for right, orange red for wrong
// (kWrongFullRgb); a right key that was not pressed lights steady green at
// kLevelRight. For the first kCelebrateMs a right answer celebrates on the
// column, and a wrong one shows orange red alone on ring, column and own key;
// the right key lights up after that. The ring shows the result (below) until
// the next state.
// Result on the ring (owner, 2026-11-14 "Buzzer-Ring", SYSTEM.md v7):
// clockwise means good or on, counterclockwise no or nothing. A flash of
// kRingFlashMs in the target colour (wrong: kWrongRgb, one stage below green)
// fades over kRingFlashFadeMs into a wave that stays: right green at
// kLevelWaveBase with two heads at kLevelWavePeak clockwise, one turn per
// kRightWaveMs, each LED swaying slightly (kRightSwayMs); wrong one stage
// lower (owner, 2026-12-19: "half as bright" is one stage lower), its colour
// at kLevelLowWaveBase with one head at kLevelLowWavePeak counterclockwise
// per kWrongWaveMs; no answer kNotGivenRgb at the same stages, slowly
// counterclockwise per kNoneWaveMs.
// Anonymous round (owner, 2026-12-21): the device shows that an answer is in,
// not which one, so nobody beside the player reads it. The answer keys go
// dark once one is given; the ring and the centre key are white. A scale
// needs its value to be set: it stands on the column in white for
// kAnonValueMs after each press, with a confirm key until it is logged in.
// Move rounds keep their own marks.
// After the resolution: no result colours, the ring warm white at
// kLevelFaint, Enter breathes white and shows the result for kPeekMs when
// pressed.
// Teacher device (owner, 2026-11-18; 2026-12-08: the hub's remote, it plays
// in no round): each press goes out at once, a key held kTeacherHoldMs sends
// a hold, each kTeacherRepeats times kTeacherRepeatMs apart; a press flashes
// the column for kTeacherPressShowMs. Its status dot flashes twice
// (kTeacherFlashMs on, off, on) every kTeacherMarkMs.
static constexpr uint32_t kTeacherHoldMs = kShortHoldMs;
static constexpr uint8_t kTeacherRepeats = 3;
static constexpr uint32_t kTeacherRepeatMs = 40;
static constexpr uint32_t kTeacherMarkMs = 2000;
static constexpr uint32_t kTeacherFlashMs = 80;
static constexpr uint32_t kTeacherPressShowMs = 150;
// A hold that went off (centre key release, teacher command): the column
// flashes white for kHoldDoneMs, as a hold of direct mode.
static constexpr uint8_t kLevelGiven = brightness::kHighlight;
// 25 % after the v7 comprehension test, Aktiv since the stages (2026-12-19).
static constexpr uint8_t kLevelRelease = brightness::kActive;
// Farbkarussell (owner, 2026-12-15): in an open choice round the centre key
// invites a press of the answer keys around it. While the device has no
// answer it shows the colours of the answer keys the round frees, one after
// the other in answer order (up, right, down, left: clockwise around the
// cross in every orientation), each for kCarouselStepMs, fading over
// kCarouselFadeMs from the colour before. Its LEDs hold kLevelCarouselBase,
// and a wave raises them to kLevelCarouselPeak, clockwise from the top, one
// turn per step (rev 1: its one LED pulses once per step). The answer key
// whose colour the centre shows glows up from kLevelFree to kLevelCarouselKey
// and back within its step. Every device counts from the round's start, so
// a room shows the same colour at the same time. Once the device has an
// answer, the centre shows that colour steadily at kLevelCarouselPeak in
// place of the release white; while held toward a release it turns white
// and brightens toward full. A round with the centre key as an answer has
// no Farbkarussell.
static constexpr uint32_t kCarouselStepMs = 1000;
static constexpr uint32_t kCarouselFadeMs = 400;
static constexpr uint8_t kLevelCarouselBase = brightness::kBase;
static constexpr uint8_t kLevelCarouselPeak = brightness::kActive;
static constexpr uint8_t kLevelCarouselKey = brightness::kHighlight;
static constexpr uint8_t kLevelRight = brightness::kActive;
// Stimmen verteilen (owner, 2026-12-19): a direction pressed with every
// vote given changes nothing; the column flashes white for kVotesFullMs.
static constexpr uint32_t kVotesFullMs = 150;
static constexpr uint32_t kClosedShowMs = 2000;
static constexpr uint32_t kRingFlashMs = 80;
static constexpr uint32_t kRingFlashFadeMs = 300;
static constexpr uint8_t kLevelWaveBase = brightness::kActive;
static constexpr uint8_t kLevelWavePeak = brightness::kHighlight;
static constexpr uint32_t kRightWaveMs = 1000;
static constexpr uint32_t kRightSwayMs = 1300;
static constexpr uint32_t kWrongWaveMs = 3200;
static constexpr uint8_t kLevelLowWaveBase = brightness::kBase;
static constexpr uint8_t kLevelLowWavePeak = brightness::kActive;
static constexpr uint32_t kNoneWaveMs = 4000;
static constexpr uint32_t kPeekMs = 3000;
static constexpr uint32_t kAnonValueMs = 2000;
static constexpr uint32_t kBreathMs = 3000;
// Buzzer teilen (owner, 2026-12-21, Share.h). Ring: a part whose answer is in
// at kLevelGiven, the part whose turn it is pulsing between kLevelFree and
// kLevelBright, the waiting ones at kLevelFaint. An answer that is in shows
// for kSharePassMs, its part blinking off once at the start of it, then the
// next person is on; the keys rest meanwhile, so a second press counts for
// nobody. A scale without a confirm key passes on with the big button, or by
// itself kShareScaleMs after the last step.
static constexpr uint32_t kSharePassMs = 1200;
static constexpr uint32_t kShareBlinkMs = 200;
static constexpr uint32_t kShareScaleMs = 5000;
static constexpr uint32_t kShareForgetMs = 10000;
// Owner (2026-11-14, "LED-Leiste: Darstellung"; levels 2026-12-16, stages
// 2026-12-19): the column of a scale glows at Grund in the colour of each
// value (kLevelScale; above the factory brightness Grund grows with the
// square root of the brightness only, owner 2026-12-17, led/Brightness.h),
// the own value at kLevelSelect (Highlight), a value between two LEDs lights
// the neighbour at kLevelBetween (Aktiv).
static constexpr uint8_t kLevelScale = brightness::kBase;
static constexpr uint8_t kLevelBetween = brightness::kActive;
static constexpr uint8_t kLevelSelect = brightness::kHighlight;

}  // namespace game
