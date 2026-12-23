// When a round of the hub's own closes by itself once everybody has
// answered (owner, 2026-12-21, as at the laptop), and whether its time waits
// for "Zeit starten" ("nach dem Vorlesen"). HubGame feeds it each tick.
//
// Host-testable: no Arduino, no bridge, no clock (test/host/hub_clock_test.cpp).
#pragma once

#include <stdint.h>

namespace display {

// The answers of the running round, counted anew each tick.
struct RoundTally {
    uint16_t here = 0;     // members in reach
    uint16_t missing = 0;  // of them without a whole answer
    uint32_t sig = 0;      // changes with every answer given, changed or taken back

    // One member; seq: the running number of its answers, whatever they say.
    void add(uint16_t n, bool done, uint8_t seq) {
        here++;
        if (!done) missing++;
        sig = (sig ^ ((uint32_t)n << 8 | seq)) * 16777619u;
    }
    bool all() const { return here && !missing; }
};

// Everybody has answered: the round closes kCloseMs after the last change,
// so an answer can still be corrected, unless the presenter keeps it open.
// Once it was closed and opened again it stays open.
class AllAnswered {
   public:
    static constexpr uint32_t kCloseMs = 3000;

    // open: the round takes answers. watch: it may close by itself. Returns
    // true once, when it closes now.
    bool tick(uint16_t round, bool open, bool watch, const RoundTally& t, uint32_t now) {
        if (round != _round) {
            _round = round;
            _keep = false;
            _on = false;
        }
        if (!open) _keep = true;
        if (_keep || !watch || !t.all()) {
            _on = false;
            return false;
        }
        if (!_on || t.sig != _sig) {
            _on = true;
            _sig = t.sig;
            _at = now;
        }
        if (now - _at < kCloseMs) return false;
        _on = false;
        _keep = true;
        return true;
    }
    // "Offen lassen": this round stays open until it is closed by hand.
    void keep() {
        _keep = true;
        _on = false;
    }
    // Seconds until the round closes, rounded up; 0 = it does not.
    uint8_t secondsLeft(uint32_t now) const {
        if (!_on) return 0;
        const uint32_t gone = now - _at;
        return gone >= kCloseMs ? 1 : (uint8_t)((kCloseMs - gone + 999) / 1000);
    }

   private:
    uint16_t _round = 0;
    bool _keep = false;
    bool _on = false;
    uint32_t _sig = 0;
    uint32_t _at = 0;
};

// "Zeit nach dem Vorlesen" (owner, 2026-12-21): the round opens without its
// time and takes answers; "Zeit starten" starts it. A Schnellrunde has its
// time from the start: the first press counts, so it opens only once the
// question was read. race: a Schnellrunde.
class RoundWait {
   public:
    static bool waits(bool readFirst, bool race, uint8_t seconds) {
        return readFirst && !race && seconds;
    }
    void begin(uint16_t round, uint8_t seconds) {
        _round = round;
        _seconds = seconds;
    }
    void clear() { _round = 0; }
    // The seconds the round's time will run, 0 = it does not wait.
    uint8_t seconds(uint16_t round) const { return round && round == _round ? _seconds : 0; }

   private:
    uint16_t _round = 0;
    uint8_t _seconds = 0;
};

}  // namespace display
