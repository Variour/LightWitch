#pragma once
#include <ArduinoJson.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include <functional>

#include "../buttons/HallKey.h"
#include "../game/Link.h"
#include "../sound/Cues.h"
#include "../sound/Loudness.h"

// The USB tests of the Hall keys and the piezo (docs/usb-link.md, `test
// hall`, `test hall-cal`, `test sound`; docs/hall-keys.md): live readings,
// calibration and test sounds for the first rev 2 boards. Plain C++ plus
// ArduinoJson: everything device-specific comes in through Io, the host
// tests drive it with fakes.
namespace fleet {

class HallSoundTest {
   public:
    using Link = game::Link;
    using ReqId = game::ReqId;

    struct HallReading {
        int16_t raw[3] = {};
        uint32_t seq = 0;  // counts readings, 0 = none yet
        uint8_t travel = 0;
        bool down = false;
    };

    struct Io {
        // Hall keys: kKeyCount slots; a key without a sensor is not present.
        std::function<bool(uint8_t key)> hallPresent;
        std::function<bool(uint8_t key, HallReading&)> hallRead;
        std::function<uint16_t(uint8_t key)> rangeMt;  // full scale of the sensor
        // The stored calibration; false = none.
        std::function<bool(uint8_t key, hall::Calibration&)> calibration;
        std::function<bool(uint8_t key, const hall::Calibration&)> storeCal;
        std::function<bool(uint8_t key)> clearCal;
        // Piezo: unset without one. playTest plays steps at volume (0-10),
        // with or without the pitch correction (eq); endTest stops it and
        // restores the stored volume.
        std::function<bool(const sound::Step* steps, uint8_t count, uint8_t volume, bool eq)>
            playTest;
        std::function<void()> endTest;
        std::function<uint8_t()> volume;
    };

    static constexpr uint8_t kKeyCount = 2;
    static constexpr const char* kKeyNames[kKeyCount] = {"l1", "l2"};

    static constexpr uint16_t kStreamMsMin = 20;
    static constexpr uint16_t kStreamMsMax = 1000;
    static constexpr uint16_t kStreamMsDefault = 50;
    static constexpr uint16_t kAvgMin = 10;
    static constexpr uint16_t kAvgMax = 1000;
    static constexpr uint16_t kAvgDefault = 100;
    // An averaging ends with an error when the readings stop.
    static constexpr uint32_t kAvgTimeoutMs = 15000;

    // Test sounds.
    static constexpr uint16_t kToneMs = 400;
    static constexpr uint16_t kToneGapMs = 300;
    static constexpr uint16_t kCueGapMs = 800;
    static constexpr uint16_t kSweepFromHz = 1000;
    static constexpr uint16_t kSweepToHz = 8000;
    static constexpr uint16_t kSweepStepHz = 250;
    static constexpr uint16_t kLevelsHz = 4000;  // the piezo's resonance
    static constexpr uint16_t kToneMsMax = 3000;

    enum class SoundKind : uint8_t { None, Cues, Sweep, Levels, Tone };

    // One sound of a test run: a cue or a tone.
    struct Item {
        uint8_t cue = 0;  // sound::Cue, 0 = tone
        uint16_t hz = 0;
        uint16_t ms = 0;  // tone length
        uint8_t volume = 0;
    };

    void begin(const Io& io) { _io = io; }

    bool streaming() const { return _streamMs != 0; }
    bool soundRunning() const { return _sound != SoundKind::None; }

    // The link closed: stop everything without a result.
    void abort() {
        _streamMs = 0;
        for (Avg& a : _avg) a.active = false;
        _stopSound();
    }

    // `test hall`, `hall-end`, `hall-cal`, `sound`, `sound-end`; false for
    // any other command.
    bool command(Link& link, const char* cmd, JsonObjectConst o, const ReqId& id, uint32_t now) {
        if (strcmp(cmd, "hall") == 0) return _hall(link, o, id, now), true;
        if (strcmp(cmd, "hall-end") == 0) {
            _streamMs = 0;
            JsonDocument d;
            Link::head(d, "test", "hall-end", id);
            d["ok"] = true;
            link.emit(d);
            return true;
        }
        if (strcmp(cmd, "hall-cal") == 0) return _hallCal(link, o, id, now), true;
        if (strcmp(cmd, "sound") == 0) return _soundCmd(link, o, id, now), true;
        if (strcmp(cmd, "sound-end") == 0) {
            bool was = soundRunning();
            _stopSound();
            JsonDocument d;
            Link::head(d, "test", "sound-end", id);
            d["ok"] = true;
            d["stopped"] = was;
            link.emit(d);
            return true;
        }
        return false;
    }

    // Every loop() pass while the link is open.
    void tick(Link& link, uint32_t now) {
        _tickAvg(link, now);
        _tickStream(link, now);
        _tickSound(link, now);
    }

    // The items of a test sound (cues, sweep, levels or one tone). Returns
    // the count written (at most max).
    static uint8_t plan(SoundKind kind, uint8_t volume, uint16_t hz, uint16_t ms, Item* out,
                        uint8_t max) {
        uint8_t n = 0;
        auto add = [&](const Item& it) {
            if (n < max) out[n++] = it;
        };
        switch (kind) {
            case SoundKind::Cues:
                for (uint8_t c = 1; c < sound::kCueCount; c++) add(Item{c, 0, 0, volume});
                break;
            case SoundKind::Sweep:
                for (uint16_t f = kSweepFromHz; f <= kSweepToHz; f += kSweepStepHz)
                    add(Item{0, f, kToneMs, volume});
                break;
            case SoundKind::Levels:
                for (uint8_t v = 1; v <= sound::kVolumeMax; v++)
                    add(Item{0, kLevelsHz, kToneMs, v});
                break;
            case SoundKind::Tone:
                add(Item{0, hz, ms, volume});
                break;
            default:
                break;
        }
        return n;
    }

    // How long an item plays, then the pause before the next one.
    static uint32_t itemMs(const Item& it) {
        if (it.cue == 0) return it.ms;
        const sound::CueDef& d = sound::cueDef((sound::Cue)it.cue);
        return sound::stepsMs(d.steps, d.count);
    }
    static uint32_t gapMs(const Item& it) { return it.cue == 0 ? kToneGapMs : kCueGapMs; }

   private:
    struct Avg {
        bool active = false;
        bool step = false;  // false = rest, true = pressed
        uint16_t want = 0;
        uint32_t lastSeq = 0;
        uint32_t lastNew = 0;
        ReqId id;
        hall::Average acc;
    };
    // What this link session measured, per key: [0] rest, [1] pressed.
    struct Measured {
        bool have[2] = {};
        int16_t mean[2][3] = {};
        float var[2][3] = {};
    };

    Io _io;
    uint16_t _streamMs = 0;
    uint32_t _lastStream = 0;
    Avg _avg[kKeyCount];
    Measured _meas[kKeyCount];

    static constexpr uint8_t kItemsMax = 32;
    SoundKind _sound = SoundKind::None;
    Item _items[kItemsMax];
    uint8_t _itemCount = 0;
    uint8_t _item = 0;
    bool _itemPlaying = false;
    uint32_t _itemAt = 0;  // when the current phase (sound or pause) ends
    bool _eq = true;
    ReqId _soundId;

    static const char* _soundName(SoundKind k) {
        switch (k) {
            case SoundKind::Cues:
                return "cues";
            case SoundKind::Sweep:
                return "sweep";
            case SoundKind::Levels:
                return "levels";
            case SoundKind::Tone:
                return "tone";
            default:
                return "";
        }
    }

    static int _keyIndex(const char* name) {
        for (uint8_t i = 0; i < kKeyCount; i++)
            if (strcmp(name, kKeyNames[i]) == 0) return i;
        return -1;
    }

    bool _present(uint8_t k) const { return _io.hallPresent && _io.hallPresent(k); }

    bool _anyHall() const {
        for (uint8_t k = 0; k < kKeyCount; k++)
            if (_present(k)) return true;
        return false;
    }

    static float _cpm(uint16_t rangeMt) { return rangeMt ? 32768.0f / rangeMt : 0.0f; }

    static void _put3(JsonObject o, const char* key, const int16_t v[3]) {
        JsonArray a = o[key].to<JsonArray>();
        for (uint8_t i = 0; i < 3; i++) a.add(v[i]);
    }

    // ── hall ─────────────────────────────────────────────────────────────────
    void _hall(Link& link, JsonObjectConst o, const ReqId& id, uint32_t now) {
        if (!_anyHall())
            return link.error(id, "no_hall", "test", "hall", nullptr,
                              "this device has no Hall keys");
        uint16_t ms = kStreamMsDefault;
        if (!o["ms"].isNull()) {
            if (!o["ms"].is<int>() || o["ms"].as<int>() < kStreamMsMin ||
                o["ms"].as<int>() > kStreamMsMax)
                return link.error(id, "bad_field", "test", "hall", "ms", "ms must be 20-1000");
            ms = (uint16_t)o["ms"].as<int>();
        }
        JsonDocument d;
        Link::head(d, "test", "hall", id);
        d["ok"] = true;
        d["ms"] = ms;
        JsonArray keys = d["keys"].to<JsonArray>();
        for (uint8_t k = 0; k < kKeyCount; k++) {
            JsonObject e = keys.add<JsonObject>();
            e["key"] = kKeyNames[k];
            e["found"] = _present(k);
            if (!_present(k)) continue;
            e["rangeMt"] = _io.rangeMt ? _io.rangeMt(k) : 0;
            hall::Calibration c;
            if (_io.calibration && _io.calibration(k, c)) {
                JsonObject cal = e["cal"].to<JsonObject>();
                int16_t rest[3], pressed[3];  // out of the packed blob
                memcpy(rest, c.rest, sizeof(rest));
                memcpy(pressed, c.pressed, sizeof(pressed));
                _put3(cal, "rest", rest);
                _put3(cal, "pressed", pressed);
                cal["press"] = c.pressPct;
                cal["release"] = c.releasePct;
            } else {
                e["cal"] = nullptr;
            }
        }
        link.emit(d);
        _streamMs = ms;
        _lastStream = now - ms;
    }

    void _tickStream(Link& link, uint32_t now) {
        if (!_streamMs || now - _lastStream < _streamMs) return;
        _lastStream = now;
        JsonDocument d;
        Link::head(d, "test", "field", ReqId{});
        d["ms"] = now;
        for (uint8_t k = 0; k < kKeyCount; k++) {
            HallReading r;
            if (!_present(k) || !_io.hallRead || !_io.hallRead(k, r) || r.seq == 0) continue;
            JsonObject e = d[kKeyNames[k]].to<JsonObject>();
            _put3(e, "raw", r.raw);
            hall::Calibration c;
            bool cal = _io.calibration && _io.calibration(k, c);
            if (cal)
                e["t"] = r.travel;
            else
                e["t"] = nullptr;
            e["down"] = r.down;
        }
        link.emit(d);
    }

    // ── hall-cal ─────────────────────────────────────────────────────────────
    void _hallCal(Link& link, JsonObjectConst o, const ReqId& id, uint32_t now) {
        const char* cmd = "hall-cal";
        if (!_anyHall())
            return link.error(id, "no_hall", "test", cmd, nullptr, "this device has no Hall keys");
        int k = _keyIndex(o["key"] | "");
        if (k < 0) return link.error(id, "bad_field", "test", cmd, "key", "key must be l1 or l2");
        if (!_present((uint8_t)k))
            return link.error(id, "no_hall", "test", cmd, "key", "no sensor answers for this key");
        const char* step = o["step"] | "";
        bool rest = strcmp(step, "rest") == 0;
        bool pressed = strcmp(step, "pressed") == 0;
        if (rest || pressed) {
            uint16_t n = kAvgDefault;
            if (!o["n"].isNull()) {
                if (!o["n"].is<int>() || o["n"].as<int>() < kAvgMin || o["n"].as<int>() > kAvgMax)
                    return link.error(id, "bad_field", "test", cmd, "n", "n must be 10-1000");
                n = (uint16_t)o["n"].as<int>();
            }
            Avg& a = _avg[k];
            if (a.active)
                return link.error(id, "busy", "test", cmd, nullptr,
                                  "this key is still being measured");
            HallReading r;
            if (_io.hallRead) _io.hallRead((uint8_t)k, r);
            a.active = true;
            a.step = pressed;
            a.want = n;
            a.lastSeq = r.seq;
            a.lastNew = now;
            a.id = id;
            a.acc.reset();
            return;
        }
        if (strcmp(step, "save") == 0) return _calSave(link, (uint8_t)k, o, id);
        if (strcmp(step, "clear") == 0) {
            _meas[k] = Measured{};
            if (!_io.clearCal || !_io.clearCal((uint8_t)k))
                return link.error(id, "store_failed", "test", cmd, nullptr,
                                  "the calibration could not be removed");
            JsonDocument d;
            Link::head(d, "test", cmd, id);
            d["ok"] = true;
            d["key"] = kKeyNames[k];
            d["step"] = "clear";
            link.emit(d);
            return;
        }
        link.error(id, "bad_field", "test", cmd, "step",
                   "step must be rest, pressed, save or clear");
    }

    void _tickAvg(Link& link, uint32_t now) {
        for (uint8_t k = 0; k < kKeyCount; k++) {
            Avg& a = _avg[k];
            if (!a.active) continue;
            HallReading r;
            if (_io.hallRead && _io.hallRead(k, r) && r.seq != a.lastSeq) {
                a.lastSeq = r.seq;
                a.lastNew = now;
                a.acc.add(r.raw);
            } else if (now - a.lastNew > kAvgTimeoutMs) {
                a.active = false;
                link.error(a.id, "no_readings", "test", "hall-cal", nullptr,
                           "the sensor stopped answering");
                continue;
            }
            if (a.acc.count() < a.want) continue;
            a.active = false;
            uint8_t s = a.step ? 1 : 0;
            Measured& m = _meas[k];
            a.acc.mean(m.mean[s]);
            a.acc.variance(m.var[s]);
            m.have[s] = true;
            float cpm = _cpm(_io.rangeMt ? _io.rangeMt(k) : 0);
            JsonDocument d;
            Link::head(d, "test", "hall-cal", a.id);
            d["ok"] = true;
            d["key"] = kKeyNames[k];
            d["step"] = a.step ? "pressed" : "rest";
            d["n"] = a.acc.count();
            _put3(d.as<JsonObject>(), "mean", m.mean[s]);
            JsonArray sd = d["sd"].to<JsonArray>();
            for (uint8_t i = 0; i < 3; i++) sd.add(roundf(sqrtf(m.var[s][i]) * 10.0f) / 10.0f);
            JsonArray mt = d["mt"].to<JsonArray>();
            for (uint8_t i = 0; i < 3; i++)
                mt.add(cpm > 0 ? roundf(m.mean[s][i] / cpm * 1000.0f) / 1000.0f : 0.0f);
            link.emit(d);
        }
    }

    void _calSave(Link& link, uint8_t k, JsonObjectConst o, const ReqId& id) {
        const char* cmd = "hall-cal";
        Measured& m = _meas[k];
        if (!m.have[0] || !m.have[1])
            return link.error(id, "cal_incomplete", "test", cmd, nullptr,
                              "measure rest and pressed first");
        hall::Calibration c;
        memcpy(c.rest, m.mean[0], sizeof(c.rest));
        memcpy(c.pressed, m.mean[1], sizeof(c.pressed));
        if (!o["press"].isNull()) {
            if (!o["press"].is<int>() || o["press"].as<int>() < 0 || o["press"].as<int>() > 100)
                return link.error(id, "bad_field", "test", cmd, "press", "press must be 0-100");
            c.pressPct = (uint8_t)o["press"].as<int>();
        }
        if (!o["release"].isNull()) {
            if (!o["release"].is<int>() || o["release"].as<int>() < 0 ||
                o["release"].as<int>() > 100)
                return link.error(id, "bad_field", "test", cmd, "release", "release must be 0-100");
            c.releasePct = (uint8_t)o["release"].as<int>();
        }
        float cpm = _cpm(_io.rangeMt ? _io.rangeMt(k) : 0);
        float noise = fmaxf(hall::noiseAlong(c, m.var[0]), hall::noiseAlong(c, m.var[1]));
        float span = hall::spanCounts(c);
        hall::Check chk = hall::check(c, cpm, noise);
        JsonDocument d;
        Link::head(d, "test", cmd, id);
        d["key"] = kKeyNames[k];
        d["step"] = "save";
        d["spanMt"] = cpm > 0 ? roundf(span / cpm * 1000.0f) / 1000.0f : 0.0f;
        d["noiseMt"] = cpm > 0 ? roundf(noise / cpm * 10000.0f) / 10000.0f : 0.0f;
        d["ratio"] = noise > 0 ? roundf(span / noise) : 0.0f;
        d["press"] = c.pressPct;
        d["release"] = c.releasePct;
        if (chk != hall::Check::Ok) {
            d["ok"] = false;
            d["error"] = hall::checkName(chk);
            link.emit(d);
            return;
        }
        if (!_io.storeCal || !_io.storeCal(k, c))
            return link.error(id, "store_failed", "test", cmd, nullptr,
                              "the calibration could not be stored");
        d["ok"] = true;
        link.emit(d);
    }

    // ── sound ────────────────────────────────────────────────────────────────
    void _soundCmd(Link& link, JsonObjectConst o, const ReqId& id, uint32_t now) {
        const char* cmd = "sound";
        if (!_io.playTest)
            return link.error(id, "no_sound", "test", cmd, nullptr, "this device has no piezo");
        if (soundRunning())
            return link.error(id, "busy", "test", cmd, nullptr, "a test sound is running");
        const char* step = o["step"] | "";
        SoundKind kind = SoundKind::None;
        for (SoundKind k : {SoundKind::Cues, SoundKind::Sweep, SoundKind::Levels, SoundKind::Tone})
            if (strcmp(step, _soundName(k)) == 0) kind = k;
        if (kind == SoundKind::None)
            return link.error(id, "bad_field", "test", cmd, "step",
                              "step must be cues, sweep, levels or tone");
        uint8_t volume = _io.volume ? _io.volume() : sound::kVolumeMax;
        if (!o["volume"].isNull()) {
            if (!o["volume"].is<int>() || o["volume"].as<int>() < 1 ||
                o["volume"].as<int>() > sound::kVolumeMax)
                return link.error(id, "bad_field", "test", cmd, "volume", "volume must be 1-10");
            volume = (uint8_t)o["volume"].as<int>();
        }
        uint16_t hz = 0, ms = kToneMs;
        if (kind == SoundKind::Tone) {
            if (!o["hz"].is<int>() || o["hz"].as<int>() < sound::kMinHz ||
                o["hz"].as<int>() > sound::kMaxHz)
                return link.error(id, "bad_field", "test", cmd, "hz", "hz must be 200-12000");
            hz = (uint16_t)o["hz"].as<int>();
            if (!o["ms"].isNull()) {
                if (!o["ms"].is<int>() || o["ms"].as<int>() < 50 || o["ms"].as<int>() > kToneMsMax)
                    return link.error(id, "bad_field", "test", cmd, "ms", "ms must be 50-3000");
                ms = (uint16_t)o["ms"].as<int>();
            }
        }
        if (!o["eq"].isNull() && !o["eq"].is<bool>())
            return link.error(id, "bad_field", "test", cmd, "eq", "eq must be true or false");
        _eq = o["eq"] | true;
        _itemCount = plan(kind, volume, hz, ms, _items, kItemsMax);
        _sound = kind;
        _soundId = id;
        _item = 0;
        _itemPlaying = false;
        _itemAt = now;
    }

    void _tickSound(Link& link, uint32_t now) {
        if (!soundRunning() || (int32_t)(now - _itemAt) < 0) return;
        if (_itemPlaying) {  // the item is over: pause
            _itemPlaying = false;
            _itemAt = now + gapMs(_items[_item]);
            _item++;
            return;
        }
        if (_item >= _itemCount) {
            SoundKind k = _sound;
            _stopSound();
            JsonDocument d;
            Link::head(d, "test", "sound", _soundId);
            d["ok"] = true;
            d["step"] = _soundName(k);
            d["n"] = _itemCount;
            link.emit(d);
            return;
        }
        const Item& it = _items[_item];
        bool ok;
        if (it.cue != 0) {
            const sound::CueDef& def = sound::cueDef((sound::Cue)it.cue);
            ok = _io.playTest(def.steps, def.count, it.volume, _eq);
        } else {
            sound::Step s{it.hz, 0, it.ms, 100, sound::kSameLevel, (uint8_t)sound::StepKind::Tone};
            ok = _io.playTest(&s, 1, it.volume, _eq);
        }
        JsonDocument d;
        Link::head(d, "test", "tone", ReqId{});
        d["i"] = _item;
        d["n"] = _itemCount;
        if (it.cue != 0)
            d["cue"] = sound::cueDef((sound::Cue)it.cue).name;
        else
            d["hz"] = it.hz;
        d["volume"] = it.volume;
        d["eq"] = _eq;
        d["ok"] = ok;
        link.emit(d);
        _itemPlaying = true;
        _itemAt = now + itemMs(it);
    }

    void _stopSound() {
        if (_sound == SoundKind::None) return;
        _sound = SoundKind::None;
        if (_io.endTest) _io.endTest();
    }
};

}  // namespace fleet
