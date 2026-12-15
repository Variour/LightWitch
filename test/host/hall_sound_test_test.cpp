// Host test: the USB tests of the Hall keys and the piezo
// (src/fleet/HallSoundTest.h) through a real game::Link: `test hall` with
// its field lines, the calibration steps with their checks and errors, and
// the test sounds with their tone lines and timing.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src test/host/hall_sound_test_test.cpp -o
//   /tmp/hstt /tmp/hstt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../src/fleet/HallSoundTest.h"
#include "../../src/game/Bridge.h"
#include "../../src/game/Link.h"

using namespace game;
using fleet::HallSoundTest;

namespace {

struct Port : Link::Writer {
    std::string out;
    int availableForWrite() override { return 4096; }
    void write(const char* data, size_t len) override { out.append(data, len); }
};

// `test` opens the link like FleetLink does and goes to the tests.
struct TestExt : Link::Extension {
    HallSoundTest* t = nullptr;
    Scope scope(const char* ns) const override {
        return strcmp(ns, "test") == 0 ? Scope::Device : Scope::None;
    }
    const char* names() const override { return "test"; }
    void addSpaces(JsonObject spaces) override { spaces["test"] = 0; }
    void command(Link& link, const char*, const char* cmd, JsonObjectConst o, const ReqId& id,
                 uint32_t now) override {
        if (!t->command(link, cmd, o, id, now))
            link.error(id, "unknown_cmd", "test", cmd, nullptr, "unknown");
    }
    void onHello() override {}
    void flushTable(Link&, uint32_t) override {}
};

// What the fake device holds.
struct Device {
    bool present[2] = {true, false};
    int16_t field[2][3] = {};
    uint32_t seq[2] = {};
    bool frozen = false;  // the sensor stopped answering
    bool calHave[2] = {};
    hall::Calibration cal[2];
    int stores = 0;
    bool storeFails = false;
    struct Play {
        std::vector<sound::Step> steps;
        uint8_t volume;
        bool eq;
    };
    std::vector<Play> plays;
    int endTests = 0;
};

struct Harness {
    Bridge bridge;
    Link link;
    Port port;
    TestExt ext;
    HallSoundTest test;
    Device dev;
    caps::Ident ident{};
    uint32_t now = 1000;
    size_t read = 0;  // lines of port.out taken so far

    explicit Harness(bool sound = true, bool hallKeys = true) {
        static const uint8_t kMac[6] = {0x10, 0xbd, 0xa3, 0x00, 0x00, 0x01};
        Bridge::Io bio;
        bio.send = [](const uint8_t*, size_t) {};
        bio.setChannel = [](uint8_t) {};
        bio.enterQuiet = [] {};
        bio.leaveQuiet = [] {};
        bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        Link::Io lio;
        lio.fwBuild = [] { return 1u; };
        lio.ident = [this]() -> const caps::Ident& { return ident; };
        bridge.begin(bio, &link);
        link.begin(&bridge, &port, lio, kMac);
        ext.t = &test;
        link.setExtension(&ext);

        HallSoundTest::Io io;
        if (hallKeys) {
            io.hallPresent = [this](uint8_t k) { return k < 2 && dev.present[k]; };
            io.hallRead = [this](uint8_t k, HallSoundTest::HallReading& r) {
                if (k >= 2 || !dev.present[k]) return false;
                memcpy(r.raw, dev.field[k], sizeof(r.raw));
                r.seq = dev.seq[k];
                if (dev.calHave[k]) {
                    r.travel = hall::travel(dev.cal[k], dev.field[k]);
                    r.down = r.travel >= hall::pctToTravel(dev.cal[k].pressPct);
                }
                return true;
            };
            io.rangeMt = [](uint8_t) { return (uint16_t)133; };
            io.calibration = [this](uint8_t k, hall::Calibration& c) {
                if (!dev.calHave[k]) return false;
                c = dev.cal[k];
                return true;
            };
            io.storeCal = [this](uint8_t k, const hall::Calibration& c) {
                if (dev.storeFails) return false;
                dev.cal[k] = c;
                dev.calHave[k] = true;
                dev.stores++;
                return true;
            };
            io.clearCal = [this](uint8_t k) {
                dev.calHave[k] = false;
                return true;
            };
        }
        if (sound) {
            io.playTest = [this](const sound::Step* s, uint8_t n, uint8_t volume, bool eq) {
                Device::Play p;
                p.steps.assign(s, s + n);
                p.volume = volume;
                p.eq = eq;
                dev.plays.push_back(p);
                return true;
            };
            io.endTest = [this]() { dev.endTests++; };
            io.volume = []() { return (uint8_t)6; };
        }
        test.begin(io);
    }

    void send(const char* line) {
        for (const char* c = line; *c; c++) link.feedByte((uint8_t)*c, now);
        link.feedByte('\n', now);
        link.tick(now);
    }

    // One loop pass ms later; the sensor delivers a new reading every pass
    // (100 Hz in the firmware, here one per pass), with a little noise.
    void step(uint32_t ms) {
        now += ms;
        for (uint8_t k = 0; k < 2; k++) {
            if (!dev.present[k] || dev.frozen) continue;
            dev.seq[k]++;
        }
        test.tick(link, now);
        link.tick(now);
    }

    // Runs for ms, keeping the link open with a ping every 5 s.
    void run(uint32_t ms, uint32_t stepMs = 10) {
        uint32_t lastPing = now;
        for (uint32_t t = 0; t < ms; t += stepMs) {
            if (now - lastPing >= 5000) {
                send("{\"ns\":\"link\",\"cmd\":\"ping\"}");
                lastPing = now;
            }
            step(stepMs);
        }
    }

    // The lines that came since the last call.
    std::vector<std::string> lines() {
        std::vector<std::string> r;
        while (read < port.out.size()) {
            size_t end = port.out.find('\n', read);
            if (end == std::string::npos) break;
            r.push_back(port.out.substr(read, end - read));
            read = end + 1;
        }
        return r;
    }

    // The last line with this ev ("" when none came).
    std::string last(const char* ev) {
        std::string found;
        std::string want = std::string("\"ev\":\"") + ev + "\"";
        for (const std::string& l : lines())
            if (l.find(want) != std::string::npos) found = l;
        return found;
    }
};

JsonDocument parse(const std::string& line) {
    JsonDocument d;
    DeserializationError e = deserializeJson(d, line);
    assert(!e);
    return d;
}

void setField(Harness& h, uint8_t k, int16_t x, int16_t y, int16_t z) {
    h.dev.field[k][0] = x;
    h.dev.field[k][1] = y;
    h.dev.field[k][2] = z;
}

void testHallStream() {
    Harness h;
    setField(h, 0, 10, -20, 300);
    h.send("{\"ns\":\"test\",\"cmd\":\"hall\",\"id\":1}");
    JsonDocument r = parse(h.last("hall"));
    assert(r["id"] == 1 && r["ok"] == true && r["ms"] == 50);
    assert(r["keys"][0]["key"] == "l1" && r["keys"][0]["found"] == true);
    assert(r["keys"][0]["rangeMt"] == 133);
    assert(r["keys"][0]["cal"].isNull());
    assert(r["keys"][1]["key"] == "l2" && r["keys"][1]["found"] == false);
    assert(h.test.streaming());

    // Every 50 ms a field line with the raw reading, no travel yet.
    h.run(200);
    std::vector<std::string> ls = h.lines();
    int fields = 0;
    for (const std::string& l : ls) {
        if (l.find("\"ev\":\"field\"") == std::string::npos) continue;
        fields++;
        JsonDocument f = parse(l);
        assert(f["l1"]["raw"][0] == 10 && f["l1"]["raw"][1] == -20 && f["l1"]["raw"][2] == 300);
        assert(f["l1"]["t"].isNull() && f["l1"]["down"] == false);
        assert(f["l2"].isNull());
    }
    assert(fields == 4);

    // A faster stream, and the stop.
    h.send("{\"ns\":\"test\",\"cmd\":\"hall\",\"ms\":20}");
    assert(parse(h.last("hall"))["ms"] == 20);
    h.run(200);
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-end\",\"id\":2}");
    assert(parse(h.last("hall-end"))["ok"] == true);
    assert(!h.test.streaming());
    h.run(200);
    assert(h.last("field").empty());

    // Out of range.
    h.send("{\"ns\":\"test\",\"cmd\":\"hall\",\"ms\":5}");
    JsonDocument e = parse(h.last("error"));
    assert(e["code"] == "bad_field" && e["field"] == "ms");

    // The link closes: the stream stops.
    h.send("{\"ns\":\"test\",\"cmd\":\"hall\"}");
    h.test.abort();
    assert(!h.test.streaming());
}

void measure(Harness& h, const char* step, int n, int16_t z, int id) {
    setField(h, 0, 0, 0, z);
    char line[96];
    snprintf(line, sizeof(line),
             "{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"%s\","
             "\"n\":%d,\"id\":%d}",
             step, n, id);
    h.send(line);
    // Alternating +-2 counts of noise on Z.
    for (int i = 0; i < n + 2; i++) {
        setField(h, 0, 0, 0, (int16_t)(z + (i % 2 ? 2 : -2)));
        h.step(10);
    }
}

void testCalibration() {
    Harness h;
    // Save before measuring.
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"save\"}");
    assert(parse(h.last("error"))["code"] == "cal_incomplete");

    measure(h, "rest", 20, 1000, 3);
    JsonDocument r = parse(h.last("hall-cal"));
    assert(r["id"] == 3 && r["ok"] == true && r["step"] == "rest" && r["n"] == 20);
    assert(r["mean"][2] == 1000);
    float sd = r["sd"][2];
    assert(sd > 1.9f && sd < 2.2f);
    float mt = r["mt"][2];
    assert(mt > 4.05f && mt < 4.07f);  // 1000 / 246.4

    // 3000 counts further (12.2 mT), noise 2 counts: ratio ~1450.
    measure(h, "pressed", 20, 4000, 4);
    assert(parse(h.last("hall-cal"))["step"] == "pressed");

    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"save\",\"id\":5}");
    JsonDocument s = parse(h.last("hall-cal"));
    assert(s["ok"] == true && s["step"] == "save");
    float span = s["spanMt"];
    assert(span > 12.1f && span < 12.3f);
    assert(s["press"] == 55 && s["release"] == 35);
    assert(h.dev.stores == 1 && h.dev.calHave[0]);
    assert(h.dev.cal[0].rest[2] == 1000 && h.dev.cal[0].pressed[2] == 4000);

    // `hall` shows the calibration, the field lines the travel.
    setField(h, 0, 0, 0, 2500);
    h.send("{\"ns\":\"test\",\"cmd\":\"hall\"}");
    JsonDocument hl = parse(h.last("hall"));
    assert(hl["keys"][0]["cal"]["rest"][2] == 1000);
    assert(hl["keys"][0]["cal"]["pressed"][2] == 4000);
    assert(hl["keys"][0]["cal"]["press"] == 55);
    h.run(60);
    JsonDocument f = parse(h.last("field"));
    assert(f["l1"]["t"] == 128 && f["l1"]["down"] == false);
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-end\"}");

    // Own thresholds.
    h.send(
        "{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"save\",\"press\":70,"
        "\"release\":50}");
    JsonDocument s2 = parse(h.last("hall-cal"));
    assert(s2["ok"] == true && h.dev.cal[0].pressPct == 70 && h.dev.cal[0].releasePct == 50);
    // A band too narrow is not stored.
    h.send(
        "{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"save\",\"press\":50,"
        "\"release\":45}");
    JsonDocument s3 = parse(h.last("hall-cal"));
    assert(s3["ok"] == false && s3["error"] == "cal_thresholds" && h.dev.stores == 2);
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"save\",\"press\":101}");
    assert(parse(h.last("error"))["field"] == "press");

    // The storage fails.
    h.dev.storeFails = true;
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"save\"}");
    assert(parse(h.last("error"))["code"] == "store_failed");
    h.dev.storeFails = false;

    // Clear: gone on the device and in this session.
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"clear\"}");
    assert(parse(h.last("hall-cal"))["step"] == "clear" && !h.dev.calHave[0]);
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"save\"}");
    assert(parse(h.last("error"))["code"] == "cal_incomplete");

    // A magnet too weak: 150 counts = 0.6 mT.
    measure(h, "rest", 20, 1000, 6);
    measure(h, "pressed", 20, 1150, 7);
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"save\"}");
    JsonDocument w = parse(h.last("hall-cal"));
    assert(w["ok"] == false && w["error"] == "cal_span");

    // Too noisy: 400 counts apart (1.6 mT), noise 20 counts: ratio 20 ...
    // here +-30 counts of noise give a ratio of about 13.
    setField(h, 0, 0, 0, 1000);
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"rest\",\"n\":20}");
    for (int i = 0; i < 22; i++) {
        setField(h, 0, 0, 0, (int16_t)(1000 + (i % 2 ? 30 : -30)));
        h.step(10);
    }
    measure(h, "pressed", 20, 1400, 8);
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"save\"}");
    JsonDocument nz = parse(h.last("hall-cal"));
    assert(nz["ok"] == false && nz["error"] == "cal_noise");
}

void testCalErrors() {
    Harness h;
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l2\",\"step\":\"rest\"}");
    JsonDocument e = parse(h.last("error"));
    assert(e["code"] == "no_hall" && e["field"] == "key");
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"r1\",\"step\":\"rest\"}");
    assert(parse(h.last("error"))["field"] == "key");
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"up\"}");
    assert(parse(h.last("error"))["field"] == "step");
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"rest\",\"n\":5}");
    assert(parse(h.last("error"))["field"] == "n");

    // One measurement per key at a time.
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"rest\",\"id\":1}");
    h.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"pressed\",\"id\":2}");
    JsonDocument b = parse(h.last("error"));
    assert(b["code"] == "busy" && b["id"] == 2);

    // The sensor stops answering: an error after 15 s.
    h.dev.frozen = true;
    h.run(14000);
    assert(h.last("error").empty());
    h.run(2000);
    JsonDocument nr = parse(h.last("error"));
    assert(nr["code"] == "no_readings" && nr["id"] == 1);

    // No Hall keys at all.
    Harness none(true, false);
    none.send("{\"ns\":\"test\",\"cmd\":\"hall\"}");
    assert(parse(none.last("error"))["code"] == "no_hall");
    none.send("{\"ns\":\"test\",\"cmd\":\"hall-cal\",\"key\":\"l1\",\"step\":\"rest\"}");
    assert(parse(none.last("error"))["code"] == "no_hall");
    // Unknown commands stay with the caller.
    none.send("{\"ns\":\"test\",\"cmd\":\"leds\"}");
    assert(parse(none.last("error"))["code"] == "unknown_cmd");
}

// Runs a test sound to its end and returns its tone lines.
std::vector<JsonDocument> runSound(Harness& h, const char* line, uint32_t maxMs) {
    h.lines();
    h.send(line);
    std::vector<JsonDocument> tones;
    uint32_t lastPing = h.now;
    for (uint32_t t = 0; t < maxMs && h.test.soundRunning(); t += 10) {
        if (h.now - lastPing >= 5000) {
            h.send("{\"ns\":\"link\",\"cmd\":\"ping\"}");
            lastPing = h.now;
        }
        h.step(10);
        for (const std::string& l : h.lines()) {
            if (l.find("\"ev\":\"tone\"") != std::string::npos) tones.push_back(parse(l));
            if (l.find("\"ev\":\"sound\"") != std::string::npos) {
                JsonDocument d = parse(l);
                assert(d["ok"] == true);
                assert(d["n"] == (int)tones.size());
            }
        }
    }
    assert(!h.test.soundRunning());
    return tones;
}

void testSound() {
    // The plans.
    HallSoundTest::Item items[32];
    assert(HallSoundTest::plan(HallSoundTest::SoundKind::Cues, 6, 0, 0, items, 32) ==
           sound::kCueCount - 1);
    assert(HallSoundTest::plan(HallSoundTest::SoundKind::Sweep, 6, 0, 0, items, 32) == 29);
    assert(items[0].hz == 1000 && items[28].hz == 8000 && items[1].hz == 1250);
    assert(HallSoundTest::plan(HallSoundTest::SoundKind::Levels, 6, 0, 0, items, 32) == 10);
    assert(items[0].volume == 1 && items[9].volume == 10 && items[5].hz == 4000);
    assert(HallSoundTest::plan(HallSoundTest::SoundKind::Tone, 3, 2000, 700, items, 32) == 1);
    assert(items[0].hz == 2000 && items[0].ms == 700 && items[0].volume == 3);
    // Every built-in cue passes the checks of a played step.
    for (uint8_t c = 1; c < sound::kCueCount; c++) {
        const sound::CueDef& d = sound::cueDef((sound::Cue)c);
        assert(d.count > 0 && d.count <= sound::kMaxSteps);
        for (uint8_t i = 0; i < d.count; i++) assert(sound::stepOk(d.steps[i]));
    }
    // The greeting when switched on passes them too, short and quiet.
    {
        const sound::Step* g = sound::detail::kGreeting;
        const uint8_t n = (uint8_t)(sizeof(sound::detail::kGreeting) / sizeof(g[0]));
        assert(n > 0 && n <= sound::kMaxSteps);
        for (uint8_t i = 0; i < n; i++) {
            assert(sound::stepOk(g[i]));
            assert(g[i].level <= 50 && (g[i].toLevel == sound::kSameLevel || g[i].toLevel <= 50));
        }
        assert(sound::stepsMs(g, n) <= 300);
    }

    Harness h;
    // The cues at the device volume, one after the other.
    std::vector<JsonDocument> cues =
        runSound(h, "{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"cues\",\"id\":9}", 120000);
    assert(cues.size() == sound::kCueCount - 1);
    assert(cues[0]["cue"] == "lock" && cues[0]["volume"] == 6 && cues[0]["eq"] == true);
    assert(cues[0]["i"] == 0 && cues[0]["n"] == sound::kCueCount - 1);
    assert(h.dev.plays.size() == sound::kCueCount - 1);
    assert(h.dev.plays[0].steps.size() == sound::cueDef(sound::Cue::Lock).count);
    assert(h.dev.endTests == 1);

    // The sweep without pitch correction at volume 4: 400 ms each, 300 ms apart.
    h.dev.plays.clear();
    uint32_t t0 = h.now;
    std::vector<JsonDocument> sweep = runSound(
        h, "{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"sweep\",\"volume\":4,\"eq\":false}",
        60000);
    assert(sweep.size() == 29 && h.dev.plays.size() == 29);
    assert(sweep[0]["hz"] == 1000 && sweep[28]["hz"] == 8000 && sweep[3]["eq"] == false);
    for (const Device::Play& p : h.dev.plays) {
        assert(p.volume == 4 && !p.eq && p.steps.size() == 1);
        assert(p.steps[0].ms == 400 && p.steps[0].level == 100);
    }
    uint32_t took = h.now - t0;
    assert(took >= 29 * 700 - 300 && took <= 29 * 700 + 100);

    // The levels.
    h.dev.plays.clear();
    std::vector<JsonDocument> lv =
        runSound(h, "{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"levels\"}", 60000);
    assert(lv.size() == 10 && lv[9]["volume"] == 10 && lv[0]["hz"] == 4000);

    // One tone.
    h.dev.plays.clear();
    std::vector<JsonDocument> tone = runSound(
        h, "{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"tone\",\"hz\":2500,\"ms\":1000}", 5000);
    assert(tone.size() == 1 && h.dev.plays[0].steps[0].hz == 2500);
    assert(h.dev.plays[0].steps[0].ms == 1000);

    // Field checks.
    h.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"tone\"}");
    assert(parse(h.last("error"))["field"] == "hz");
    h.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"tone\",\"hz\":100}");
    assert(parse(h.last("error"))["field"] == "hz");
    h.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"tone\",\"hz\":1000,\"ms\":4000}");
    assert(parse(h.last("error"))["field"] == "ms");
    h.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"cues\",\"volume\":0}");
    assert(parse(h.last("error"))["field"] == "volume");
    h.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"cues\",\"eq\":1}");
    assert(parse(h.last("error"))["field"] == "eq");
    h.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"song\"}");
    assert(parse(h.last("error"))["field"] == "step");

    // Busy, then stopped early.
    int ends = h.dev.endTests;
    h.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"sweep\"}");
    h.run(1000);
    h.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"levels\"}");
    assert(parse(h.last("error"))["code"] == "busy");
    h.send("{\"ns\":\"test\",\"cmd\":\"sound-end\",\"id\":7}");
    JsonDocument se = parse(h.last("sound-end"));
    assert(se["ok"] == true && se["stopped"] == true);
    assert(!h.test.soundRunning() && h.dev.endTests == ends + 1);
    h.send("{\"ns\":\"test\",\"cmd\":\"sound-end\"}");
    assert(parse(h.last("sound-end"))["stopped"] == false);

    // The link closes during a sound: it stops.
    h.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"levels\"}");
    h.run(500);
    h.test.abort();
    assert(!h.test.soundRunning() && h.dev.endTests == ends + 2);

    // A device without a piezo.
    Harness quiet(false, true);
    quiet.send("{\"ns\":\"test\",\"cmd\":\"sound\",\"step\":\"cues\"}");
    assert(parse(quiet.last("error"))["code"] == "no_sound");
}

}  // namespace

int main() {
    testHallStream();
    testCalibration();
    testCalErrors();
    testSound();
    printf("hall_sound_test_test: ok\n");
    return 0;
}
