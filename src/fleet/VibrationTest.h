#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <functional>

#include "../game/Link.h"
#include "../vibration/Sequencer.h"

// The USB test of the vibration motors (docs/usb-link.md, `test vibration`):
// the patterns one after the other or raw steps, and what the driver chip
// reported, for the first rev 2 boards, the production check and tests by
// feel. Plain C++ plus ArduinoJson: everything device-specific comes in
// through Io, the host tests drive it with fakes.
namespace fleet {

class VibrationTest {
   public:
    using Link = game::Link;
    using ReqId = game::ReqId;

    // What the driver chip reported (VibrationDriver::Status) and VSYS.
    struct Status {
        bool found = false;
        uint8_t version = 0;
        bool readsOk = false;
        uint8_t ifcnt = 0;
        uint16_t mscnt = 0;
        uint16_t amp = 0;  // permille
        vibration::Coil coil = vibration::Coil::B;
        uint32_t wakes = 0;
        uint16_t vsysMv = 0;
    };

    // Unset on a device without a driver.
    struct Io {
        // vibration::Pattern once, for one or two motors (0 = the stored number).
        std::function<bool(uint8_t pattern, uint8_t level, uint8_t motors)> play;
        // Raw steps: no kick, no minimum.
        std::function<bool(const vibration::RawStep* steps, uint8_t n)> steps;
        std::function<void()> end;
        std::function<void(Status&)> status;
        std::function<uint8_t()> level;  // the stored level 0-3
        std::function<bool(uint8_t level)> setLevel;
        std::function<uint8_t()> motors;  // the stored number of motors 1-2
        std::function<bool(uint8_t motors)> setMotors;
    };

    static constexpr uint16_t kGapMs = 700;  // between two items
    static constexpr uint16_t kPulseMvMin = 500;
    static constexpr uint16_t kPulseMsMin = 10;
    static constexpr uint16_t kPulseMsMax = 2000;
    static constexpr uint8_t kItemsMax = vibration::kPatternCount;
    static constexpr uint8_t kStepsMax = vibration::kMaxPulses;

    // One item of a test run: a pattern at a level for one or two motors (0
    // = the stored number), or the raw steps.
    struct Item {
        uint8_t pattern = 0;  // vibration::Pattern, 0 = the raw steps
        uint8_t level = 0;
        uint8_t motors = 0;
    };

    void begin(const Io& io) { _io = io; }
    bool running() const { return _running; }

    // The link closed: stop without a result.
    void abort() { _stop(); }

    // `test vibration`, `vibration-end`; false for any other command.
    bool command(Link& link, const char* cmd, JsonObjectConst o, const ReqId& id, uint32_t now) {
        if (strcmp(cmd, "vibration") == 0) return _start(link, o, id, now), true;
        if (strcmp(cmd, "vibration-end") == 0) {
            bool was = _running;
            _stop();
            JsonDocument d;
            Link::head(d, "test", "vibration-end", id);
            d["ok"] = true;
            d["stopped"] = was;
            link.emit(d);
            return true;
        }
        return false;
    }

    // Every loop() pass while the link is open.
    void tick(Link& link, uint32_t now) {
        if (!_running || (int32_t)(now - _itemAt) < 0) return;
        if (_itemPlaying) {  // the item is over: pause
            _itemPlaying = false;
            _itemAt = now + kGapMs;
            _item++;
            return;
        }
        if (_item >= _itemCount) {
            _stop();
            JsonDocument d;
            Link::head(d, "test", "vibration", _id);
            d["ok"] = true;
            d["n"] = _itemCount;
            _addStatus(d);
            link.emit(d);
            return;
        }
        const Item& it = _items[_item];
        bool ok =
            it.pattern ? _io.play(it.pattern, it.level, it.motors) : _io.steps(_steps, _stepCount);
        JsonDocument d;
        Link::head(d, "test", "pattern", ReqId{});
        d["i"] = _item;
        d["n"] = _itemCount;
        if (it.pattern) {
            d["pattern"] = vibration::patternDef((vibration::Pattern)it.pattern).name;
            d["level"] = it.level;
            if (it.motors)
                d["motors"] = it.motors;
            else
                d["motors"] = _io.motors ? _io.motors() : vibration::kMotorsDefault;
        } else if (_stepCount == 1) {
            d["mv"] = _steps[0].mv;
            d["ms"] = _steps[0].ms;
            d["coil"] = vibration::coilName(_steps[0].coil);
        } else {
            d["steps"] = _stepCount;
            d["ms"] = stepsMs(_steps, _stepCount);
        }
        d["ok"] = ok;
        link.emit(d);
        _itemPlaying = true;
        _itemAt = now + itemMs(it, stepsMs(_steps, _stepCount));
    }

    // The items of a run: one pattern (1-7) or all (0) at level for motors
    // (0 = the stored number), or the raw steps. Returns the count written
    // (at most max).
    static uint8_t plan(uint8_t pattern, uint8_t level, uint8_t motors, bool raw, Item* out,
                        uint8_t max) {
        uint8_t n = 0;
        auto add = [&](const Item& it) {
            if (n < max) out[n++] = it;
        };
        if (raw) {
            add(Item{0, 0, 0});
        } else if (pattern != 0) {
            add(Item{pattern, level, motors});
        } else {
            for (uint8_t p = 1; p < vibration::kPatternCount; p++) add(Item{p, level, motors});
        }
        return n;
    }

    // How long an item runs: a pattern once at its level (locate one
    // round), the raw steps rawMs.
    static uint32_t itemMs(const Item& it, uint32_t rawMs) {
        if (it.pattern == 0) return rawMs;
        return vibration::patternMs((vibration::Pattern)it.pattern, it.level);
    }

    static uint32_t stepsMs(const vibration::RawStep* s, uint8_t n) {
        uint32_t ms = 0;
        for (uint8_t i = 0; i < n; i++) ms += s[i].ms;
        return ms;
    }

   private:
    Io _io;
    bool _running = false;
    ReqId _id;
    Item _items[kItemsMax];
    uint8_t _itemCount = 0;
    vibration::RawStep _steps[kStepsMax];
    uint8_t _stepCount = 0;
    uint8_t _item = 0;
    bool _itemPlaying = false;
    uint32_t _itemAt = 0;

    void _start(Link& link, JsonObjectConst o, const ReqId& id, uint32_t now) {
        const char* cmd = "vibration";
        if (!_io.play || !_io.steps)
            return link.error(id, "no_vibration", "test", cmd, nullptr,
                              "this device has no vibration motor driver");
        if (_running) return link.error(id, "busy", "test", cmd, nullptr, "a test is running");
        bool steps = !o["steps"].isNull();
        bool single = false;
        for (const char* k : {"mv", "ms", "to", "coil", "flip"}) single = single || !o[k].isNull();
        bool raw = steps || single;
        if (steps && single)
            return link.error(id, "bad_field", "test", cmd, "steps",
                              "steps goes without mv, ms, to, coil and flip");
        uint8_t pattern = 0;
        if (!o["pattern"].isNull()) {
            const char* name = o["pattern"].is<const char*>() ? o["pattern"].as<const char*>() : "";
            pattern = vibration::patternByName(name);
            if (raw || (pattern == 0 && strcmp(name, "all") != 0))
                return link.error(id, "bad_field", "test", cmd, "pattern",
                                  "pattern must be all, tap, double, tick, right, winner, wrong "
                                  "or locate, without mv, ms and steps");
        }
        uint8_t level = _io.level ? _io.level() : vibration::kLevelDefault;
        if (level == vibration::kLevelOff) level = vibration::kLevelDefault;
        if (!o["level"].isNull()) {
            long long l = 0;
            if (raw || Link::intField(o, "level", 1, vibration::kLevelMax, l) != Link::Field::Ok)
                return link.error(id, "bad_field", "test", cmd, "level",
                                  "level must be 1-3, without mv, ms and steps");
            level = (uint8_t)l;
        }
        uint8_t motors = 0;
        if (!o["motors"].isNull()) {
            long long m = 0;
            if (raw || Link::intField(o, "motors", vibration::kMotorsMin, vibration::kMotorsMax,
                                      m) != Link::Field::Ok)
                return link.error(id, "bad_field", "test", cmd, "motors",
                                  "motors must be 1 or 2, without mv, ms and steps");
            motors = (uint8_t)m;
        }
        _stepCount = 0;
        if (single) {
            const char* field = nullptr;
            const char* msg = nullptr;
            if (o["mv"].isNull())
                return link.error(id, "bad_field", "test", cmd, "mv", "mv must be 500-3300");
            if (!_step(o, _steps[0], field, msg))
                return link.error(id, "bad_field", "test", cmd, field, msg);
            _stepCount = 1;
        } else if (steps) {
            JsonArrayConst a = o["steps"].as<JsonArrayConst>();
            bool voiced = false;
            bool ok = !a.isNull() && a.size() >= 1 && a.size() <= kStepsMax;
            for (size_t i = 0; ok && i < a.size(); i++) {
                const char* field = nullptr;
                const char* msg = nullptr;
                JsonObjectConst so = a[i].as<JsonObjectConst>();
                if (so.isNull()) {
                    ok = false;
                    break;
                }
                if (!_step(so, _steps[i], field, msg)) {
                    char m[96];
                    snprintf(m, sizeof(m), "steps[%u]: %s", (unsigned)i, msg);
                    return link.error(id, "bad_field", "test", cmd, "steps", m);
                }
                voiced = voiced || _steps[i].mv != 0;
                _stepCount = (uint8_t)(i + 1);
            }
            if (!ok || !voiced)
                return link.error(id, "bad_field", "test", cmd, "steps",
                                  "steps must be 1-8 objects, at least one with mv");
        }
        _itemCount = plan(pattern, level, motors, raw, _items, kItemsMax);
        _running = true;
        _id = id;
        _item = 0;
        _itemPlaying = false;
        _itemAt = now;
    }

    // One raw step from o: ms 10-2000; mv 500-3300 or none for a pause; with
    // mv also to 500-3300 (a ramp), coil A, B or AB and flip (a brake).
    // False with the field and message of the first bad one.
    static bool _step(JsonObjectConst o, vibration::RawStep& s, const char*& field,
                      const char*& msg) {
        s = vibration::RawStep{};
        long long v = 0;
        if (Link::intField(o, "ms", kPulseMsMin, kPulseMsMax, v) != Link::Field::Ok)
            return field = "ms", msg = "ms must be 10-2000", false;
        s.ms = (uint16_t)v;
        bool voiced = !o["mv"].isNull();
        if (voiced) {
            if (Link::intField(o, "mv", kPulseMvMin, vibration::kMaxMv, v) != Link::Field::Ok)
                return field = "mv", msg = "mv must be 500-3300", false;
            s.mv = (uint16_t)v;
        }
        if (!o["to"].isNull()) {
            if (!voiced ||
                Link::intField(o, "to", kPulseMvMin, vibration::kMaxMv, v) != Link::Field::Ok)
                return field = "to", msg = "to must be 500-3300, with mv", false;
            s.to = (uint16_t)v;
        }
        if (!o["coil"].isNull()) {
            const char* c = o["coil"].is<const char*>() ? o["coil"].as<const char*>() : nullptr;
            if (!voiced || !vibration::coilByName(c, s.coil))
                return field = "coil", msg = "coil must be A, B or AB, with mv", false;
        }
        if (!o["flip"].isNull()) {
            if (!voiced || !o["flip"].is<bool>())
                return field = "flip", msg = "flip must be true or false, with mv", false;
            s.flip = o["flip"].as<bool>();
        }
        return true;
    }

    void _addStatus(JsonDocument& d) {
        Status s;
        if (_io.status) _io.status(s);
        d["found"] = s.found;
        d["version"] = s.version;
        d["readsOk"] = s.readsOk;
        d["ifcnt"] = s.ifcnt;
        d["mscnt"] = s.mscnt;
        d["amp"] = s.amp;
        d["coil"] = vibration::coilName(s.coil);
        d["wakes"] = s.wakes;
        if (s.vsysMv)
            d["vsys"] = s.vsysMv;
        else
            d["vsys"] = nullptr;
    }

    void _stop() {
        if (!_running) return;
        _running = false;
        if (_io.end) _io.end();
    }
};

}  // namespace fleet
