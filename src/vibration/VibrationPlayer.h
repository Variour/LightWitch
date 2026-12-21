#pragma once
#include <Arduino.h>
#include <Preferences.h>

#include "../logging/Logger.h"
#include "../sound/Cues.h"
#include "Patterns.h"
#include "Rules.h"
#include "Sequencer.h"
#include "VibrationDriver.h"
#include "VibrationPins.h"

// The device's vibration (docs/vibration.md): the patterns of its own game,
// the hub's locate signal, the stored level and the rules for when the
// motor runs. Without a driver (every board but Buzzerboard rev 2) it plays
// nothing and has() is false.
namespace vibration {

class VibrationPlayer {
   public:
    // Reads the stored level and starts the driver on a board with one.
    void begin() {
        Preferences p;
        if (p.begin(kNvsNs, /*readOnly=*/true)) {
            uint8_t l = p.getUChar(kKeyLevel, kLevelDefault);
            _ctx.level = l > kLevelMax ? kLevelDefault : l;
            p.end();
        } else {
            _ctx.level = kLevelDefault;
        }
        if (!hasDriver()) return;
        _ctx.motor = _driver.begin(kVioPin, kUartPin);
        if (_ctx.motor) Logger::i("[vibe] level %u", _ctx.level);
    }

    // The board drives a motor (rev 2), also when the chip does not read back.
    bool has() const { return _ctx.motor; }
    // The chip answered at start: the device reports `vibration`.
    bool found() const { return _ctx.motor && _driver.found(); }
    uint8_t level() const { return _ctx.level; }

    // Stores the level 0-3 (USB `config vibration`); 0 = off, also for
    // locate. A device without a driver keeps nothing.
    bool setLevel(uint8_t l) {
        if (!_ctx.motor || l > kLevelMax) return false;
        if (l != _ctx.level) {
            Preferences p;
            bool ok = p.begin(kNvsNs, false) && p.putUChar(kKeyLevel, l) > 0;
            p.end();
            if (!ok) {
                Logger::e("[vibe] level could not be stored");
                return false;
            }
            _ctx.level = l;
        }
        if (l == kLevelOff) _driver.stop(0);
        Logger::i("[vibe] level %u", l);
        return true;
    }

    // The device's state for the rules and VSYS for the voltage, every loop()
    // pass. vsysMv 0 = no fresh reading.
    void setState(bool bridge, bool dimmed, bool charging, uint16_t vsysMv) {
        _ctx.bridge = bridge;
        _ctx.dimmed = dimmed;
        _ctx.charging = charging;
        if (_ctx.motor) _driver.setVsys(vsysMv);
    }

    // A cue of the device's own game (GameSounds.h, Out::feel).
    bool onCue(sound::Cue c) { return _play(Source::Game, fromCue(c), 0); }

    // The own input went in outside a round: switched on, help key.
    bool tap() { return _play(Source::Game, Pattern::Tap, 0); }

    // The hub shows the device (fleet identify): locate for ms, 0 = stop.
    void locate(uint32_t ms, uint32_t now) {
        if (!_ctx.motor) return;
        if (ms == 0) {
            _driver.stop((uint8_t)Pattern::Locate);
            return;
        }
        _play(Source::Locate, Pattern::Locate, now + ms);
    }

    // `test vibration` (docs/usb-link.md), whatever the rules say: a pattern
    // once at level 1-3, or a raw pulse of mv for ms. endTest() stops it.
    bool playTest(Pattern pat, uint8_t level) {
        if (!_ctx.motor || level == kLevelOff || level > kLevelMax) return false;
        Sequencer::Play p;
        if (!Sequencer::fromPattern(pat, levelMv(level), p)) return false;
        p.loops = false;
        p.rank = Rank::Locate;
        p.tag = kTagTest;
        return _driver.play(p);
    }
    bool playTestPulse(uint16_t mv, uint16_t ms) {
        if (!_ctx.motor || mv == 0 || mv > kMaxMv || ms == 0) return false;
        Sequencer::Play p;
        p.pulses[0] = Pulse{100, ms};
        p.count = 1;
        p.rank = Rank::Locate;
        p.tag = kTagTest;
        p.mv = mv;
        p.raw = true;
        return _driver.play(p);
    }
    void endTest() {
        if (_ctx.motor) _driver.stop(kTagTest);
    }

    VibrationDriver::Status status() const { return _driver.status(); }

   private:
    static constexpr const char* kNvsNs = "vibe";
    static constexpr const char* kKeyLevel = "lvl";
    static constexpr uint8_t kTagTest = 0xFD;  // `test vibration`

    VibrationDriver _driver;
    Context _ctx;

    bool _play(Source src, Pattern pat, uint32_t loopUntil) {
        if (pat == Pattern::None || !mayVibrate(src, _ctx)) return false;
        Sequencer::Play p;
        if (!Sequencer::fromPattern(pat, levelMv(_ctx.level), p)) return false;
        if (p.loops) p.loopUntil = loopUntil;
        return _driver.play(p);
    }
};

}  // namespace vibration
