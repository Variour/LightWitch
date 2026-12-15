#pragma once
#include <Arduino.h>
#include <Wire.h>

#include "../logging/Logger.h"

// AXP2101 power management IC of the hub boards (Waveshare ESP32-C5- and
// ESP32-S3-Touch-LCD-3.5), I2C 0x34 on the board's I2C bus. begin() sets the
// charger for one 18650 cell, the power-off voltage, the battery
// measurements and the power key; the hub calls it at every boot. Register
// addresses and encodings as in XPowersLib (lewisxhe/XPowersLib:
// src/REG/AXP2101Constants.h, src/XPowersParams.hpp,
// src/XPowersAXP2101.hpp). The TS pin setting follows Waveshare's board
// examples for both boards (06_axp2101_example on the C5, XPowersLib's
// default on the S3): TS measurement off, the pin does not gate the charger.
//
// The PWR key is the AXP2101's PWRON on both boards, and its IRQ line goes
// to the IO expander (S3: TCA9554 EXIO5, C5: EXIO3; Waveshare schematics), so
// the hub polls the key's edges (keyEdges()). Holding PWR for kKeyOffS
// switches the board off in hardware; the hub switches off by itself before
// that (powerOff(), display/HubUi.h).
class Axp2101 {
   public:
    static constexpr uint16_t kChargeMa = 1000;    // constant-current phase
    static constexpr uint16_t kChargeMv = 4200;    // charge target
    static constexpr uint16_t kPowerOffMv = 3000;  // the PMU switches the system off below
    static constexpr uint8_t kKeyOffS = 10;        // PWR held this long: off in hardware

    // The cell as the PMU sees it (battery()).
    struct Battery {
        bool present = false;   // a cell on the battery connector
        bool usb = false;       // USB power at the board's USB-C port
        bool charging = false;  // the charger fills the cell
        uint8_t percent = 0;    // fuel gauge 0-100, with present
        uint16_t mv = 0;        // the cell's voltage, with present
    };

    bool begin(TwoWire& wire) {
        _wire = &wire;
        uint8_t id = 0;
        _ok = _read(kRegChipId, id) && id == kChipId;
        if (!_ok) {
            Logger::w("[pmu] no AXP2101 at 0x%02X", kAddress);
            return false;
        }
        // ADC: battery voltage on, TS off. The press that switched the hub on
        // is no edge for keyEdges().
        const bool set =
            _update(kRegVoff, 0x07, (kPowerOffMv - 2600) / 100) &&
            _update(kRegChargeCurrent, 0x1F, kChargeCurrentCode) &&
            _update(kRegChargeVoltage, 0x07, kChargeVoltageCode) &&
            _update(kRegTsPin, 0x1F, 0x10) && _update(kRegAdcEnable, 0x03, 0x01) &&
            _update(kRegBatDetect, 0x01, 0x01) && _update(kRegKeyTimes, 0x0C, kKeyOffCode << 2) &&
            _update(kRegIrqEnable2, kKeyEdges, kKeyEdges) && _write(kRegIrqStatus2, kKeyEdges);
        uint8_t voff = 0, icc = 0, cv = 0, keys = 0;
        _read(kRegVoff, voff);
        _read(kRegChargeCurrent, icc);
        _read(kRegChargeVoltage, cv);
        _read(kRegKeyTimes, keys);
        Logger::i(
            "[pmu] AXP2101 %s: power-off %u mV, charge code %u (%u mA), target code %u, key off "
            "%u s",
            set ? "set" : "partly set", 2600 + (voff & 0x07) * 100, icc & 0x1F, kChargeMa,
            cv & 0x07, 4 + 2 * ((keys >> 2) & 0x03));
        return set;
    }

    bool online() const { return _ok; }

    // USB power at the board's USB-C port (status register: VBUS good).
    bool vbusGood() {
        uint8_t s = 0;
        return _ok && _read(kRegStatus1, s) && (s & 0x20);
    }
    // USB power at the board's USB-C port (VBUS good); false when the status
    // could not be read.
    bool vbus(bool& present) {
        uint8_t s = 0;
        if (!_ok || !_read(kRegStatus1, s)) return false;
        present = s & 0x20;
        return true;
    }

    // One reading of the cell; false when a register could not be read.
    bool battery(Battery& b) {
        uint8_t s1 = 0, s2 = 0;
        if (!_ok || !_read(kRegStatus1, s1) || !_read(kRegStatus2, s2)) return false;
        Battery r;
        r.usb = s1 & 0x20;
        r.present = s1 & 0x08;
        r.charging = ((s2 >> 5) & 0x03) == 0x01;  // 01 charge, 10 discharge, 00 standby
        if (r.present) {
            uint8_t pct = 0, hi = 0, lo = 0;
            if (!_read(kRegBatPercent, pct) || !_read(kRegVbatHigh, hi) || !_read(kRegVbatLow, lo))
                return false;
            r.percent = pct > 100 ? 100 : pct;
            r.mv = (uint16_t)(((hi & 0x1F) << 8) | lo);
        }
        b = r;
        return true;
    }

    // The PWR key's edges since the last call; false when the status could
    // not be read or cleared (the edges then come with the next call).
    bool keyEdges(bool& pressed, bool& released) {
        pressed = released = false;
        uint8_t s = 0;
        if (!_ok || !_read(kRegIrqStatus2, s)) return false;
        s &= kKeyEdges;
        if (s && !_write(kRegIrqStatus2, s)) return false;  // a 1 clears the bit
        pressed = s & kKeyFalling;
        released = s & kKeyRising;
        return true;
    }

    // Switches the board off; PWR switches it on again.
    bool powerOff() { return _ok && _update(kRegCommon, 0x01, 0x01); }

   private:
    static constexpr uint8_t kAddress = 0x34;
    static constexpr uint8_t kChipId = 0x4A;
    static constexpr uint8_t kRegStatus1 = 0x00;  // bit 5: VBUS good, bit 3: battery present
    static constexpr uint8_t kRegStatus2 = 0x01;  // [6:5]: charger current direction
    static constexpr uint8_t kRegChipId = 0x03;
    static constexpr uint8_t kRegCommon = 0x10;         // bit 0: switch the system off
    static constexpr uint8_t kRegVoff = 0x24;           // [2:0] 2.6-3.3 V in 0.1 V steps
    static constexpr uint8_t kRegKeyTimes = 0x27;       // [3:2]: PWRON off time 4/6/8/10 s
    static constexpr uint8_t kRegAdcEnable = 0x30;      // bit 0: battery voltage, bit 1: TS
    static constexpr uint8_t kRegVbatHigh = 0x34;       // [4:0]: battery mV, bits 12-8
    static constexpr uint8_t kRegVbatLow = 0x35;        // battery mV, bits 7-0
    static constexpr uint8_t kRegIrqEnable2 = 0x41;     // same bits as kRegIrqStatus2
    static constexpr uint8_t kRegIrqStatus2 = 0x49;     // bit 1: PWRON falling, bit 0: rising
    static constexpr uint8_t kRegTsPin = 0x50;          // [4]: TS pin is an external input
    static constexpr uint8_t kRegChargeCurrent = 0x62;  // [4:0]
    static constexpr uint8_t kRegChargeVoltage = 0x64;  // [2:0]
    static constexpr uint8_t kRegBatDetect = 0x68;      // bit 0: battery detection
    static constexpr uint8_t kRegBatPercent = 0xA4;     // fuel gauge, 0-100
    // PWRON is low while PWR is held: falling = pressed, rising = let go.
    static constexpr uint8_t kKeyFalling = 0x02, kKeyRising = 0x01;
    static constexpr uint8_t kKeyEdges = kKeyFalling | kKeyRising;
    // xpowers_press_off_time_t: 0 = 4 s, 1 = 6 s, 2 = 8 s, 3 = 10 s.
    static constexpr uint8_t kKeyOffCode = (kKeyOffS - 4) / 2;
    static_assert(kKeyOffS >= 4 && kKeyOffS <= 10 && kKeyOffS % 2 == 0,
                  "PWRON off time: 4, 6, 8 or 10 s");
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
