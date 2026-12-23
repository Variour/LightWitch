// Host test for the lines the fleet link adds for LightWitch #601 and #602,
// through a real game::Link: `test motion` with its readings, its end and
// its errors (src/fleet/MotionRecord.h; the readings here are synthetic),
// `fleet op` trace, and the `fleet trace` lines at their longest
// (src/fleet/FleetLink.h).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../src/fleet/FleetLink.h"
#include "../../src/game/Bridge.h"
#include "../../src/game/Link.h"

using namespace game;
using fleet::FleetLink;

namespace {

const uint8_t kMac[6] = {0x10, 0xbd, 0xa3, 0xf3, 0xc5, 0x68};

struct Port : Link::Writer {
    std::string out;
    int availableForWrite() override { return 4096; }
    void write(const char* data, size_t len) override { out.append(data, len); }
};

struct Harness {
    Bridge bridge;
    Link link;
    Port port;
    FleetLink fleetLink;
    fleet::CommandSender sender;
    std::vector<fleet::FleetCommandMsg> sent;
    caps::Ident ident{};
    uint32_t now = 1000;
    bool sensor = true, session = false, tapMode = false, on = false, knock = false;

    Harness() {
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
        sender.begin([](const uint8_t*, size_t) {}, [](uint32_t lo, uint32_t) { return lo; });
        FleetLink::Io io;
        io.participantBusy = [this] { return session; };
        io.sent = [this](const fleet::FleetCommandMsg& m) { sent.push_back(m); };
        io.nonce = [this] { return now; };
        io.motion.start = [this](bool tap) {
            tapMode = tap;
            on = sensor;
            return sensor;
        };
        io.motion.read = [](float g[3]) {
            g[0] = -1.999f, g[1] = 0.001f, g[2] = 1.5f;
            return true;  // as with tap, where the sensor always has a new one
        };
        io.motion.knock = [this] {
            bool k = knock;
            knock = false;
            return k;
        };
        io.motion.stop = [this] { on = false; };
        io.motion.busy = [this] { return session; };
        fleetLink.begin(&link, io, nullptr, &sender, nullptr);
        link.setExtension(&fleetLink);
        say("{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0}");
    }

    void say(const std::string& line) {
        std::string l = line + "\n";
        for (char c : l) link.feedByte((uint8_t)c, now);
        link.tick(now);
    }

    void run(uint32_t ms) {
        for (uint32_t end = now + ms, i = 1; now < end; now += 5, i++) {
            // The program keeps the link open.
            if (i % 400 == 0) say("{\"ns\":\"link\",\"cmd\":\"ping\"}");
            fleetLink.tick(now);
            link.tick(now);
        }
    }

    // The lines since the last call that hold `what`.
    std::vector<std::string> lines(const char* what) {
        std::vector<std::string> v;
        size_t from = 0;
        for (size_t end; (end = port.out.find('\n', from)) != std::string::npos; from = end + 1) {
            std::string l = port.out.substr(from, end - from);
            assert(l.size() < kEventLineMax);
            JsonDocument d;
            assert(deserializeJson(d, l) == DeserializationError::Ok);
            if (l.find(what) != std::string::npos) v.push_back(l);
        }
        port.out.clear();
        return v;
    }
};

void motion() {
    Harness h;
    h.lines("");
    h.say("{\"ns\":\"test\",\"cmd\":\"motion\",\"s\":10,\"tap\":true,\"id\":4}");
    auto v = h.lines("\"ev\":\"motion\"");
    assert(v.size() == 1 && v[0].find("\"id\":4") != std::string::npos &&
           v[0].find("\"s\":10,\"tap\":true") != std::string::npos);
    assert(h.on && h.tapMode);
    h.knock = true;
    h.run(10100);
    v = h.lines("\"ns\":\"test\"");
    // About 26 readings a second, 13 a line, then the end by itself.
    assert(v.size() >= 19 && v.size() <= 23);
    assert(v.back().find("\"ev\":\"motion-end\",\"ok\":true") != std::string::npos);
    assert(v.back().find("\"knocks\":1") != std::string::npos);
    assert(v[0].find("[-1999,") == std::string::npos &&
           v[0].find(",-1999,1,1500]") != std::string::npos);
    assert(v[18].find("\"rest\":\"face-down\"") != std::string::npos);
    assert(!h.on);

    // Ended early, then again without one running.
    h.say("{\"ns\":\"test\",\"cmd\":\"motion\"}");
    h.run(1000);
    h.say("{\"ns\":\"test\",\"cmd\":\"motion-end\",\"id\":5}");
    v = h.lines("motion-end");
    assert(v.size() == 1 && v[0].find("\"ok\":true") != std::string::npos && !h.on);
    h.say("{\"ns\":\"test\",\"cmd\":\"motion-end\",\"id\":6}");
    v = h.lines("motion-end");
    assert(v.size() == 1 && v[0].find("\"ok\":false") != std::string::npos);

    h.say("{\"ns\":\"test\",\"cmd\":\"motion\",\"s\":301}");
    assert(h.lines("bad_field").size() == 1);
    h.session = true;
    h.say("{\"ns\":\"test\",\"cmd\":\"motion\"}");
    assert(h.lines("session_active").size() == 1 && !h.on);
    h.session = false;
    // A session that starts ends the recording.
    h.say("{\"ns\":\"test\",\"cmd\":\"motion\"}");
    h.run(100);
    h.session = true;
    h.run(10);
    assert(!h.on && h.lines("motion-end").size() == 1);
    h.session = false;
    h.sensor = false;
    h.say("{\"ns\":\"test\",\"cmd\":\"motion\"}");
    assert(h.lines("no_sensor").size() == 1);
}

void fetch() {
    Harness h;
    h.lines("");
    h.say("{\"ns\":\"fleet\",\"cmd\":\"op\",\"op\":\"trace\"}");
    assert(h.lines("bad_field").size() == 1 && h.sent.empty());
    h.say("{\"ns\":\"fleet\",\"cmd\":\"op\",\"op\":\"trace\",\"targets\":[\"10:bd:a3:00:00:07\"]}");
    assert(h.lines("\"ev\":\"sent\"").size() == 1);
    assert(h.sent.size() == 1 && h.sent[0].op == (uint8_t)fleet::Op::Trace &&
           h.sent[0].targetCount == 1);
}

void traceLines() {
    Harness h;
    h.lines("");
    fleet::FleetTraceMsg m;
    memset(&m, 0xFF, sizeof(m));
    m.flags = 0;
    m.count = fleet::kTracePartEntries;
    h.fleetLink.onTrace(m);
    h.link.tick(h.now);
    auto v = h.lines("\"ev\":\"trace\"");
    assert(v.size() == 2);
    assert(v[0].find("\"from\":0") != std::string::npos);
    assert(v[1].find("\"from\":13") != std::string::npos);
    assert(v[0].find("[134217727,31,4294967295]") != std::string::npos);

    m.flags = fleet::kTraceCrash;
    m.count = fleet::kTraceCrashDepth;
    memset(m.crash.reason, 'W', sizeof(m.crash.reason));
    h.fleetLink.onTrace(m);
    h.link.tick(h.now);
    v = h.lines("\"crash\"");
    assert(v.size() == 1 && v[0].find("\"pc\":4294967295") != std::string::npos);
    // An empty memory: one line without entries.
    m.flags = 0;
    m.count = 0;
    h.fleetLink.onTrace(m);
    h.link.tick(h.now);
    v = h.lines("\"e\":[]");
    assert(v.size() == 1);
}

}  // namespace

int main() {
    motion();
    fetch();
    traceLines();
    printf("motion_record_test: ok\n");
    return 0;
}
