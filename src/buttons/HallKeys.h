#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>

#include "../io/Tmag5273.h"
#include "../logging/Logger.h"
#include "HallKey.h"
#include "HallPins.h"

// The board's Hall keys (HallPins.h): polls both sensors on the loop task,
// keeps the calibration of each key in NVS ("hall", one blob per key) and
// tells ButtonManager whether a key is down (ButtonHardwareConfig::viaHall,
// pin = key index). docs/hall-keys.md.
class HallKeys {
   public:
    // 100 Hz per sensor: one 6-byte read each, ~0.85 ms per sensor at the
    // bus's 100 kHz.
    static constexpr uint32_t kPollMs = 10;

    struct Sample {
        Tmag5273::Field raw;
        uint32_t seq = 0;  // counts readings since begin(), 0 = none yet
    };

    // After Wire.begin() on the board's bus. False if no sensor answered.
    bool begin(TwoWire& wire) {
        if (!hall::kBoardHasHall) return false;
        bool any = false;
        for (uint8_t i = 0; i < hall::kKeyCount; i++) {
            _present[i] = _sensor[i].begin(wire, hall::kAddress[i]);
            if (_present[i]) {
                any = true;
                Logger::i("[hall] %s at 0x%02X, +-%u mT", hall::kName[i], hall::kAddress[i],
                          _sensor[i].rangeMt());
            } else {
                Logger::w("[hall] %s: no TMAG5273 at 0x%02X", hall::kName[i], hall::kAddress[i]);
            }
            _load(i);
        }
        return any;
    }

    // Every loop() pass.
    void tick(uint32_t now) {
        if (now - _lastPoll < kPollMs) return;
        _lastPoll = now;
        for (uint8_t i = 0; i < hall::kKeyCount; i++) {
            if (!_present[i]) continue;
            // A sensor that keeps failing is asked once a second.
            if (_failing[i] >= kErrorsLogged && now - _lastTry[i] < kRetryMs) continue;
            _lastTry[i] = now;
            Tmag5273::Field f;
            if (!_sensor[i].read(f)) {
                if (_failing[i] < kErrorsLogged && ++_failing[i] == kErrorsLogged)
                    Logger::w("[hall] %s: %u reads failed, retrying every %lu ms", hall::kName[i],
                              kErrorsLogged, (unsigned long)kRetryMs);
                continue;
            }
            if (_failing[i] >= kErrorsLogged) Logger::i("[hall] %s answers again", hall::kName[i]);
            _failing[i] = 0;
            _sample[i].raw = f;
            _sample[i].seq++;
            const int16_t raw[3] = {f.x, f.y, f.z};
            _key[i].update(raw);
        }
    }

    // Sleep mode before the ESP deep sleep; begin() wakes them again.
    void sleep() {
        for (uint8_t i = 0; i < hall::kKeyCount; i++)
            if (_present[i]) _sensor[i].sleep();
    }

    uint8_t count() const {
        uint8_t n = 0;
        for (uint8_t i = 0; i < hall::kKeyCount; i++) n += _present[i];
        return n;
    }
    bool present(uint8_t i) const { return i < hall::kKeyCount && _present[i]; }
    bool down(uint8_t i) const { return present(i) && _key[i].down(); }
    uint8_t travel(uint8_t i) const { return present(i) ? _key[i].travel() : 0; }
    bool calibrated(uint8_t i) const { return present(i) && _key[i].calibrated(); }
    const hall::Calibration& calibration(uint8_t i) const { return _key[i].calibration(); }
    const Sample& sample(uint8_t i) const { return _sample[i]; }
    float countsPerMt(uint8_t i) const { return present(i) ? _sensor[i].countsPerMt() : 0.0f; }
    uint16_t rangeMt(uint8_t i) const { return present(i) ? _sensor[i].rangeMt() : 0; }

    // Stores c for key i and uses it from now on.
    bool store(uint8_t i, const hall::Calibration& c) {
        if (i >= hall::kKeyCount) return false;
        Preferences p;
        bool ok = p.begin(kNvsNs, false) && p.putBytes(_nvsKey(i), &c, sizeof(c)) == sizeof(c);
        p.end();
        if (!ok) {
            Logger::e("[hall] %s: calibration could not be stored", hall::kName[i]);
            return false;
        }
        _key[i].setCalibration(&c);
        Logger::i("[hall] %s calibrated: press %u %%, release %u %%", hall::kName[i], c.pressPct,
                  c.releasePct);
        return true;
    }

    // Removes the calibration of key i; the key stays up.
    bool clear(uint8_t i) {
        if (i >= hall::kKeyCount) return false;
        Preferences p;
        bool ok = p.begin(kNvsNs, false);
        if (ok && p.isKey(_nvsKey(i))) ok = p.remove(_nvsKey(i));
        p.end();
        if (ok) _key[i].setCalibration(nullptr);
        return ok;
    }

   private:
    static constexpr const char* kNvsNs = "hall";
    static constexpr uint16_t kErrorsLogged = 10;
    static constexpr uint32_t kRetryMs = 1000;

    Tmag5273 _sensor[hall::kKeyCount];
    hall::HallKey _key[hall::kKeyCount];
    Sample _sample[hall::kKeyCount];
    bool _present[hall::kKeyCount] = {};
    uint16_t _failing[hall::kKeyCount] = {};  // reads failed in a row
    uint32_t _lastTry[hall::kKeyCount] = {};
    uint32_t _lastPoll = 0;

    static const char* _nvsKey(uint8_t i) { return hall::kRole[i]; }

    void _load(uint8_t i) {
        hall::Calibration c;
        Preferences p;
        bool ok = p.begin(kNvsNs, /*readOnly=*/true) && p.getBytesLength(_nvsKey(i)) == sizeof(c) &&
                  p.getBytes(_nvsKey(i), &c, sizeof(c)) == sizeof(c) &&
                  c.version == hall::kCalVersion;
        p.end();
        _key[i].setCalibration(ok ? &c : nullptr);
        if (!ok && _present[i])
            Logger::i("[hall] %s not calibrated: key stays up (test hall-cal)", hall::kName[i]);
    }
};
