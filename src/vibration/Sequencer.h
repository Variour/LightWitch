#pragma once
#include <stdint.h>

#include "Patterns.h"

// Plays one vibration pattern against a millisecond clock: at() gives the
// motor voltage for a moment, spotAt() the coil it goes to, nextChangeMs()
// when to ask again. No hardware, no allocation: the driver runs it on its
// own task, the host checks run it directly.
namespace vibration {

// One step of a raw play (`test vibration` with mv or steps): a voltage
// for ms on a coil, 0 = a pause; a ramp to `to` over the step (0 = holds
// mv); flip: the step starts with the coil's polarity reversed, a brake.
struct RawStep {
    uint16_t mv = 0;
    uint16_t to = 0;
    uint16_t ms = 0;
    Coil coil = Coil::B;
    bool flip = false;
};

class Sequencer {
   public:
    // A pattern to play at a level: up to kMaxPulses pulses with their
    // lengths, its rank, a tag to stop it by (stop(tag)), and for looping
    // patterns the moment the loop ends. A raw play applies each step's
    // voltage as it is, with no kick and no minimum (`test vibration` with mv
    // or steps, for measuring the motor).
    struct Play {
        Pulse pulses[kMaxPulses];
        uint8_t count = 0;
        Rank rank = Rank::Input;
        uint8_t tag = 0;  // usually the Pattern; 0 = none
        bool loops = false;
        uint32_t loopUntil = 0;  // loops: stop at this moment
        uint16_t mv = 0;         // the level's voltage after the kick; raw: the highest step's
        uint16_t kickMs = 0;     // the level's kick time at kMaxMv
        bool raw = false;
        uint16_t rawMv[kMaxPulses] = {};  // raw: each step's voltage
        uint16_t rawTo[kMaxPulses] = {};  // raw: where it ramps to, 0 = holds
    };

    // Where the sine table has to stand: the coil of the pulse (in a pause,
    // of the next pulse), and for a pulse that brakes (Pulse::flip) a key
    // that tells this pulse from every other one.
    struct Spot {
        Coil coil = Coil::B;
        bool flip = false;
        uint32_t key = 0;
    };

    // A ramp changes its voltage every kRampStepMs.
    static constexpr uint32_t kRampStepMs = 10;

    // Whether start(p, now) would start p: it has pulses and a voltage, and
    // no pattern of a higher rank is still playing.
    bool accepts(const Play& p, uint32_t now) const {
        if (p.count == 0 || p.mv == 0) return false;
        return !(active(now) && (uint8_t)p.rank < (uint8_t)_p.rank);
    }

    // Starts p unless a pattern of a higher rank is still playing. Returns
    // whether it started.
    bool start(const Play& p, uint32_t now) {
        if (!accepts(p, now)) return false;
        _p = p;
        if (_p.count > kMaxPulses) _p.count = kMaxPulses;
        _start = now;
        _total = pulsesMs(_p.pulses, _p.count);
        _serial++;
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
        if (_p.raw) return _rawMv(w);
        if (w.t < kickLen(_p.kickMs, pu.strength) && _fromRest(w)) return kMaxMv;
        return runMv(_p.mv, pu.strength);
    }

    // Where the table has to stand at now (Spot). False when nothing plays.
    bool spotAt(uint32_t now, Spot& s) const {
        if (!active(now)) return false;
        Where w = _where(now);
        uint8_t n = _p.count;
        if (w.i < n && _p.pulses[w.i].strength != 0) {
            const Pulse& pu = _p.pulses[w.i];
            s.coil = pu.coil;
            s.flip = pu.flip;
            s.key = (_serial << 16) ^ ((w.cycle & 0xFF) << 8) ^ w.i;
            return true;
        }
        s.flip = false;
        s.key = 0;
        // A pause: the next pulse's coil, so the table turns while the
        // motor is off.
        for (uint8_t k = 1; k <= n; k++) {
            uint8_t i = (uint8_t)(w.i + k);
            if (i >= n) {
                if (!_p.loops) break;
                i = (uint8_t)(i % n);
            }
            if (_p.pulses[i].strength != 0) {
                s.coil = _p.pulses[i].coil;
                return true;
            }
        }
        // A pause at the end: where the last pulse left it.
        for (uint8_t i = w.i < n ? w.i : n; i > 0; i--) {
            if (_p.pulses[i - 1].strength != 0) {
                s.coil = _p.pulses[i - 1].coil;
                return true;
            }
        }
        return false;
    }

    // The coil of the first pulse of p (B if it has none).
    static Coil firstCoil(const Play& p) {
        for (uint8_t i = 0; i < p.count && i < kMaxPulses; i++)
            if (p.pulses[i].strength != 0) return p.pulses[i].coil;
        return Coil::B;
    }

    // Milliseconds until the voltage may change: the end of the kick or of
    // the pulse, the next step of a ramp. 0 when nothing plays.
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
        if (pu.strength != 0 && _p.raw && _p.rawTo[w.i] != 0 && left > kRampStepMs)
            left = kRampStepMs;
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

    // Fills p with a pattern at a level 1-kLevelMax for a device with one or
    // two motors: with one, every pulse goes to coil B.
    static bool fromPattern(Pattern pat, uint8_t level, uint8_t motors, Play& p) {
        const PatternDef& d = patternDef(pat);
        uint16_t mv = levelMv(level);
        if (d.count == 0 || d.count > kMaxPulses || mv == 0) return false;
        for (uint8_t i = 0; i < d.count; i++) {
            p.pulses[i] = pulseAt(d.pulses[i], level);
            if (motors < 2) p.pulses[i].coil = Coil::B;
        }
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

    // Fills p with raw steps (RawStep), 1-kMaxPulses of them, at least one
    // with a voltage.
    static bool fromSteps(const RawStep* steps, uint8_t n, Play& p) {
        if (n == 0 || n > kMaxPulses) return false;
        uint16_t top = 0;
        for (uint8_t i = 0; i < n; i++) {
            const RawStep& s = steps[i];
            bool on = s.mv != 0;
            p.pulses[i] = Pulse{(uint8_t)(on ? 100 : 0), s.ms, s.coil, on && s.flip};
            p.rawMv[i] = s.mv;
            p.rawTo[i] = on ? s.to : 0;
            if (on && s.ms != 0) {
                if (s.mv > top) top = s.mv;
                if (s.to > top) top = s.to;
            }
        }
        if (top == 0) return false;
        p.count = n;
        p.rank = Rank::Input;
        p.tag = 0;
        p.loops = false;
        p.loopUntil = 0;
        p.mv = top;
        p.kickMs = 0;
        p.raw = true;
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
    uint32_t _serial = 0;  // counts the plays started, for Spot::key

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

    // A raw step's voltage at w: its own, or along its ramp.
    uint16_t _rawMv(const Where& w) const {
        int32_t mv = _p.rawMv[w.i];
        uint16_t to = _p.rawTo[w.i];
        uint16_t ms = _p.pulses[w.i].ms;
        if (to != 0 && ms != 0) mv += ((int32_t)to - mv) * (int32_t)w.t / (int32_t)ms;
        if (mv > kMaxMv) mv = kMaxMv;
        return mv < 0 ? 0 : (uint16_t)mv;
    }

    // The motor of this pulse stood still before it: a pause came first, or
    // the pulse before ran another coil.
    bool _fromRest(const Where& w) const {
        const Pulse* prev = nullptr;
        if (w.i > 0)
            prev = &_p.pulses[w.i - 1];
        else if (_p.loops && w.cycle > 0)
            prev = &_p.pulses[_p.count - 1];
        if (!prev) return true;
        return prev->strength == 0 || prev->coil != _p.pulses[w.i].coil;
    }
};

}  // namespace vibration
