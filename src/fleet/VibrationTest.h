#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>

#include <functional>

#include "../game/Link.h"
#include "../vibration/Patterns.h"

// The USB test of the vibration motor (docs/usb-link.md, `test vibration`):
// the patterns one after the other or one raw pulse, and what the driver
// chip reported, for the first rev 2 boards and the production check. Plain
// C++ plus ArduinoJson: everything device-specific comes in through Io, the
// host tests drive it with fakes.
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
        uint32_t wakes = 0;
        uint16_t vsysMv = 0;
    };

    // Unset on a device without a driver.
    struct Io {
        std::function<bool(uint8_t pattern, uint8_t level)> play;  // vibration::Pattern, once
        std::function<bool(uint16_t mv, uint16_t ms)> pulse;       // raw: no kick, no minimum
        std::function<void()> end;
        std::function<void(Status&)> status;
        std::function<uint8_t()> level;  // the stored level 0-3
        std::function<bool(uint8_t level)> setLevel;
    };

    static constexpr uint16_t kGapMs = 700;  // between two items
    static constexpr uint16_t kPulseMvMin = 500;
    static constexpr uint16_t kPulseMsMin = 10;
    static constexpr uint16_t kPulseMsMax = 2000;
    static constexpr uint8_t kItemsMax = vibration::kPatternCount;

    // One item of a test run: a pattern at a level, or a raw pulse.
    struct Item {
        uint8_t pattern = 0;  // vibration::Pattern, 0 = raw pulse
        uint8_t level = 0;
        uint16_t mv = 0;
        uint16_t ms = 0;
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
        bool ok = it.pattern ? _io.play(it.pattern, it.level) : _io.pulse(it.mv, it.ms);
        JsonDocument d;
        Link::head(d, "test", "pattern", ReqId{});
        d["i"] = _item;
        d["n"] = _itemCount;
        if (it.pattern) {
            d["pattern"] = vibration::patternDef((vibration::Pattern)it.pattern).name;
            d["level"] = it.level;
        } else {
            d["mv"] = it.mv;
            d["ms"] = it.ms;
        }
        d["ok"] = ok;
        link.emit(d);
        _itemPlaying = true;
        _itemAt = now + itemMs(it);
    }

    // The items of a run: one pattern (1-7) or all (0) at level, or one raw
    // pulse (pattern 0 with mv). Returns the count written (at most max).
    static uint8_t plan(uint8_t pattern, uint8_t level, uint16_t mv, uint16_t ms, Item* out,
                        uint8_t max) {
        uint8_t n = 0;
        auto add = [&](const Item& it) {
            if (n < max) out[n++] = it;
        };
        if (mv != 0) {
            add(Item{0, 0, mv, ms});
        } else if (pattern != 0) {
            add(Item{pattern, level, 0, 0});
        } else {
            for (uint8_t p = 1; p < vibration::kPatternCount; p++) add(Item{p, level, 0, 0});
        }
        return n;
    }

    // How long an item runs: a pattern once (locate one round), a pulse its ms.
    static uint32_t itemMs(const Item& it) {
        if (it.pattern == 0) return it.ms;
        const vibration::PatternDef& d = vibration::patternDef((vibration::Pattern)it.pattern);
        return vibration::pulsesMs(d.pulses, d.count);
    }

   private:
    Io _io;
    bool _running = false;
    ReqId _id;
    Item _items[kItemsMax];
    uint8_t _itemCount = 0;
    uint8_t _item = 0;
    bool _itemPlaying = false;
    uint32_t _itemAt = 0;

    void _start(Link& link, JsonObjectConst o, const ReqId& id, uint32_t now) {
        const char* cmd = "vibration";
        if (!_io.play || !_io.pulse)
            return link.error(id, "no_vibration", "test", cmd, nullptr,
                              "this device has no vibration motor driver");
        if (_running) return link.error(id, "busy", "test", cmd, nullptr, "a test is running");
        bool raw = !o["mv"].isNull() || !o["ms"].isNull();
        uint8_t pattern = 0;
        if (!o["pattern"].isNull()) {
            const char* name = o["pattern"].is<const char*>() ? o["pattern"].as<const char*>() : "";
            pattern = vibration::patternByName(name);
            if (raw || (pattern == 0 && strcmp(name, "all") != 0))
                return link.error(id, "bad_field", "test", cmd, "pattern",
                                  "pattern must be all, tap, double, tick, right, winner, wrong "
                                  "or locate, without mv and ms");
        }
        uint8_t level = _io.level ? _io.level() : vibration::kLevelDefault;
        if (level == vibration::kLevelOff) level = vibration::kLevelDefault;
        if (!o["level"].isNull()) {
            long long l = 0;
            if (raw || Link::intField(o, "level", 1, vibration::kLevelMax, l) != Link::Field::Ok)
                return link.error(id, "bad_field", "test", cmd, "level",
                                  "level must be 1-3, without mv and ms");
            level = (uint8_t)l;
        }
        uint16_t mv = 0, ms = 0;
        if (raw) {
            long long v = 0;
            if (Link::intField(o, "mv", kPulseMvMin, vibration::kMaxMv, v) != Link::Field::Ok)
                return link.error(id, "bad_field", "test", cmd, "mv", "mv must be 500-3300");
            mv = (uint16_t)v;
            if (Link::intField(o, "ms", kPulseMsMin, kPulseMsMax, v) != Link::Field::Ok)
                return link.error(id, "bad_field", "test", cmd, "ms", "ms must be 10-2000");
            ms = (uint16_t)v;
        }
        _itemCount = plan(pattern, level, mv, ms, _items, kItemsMax);
        _running = true;
        _id = id;
        _item = 0;
        _itemPlaying = false;
        _itemAt = now;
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
