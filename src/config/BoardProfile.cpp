#include "BoardProfile.h"

#include "../buttons/ButtonRoles.h"
#include "../buttons/HallPins.h"

// BOARD_BUZZERBOARD (esp32c5 env) compiles the Buzzerboard detection and
// profile into the C5 image only: GPIO26/27 are general-purpose pins on the
// C5, but SPI flash/PSRAM pins on the ESP32-S3.
#ifdef BOARD_BUZZERBOARD

#include <Arduino.h>
#include <Wire.h>

#include "../fleet/FleetConfig.h"
#include "../game/GameConfig.h"
#include "../logging/Logger.h"
#include "../power/Bq25628.h"

// Buzzerboard rev A0 (ESP32-C5-WROOM-1U-N8R8). Source of every value below:
// the board repo's hardware/gen/buzzer.py (nets) and hardware/README.md
// ("GPIO map (ESP32-C5-WROOM-1U)", "LED rail = PMID", charger table).
namespace {

struct KeyPin {
    const char* role;
    const char* name;
    uint8_t gpio;
};

// Every key switches its net to GND and has an external 10k pull-up to 3V3
// plus 100 nF to GND, so all of them are active low. POWER reaches GPIO4
// through one half of a BAT54C (the other half drives the charger's QON).
constexpr KeyPin kKeys[] = {
    {ButtonRole::BUZZ, "Buzzer", 2},   // KEY_BUZZ, module pin 4 (MTMS)
    {ButtonRole::UP, "Up", 3},         // KEY_UP, module pin 5 (MTDI strap)
    {ButtonRole::DOWN, "Down", 5},     // KEY_DOWN, module pin 16
    {ButtonRole::LEFT, "Left", 1},     // KEY_LEFT, module pin 7
    {ButtonRole::RIGHT, "Right", 12},  // KEY_RIGHT, module pin 24 (RXD0)
    {ButtonRole::ENTER, "Enter", 0},   // KEY_ENTER, module pin 6
    {ButtonRole::L1, "L1", 28},        // KEY_SIDE_L1, module pin 15 (BOOT strap)
    {ButtonRole::L2, "L2", 10},        // KEY_SIDE_L2, module pin 12
    {ButtonRole::R1, "R1", 23},        // KEY_SIDE_R1, module pin 21
    {ButtonRole::R2, "R2", 24},        // KEY_SIDE_R2, module pin 23
    {ButtonRole::POWER, "Power", 4},   // PWR_KEY, module pin 17 (via BAT54C)
};
static_assert(sizeof(kKeys) / sizeof(kKeys[0]) + (hall::kBoardHasHall ? hall::kKeyCount : 0) <=
                  MAX_BUTTONS,
              "MAX_BUTTONS must cover every Buzzerboard key");

// I2C bus: BQ25628 (0x6A) and LSM6DS3TR-C (0x6B), 4.7k pull-ups.
constexpr uint8_t kI2cSdaPin = 26;
constexpr uint8_t kI2cSclPin = 27;
// LSM6DS3TR-C INT1 (net IMU_INT, module pin 26); not an LP GPIO.
constexpr uint8_t kImuIntPin = 25;

// 34 x SK6812MINI-E in one chain behind the SN74LV1T34 5 V buffer, on the
// WS2812B driver. GRB: the 24-bit word goes out G7..G0, R7..R0, B7..B0
// (OPSCO SK6812MINI-E datasheet Rev. 04, §15).
constexpr uint8_t kLedDataPin = 8;
using game::kLedCount;

// LED current cap for the whole chain. The LEDs hang on the charger's PMID
// node, which the charger cannot regulate: on a default USB source the input
// is held at the ILIM pin's 446 mA (5.6k, 398-496 mA with KILIM and 1 %
// tolerance), and PMID_GD cuts the LED rail once the ILIM pin passes
// VILIM_OCP (0.9 V = 112.5 % of the 0.8 V regulation point, BQ25628
// SLUSEG4C §8.3.3.4 / §8.3.10.2.7). Worst case that trip point is
// 398 x 1.125 = 448 mA. The pixels at the cap (300 mA), the chain's idle
// current (34 x 1 mA, IDD typ., OPSCO SK6812MINI-E datasheet Rev. 04, §9)
// and ~75 mA for the C5 when the cell cannot supplement the system add up
// to ~409 mA. On battery the boost could deliver more (board budget
// 1.22 A), but one cap has to hold on USB too.
// UNVERIFIED: the ~75 mA system figure is an estimate; measure IBUS with
// the LEDs dark and at the cap on a 500 mA USB port.
constexpr uint16_t kLedCurrentLimitMa = 300;

// Up / Down step through fleet::kBrightnessSteps (FleetConfig.h).
using fleet::kBrightnessSteps;
constexpr int kBrightnessStep = 1;  // the direction, Up +1 / Down -1

bool sDetected = false;

// The I2C pull-ups (4.7k to 3V3) hold a line high against the internal
// pull-down; a pin without them (e.g. the RGB LED input on GPIO27 of the
// ESP32-C5-DevKitC-1) reads low and is left alone.
bool hasPullUp(uint8_t pin) {
    pinMode(pin, INPUT_PULLDOWN);
    delayMicroseconds(100);
    bool high = digitalRead(pin) == HIGH;
    pinMode(pin, INPUT);
    return high;
}

}  // namespace

// A Buzzerboard is a C5 with a BQ25628 (PART_INFO part number 2) at 0x6A on
// GPIO26/27. The bus runs at Wire's default 100 kHz.
void detectBoard() {
    sDetected = false;
    if (!hasPullUp(kI2cSdaPin) || !hasPullUp(kI2cSclPin)) {
        Logger::i("[cfg] no Buzzerboard: no I2C pull-ups on GPIO%u/%u", kI2cSdaPin, kI2cSclPin);
        return;
    }
    if (!Wire.begin(kI2cSdaPin, kI2cSclPin)) {
        Logger::w("[cfg] Buzzerboard check: I2C on GPIO%u/%u did not start", kI2cSdaPin,
                  kI2cSclPin);
        return;
    }
    sDetected = Bq25628(Wire).probe();
    Wire.end();
    Logger::i("[cfg] %s", sDetected ? "Buzzerboard detected (BQ25628 at 0x6A)"
                                    : "no Buzzerboard: no BQ25628 at 0x6A");
}

bool applyBoardProfile(DeviceConfig& cfg) {
    if (!sDetected) return false;
    cfg.i2cSdaPin = kI2cSdaPin;
    cfg.i2cSclPin = kI2cSclPin;
    cfg.chargerEnabled = true;
    // The battery is read from the charger's ADC (no BATTERY_ADC_PIN on this
    // board), so turn the existing battery reporting on.
    cfg.batteryMonitoringEnabled = true;

    LightHardwareConfig& l = cfg.lights[0];
    l = LightHardwareConfig{};
    strlcpy(l.name, "Buzzer LEDs", sizeof(l.name));
    l.ledType = LedType::WS2812B;
    l.colorOrder = ColorOrder::GRB;
    l.dataPin = kLedDataPin;
    l.width = kLedCount;
    l.height = 1;
    l.groupId = 0;
    l.currentLimitMa = kLedCurrentLimitMa;
    l.exists = true;

    // Idle look of the default group: violet breathing at about 4 %
    // brightness instead of full white (Timo, 2026-11-09). Violet is not one
    // of the game colours (blue invites, green joined, yellow race, red
    // wrong). Without own colours (`config look`) the calm idle breath
    // (fleet::CalmBreath) shows in this colour.
    LightConfig& idle = cfg.groups[0].light;
    idle.mode = GroupMode::Pattern;
    idle.pattern = PatternId::Breathing;
    idle.color = Color{140, 0, 255};
    idle.brightness = fleet::kDefaultBrightness;
    idle.speed = 1.0f;  // 4 s per breath

    uint8_t i = 0;
    for (const KeyPin& k : kKeys) {
        ButtonHardwareConfig& b = cfg.buttons[i++];
        b = ButtonHardwareConfig{};
        strlcpy(b.name, k.name, sizeof(b.name));
        strlcpy(b.role, k.role, sizeof(b.role));
        b.pin = k.gpio;
        b.activeLow = true;
        b.viaExpander = false;
        b.exists = true;
        // Timo, 2026-11-09, outside a game session: Up / Down step the
        // brightness through kBrightnessSteps, below the lowest step the LEDs
        // switch off. The fleet
        // runs this step on the press, in every device state (2026-11-10,
        // src/fleet/FleetConfig.h). R2 shows the battery level
        // (FleetManager); its long press brings back the configured
        // brightness.
        if (strcmp(k.role, ButtonRole::R2) == 0) {
            b.onLongPress.action = ActionId::LightBrightnessOverrideClear;
            b.onLongPress.lightIndex = 0;
        } else if (strcmp(k.role, ButtonRole::UP) == 0 || strcmp(k.role, ButtonRole::DOWN) == 0) {
            b.onShortPress.action = ActionId::LightBrightnessOverrideStep;
            b.onShortPress.lightIndex = 0;
            b.onShortPress.params.numberValue =
                strcmp(k.role, ButtonRole::UP) == 0 ? kBrightnessStep : -kBrightnessStep;
        }
    }
    // Hall keys (rev 2: L1 and L2, src/buttons/HallPins.h): pin = key index.
    for (uint8_t h = 0; hall::kBoardHasHall && h < hall::kKeyCount; h++) {
        ButtonHardwareConfig& b = cfg.buttons[i++];
        b = ButtonHardwareConfig{};
        strlcpy(b.name, hall::kName[h], sizeof(b.name));
        strlcpy(b.role, hall::kRole[h], sizeof(b.role));
        b.pin = h;
        b.viaHall = true;
        b.exists = true;
    }
    return true;
}

bool boardDetected() { return sDetected; }

int boardBrightnessStep(uint8_t current, int direction) {
    if (!sDetected || direction == 0) return -1;
    if (direction > 0) {
        for (uint8_t v : kBrightnessSteps)
            if (v > current) return v;
        return kBrightnessSteps[sizeof(kBrightnessSteps) - 1];
    }
    for (int i = (int)sizeof(kBrightnessSteps) - 1; i >= 0; i--)
        if (kBrightnessSteps[i] < current) return kBrightnessSteps[i];
    return 0;
}
bool boardHasFallbackAp() { return !sDetected; }
int8_t boardImuIntPin() { return sDetected ? (int8_t)kImuIntPin : -1; }

// Every light: the Buzzerboard's LEDs all hang on the PMID rail.
// On boost the LED rail (PMID behind PMID_GD) can drop for a moment while
// the charger stays in OTG, and the LEDs come back dark: first board on
// battery, 2026-11-09 (PMID 3.1 V in one ADC reading, VBUS_STAT OTG
// throughout, LEDs dark afterwards). Sending the frame again brings them
// back.
constexpr uint16_t kLedRefreshMs = 250;

uint16_t boardLedRefreshMs() { return sDetected ? kLedRefreshMs : 0; }

// 200 Hz output with temporal dithering: slow fades stay smooth down to
// about 6/255 at the darkest point, and the dither ripple stays below about
// 2 % (eye model, report "LED-Ansteuerung der Buzzer: weich im Dunkeln",
// 2026-12-09). One frame of 34 LEDs takes about 1 ms on the wire.
constexpr uint8_t kLedDitherMs = 5;

uint8_t boardLedDitherMs() { return sDetected ? kLedDitherMs : 0; }

uint16_t boardLedCurrentLimitMa(uint16_t configuredMa) {
    if (!sDetected) return configuredMa;
    if (configuredMa == 0 || configuredMa > kLedCurrentLimitMa) return kLedCurrentLimitMa;
    return configuredMa;
}

#elif defined(BOARD_HUB_C5_LCD35) || defined(BOARD_HUB_S3_LCD35)

// Hub boards, found by their FT6336 touch controller on the board's I2C bus.
// Display, touch, BOOT key, PMU and SD card: src/display/HubBoard.h,
// src/storage/SdCardManager.h.
// - Waveshare ESP32-C5-Touch-LCD-3.5: pins from Waveshare's board support
//   package (waveshareteam/ESP32-C5-Touch-LCD-3.5 @ ef03a84,
//   examples/esp-idf/*/components/waveshare__esp32_c5_touch_lcd_3_5/include/
//   bsp/esp32_c5_touch_lcd_3_5.h). SDA and SCL sit the other way round than
//   on the Buzzerboard.
// - Waveshare ESP32-S3-Touch-LCD-3.5: pins from its V2 schematic
//   (waveshareteam/ESP32-S3-Touch-LCD-3.5, hardware/schematic/).

#include <Arduino.h>
#include <Wire.h>

#include "../logging/Logger.h"

namespace {

#if defined(BOARD_HUB_S3_LCD35)
constexpr uint8_t kI2cSdaPin = 8;
constexpr uint8_t kI2cSclPin = 7;
#else
constexpr uint8_t kI2cSdaPin = 27;
constexpr uint8_t kI2cSclPin = 26;
#endif
constexpr uint8_t kTouchAddress = 0x38;  // FT6336

bool sDetected = false;

}  // namespace

// Up to kTouchTries probes kTouchRetryMs apart, each on a freshly started
// bus: the touch controller missed a single probe once after a restart.
constexpr uint8_t kTouchTries = 5;
constexpr uint32_t kTouchRetryMs = 50;

void detectBoard() {
    sDetected = false;
    uint8_t tries = 0;
    while (!sDetected && tries < kTouchTries) {
        if (tries++) delay(kTouchRetryMs);
        if (!Wire.begin(kI2cSdaPin, kI2cSclPin)) continue;
        Wire.beginTransmission(kTouchAddress);
        sDetected = Wire.endTransmission() == 0;
        Wire.end();
    }
    if (sDetected)
        Logger::i("[cfg] hub board detected (FT6336 at 0x38, probe %u)", tries);
    else
        Logger::i("[cfg] no hub board: no FT6336 at 0x38 on GPIO%u/%u after %u probes", kI2cSdaPin,
                  kI2cSclPin, tries);
}

bool applyBoardProfile(DeviceConfig& cfg) {
    if (!sDetected) return false;
    cfg.i2cSdaPin = kI2cSdaPin;
    cfg.i2cSclPin = kI2cSclPin;
    return true;
}

uint16_t boardLedCurrentLimitMa(uint16_t configuredMa) { return configuredMa; }
uint16_t boardLedRefreshMs() { return 0; }
uint8_t boardLedDitherMs() { return 0; }
bool boardDetected() { return sDetected; }

int boardBrightnessStep(uint8_t, int) { return -1; }
bool boardHasFallbackAp() { return true; }
int8_t boardImuIntPin() { return -1; }

#else

void detectBoard() {}
bool applyBoardProfile(DeviceConfig&) { return false; }
uint16_t boardLedCurrentLimitMa(uint16_t configuredMa) { return configuredMa; }
uint16_t boardLedRefreshMs() { return 0; }
uint8_t boardLedDitherMs() { return 0; }
bool boardDetected() { return false; }
int boardBrightnessStep(uint8_t, int) { return -1; }
bool boardHasFallbackAp() { return true; }
int8_t boardImuIntPin() { return -1; }

#endif
