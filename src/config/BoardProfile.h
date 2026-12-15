#pragma once
#include "Config.h"

// Looks for the board this build targets and keeps the answer for the rest of
// the boot. Config::load() calls it first, before the device I2C bus is set
// up: it borrows Wire on the board's own I2C pins and releases it again.
void detectBoard();

// Seeds the hardware configuration of the board this build targets (lights,
// buttons with roles, I2C bus, charger) into a fresh DeviceConfig. Config::load()
// calls it only when no saved config exists, so it never overrides a device
// that has already been configured. Returns false unless detectBoard() found
// the board (cfg is left untouched).
bool applyBoardProfile(DeviceConfig& cfg);

// The LED current cap (mA, 0 = off) to drive a light with when its setting is
// configuredMa: on a detected board whose LED rail has a supply limit, at most
// that board's cap, also when the setting is off; elsewhere the setting.
uint16_t boardLedCurrentLimitMa(uint16_t configuredMa);

// How often to send an unchanged LED frame again (ms, 0 = only on change):
// on a detected board whose LED rail can drop for a moment without the
// firmware seeing it, so the LEDs come back; elsewhere 0.
uint16_t boardLedRefreshMs();

// Frame period of temporal dithering (ms, 0 = off;
// Ws2812bDriver::startTemporalDither): on a detected Buzzerboard 5 (200 Hz);
// elsewhere 0.
uint8_t boardLedDitherMs();

// Whether detectBoard() found the board this build targets at this boot (the
// Buzzerboard on esp32c5 and esp32c6 builds, the hub on hub builds; false on
// every other build).
bool boardDetected();

// The brightness a LightBrightnessOverrideStep moves to from `current` on a
// detected board with its own steps: the next step up (direction > 0) or
// down (direction < 0), 0 below the lowest. -1 on every other board, which
// adds the action's numberValue instead.
int boardBrightnessStep(uint8_t current, int direction);

// Whether a detected board has the orientation sensor (LSM6DS3TR-C at 0x6B
// on the device I2C bus, fleet/Imu.h): every Buzzerboard.
bool boardHasImu();

#if defined(BOARD_BUZZERBOARD) && defined(BUZZERBOARD_REV) && BUZZERBOARD_REV >= 2
// Whether the light on dataPin with numLeds LEDs is a detected rev 2 board's
// LED chain: it draws the rev 1 picture (game::kLedCount LEDs) and shows it
// through Rev2LedDriver (led/Rev2LedDriver.h).
bool boardLedRev2Chain(uint8_t dataPin, uint16_t numLeds);
#endif

// Whether the device opens its fallback softAP by itself (no WiFi network
// configured or reachable). False on a detected Buzzerboard: 50 open APs at
// an event saturate the channel and let anyone reconfigure the devices, so
// the Buzzerboard opens a maintenance AP on request only (src/mesh/SoftAp.h).
bool boardHasFallbackAp();
