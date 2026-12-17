#include "Tmag5273.h"

#include <Arduino.h>
#include <Wire.h>

// Registers and fields: TI SLYS045C, section 7.6.
namespace {
constexpr uint8_t kDeviceConfig1 = 0x00;  // CONV_AVG bits 4-2, I2C_RD bits 1-0
constexpr uint8_t kDeviceConfig2 = 0x01;  // OPERATING_MODE bits 1-0, TRIGGER_MODE bit 2
constexpr uint8_t kSensorConfig1 = 0x02;  // MAG_CH_EN bits 7-4, SLEEPTIME bits 3-0
constexpr uint8_t kSensorConfig2 = 0x03;  // X_Y_RANGE bit 1, Z_RANGE bit 0
constexpr uint8_t kIntConfig1 = 0x08;     // MASK_INTB bit 0
constexpr uint8_t kDeviceId = 0x0D;       // VER bits 1-0
constexpr uint8_t kManufacturerIdLsb = 0x0E;
constexpr uint8_t kXMsb = 0x12;
constexpr uint8_t kConvStatus = 0x18;

constexpr uint8_t kTrigger = 0x80;  // MSB of the register byte starts a conversion (standby)

constexpr uint16_t kManufacturerId = 0x5449;  // "TI"
constexpr uint8_t kModeStandby = 0x00;
constexpr uint8_t kModeSleep = 0x01;
constexpr uint8_t kModeWakeSleep = 0x03;
constexpr uint8_t kChannelsXyz = 0x70;  // MAG_CH_EN = 7h: X, Y, Z
constexpr uint8_t kSleep1ms = 0x00;     // SLEEPTIME = 0h: 1 ms
constexpr uint8_t kMaskIntb = 0x01;     // INT on GND: no interrupt output
constexpr uint8_t kVersionX2 = 0x02;    // DEVICE_ID VER: +-133 / +-266 mT

// One wake-up-and-sleep cycle at SLEEPTIME 1 ms lasts well under 5 ms.
constexpr uint32_t kWakeSleepCycleMs = 5;
constexpr uint8_t kStandbyTries = 3;
constexpr uint8_t kWakeTries = 3;
}  // namespace

bool Tmag5273::begin(TwoWire& wire, uint8_t address, uint8_t avg) {
    _wire = &wire;
    _address = address;
    _online = false;

    // From sleep mode the first access wakes the sensor; ask again.
    uint8_t id[2];
    bool answered = false;
    for (uint8_t i = 0; i < kWakeTries && !answered; i++) {
        if (i > 0) delay(1);
        answered = _read(kManufacturerIdLsb, id, 2);
    }
    if (!answered) return false;
    if ((uint16_t(id[1]) << 8 | id[0]) != kManufacturerId) return false;

    uint8_t version;
    if (!_read(kDeviceId, &version, 1)) return false;
    _rangeMt = (version & 0x03) == kVersionX2 ? 133 : 40;

    if (!_write(kIntConfig1, kMaskIntb)) return false;
    if (!_write(kSensorConfig1, kChannelsXyz | kSleep1ms)) return false;
    if (!_write(kSensorConfig2, 0x00)) return false;  // smallest range on X, Y and Z
    if (!_write(kDeviceConfig1, uint8_t((avg & 0x07) << 2))) return false;

    // The wake-up-and-sleep cycle TI asks for after a slow supply ramp. The
    // first I2C access afterwards wakes the sensor; write standby until it
    // reads back.
    if (!_write(kDeviceConfig2, kModeWakeSleep)) return false;
    delay(kWakeSleepCycleMs);
    bool standby = false;
    for (uint8_t i = 0; i < kStandbyTries && !standby; i++) {
        if (i > 0) delay(1);
        uint8_t mode = 0xFF;
        standby = _write(kDeviceConfig2, kModeStandby) && _read(kDeviceConfig2, &mode, 1) &&
                  (mode & 0x03) == kModeStandby;
    }
    if (!standby) return false;

    // First conversion; the first read() returns its result.
    if (!_trigger()) return false;
    _online = true;
    return true;
}

bool Tmag5273::read(Field& out) {
    if (!_online) return false;
    uint8_t b[6];
    if (!_read(kXMsb, b, 6)) return false;
    out.x = int16_t(uint16_t(b[0]) << 8 | b[1]);
    out.y = int16_t(uint16_t(b[2]) << 8 | b[3]);
    out.z = int16_t(uint16_t(b[4]) << 8 | b[5]);
    return _trigger();
}

// A one-byte read of CONV_STATUS with the trigger bit: the conversion runs
// after the frame, while the bus is free (as the Zephyr driver triggers).
bool Tmag5273::_trigger() {
    uint8_t status;
    return _read(kConvStatus | kTrigger, &status, 1);
}

bool Tmag5273::sleep() {
    if (!_online) return false;
    _online = false;
    return _write(kDeviceConfig2, kModeSleep);
}

bool Tmag5273::_write(uint8_t reg, uint8_t value) {
    _wire->beginTransmission(_address);
    _wire->write(reg);
    _wire->write(value);
    return _wire->endTransmission() == 0;
}

bool Tmag5273::_read(uint8_t reg, uint8_t* buf, uint8_t len) {
    _wire->beginTransmission(_address);
    _wire->write(reg);
    if (_wire->endTransmission(false) != 0) return false;
    if (_wire->requestFrom(_address, len) != len) return false;
    for (uint8_t i = 0; i < len; i++) buf[i] = _wire->read();
    return true;
}
