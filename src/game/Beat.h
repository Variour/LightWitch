#pragma once
#include <stdint.h>
#include <string.h>

#include "GameConfig.h"
#include "GameFrames.h"
#include "GameTypes.h"

namespace game {

// The beat of a device in direct mode (Buzzer API `direct.beat`, link `game
// beat`, frame QuizLocal): the column fills over each period, from its base
// (a share that stays lit) to full, upward or from both ends to the middle,
// and every press of the beat's keys belongs to the nearer full moment and
// is rated against it with the device's own clock. Only the period and the result go
// over the radio. Without restart a new period starts at the next full
// moment, so the beat never jumps; the first full moment comes one period
// after the start. Plain C++, times in ms of millis().
class Beat {
   public:
    struct Press {
        uint8_t key;
        BeatRating rating;
        int16_t offset;  // ms from the full moment, negative = early
        uint16_t beat;   // that full moment, from 1
        uint16_t period;
    };

    bool on() const { return _on; }
    const uint8_t* rgb() const { return _rgb; }
    // The column fills from both ends to the middle.
    bool center() const { return _center; }

    // The beat of a QuizLocal entry; each beatGen counts once.
    void apply(const LocalEntry& e, uint32_t now) {
        if (_genKnown && e.beatGen == _gen) return;
        _genKnown = true;
        _gen = e.beatGen;
        if (e.period == 0) {
            _on = false;
            return;
        }
        memcpy(_rgb, e.beatRgb, 3);
        _center = (e.flags & kBeatCenter) != 0;
        _base = (uint8_t)(e.flags >> kBeatBaseShift);
        _perfect = e.perfect;
        _good = e.good;
        _keys = e.beatKeys;
        if ((e.flags & kBeatRestart) || !_on) {
            _on = true;
            _n = 0;
            _rated = 0;
            _lastValid = false;
            _ratedValid = false;
            _start = now;
            _period = e.period;
            _pending = 0;
            _lastPeriod = 0;
            _next = now + e.period;
        } else {
            _pending = e.period;
        }
    }

    // Out of direct mode: no beat, and the next entry counts whatever its gen.
    void stop() {
        _on = false;
        _genKnown = false;
    }

    // Moves past every full moment up to now.
    void advance(uint32_t now) {
        while (_on && (int32_t)(now - _next) >= 0) {
            _lastPeriod = (uint16_t)(_next - (_lastValid ? _last : _start));
            _last = _next;
            _lastValid = true;
            _n++;
            if (_pending) {
                _period = _pending;
                _pending = 0;
            }
            _next = _last + _period;
        }
    }

    // A key going down at t (its edge, up to half a period old): the press
    // and its rating when k is a key of the beat.
    bool press(Key k, uint32_t t, Press& out) {
        if (!_on || (uint8_t)k >= kKeySlots || !(_keys & (1u << (uint8_t)k))) return false;
        advance(t);
        uint16_t beat;
        int32_t offset;
        uint16_t period;
        if (_lastValid && (int32_t)(t - _last) < 0) {
            // The edge came before the full moment passed: early for it.
            beat = _n;
            offset = (int32_t)(t - _last);
            period = _lastPeriod;
        } else if (_lastValid && 2 * (t - _last) < _next - _last) {
            beat = _n;
            offset = (int32_t)(t - _last);
            period = _lastPeriod;
        } else {
            beat = (uint16_t)(_n + 1);
            offset = (int32_t)(t - _next);
            period = (uint16_t)(_next - (_lastValid ? _last : _start));
        }
        BeatRating r = BeatRating::Double;
        if (_rated == 0 || seq16Newer(beat, _rated)) {
            _rated = beat;
            uint32_t a = (uint32_t)(offset < 0 ? -offset : offset);
            r = a <= _perfect ? BeatRating::Perfect
                : a <= _good  ? BeatRating::Good
                              : BeatRating::Miss;
        }
        _ratedAt = t;
        _ratedValid = true;
        _rating = r;
        out = Press{(uint8_t)k, r, (int16_t)offset, beat, period};
        return true;
    }

    // The lit share of columnCount LEDs at now, in 1/256 LED: from the base
    // at the start of a period to columnCount * 256 at its full moment. With
    // center() each half of the column fills this way: pass its LEDs.
    uint16_t fill(uint32_t now, uint8_t columnCount) const {
        uint32_t from, to;
        _interval(now, from, to);
        uint32_t span = to - from, at = now - from;
        if ((int32_t)(now - from) < 0) at = 0;
        if (at > span) at = span;
        uint32_t all = (uint32_t)columnCount * 256u;
        uint32_t base = all * _base / kBeatBaseMax;
        return (uint16_t)(base + (all - base) * at / (span ? span : 1));
    }

    // The ring at now: true with the rating of a press within kBeatRatedMs.
    // ringFull: true within kBeatFullMs of a full moment (the beat's click).
    bool ringRating(uint32_t now, BeatRating& r) const {
        if (!_on || !_ratedValid || now - _ratedAt >= kBeatRatedMs) return false;
        r = _rating;
        return true;
    }
    bool ringFull(uint32_t now) const {
        if (!_on) return false;
        uint32_t from, to;
        _interval(now, from, to);
        bool full = _lastValid || from != _start;
        return full && now - from < kBeatFullMs;
    }

   private:
    bool _on = false;
    bool _center = false;
    uint8_t _base = 0;  // 0-kBeatBaseMax
    bool _genKnown = false;
    uint8_t _gen = 0;
    uint8_t _rgb[3] = {};
    uint16_t _perfect = 0, _good = 0;
    uint16_t _keys = 0;
    uint32_t _start = 0;  // (re)start
    uint32_t _last = 0;   // the newest full moment passed
    bool _lastValid = false;
    uint32_t _next = 0;  // the next full moment
    uint16_t _period = 0;
    uint16_t _pending = 0;     // the period after the next full moment, 0 = the same
    uint16_t _lastPeriod = 0;  // the period that ended in _last
    uint16_t _n = 0;           // full moments passed
    uint16_t _rated = 0;       // the newest full moment with a rated press, 0 = none
    uint32_t _ratedAt = 0;
    bool _ratedValid = false;
    BeatRating _rating = BeatRating::Miss;

    // The period that contains now, without moving: its start (a full
    // moment, or the start) and its end.
    void _interval(uint32_t now, uint32_t& from, uint32_t& to) const {
        from = _lastValid ? _last : _start;
        to = _next;
        if ((int32_t)(now - _next) < 0) return;
        uint16_t p = _pending ? _pending : _period;
        uint32_t k = (now - _next) / p;
        from = _next + k * p;
        to = from + p;
    }
};

}  // namespace game
