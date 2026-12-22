#pragma once
#include <stdint.h>

namespace display {

// "Schnellstart" (#582, docs/hub.md "Schnellstart"): from an empty table to
// the first question, one step a page. It looks at what the hub sees
// (StartIn), goes on by itself once a step is done and back when what a step
// needs is gone again. Pure: HubStartSheet.h draws the step
// (test/host/hub_start_test.cpp).
enum class StartPath : uint8_t {
    None,
    Hub,     // Quiz hier am Hub
    Slides,  // Mit PowerPoint
    Quiz,    // Eigenes Quiz am Laptop
    Devkit,  // Selbst programmieren
};
constexpr uint8_t kStartPaths = 4;

enum class StartStep : uint8_t {
    None,
    Wake,     // buzzers awake, then "Sitzung starten"
    Join,     // everyone presses the big button
    Ask,      // the first question
    Cable,    // the hub on the laptop
    Files,    // the SD card's files at the laptop
    Program,  // the program there finds the hub
    Begin,    // what to do in the program
};

struct StartIn {
    bool laptop = false;    // a laptop on the cable
    bool atLaptop = false;  // S3 hub: the laptop has the SD card
    bool program = false;   // a program on the laptop talks to the hub
    bool session = false;   // a session runs
    bool own = false;       // the hub runs it, not the laptop
    bool round = false;     // a round is on
    uint16_t in = 0;        // buzzers in the session
    uint16_t out = 0;       // awake, not in it yet
};

class HubStart {
   public:
    // A done step shows its tick this long, then the next one comes.
    static constexpr uint32_t kShowMs = 1200;
    // Everyone in reach is in: time for one that wakes late.
    static constexpr uint32_t kAllMs = 3000;
    // The cable or the program is gone: the laptop looks for the hub again
    // when it gets the SD card, so a short gap is none.
    static constexpr uint32_t kGoneMs = 6000;

    enum class Move : uint8_t { None, Step, End };

    static uint8_t count(StartPath p) {
        return p == StartPath::None ? 0 : p == StartPath::Hub ? 3 : p == StartPath::Devkit ? 4 : 5;
    }
    static StartStep step(StartPath p, uint8_t i) {
        static constexpr StartStep kHub[3] = {StartStep::Wake, StartStep::Join, StartStep::Ask};
        static constexpr StartStep kLaptop[5] = {StartStep::Cable, StartStep::Files,
                                                 StartStep::Program, StartStep::Begin,
                                                 StartStep::Join};
        if (i >= count(p)) return StartStep::None;
        return p == StartPath::Hub ? kHub[i] : kLaptop[i];
    }

    StartPath path() const { return _path; }
    bool running() const { return _path != StartPath::None; }
    uint8_t index() const { return _at; }
    uint8_t count() const { return count(_path); }
    StartStep step() const { return step(_path, _at); }
    bool last() const { return _at + 1 >= count(); }

    // Starts path p at the first step that is still to do.
    void pick(StartPath p, const StartIn& in) {
        _path = p;
        _go(0);
        _skip(in);
    }
    void leave() { _path = StartPath::None, _go(0); }

    // "Weiter": also when the hub does not see that a step is done.
    Move next(const StartIn& in) {
        if (!running()) return Move::None;
        if (last()) return _end();
        if (step() == StartStep::Program) _program = in.program;
        _go((uint8_t)(_at + 1));
        _skip(in);
        return Move::Step;
    }
    // "Zurück": the step stays until it is done anew; false: it was the first.
    bool back(const StartIn& in) {
        if (!running() || !_at) return false;
        _go((uint8_t)(_at - 1));
        _held = done(in);
        return true;
    }

    // What the step asks for is there.
    bool done(const StartIn& in) const { return _done(step(), in); }

    // Every look at the hub, also while the sheet is closed.
    Move tick(const StartIn& in, uint32_t now) {
        if (!running()) return Move::None;
        // The first question is on: there is nothing left to show.
        if (in.session && in.round && (_path == StartPath::Hub || !in.own)) return _end();
        const uint8_t from = _lost(in);
        if (from != _at) {
            // The session's end is no gap, a cable may be.
            if (_wait(_goneOn, _goneAt, now, step(_path, from) == StartStep::Wake ? 0 : kGoneMs)) {
                _go(from);
                _laptop = _program = false;
                return Move::Step;
            }
        } else {
            _goneOn = false;
        }
        _laptop = _laptop || in.laptop;
        _program = _program || in.program;
        if (!done(in)) {
            _held = _doneOn = false;
            return Move::None;
        }
        // The last step ends with the round or with "Fertig".
        if (_held || last()) return Move::None;
        if (!_wait(_doneOn, _doneAt, now, step() == StartStep::Join ? kAllMs : kShowMs))
            return Move::None;
        _go((uint8_t)(_at + 1));
        _skip(in);
        return Move::Step;
    }

   private:
    StartPath _path = StartPath::None;
    uint8_t _at = 0;
    bool _held = false;  // gone back to: what was done before does not count
    bool _doneOn = false, _goneOn = false;
    uint32_t _doneAt = 0, _goneAt = 0;
    // Seen on this path: only what was there can be lost.
    bool _laptop = false, _program = false;

    static bool _done(StartStep s, const StartIn& in) {
        switch (s) {
            case StartStep::Wake:
                return in.session;
            case StartStep::Join:
                return in.session && in.in && !in.out;
            case StartStep::Cable:
                return in.laptop || in.program;
            case StartStep::Files:
                return in.atLaptop || in.program;
            case StartStep::Program:
                return in.program;
            case StartStep::Begin:
                return in.session && !in.own;
            default:
                return false;
        }
    }

    // The step to go back to, _at when nothing is missing.
    uint8_t _lost(const StartIn& in) const {
        if (_path == StartPath::Hub) return in.session ? _at : 0;
        if (in.session && !in.own) return _at;
        const StartStep s = step();
        if (s == StartStep::Files || s == StartStep::Program)
            return _laptop && !in.laptop && !in.program ? 0 : _at;
        if (s == StartStep::Begin || s == StartStep::Join) {
            if (_program && !in.program) return 2;
            if (s == StartStep::Join) return 3;
        }
        return _at;
    }

    static bool _wait(bool& on, uint32_t& at, uint32_t now, uint32_t ms) {
        if (!on) on = true, at = now;
        return now - at >= ms;
    }
    void _go(uint8_t at) {
        _at = at;
        _held = _doneOn = _goneOn = false;
        if (!at) _laptop = _program = false;
    }
    // Over the steps that are done already, never over the last one.
    void _skip(const StartIn& in) {
        while (!last() && step() != StartStep::Join && done(in)) _at++;
    }
    Move _end() {
        leave();
        return Move::End;
    }
};

}  // namespace display
