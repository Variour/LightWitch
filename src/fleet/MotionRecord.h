#pragma once
#include <ArduinoJson.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include <functional>

#include "../game/Link.h"
#include "Rest.h"

// `test motion` on the USB link (LightWitch #601, docs/usb-link.md "Motion
// recording"): the accelerometer's raw readings at 26 Hz for up to
// kSecondsMax, with what the rest detector makes of them, to set the
// thresholds in Rest.h from real situations. With `tap` the sensor also
// looks for knocks (its built-in tap detection, which needs 416 Hz). Plain
// C++ plus ArduinoJson; the sensor comes in through Io.
namespace fleet {

class MotionRecord {
   public:
    using Link = game::Link;
    using ReqId = game::ReqId;

    struct Io {
        // Takes the sensor for the recording; false without one.
        std::function<bool(bool tap)> start;
        std::function<bool(float g[3])> read;  // true with a new reading
        std::function<bool()> knock;           // a knock since the last call
        std::function<void()> stop;            // gives the sensor back
        std::function<bool()> busy;            // a session needs the sensor
    };

    static constexpr uint16_t kSecondsMax = 300;
    static constexpr uint16_t kSecondsDefault = 60;
    static constexpr uint8_t kPerLine = 13;     // half a second at 26 Hz
    static constexpr uint32_t kDetectMs = 100;  // as game::kLagePollMs feeds the detector
    // Just below one reading at 26 Hz: with tap the sensor has many more.
    static constexpr uint32_t kReadGapMs = 35;

    void begin(const Io& io) { _io = io; }
    bool running() const { return _running; }

    // `test motion` and `test motion-end`.
    void command(Link& link, const char* cmd, JsonObjectConst o, const ReqId& id, uint32_t now) {
        if (strcmp(cmd, "motion-end") == 0) {
            JsonDocument d;
            Link::head(d, "test", "motion-end", id);
            _result(d);
            _stop();
            link.emit(d);
            return;
        }
        long long s = kSecondsDefault;
        if (Link::intField(o, "s", 1, kSecondsMax, s) == Link::Field::Bad)
            return link.error(id, "bad_field", "test", cmd, "s", "s must be 1-300");
        bool tap = o["tap"] | false;
        _stop();
        if (!_io.start || !_io.start(tap))
            return link.error(id, "no_sensor", "test", cmd, nullptr,
                              "this device has no motion sensor");
        _running = true;
        _startMs = now;
        _forMs = (uint32_t)s * 1000;
        _samples = _knocks = 0;
        _count = 0;
        _detect.reset();
        JsonDocument d;
        Link::head(d, "test", "motion", id);
        d["ok"] = true;
        d["s"] = (uint32_t)s;
        d["tap"] = tap;
        link.emit(d);
    }

    // Every loop() pass while the link is open.
    void tick(Link& link, uint32_t now) {
        if (!_running) return;
        float g[3];
        if (now - _readAt >= kReadGapMs && _io.read && _io.read(g)) {
            _readAt = now;
            int32_t* v = _line[_count++];
            v[0] = (int32_t)(now - _startMs);
            for (uint8_t i = 0; i < 3; i++) v[i + 1] = (int32_t)lroundf(g[i] * 1000.0f);
            _samples++;
            if (now - _fedAt >= kDetectMs) {
                _fedAt = now;
                _detect.feed(g, now);
            }
        }
        if (_io.knock && _io.knock()) _knocks++;
        const bool over = now - _startMs >= _forMs || (_io.busy && _io.busy());
        if (_count == kPerLine || (over && _count)) _emit(link);
        if (!over) return;
        JsonDocument d;
        Link::head(d, "test", "motion-end", ReqId{});
        _result(d);
        _stop();
        link.emit(d);
    }

    // The link closed.
    void abort() { _stop(); }

   private:
    Io _io;
    bool _running = false;
    uint32_t _startMs = 0, _forMs = 0, _fedAt = 0, _readAt = 0;
    uint32_t _samples = 0, _knocks = 0;
    int32_t _line[kPerLine][4];
    uint8_t _count = 0;
    RestDetect _detect;

    void _stop() {
        if (_running && _io.stop) _io.stop();
        _running = false;
    }

    void _result(JsonDocument& d) const {
        d["ok"] = _running;
        d["samples"] = _running ? _samples : 0;
        d["knocks"] = _running ? _knocks : 0;
    }

    void _emit(Link& link) {
        JsonDocument d;
        Link::head(d, "test", "motion", ReqId{});
        JsonArray mg = d["mg"].to<JsonArray>();
        for (uint8_t i = 0; i < _count; i++) {
            JsonArray r = mg.add<JsonArray>();
            for (int32_t v : _line[i]) r.add(v);
        }
        _count = 0;
        d["spread"] = roundf(_detect.spreadMg() * 10.0f) / 10.0f;
        const char* rest = restName((uint8_t)_detect.rest());
        if (rest)
            d["rest"] = rest;
        else
            d["rest"] = nullptr;
        d["knocks"] = _knocks;
        link.emit(d);
    }
};

}  // namespace fleet
