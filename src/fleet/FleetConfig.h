#pragma once
#include <stdint.h>

#include "../game/GameConfig.h"

// Every tunable of the fleet package (src/fleet/) in one place: device
// states, transport protection, charge target, fleet status and commands,
// maintenance AP, LED display and factory test. "owner" marks a value the
// project owner set, "spec" one from the fleet protocol (docs/usb-link.md,
// docs/mesh-compatibility.md), "review" one from the safety review,
// "decided" a project decision, "firmware" one chosen here.
//
// Build flags for a bring-up image with short times (defaults below):
//   -DFLEET_DIM_MS=...            kDimMs
//   -DFLEET_INACTIVE_MS=...       kInactiveMs
//   -DFLEET_WAKE_INACTIVE_MS=...  kWakeInactiveMs
//   -DFLEET_SLEEP_TO_SHIP_S=...   kSleepToShipS
//   -DFLEET_STORAGE_PERCENT=...   kStoragePercent
//   -DFLEET_STORAGE_MV=...        kStorageMv
#ifndef FLEET_DIM_MS
#define FLEET_DIM_MS (10UL * 60UL * 1000UL)
#endif
#ifndef FLEET_INACTIVE_MS
#define FLEET_INACTIVE_MS (8UL * 60UL * 60UL * 1000UL)
#endif
#ifndef FLEET_WAKE_INACTIVE_MS
#define FLEET_WAKE_INACTIVE_MS (5UL * 60UL * 1000UL)
#endif
#ifndef FLEET_SLEEP_TO_SHIP_S
#define FLEET_SLEEP_TO_SHIP_S (7UL * 24UL * 60UL * 60UL)
#endif
#ifndef FLEET_STORAGE_PERCENT
#define FLEET_STORAGE_PERCENT 80
#endif
#ifndef FLEET_STORAGE_MV
#define FLEET_STORAGE_MV 4020
#endif

namespace fleet {

// ── Device states ────────────────────────────────────────────────────────────
// owner (2026-12-07): the dimmed mode before standby. On battery, active or
// in a game session, kDimMs without a key press, a movement or a round: the
// LEDs show at kDimLevel until one of those comes (Dimmer, PowerState.h).
static constexpr uint32_t kDimMs = FLEET_DIM_MS;
static_assert(kDimMs > 0 && kDimMs <= 0x7FFFFFFFUL, "kDimMs fits the signed millis() difference");
// owner (2026-12-07): the lowest level the LEDs can show. Every channel of
// every LED at most 1/255 (the hardware clamp of LedDriver), so what is lit
// stays lit at the smallest LED step.
static constexpr uint8_t kDimLevel = 1;
// owner (2026-12-08, docs/techlog.md): power saving from the hub (op save)
// for a device that would not last the event. Level 1 and up: every channel
// at most kSaveLevel (2 % of 255) and dimmed kSaveDimMs after the last key,
// movement or round; level 2 also turns the LED supply off while dimmed.
static constexpr uint8_t kSaveLevel = 5;
static constexpr uint32_t kSaveDimMs = 30000;
static constexpr uint8_t kSaveMax = 2;
// firmware: a movement for the dimmed mode (MotionDetect, Motion.h). Every
// reading for kMotionHoldMs is this far (vector length) from the reading at
// the last movement. The accelerometer runs as in a game session
// (game::kLagePollMs, 100 ms), so a movement takes four readings in a row.
// Not checked on hardware.
static constexpr uint16_t kMotionMg = 100;
// firmware: how long a movement lasts at least. Lifting or tilting the
// device lasts longer; a knock or typing at the table passes sooner.
static constexpr uint32_t kMotionHoldMs = 300;
// owner: on battery without key, session, USB or host link for 8 h -> standby.
// 8 h covers the breaks between talks on an event day.
static constexpr uint32_t kInactiveMs = FLEET_INACTIVE_MS;
// review: after a key wake from sleep, 5 min until standby, unless a further
// key press, an invite or session, USB or a host link follows (then 8 h).
static constexpr uint32_t kWakeInactiveMs = FLEET_WAKE_INACTIVE_MS;
// firmware: a key press within this time of the first loop pass was held at
// boot (the press that woke the device); like PowerManager's boot grace.
static constexpr uint32_t kBootPressGraceMs = 100;
// owner: standby lasts until the battery is down to the storage level, then sleep.
static constexpr uint8_t kStoragePercent = FLEET_STORAGE_PERCENT;
// firmware: the same level as VBAT, for a device without a battery
// percentage: 4.02 V is 80 % on BatteryMonitor's curve.
static constexpr uint16_t kStorageMv = FLEET_STORAGE_MV;
// firmware: at boot on USB, how long to wait for the USB-Serial-JTAG to see
// a host before booting into charging mode.
static constexpr uint32_t kHostDetectMs = 200;
// firmware: a key press that wakes the device (or that charging mode or a
// key test takes) triggers no button action. Button actions stay off until
// every key has been up this long: ButtonManager fires a short press
// DOUBLE_CLICK_WINDOW_MS (350 ms) after the release.
static constexpr uint32_t kKeyQuietMs = 500;
// (owner, 2026-11-28): the Buzzerboard's brightness steps for Up and
// Down (config/BoardProfile.cpp): 1, 2, 4, 8, 15, 25, 40, 50, 75 and 100 % of
// 255. Down from the lowest step switches the LEDs off.
static constexpr uint8_t kBrightnessSteps[] = {3, 5, 10, 20, 38, 64, 102, 128, 191, 255};
// owner (2026-12-04): the brightness from the factory, 4 %, the third step.
static constexpr uint8_t kDefaultBrightness = kBrightnessSteps[2];
// owner (2026-11-10): Up and Down step the brightness at any time outside a
// game session: active, in charging mode and in standby. The fleet runs the
// key's own short-press step (config/BoardProfile.cpp) on the press and
// takes the key, so it steps once per press without waiting for
// ButtonManager. Down to 0 switches the LEDs off, Up from 0 on again. The
// display shows the new brightness at once (owner, 2026-12-09: idle, the calm
// breath's width and intensity). A participant in a session keeps Up and
// Down as answer keys.
// decided (2026-11-10, review): a press that wakes the device (from standby
// or sleep) only wakes it, and while an invite shows Up and Down do nothing
// (the screen asks for them right after the join).

// ── Sleep (ESP deep sleep) ───────────────────────────────────────────────────
static constexpr uint32_t kSleepWakeIntervalS = 60;  // owner: check USB and VBAT every 60 s
static constexpr uint32_t kSleepToShipS = FLEET_SLEEP_TO_SHIP_S;  // owner: 7 days -> ship mode
static constexpr uint16_t kSleepShipMv = 3500;    // owner: VBAT below ~3.5 V in sleep -> ship mode
static constexpr uint8_t kWakeReadTries = 3;      // review: charger reads at a timer wake
static constexpr uint32_t kWakeReadRetryMs = 10;  // firmware: pause between those reads
static constexpr uint32_t kSleepRetryMs = 1000;   // firmware: next try after a refused sleep

// ── Weak USB supply ──────────────────────────────────────────────────────────
// review: in charging mode, power good but the battery discharging (IBAT
// below -kWeakIbatMa) for kWeakSupplyMs: the supply is too weak. LEDs off,
// standby radio, error bit, until USB is unplugged.
static constexpr uint32_t kWeakSupplyMs = 60000;
static constexpr int16_t kWeakIbatMa = 40;  // firmware: above the IBAT noise around 0
// review: on USB with VBAT below kUsbSleepMv for kUsbSleepHoldMs (any
// state): deep sleep, the charger charges on. A timer wake on USB boots
// again from kUsbWakeMv (firmware: hysteresis).
static constexpr uint16_t kUsbSleepMv = 3300;
static constexpr uint32_t kUsbSleepHoldMs =
    30000;  // firmware: = PowerManager::LOW_BATTERY_HOLD_MS (checked in FleetManager.h)
static constexpr uint16_t kUsbWakeMv = 3500;

// ── Charge target (charger VREG) ─────────────────────────────────────────────
// owner: ~80 %, 4.05 V; tune after measuring the real cells.
static constexpr uint16_t kStoreVregMv = 4050;
static constexpr uint16_t kEventVregMv = 4200;  // owner: 100 %
// VREG has 10 mV steps over 3500-4800 mV (SLUSEG4C Table 8-10); Li-ion stays
// at or below 4.20 V (checked against PowerManager in FleetManager.h).
static_assert(kStoreVregMv % 10 == 0 && kEventVregMv % 10 == 0, "VREG has 10 mV steps");
static_assert(kStoreVregMv >= 3500 && kStoreVregMv <= kEventVregMv && kEventVregMv <= 4200,
              "charge targets within 3500-4200 mV");
// review: lowering the target below VBAT on USB trips the charger's battery
// over-voltage protection (VBAT_OVP 103-105 % of VREG, §7.5) until VBAT has
// come down. Expected up to the event target plus this margin.
static constexpr uint16_t kVregOvpMarginMv = 50;

// ── FleetStatus beacon ───────────────────────────────────────────────────────
static constexpr uint32_t kStatusPeriodMs = 30000;   // spec: about every 30 s
static constexpr uint32_t kStatusJitterMs = 3000;    // firmware: period +- jitter
static constexpr uint32_t kStatusFirstMaxMs = 3000;  // firmware: first beacon 0-3 s after boot
static constexpr uint32_t kStatusMinGapMs = 1000;    // firmware: coalesce faster changes
static constexpr uint32_t kStatusProgressMs = 3000;  // firmware: progress beacons during an update

// ── FleetCommand ─────────────────────────────────────────────────────────────
static constexpr uint8_t kCommandRepeats = 3;  // spec: every command goes out 3 times
// firmware: gap between the repeats, drawn per repeat. Spread over about one
// standby wake interval so a standby device catches at least one.
static constexpr uint32_t kCommandGapMinMs = 300;
static constexpr uint32_t kCommandGapMaxMs = 700;
static constexpr uint8_t kCommandSlots = 4;  // firmware: commands in flight on the bridge
static constexpr uint8_t kMaxTargets = 32;   // firmware: MACs per command (0 = all devices)
static constexpr uint8_t kNonceMemory = 8;   // firmware: remembered nonces per device
// firmware: a nonce counts as seen this long, longer than the bridge's
// repeats and channel sweep of an `update` together (up to about 20 s).
static constexpr uint32_t kNonceHoldMs = 30000;
// firmware: after its repeats the bridge sends `update` on every other WiFi
// channel up to kSweepLastChannel (country DE, main.cpp), kSweepCopies copies
// per channel kSweepGapMs apart, for devices that stay on another channel
// (FleetRadio.h ChannelSweep). Gaps below kStandbyWakeWindowMs: a standby
// device catches one copy.
static constexpr uint8_t kSweepLastChannel = 13;
static constexpr uint8_t kSweepCopies = 3;
static constexpr uint32_t kSweepGapMs = 400;
// firmware: the bridge's WiFi connection has ended within this, else it
// sends `update` on its own channel only.
static constexpr uint32_t kSweepLeaveMs = 3000;
// owner (2026-11-10): the console sets the brightness of every Buzzerboard
// (fleet `brightness`, 0-255 like every LightWitch brightness): light 0's
// brightness override, stored, as Up and Down set it, so it overrides the
// room's (group's) brightness; the keys go on from there. It also applies in
// a game session: there the bridge sends the command on the session channel
// (MeshManager lets FleetCommand through quiet mode) and the devices act on
// no other op. A Buzzerboard bridge applies it to itself at once.

// ── The hub's device ops (owner, 2026-12-07; FleetFrames.h Op 6-15) ─────────
static constexpr uint8_t kIdentifyMaxS = 60;       // firmware: longest identify blink
static constexpr uint32_t kIdentifyBlinkMs = 250;  // firmware: on and off phase
static constexpr uint32_t kRebootDelayMs = 500;    // firmware: op reboot, after the log line
// To another hub (MoveKey.h): the ring's breath while it is open, one blink of
// "no", and green before the restart (the new hub hears the buzzer meanwhile).
static constexpr uint32_t kMovePulseMs = 2000;
static constexpr uint32_t kMoveNoMs = 800;
static constexpr uint32_t kMoveDoneMs = 2000;
static constexpr uint32_t kPairTimeoutMs = 120000;  // firmware: pairing ends by itself
static constexpr uint32_t kPairShowMs = 5000;       // firmware: progress shown after a key
static constexpr uint32_t kPairDoneShowMs = 2000;   // firmware: the whole sequence, green
// firmware: a FleetInfo goes out this long after its trigger (drawn), so
// the answers of many devices to one `info` spread out.
static constexpr uint32_t kInfoDelayMinMs = 20;
static constexpr uint32_t kInfoDelayMaxMs = 400;
static constexpr uint32_t kInfoBootMinMs = 2000;  // firmware: the first FleetInfo after boot
static constexpr uint32_t kInfoBootMaxMs = 6000;

// ── Bridge: fleet table ──────────────────────────────────────────────────────
static constexpr uint16_t kMaxFleetDevices = 128;  // firmware: the oldest entry makes room
static constexpr uint8_t kRxQueue = 16;            // firmware: fleet frames between loop() passes

// ── Maintenance AP ───────────────────────────────────────────────────────────
static constexpr uint32_t kApComboMs = game::kLongHoldMs;  // owner: L1 + R2 held (#603)
static constexpr uint8_t kApMinutesDefault = 10;           // owner: 10 min
static constexpr uint8_t kApMinutesMax = 60;               // firmware: longest `config ap`

// ── LED display (charging mode, update) ──────────────────────────────────────
// owner (2026-11-09): every display follows the brightness light 0 renders at
// (its brightness override, else its group's brightness), at least
// game::kLevelShowMin (showLevel(), config/LightLevel.h).
// owner (2026-11-10): the breath, the charging glow and the gateway pulse
// fade very smoothly: they run at a fine level, dithered over the LEDs
// (led/Dither.h, FleetRender.h; the idle pattern in patterns/Breathing.h),
// and outside a session the Buzzerboard draws at 100 Hz (main.cpp,
// FLEET_TICK_INTERVAL_MS).
// owner (display sketch): a full device shows the column for 1 h, then only
// the status dot.
static constexpr uint32_t kFullColumnMs = 60UL * 60UL * 1000UL;
static constexpr uint32_t kTipPulseMs = 2000;  // firmware: slow pulse of the column tip
// owner (2026-11-10): every level on the column runs red at LED1 to green
// at the USB-C end, as with the LEDs switched off. While the battery
// charges, only its last kChargeGlowLeds LEDs glow up together per
// kTipGlowMs. A full column shows at the fill level.
// Owner (2026-11-28): the level shows as bright as the free answer keys
// (game::kLevelFree). The glow peaks above the fill.
// owner (2026-12-19, brightness stages, led/Brightness.h): the level, the
// charged LEDs and the status dot show at Aktiv, the glow at Highlight, each
// a share of lvl (FleetRender.h, stageLevel()).
// Owner (2026-12-11): the level looks the same at every brightness, one even
// run from red to green. Every view of it (R2 or centre key, charging, full,
// switched off) shows at least kLevelMinSteps LED steps: from there the 24
// LEDs show at least 22 shades of the run (dither::onGrid).
static constexpr uint8_t kLevelBarStage = brightness::kActive;
static constexpr uint8_t kLevelMinSteps = 4;
static constexpr int16_t kFlowMinMa = 20;  // firmware: charging from this current
static constexpr uint8_t kChargeFillStage = brightness::kActive;
static constexpr uint8_t kChargeGlowStage = brightness::kHighlight;
static constexpr uint8_t kChargeGlowLeds = 3;  // owner (2026-11-10)

// The one rule for "charging" on the devices and the hub (owner,
// 2026-12-15): at least kFlowMinMa flow into the battery. On the cable
// without that current the battery counts as full. energy::kNoCurrent
// (unknown) is below kFlowMinMa.
inline bool charging(int16_t ibatMa) { return ibatMa >= kFlowMinMa; }
// Owner (2026-12-09): active and idle, the column breathes calmly in the
// device's own colours, with no turns to the battery level (R2 shows it).
// Two dimensions: the brightness sets the bar's width and intensity, from
// kCalmWidthMinLeds in the middle at the lowest step to the whole column at
// 100 %; the battery sets the dynamics. A full cell breathes faster, deeper
// and wider, a bit brighter, and its colours drift faster; an empty one
// breathes slowly, shallowly and darker, its colours barely move. Every
// breath spreads the bar out from the middle of the column. The colours
// drift at random between the device's own two colours (the column's end
// and middle), in changing directions. Each breath is a little longer or
// shorter at random, so devices side by side do not breathe in step.
// Firmware values, provisional until the owner has seen them on the devices.
static constexpr uint8_t kCalmWidthMinLeds = 4;                // at brightness kCalmLevelMin
static constexpr uint8_t kCalmLevelMin = kBrightnessSteps[0];  // the lowest brightness step
static constexpr uint32_t kCalmPeriodFullMs = 5000;            // one breath, full cell
static constexpr uint32_t kCalmPeriodEmptyMs = 12000;          // one breath, empty cell
static constexpr uint8_t kCalmJitterPercent = 12;              // random change of each breath
static constexpr uint8_t kCalmPeakFullPercent = 100;           // brightest point, of the brightness
static constexpr uint8_t kCalmPeakEmptyPercent = 60;           // brightest point, empty cell
static constexpr uint8_t kCalmLowFullPercent = 30;             // darkest point, of the brightness
static constexpr uint8_t kCalmLowEmptyPercent = 45;            // darkest point, empty cell
static constexpr uint8_t kCalmSpreadFullPercent = 50;          // narrowest bar, of its width
static constexpr uint8_t kCalmSpreadEmptyPercent = 90;         // narrowest bar, empty cell
static constexpr uint16_t kCalmDriftFullMilliLeds = 1000;      // colour drift per second, at most
static constexpr uint16_t kCalmDriftEmptyMilliLeds = 120;  // colour drift per second, empty cell
static constexpr uint32_t kCalmTurnMs = 15000;   // drift directions change about this often
static constexpr uint32_t kCalmFollowMs = 5000;  // follows a battery change this fast
// LED drive review (2026-12-09): the driver shows fractions of an LED step
// over time (led/TemporalDither.h, 200 Hz); a breath fades smoothly from
// about 6 steps at its darkest point. The darkest point stays at
// kCalmLowMinSteps or more (at most the peak): at a low brightness the bar
// breathes by its width rather than darker. An edge LED switches on at
// kCalmEdgeMinSteps.
static constexpr uint8_t kCalmLowMinSteps = 6;
static constexpr uint8_t kCalmEdgeMinSteps = 2;
// owner (2026-11-09): LEDs switched off with a key, on USB: only the column
// shows the level at about 1 %, filling from LED1, red at LED1 to green at
// the USB-C end.
// While charging, the last LED of the level pulses slowly. 1/255 is the
// smallest step of the LEDs. The view shows at least kLevelMinSteps.
static constexpr uint8_t kOffLevel = 2;       // about 0.8 %
static constexpr uint8_t kOffTipLevel = 5;    // firmware: pulse peak, about 2 %
static constexpr uint32_t kTipGlowMs = 3000;  // firmware: one glow of the last LED
// owner (2026-11-09): the bottom-right side key (R2) shows the battery level
// on the column for this long, active and outside a session. Owner
// (2026-12-09): the battery level only on a key press; the centre key does
// the same, so every board has one.
static constexpr uint32_t kBatteryOverlayMs = 3000;  // firmware
// owner (2026-11-09): any device can be the gateway. While it is, a soft white
// pulse runs from the USB-C end down the column over its own colours, once
// per kGatewayFlowMs.
static constexpr uint32_t kGatewayFlowMs = 2500;  // firmware
static constexpr uint32_t kFaultBlinkMs = 1000;   // firmware: ring blinks at 1 Hz
static constexpr uint32_t kRingChaseMs =
    150;  // firmware: update ring, one place (45 degrees) per 150 ms
// firmware: the update result (green: installed or current, red: failed)
// shows this long or until a key press, long enough to walk past every device.
static constexpr uint32_t kUpdateResultMs = 10UL * 60UL * 1000UL;
// firmware: a fleet update still checking after this long restarts the device
// (updErr `restarted`); every step of the check ends well before it.
static constexpr uint32_t kUpdateCheckMs = 10UL * 60UL * 1000UL;

// Auto-update (owner, 2026-12-08, docs/protocol.md "Versions and updates"):
// a Buzzerboard on release firmware with auto-update on looks for a newer
// release kAutoFirstMs after the start and up to kAutoSpreadMs later (a kit
// switched on at once does not download at once), then every kAutoPeriodMs,
// and only after kAutoIdleMs without a key press, outside a session and
// standby.
static constexpr uint32_t kAutoFirstMs = 10UL * 60UL * 1000UL;
static constexpr uint32_t kAutoSpreadMs = 20UL * 60UL * 1000UL;
static constexpr uint32_t kAutoPeriodMs = 24UL * 60UL * 60UL * 1000UL;
static constexpr uint32_t kAutoIdleMs = 10UL * 60UL * 1000UL;

// ── Standby radio ────────────────────────────────────────────────────────────
// firmware: ESP-NOW listens kStandbyWakeWindowMs of every kStandbyWakeIntervalMs.
static constexpr uint16_t kStandbyWakeIntervalMs = 1000;
static constexpr uint16_t kStandbyWakeWindowMs = 500;

// ── Maintenance AP display ───────────────────────────────────────────────────
static constexpr uint32_t kApPulseMs = 2000;  // decided: status dot pulses blue slowly

// ── USB `config wifi` ────────────────────────────────────────────────────────
static constexpr uint8_t kWifiNetworksMax =
    5;                                   // = MAX_WIFI_NETWORKS (Config.h, checked in FleetManager)
static constexpr uint8_t kSsidMax = 32;  // IEEE 802.11: SSID of up to 32 bytes
static constexpr uint8_t kPassMin = 8;   // WPA2 passphrase: 8-63 characters, or "" (open)
static constexpr uint8_t kPassMax = 63;

// ── USB `config token` ───────────────────────────────────────────────────────
static constexpr uint8_t kTokenMax = 127;  // = sizeof(DeviceConfig::githubToken) - 1

// ── USB `config name` ────────────────────────────────────────────────────────
// owner (2026-11-09): the production script names each Buzzerboard
// "buzzer-<number>-<animal>". One DNS label: a-z, 0-9 and '-'.
static constexpr uint8_t kNameMax = 31;  // = sizeof(DeviceConfig::deviceName) - 1

// ── Factory test (USB `test`) ────────────────────────────────────────────────
// owner (2026-11-09): the test frames follow the display brightness, at
// least kTestLevelMin so every colour stays easy to judge.
static constexpr uint8_t kTestLevelMin = 8;
static constexpr uint32_t kTestColorMs = 600;        // firmware: each colour on all LEDs
static constexpr uint32_t kTestChaseStepMs = 60;     // firmware: chase, per LED
static constexpr uint32_t kTestChargeMs = 10000;     // spec: charge for 10 s
static constexpr uint32_t kTestAdcIntervalMs = 300;  // firmware: charger ADC during the test
static constexpr uint32_t kTestRebootDelayMs = 300;  // firmware: reply first, then restart
// The brightness test picture (`test light`, owner, 2026-12-19): the zone
// just chosen goes dark for kTestLightMarkMs; Hoch and Runter change its gain
// by a tenth, between kTestLightGainMin and 255.
static constexpr uint32_t kTestLightMarkMs = 300;
static constexpr uint8_t kTestLightGainMin = 8;

}  // namespace fleet
