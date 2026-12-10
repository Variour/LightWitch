#pragma once
#include <Arduino.h>
#include <Wire.h>

#include "../logging/Logger.h"

// AXP2101 power management IC of the hub boards (Waveshare ESP32-C5- and
// ESP32-S3-Touch-LCD-3.5), I2C 0x34 on the board's I2C bus. begin() sets the
// charger for one 18650 cell and the power-off voltage; the hub calls it at
// every boot. Register addresses and encodings as in XPowersLib
// (lewisxhe/XPowersLib: src/REG/AXP2101Constants.h, src/XPowersParams.hpp,
// src/XPowersAXP2101.hpp). The TS pin setting follows Waveshare's board
// examples for both boards (06_axp2101_example on the C5, XPowersLib's
// default on the S3): TS measurement off, the pin does not gate the charger.
class Axp2101 {
   public:
    static constexpr uint16_t kChargeMa = 1000;    // constant-current phase
    static constexpr uint16_t kChargeMv = 4200;    // charge target
    static constexpr uint16_t kPowerOffMv = 3000;  // the PMU switches the system off below

    bool begin(TwoWire& wire) {
        _wire = &wire;
        uint8_t id = 0;
        _ok = _read(kRegChipId, id) && id == kChipId;
        if (!_ok) {
            Logger::w("[pmu] no AXP2101 at 0x%02X", kAddress);
            return false;
        }
        const bool set = _update(kRegVoff, 0x07, (kPowerOffMv - 2600) / 100) &&
                         _update(kRegChargeCurrent, 0x1F, kChargeCurrentCode) &&
                         _update(kRegChargeVoltage, 0x07, kChargeVoltageCode) &&
                         _update(kRegTsPin, 0x1F, 0x10) && _update(kRegAdcEnable, 0x02, 0x00);
        uint8_t voff = 0, icc = 0, cv = 0;
        _read(kRegVoff, voff);
        _read(kRegChargeCurrent, icc);
        _read(kRegChargeVoltage, cv);
        Logger::i("[pmu] AXP2101 %s: power-off %u mV, charge code %u (%u mA), target code %u",
                  set ? "set" : "partly set", 2600 + (voff & 0x07) * 100, icc & 0x1F, kChargeMa,
                  cv & 0x07);
        return set;
    }

    bool online() const { return _ok; }

    // USB power at the board's USB-C port (status register: VBUS good).
    bool vbusGood() {
        uint8_t s = 0;
        return _ok && _read(kRegStatus1, s) && (s & 0x20);
    }
    // The status register was read and says no USB power; false when the
    // read fails.
    bool vbusAbsent() {
        uint8_t s = 0;
        return _ok && _read(kRegStatus1, s) && !(s & 0x20);
    }

   private:
    static constexpr uint8_t kAddress = 0x34;
    static constexpr uint8_t kChipId = 0x4A;
    static constexpr uint8_t kRegStatus1 = 0x00;
    static constexpr uint8_t kRegChipId = 0x03;
    static constexpr uint8_t kRegVoff = 0x24;           // [2:0] 2.6-3.3 V in 0.1 V steps
    static constexpr uint8_t kRegAdcEnable = 0x30;      // bit 1: TS measurement
    static constexpr uint8_t kRegTsPin = 0x50;          // [4]: TS pin is an external input
    static constexpr uint8_t kRegChargeCurrent = 0x62;  // [4:0]
    static constexpr uint8_t kRegChargeVoltage = 0x64;  // [2:0]
    // xpowers_axp2101_chg_curr_t: 4 = 100 mA ... 8 = 200 mA, then 100 mA
    // steps up to 16 = 1000 mA.
    static constexpr uint8_t kChargeCurrentCode = 16;
    static_assert(kChargeMa == 1000, "kChargeCurrentCode encodes 1000 mA");
    // xpowers_axp2101_chg_vol_t: 1 = 4.0 V, 2 = 4.1 V, 3 = 4.2 V.
    static constexpr uint8_t kChargeVoltageCode = 3;
    static_assert(kChargeMv == 4200, "kChargeVoltageCode encodes 4.2 V");
    static_assert(kPowerOffMv >= 2600 && kPowerOffMv <= 3300 && kPowerOffMv % 100 == 0,
                  "power-off voltage: 2.6-3.3 V in 0.1 V steps");

    TwoWire* _wire = nullptr;
    bool _ok = false;

    bool _read(uint8_t reg, uint8_t& v) {
        _wire->beginTransmission(kAddress);
        _wire->write(reg);
        if (_wire->endTransmission(false) != 0) return false;
        if (_wire->requestFrom(kAddress, (uint8_t)1) != 1) return false;
        v = (uint8_t)_wire->read();
        return true;
    }

    bool _write(uint8_t reg, uint8_t v) {
        _wire->beginTransmission(kAddress);
        _wire->write(reg);
        _wire->write(v);
        return _wire->endTransmission() == 0;
    }

    // Sets the bits in mask to value, keeps the others.
    bool _update(uint8_t reg, uint8_t mask, uint8_t value) {
        uint8_t v = 0;
        if (!_read(reg, v)) return false;
        return _write(reg, (uint8_t)((v & ~mask) | (value & mask)));
    }
};
