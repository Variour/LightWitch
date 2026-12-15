#pragma once
#include <Arduino.h>
#include <Preferences.h>

#include "../logging/Logger.h"
#include "Cues.h"
#include "PiezoDriver.h"
#include "PiezoPins.h"
#include "SoundRules.h"
#include "ToneSequencer.h"

// The device's sounds (docs/sound.md): the built-in cues, steps sent by the
// console, the hub's locate signal, the stored volume and the rules for when
// a sound plays. Without a piezo (every board but Buzzerboard rev 2) it plays
// nothing and has() is false.
namespace sound {

class SoundPlayer {
   public:
    // Reads the stored volume and starts the driver on a board with a piezo.
    void begin() {
        Preferences p;
        if (p.begin(kNvsNs, /*readOnly=*/true)) {
            uint8_t v = p.getUChar(kKeyVolume, kVolumeDefault);
            _ctx.volume = v > kVolumeMax ? kVolumeDefault : v;
            p.end();
        } else {
            _ctx.volume = kVolumeDefault;
        }
        if (!hasPiezo()) return;
        _ctx.sounder = _driver.begin(kPiezoPinP, kPiezoPinN, _ctx.volume);
    }

    // The board has a working piezo.
    bool has() const { return _ctx.sounder; }
    uint8_t volume() const { return _ctx.volume; }

    // Stores the volume 0-10 (fleet `volume`); 0 = silent, also for locate.
    // A device without a piezo keeps nothing.
    bool setVolume(uint8_t v) {
        if (!_ctx.sounder || v > kVolumeMax) return false;
        if (v != _ctx.volume) {
            Preferences p;
            bool ok = p.begin(kNvsNs, false) && p.putUChar(kKeyVolume, v) > 0;
            p.end();
            if (!ok) {
                Logger::e("[sound] volume could not be stored");
                return false;
            }
            _ctx.volume = v;
        }
        _driver.setVolume(v);
        if (v == 0) stopAll();
        Logger::i("[sound] volume %u", v);
        return true;
    }

    // The device's state for the rules, every loop() pass.
    void setState(bool bridge, bool dimmed, bool charging) {
        _ctx.bridge = bridge;
        _ctx.dimmed = dimmed;
        _ctx.charging = charging;
    }

    // A built-in cue from the device's own game (GameSounds.h). A Hold
    // lasts holdMs.
    bool playCue(Cue c, uint32_t holdMs = 0) { return _cue(Source::Game, c, holdMs); }
    // Stops a game cue that still plays (a hold let go early).
    void stopCue(Cue c) {
        if (_ctx.sounder) _driver.stop((uint8_t)c);
    }

    // From the console (QuizSound frame): a built-in cue, or count steps.
    bool playApi(uint8_t cue, const Step* steps, uint8_t count, uint32_t now) {
        if (!mayPlay(Source::Api, _ctx)) return false;
        if (!_limit.take(now)) return false;
        if (cue != 0) return validCue(cue) && _cue(Source::Api, (Cue)cue, 0);
        if (count == 0 || count > kMaxSteps) return false;
        ToneSequencer::Sound s;
        for (uint8_t i = 0; i < count; i++) {
            if (!stepOk(steps[i])) return false;
            s.steps[i] = steps[i];
        }
        s.count = count;
        s.rank = Rank::Round;
        s.tag = kTagSteps;
        return _driver.play(s);
    }

    // The hub shows the device (fleet identify): the locate signal for ms,
    // 0 = stop it.
    void locate(uint32_t ms, uint32_t now) {
        if (!_ctx.sounder) return;
        if (ms == 0) {
            _driver.stop((uint8_t)Cue::Locate);
            return;
        }
        if (!mayPlay(Source::Locate, _ctx)) return;
        ToneSequencer::Sound s;
        if (!soundFromCue(Cue::Locate, s)) return;
        s.loopUntil = now + ms;
        _driver.play(s);
    }

    // Switched on (main.cpp, on battery): the greeting once, under the rules
    // of the device's own sounds.
    bool greet() {
        if (!mayPlay(Source::Game, _ctx)) return false;
        ToneSequencer::Sound s;
        constexpr uint8_t n = (uint8_t)(sizeof(detail::kGreeting) / sizeof(detail::kGreeting[0]));
        for (uint8_t i = 0; i < n; i++) s.steps[i] = detail::kGreeting[i];
        s.count = n;
        s.rank = Rank::Input;
        s.tag = kTagGreet;
        return _driver.play(s);
    }

    void stopAll() {
        if (_ctx.sounder) _driver.stop(0);
    }

    // A test sound over USB (`test sound`, docs/usb-link.md): count steps at
    // volume 1-10, with or without the pitch correction (eq), whatever the
    // rules say. endTest() stops it and goes back to the stored volume.
    bool playTest(const Step* steps, uint8_t count, uint8_t volume, bool eq) {
        if (!_ctx.sounder || count == 0 || count > kMaxSteps || volume > kVolumeMax) return false;
        ToneSequencer::Sound s;
        for (uint8_t i = 0; i < count; i++) {
            if (!stepOk(steps[i])) return false;
            s.steps[i] = steps[i];
        }
        s.count = count;
        s.rank = Rank::Locate;
        s.tag = kTagTest;
        return _driver.setVolume(volume) && _driver.setEq(eq) && _driver.play(s);
    }
    void endTest() {
        if (!_ctx.sounder) return;
        _driver.stop(kTagTest);
        _driver.setVolume(_ctx.volume);
        _driver.setEq(true);
    }

   private:
    static constexpr const char* kNvsNs = "sound";
    static constexpr const char* kKeyVolume = "vol";
    static constexpr uint8_t kTagSteps = 0xFE;  // steps from the console
    static constexpr uint8_t kTagTest = 0xFD;   // `test sound`
    static constexpr uint8_t kTagGreet = 0xFC;  // greet()

    PiezoDriver _driver;
    Context _ctx;
    ApiLimit _limit;

    // A cue once; locate loops only from the hub (locate()).
    bool _cue(Source src, Cue c, uint32_t holdMs) {
        if (!mayPlay(src, _ctx) || !validCue((uint8_t)c)) return false;
        ToneSequencer::Sound s;
        if (!soundFromCue(c, s, holdMs)) return false;
        s.loops = false;
        return _driver.play(s);
    }
};

}  // namespace sound
