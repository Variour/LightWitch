#pragma once
#include <stdint.h>

#include "Patterns.h"

// Plays one vibration pattern against a millisecond clock: at() gives the
// motor voltage for a moment, nextChangeMs() when to ask again. No
// hardware, no allocation: the driver runs it on its own task, the host
// checks run it directly.
namespace vibration {

class Sequencer {
   public:
    // A pattern to play at a level: up to kMaxPulses pulses with their
    // lengths, its rank, a tag to stop it by (stop(tag)), and for looping
    // patterns the moment the loop ends. A raw play applies mv as it is, with
    // no kick and no minimum (`test vibration` with mv, for measuring the
    // motor).
    struct Play {
        Pulse pulses[kMaxPulses];
        uint8_t count = 0;
        Rank rank = Rank::Input;
        uint8_t tag = 0;  // usually the Pattern; 0 = none
        bool loops = false;
        uint32_t loopUntil = 0;  // loops: stop at this moment
        uint16_t mv = 0;         // the level's voltage after the kick
        uint16_t kickMs = 0;     // the level's kick time at kMaxMv
        bool raw = false;
    };

    // Starts p unless a pattern of a higher rank is still playing. Returns
    // whether it started.
    bool start(const Play& p, uint32_t now) {
        if (p.count == 0 || p.mv == 0) return false;
        if (active(now) && (uint8_t)p.rank < (uint8_t)_p.rank) return false;
        _p = p;
        if (_p.count > kMaxPulses) _p.count = kMaxPulses;
        _start = now;
        _total = pulsesMs(_p.pulses, _p.count);
        _active = _total > 0;
        if (!active(now)) _active = false;  // a loop whose end has passed
        return _active;
    }

    void stop() { _active = false; }
    // Stops the running pattern only if it carries this tag.
    void stop(uint8_t tag) {
        if (_active && _p.tag == tag) _active = false;
    }

    bool active(uint32_t now) const {
        if (!_active) return false;
        if (_p.loops) return (int32_t)(now - _p.loopUntil) < 0;
        return now - _start < _total;
    }
    uint8_t tag() const { return _active ? _p.tag : 0; }

    // The motor voltage at now in mV, 0 = off.
    uint16_t at(uint32_t now) {
        if (!active(now)) {
            _active = false;
            return 0;
        }
        Where w = _where(now);
        if (w.i >= _p.count) return 0;
        const Pulse& pu = _p.pulses[w.i];
        if (pu.strength == 0) return 0;
        if (_p.raw) return _p.mv > kMaxMv ? kMaxMv : _p.mv;
        if (w.t < kickLen(_p.kickMs, pu.strength) && _fromRest(w)) return kMaxMv;
        return runMv(_p.mv, pu.strength);
    }

    // Milliseconds until the voltage may change: the end of the kick or of
    // the pulse. 0 when nothing plays.
    uint32_t nextChangeMs(uint32_t now) const {
        if (!active(now)) return 0;
        Where w = _where(now);
        if (w.i >= _p.count) return 1;
        const Pulse& pu = _p.pulses[w.i];
        uint32_t left = pu.ms - w.t;
        uint32_t kick = kickLen(_p.kickMs, pu.strength);
        if (pu.strength != 0 && !_p.raw && w.t < kick && _fromRest(w)) {
            uint32_t k = kick - w.t;
            if (k < left) left = k;
        }
        if (_p.loops) {
            uint32_t end = _p.loopUntil - now;  // > 0: the loop is active
            if (end < left) left = end;
        }
        return left ? left : 1;
    }

    // The voltage after the kick of a pulse of this strength at the level's
    // voltage.
    static uint16_t runMv(uint16_t levelMv, uint8_t strength) {
        uint32_t mv = (uint32_t)levelMv * strength / 100;
        if (mv < kMinRunMv) mv = kMinRunMv;
        if (mv > kMaxMv) mv = kMaxMv;
        return (uint16_t)mv;
    }

    // Fills p with a pattern at a level 1-kLevelMax.
    static bool fromPattern(Pattern pat, uint8_t level, Play& p) {
        const PatternDef& d = patternDef(pat);
        uint16_t mv = levelMv(level);
        if (d.count == 0 || d.count > kMaxPulses || mv == 0) return false;
        for (uint8_t i = 0; i < d.count; i++) p.pulses[i] = pulseAt(d.pulses[i], level);
        p.count = d.count;
        p.rank = d.rank;
        p.tag = (uint8_t)pat;
        p.loops = d.loops;
        p.loopUntil = 0;
        p.mv = mv;
        p.kickMs = kickMs(level);
        p.raw = false;
        return true;
    }

   private:
    struct Where {
        uint8_t i;       // the pulse
        uint32_t t;      // ms into it
        uint32_t cycle;  // loops: the round of the loop
    };

    Play _p;
    bool _active = false;
    uint32_t _start = 0;
    uint32_t _total = 0;

    Where _where(uint32_t now) const {
        uint32_t t = now - _start;
        uint32_t cycle = 0;
        if (_p.loops) {
            cycle = t / _total;
            t %= _total;
        }
        uint8_t i = 0;
        while (i < _p.count && t >= _p.pulses[i].ms) {
            t -= _p.pulses[i].ms;
            i++;
        }
        return Where{i, t, cycle};
    }

    // The motor stood still before this pulse.
    bool _fromRest(const Where& w) const {
        if (w.i > 0) return _p.pulses[w.i - 1].strength == 0;
        if (!_p.loops || w.cycle == 0) return true;
        return _p.pulses[_p.count - 1].strength == 0;
    }
};

}  // namespace vibration
