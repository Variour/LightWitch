#pragma once
#include <math.h>
#include <stdint.h>

// How a device lies or is held, next to its orientation (LightWitch #601):
// still on a table, restless on a knee, held in a hand, carried, or still
// with the front down. Provisional: every threshold below is an estimate
// until `test motion` has recorded real situations (docs/usb-link.md,
// "Motion recording"); no game and no hub screen may depend on the state.
//
// Taken from the readings the orientation polls anyway (game::kLagePollMs),
// so it costs no extra bus or radio traffic. While the accelerometer rests
// (on USB power outside a session) the state is Unknown.
//
// Plain C++: GameManager feeds it, the host test runs it on synthetic data.
namespace fleet {

enum class Rest : uint8_t {
    Unknown = 0,  // no reading
    Still = 1,    // on a table
    Restless = 2,
    Held = 3,
    Carried = 4,
    FaceDown = 5,  // still, the front down
};
static constexpr uint8_t kRestCount = 6;
static constexpr const char* kRestNames[kRestCount] = {nullptr, "still",   "restless",
                                                       "held",  "carried", "face-down"};

// The state's name on the USB link, nullptr for Unknown and later values.
inline const char* restName(uint8_t r) { return r < kRestCount ? kRestNames[r] : nullptr; }

// ── Thresholds (provisional, #601) ───────────────────────────────────────────
// The spread is the standard deviation of the last kRestWindow readings over
// all three axes, in mg. Above kRestUpMg[k] the state goes from level k to
// k + 1 (still, restless, held, carried), below kRestDownMg[k] back.
static constexpr float kRestUpMg[3] = {8.0f, 30.0f, 150.0f};
static constexpr float kRestDownMg[3] = {5.0f, 20.0f, 100.0f};
static constexpr uint8_t kRestWindow = 20;       // readings, 2 s at 10 Hz
static constexpr uint32_t kRestHoldMs = 3000;    // a new state counts after this long
static constexpr float kRestFaceDownG = 0.8f;    // mean +Z (out of the back) from here on
static constexpr uint32_t kRestReadGapMs = 500;  // a longer gap starts the window again

class RestDetect {
   public:
    void reset() { *this = RestDetect{}; }

    // One reading in g, in the board axes (Imu.h). True when the state changed.
    bool feed(const float g[3], uint32_t now) {
        if (_count && now - _lastAt > kRestReadGapMs) _count = _next = 0;
        _lastAt = now;
        for (uint8_t i = 0; i < 3; i++) _mg[_next][i] = (int16_t)lroundf(g[i] * 1000.0f);
        _next = (uint8_t)((_next + 1) % kRestWindow);
        if (_count < kRestWindow) _count++;
        if (_count < kRestWindow) return false;
        float mean[3];
        _spread = _measure(mean);
        while (_level < 3 && _spread > kRestUpMg[_level]) _level++;
        while (_level > 0 && _spread < kRestDownMg[_level - 1]) _level--;
        Rest r = (Rest)((uint8_t)Rest::Still + _level);
        if (r == Rest::Still && mean[2] > kRestFaceDownG * 1000.0f) r = Rest::FaceDown;
        if (r == _rest) {
            _wanted = r;
            return false;
        }
        if (r != _wanted) {
            _wanted = r;
            _wantedAt = now;
            return false;
        }
        if (now - _wantedAt < kRestHoldMs) return false;
        _rest = r;
        return true;
    }

    Rest rest() const { return _rest; }
    // The spread of the last full window in mg, for the recording.
    float spreadMg() const { return _spread; }

   private:
    int16_t _mg[kRestWindow][3] = {};
    uint8_t _next = 0, _count = 0;
    uint8_t _level = 0;  // 0 still, 1 restless, 2 held, 3 carried
    float _spread = 0;
    uint32_t _lastAt = 0;
    Rest _rest = Rest::Unknown;
    Rest _wanted = Rest::Unknown;
    uint32_t _wantedAt = 0;

    float _measure(float mean[3]) const {
        float var = 0;
        for (uint8_t a = 0; a < 3; a++) {
            int32_t sum = 0;
            for (const auto& s : _mg) sum += s[a];
            mean[a] = (float)sum / kRestWindow;
            for (const auto& s : _mg) var += (s[a] - mean[a]) * (s[a] - mean[a]);
        }
        return sqrtf(var / kRestWindow);
    }
};

}  // namespace fleet
