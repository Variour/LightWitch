#pragma once
#include <stdint.h>
#include <string.h>

#include "Cues.h"

// Plays one sound (a list of Steps) against a millisecond clock: at() gives
// the pitch and loudness for a moment, nextChangeMs() when to ask again.
// No hardware, no allocation: the piezo driver runs it on its own task, the
// host checks run it directly.
namespace sound {

class ToneSequencer {
   public:
    struct Output {
        uint16_t hz;   // 0 = silent
        uint16_t amp;  // 0-1000 of the device volume
    };

    // A sound to play: up to kMaxSteps steps, its rank, an optional tag to stop
    // it by (stop(tag)), and for looping sounds the moment the loop ends.
    struct Sound {
        Step steps[kMaxSteps];
        uint8_t count = 0;
        Rank rank = Rank::Round;
        uint8_t tag = 0;  // usually the Cue; 0 = none
        bool loops = false;
        uint32_t loopUntil = 0;  // loops: stop at this moment
    };

    // Starts s unless a sound of a higher rank is still playing. Returns
    // whether it started.
    bool start(const Sound& s, uint32_t now) {
        if (s.count == 0) return false;
        if (active(now) && (uint8_t)s.rank < (uint8_t)_s.rank) return false;
        _s = s;
        if (_s.count > kMaxSteps) _s.count = kMaxSteps;
        _start = now;
        _total = stepsMs(_s.steps, _s.count);
        _active = _total > 0;
        return _active;
    }

    void stop() { _active = false; }
    // Stops the running sound only if it carries this tag.
    void stop(uint8_t tag) {
        if (_active && _s.tag == tag) _active = false;
    }

    bool active(uint32_t now) const {
        if (!_active) return false;
        if (_s.loops) return (int32_t)(now - _s.loopUntil) < 0;
        return now - _start < _total;
    }
    uint8_t tag() const { return _active ? _s.tag : 0; }

    Output at(uint32_t now) {
        if (!active(now)) {
            _active = false;
            return {0, 0};
        }
        uint32_t t = now - _start;
        if (_s.loops) t %= _total;
        uint8_t i = 0;
        while (i < _s.count && t >= _s.steps[i].ms) {
            t -= _s.steps[i].ms;
            i++;
        }
        if (i >= _s.count) return {0, 0};
        const Step& st = _s.steps[i];
        if (st.hz == 0) return {0, 0};
        uint16_t lvl = _lerp(st.level, st.toLevel == kSameLevel ? st.level : st.toLevel, t, st.ms);
        uint16_t to = st.toHz ? st.toHz : st.hz;
        uint16_t hz = _lerp(st.hz, to, t, st.ms);
        if (st.kind == (uint8_t)StepKind::Noise) {
            // Random pitch within +-40 % of the gliding centre, a new one
            // every kNoiseHopMs.
            uint32_t r = _rand();
            uint32_t spread = (uint32_t)hz * 4 / 10;
            int32_t f = (int32_t)hz - (int32_t)spread + (int32_t)(r % (2 * spread + 1));
            if (f < kMinHz) f = kMinHz;
            if (f > kMaxHz) f = kMaxHz;
            hz = (uint16_t)f;
        }
        return {hz, (uint16_t)(lvl * 10)};
    }

    // Milliseconds until the output may change: the next step, or soon for
    // a glide, a fade or noise. 0 when nothing plays.
    uint32_t nextChangeMs(uint32_t now) const {
        if (!active(now)) return 0;
        uint32_t t = now - _start;
        if (_s.loops) t %= _total;
        uint8_t i = 0;
        while (i < _s.count && t >= _s.steps[i].ms) {
            t -= _s.steps[i].ms;
            i++;
        }
        if (i >= _s.count) return 1;
        const Step& st = _s.steps[i];
        uint32_t left = st.ms - t;
        bool moves = st.hz != 0 && ((st.toHz != 0 && st.toHz != st.hz) ||
                                    (st.toLevel != kSameLevel && st.toLevel != st.level) ||
                                    st.kind == (uint8_t)StepKind::Noise);
        if (moves) {
            uint32_t hop = st.kind == (uint8_t)StepKind::Noise ? kNoiseHopMs : kGlideStepMs;
            return left < hop ? left : hop;
        }
        return left ? left : 1;
    }

    static constexpr uint32_t kGlideStepMs = 4;  // pitch and fade updates in a glide
    static constexpr uint32_t kNoiseHopMs = 3;   // a new random pitch in noise

   private:
    Sound _s;
    bool _active = false;
    uint32_t _start = 0;
    uint32_t _total = 0;
    uint32_t _seed = 0x2545F491u;

    static uint16_t _lerp(uint16_t a, uint16_t b, uint32_t t, uint32_t len) {
        if (len == 0) return b;
        int32_t d = (int32_t)b - (int32_t)a;
        return (uint16_t)((int32_t)a + d * (int32_t)t / (int32_t)len);
    }

    uint32_t _rand() {
        _seed ^= _seed << 13;
        _seed ^= _seed >> 17;
        _seed ^= _seed << 5;
        return _seed;
    }
};

// Fills s with a built-in cue. A Hold is stretched to holdMs.
inline bool soundFromCue(Cue c, ToneSequencer::Sound& s, uint32_t holdMs = 0) {
    const CueDef& d = cueDef(c);
    if (d.count == 0 || d.count > kMaxSteps) return false;
    memcpy(s.steps, d.steps, sizeof(Step) * d.count);
    s.count = d.count;
    s.rank = d.rank;
    s.tag = (uint8_t)c;
    s.loops = d.loops;
    s.loopUntil = 0;
    if (c == Cue::Hold && holdMs > 0) s.steps[0].ms = holdMs > kMaxStepMs ? kMaxStepMs : holdMs;
    return true;
}

}  // namespace sound
