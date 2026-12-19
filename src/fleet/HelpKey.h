#pragma once
#include <stdint.h>

#include "../game/GameConfig.h"
#include "../game/GameTypes.h"

// The help key (owner, 2026-12-15, LightWitch #603): one press marks a
// problem or calls for help, in every state of an active device: in a
// round, in direct mode, between rounds and outside a session.
//
// - R1 is the help key on every board and never a game key. On rev 2 it is
//   the small round key at the bottom edge (red cap in a yellow ring); it
//   needs no hold.
// - A board without a help key (rev 1: side keys not fitted) takes Up and
//   Down held together for kHelpComboMs instead; the column fills while
//   they are held.
//
// Every mark gets a running number 1-255 (0 = none yet). The device sends
// it in its status (FleetStatus outside a session, QuizStatus in one) for
// kHelpReportMs; the hub and the bridge take each number once per device.
// At most one mark per kHelpGapMs: a press within it shows the blink again
// and keeps the number.
//
// Plain C++: FleetManager feeds the key edges and draws the blink; the host
// test runs it on its own.
namespace fleet {

static constexpr uint32_t kHelpComboMs = 2000;  // owner (#603): Up + Down held 2 s on rev 1
// firmware: the column shows the combination's hold from this on, so a
// short chord of Up and Down in a round does not flash over it.
static constexpr uint32_t kHelpShowMs = 300;
static constexpr uint32_t kHelpGapMs = 10000;  // owner (#603): at most one mark per 10 s
using game::kHelpReportMs;                     // firmware: the mark rides in the status 60 s
// Owner (#603): the ring blinks amber twice at once.
static constexpr uint32_t kHelpBlinkOnMs = 200;
static constexpr uint32_t kHelpBlinkOffMs = 150;
static constexpr uint8_t kHelpBlinks = 2;
static constexpr uint32_t kHelpBlinkMs = kHelpBlinks * (kHelpBlinkOnMs + kHelpBlinkOffMs);

class HelpKey {
   public:
    // combo: Up + Down held count as the help key (boards without R1).
    // seed: where the running number starts, a random one at boot so a
    // restarted device's first mark is not taken for an old one.
    void begin(bool combo, uint8_t seed = 0) {
        _combo = combo;
        _seq = seed;
    }

    // A key edge at now (millis()). True: the help key took it (R1 on
    // every board), so no other module sees it.
    bool onKey(game::Key k, bool pressed, uint32_t now) {
        if (k == game::Key::R1) {
            if (pressed) _mark(now);
            return true;
        }
        if (k == game::Key::Up) _upDown = pressed;
        if (k == game::Key::Down) _downDown = pressed;
        if (!(_upDown && _downDown)) {
            _comboSince = 0;
            _comboFired = false;
        } else if (_combo && _comboSince == 0 && !_comboFired) {
            _comboSince = now ? now : 1;
        }
        return false;
    }

    // Every loop pass: the combination's hold.
    void tick(uint32_t now) {
        if (!_combo || _comboSince == 0 || _comboFired) return;
        if (now - _comboSince < kHelpComboMs) return;
        _comboFired = true;
        _comboSince = 0;
        _mark(now);
    }

    // The keys went to another state (standby, charging): nothing held.
    void reset() {
        _upDown = _downDown = false;
        _comboSince = 0;
        _comboFired = false;
    }

    // The running number of the last mark, 1-255 once one was made.
    uint8_t seq() const { return _seq; }
    // The number the status carries now: the last mark while it is younger
    // than kHelpReportMs, else 0.
    uint8_t report(uint32_t now) const {
        return _marked && now - _markAt < kHelpReportMs ? _seq : 0;
    }
    // True once per new mark (FleetManager passes it to the session).
    bool takeNew() {
        bool n = _new;
        _new = false;
        return n;
    }

    // The ring blinks: on, off, on, off after a press.
    bool blinking(uint32_t now) const { return _blinkAt != 0 && now - _blinkAt < kHelpBlinkMs; }
    bool blinkOn(uint32_t now) const {
        if (!blinking(now)) return false;
        return (now - _blinkAt) % (kHelpBlinkOnMs + kHelpBlinkOffMs) < kHelpBlinkOnMs;
    }

    // The combination's progress, needMs 0 = none held.
    struct Hold {
        uint32_t heldMs = 0, needMs = 0;
    };
    Hold hold(uint32_t now) const {
        if (!_combo || _comboSince == 0 || _comboFired) return {};
        return {now - _comboSince, kHelpComboMs};
    }

   private:
    bool _combo = false;
    bool _upDown = false, _downDown = false;
    uint32_t _comboSince = 0;  // both held since, 0 = not both
    bool _comboFired = false;  // fired, until one of them goes up
    uint8_t _seq = 0;
    uint32_t _markAt = 0;
    uint32_t _blinkAt = 0;
    bool _marked = false;  // a mark was made (the gap counts from it)
    bool _new = false;

    void _mark(uint32_t now) {
        _blinkAt = now ? now : 1;
        if (_marked && now - _markAt < kHelpGapMs) return;
        _marked = true;
        _markAt = now;
        _seq = (uint8_t)(_seq % 255 + 1);
        _new = true;
    }
};

}  // namespace fleet
