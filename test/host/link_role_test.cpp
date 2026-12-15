// Host test: the roles of a device for the session (#573). `game role` sets
// operator and kid, the device line carries them, the hub's own setRole
// reaches the line, a role left out stays, and the roles stay with the
// device when it gets another number.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/link_role_test.cpp -lmbedcrypto -o /tmp/lrt
//   /tmp/lrt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../src/game/Bridge.h"
#include "../../src/game/Link.h"
#include "../../src/game/Participant.h"

using namespace game;

namespace {

struct Port : Link::Writer {
    std::string out;
    int availableForWrite() override { return 4096; }
    void write(const char* data, size_t len) override { out.append(data, len); }
};

const uint8_t kGwMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x01};
const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
const char* const kMacText = "10:20:30:40:50:60";

// The gateway (link and bridge) and one buzzer that plays with its name,
// each hearing what the other sends.
struct Rig {
    Bridge bridge;
    Link link;
    Port port;
    Participant p;
    std::vector<std::vector<uint8_t>> toDevice, toGateway;
    uint32_t now = 1000;

    Rig() {
        Bridge::Io bio;
        bio.send = [this](const uint8_t* d, size_t len) { toDevice.emplace_back(d, d + len); };
        bio.setChannel = [](uint8_t) {};
        bio.enterQuiet = [] {};
        bio.leaveQuiet = [] {};
        bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        Link::Io lio;
        lio.fwBuild = [] { return 1u; };
        static caps::Ident ident{};
        lio.ident = []() -> const caps::Ident& { return ident; };
        bridge.begin(bio, &link);
        link.begin(&bridge, &port, lio, kGwMac);

        Participant::Io io;
        io.send = [this](const uint8_t* d, size_t len) { toGateway.emplace_back(d, d + len); };
        io.setChannel = [](uint8_t) {};
        io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        io.restart = [] {};
        p.begin(io, kMac, 0, 0, 0, Participant::Naming::Named, now);
        p.setCanJoin(true);
        cmd("{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0,\"id\":\"h\"}");
        cmd("{\"ns\":\"game\",\"cmd\":\"session\",\"session\":100,\"channel\":6,\"login\":true}");
        run(500);
        p.onKey(Key::Buzz, true, now, now);
        p.onKey(Key::Buzz, false, now + 50, now + 50);
        run(500);
        admit(4);
    }

    // Both sides for ms milliseconds in steps of 20 ms; the port keeps what
    // the link wrote.
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 20) {
            now += 20;
            bridge.tick(now);
            for (const auto& f : toDevice) p.onFrame(f.data(), f.size(), -40, now);
            toDevice.clear();
            p.tick(now);
            for (const auto& f : toGateway) bridge.onFrame(f.data(), f.size(), -40, now);
            toGateway.clear();
            link.tick(now);
        }
    }

    void cmd(const std::string& line) {
        for (char c : line + "\n") link.feedByte((uint8_t)c, now);
        link.tick(now);
    }

    void admit(uint16_t n) {
        char line[120];
        snprintf(line, sizeof(line),
                 "{\"ns\":\"game\",\"cmd\":\"admit\",\"id\":\"a\",\"mac\":\"%s\",\"n\":%u}",
                 kMacText, n);
        cmd(line);
        run(kAdmittedShowMs + 1500);
        assert(p.state() == Participant::State::Member);
    }

    // The last device line for number n, "" when none came.
    std::string deviceLine(uint16_t n) const {
        char head[48];
        snprintf(head, sizeof(head), "{\"ns\":\"game\",\"ev\":\"device\",\"n\":%u,", n);
        size_t at = port.out.rfind(head);
        if (at == std::string::npos) return "";
        size_t end = port.out.find('\n', at);
        return port.out.substr(at, end == std::string::npos ? std::string::npos : end - at);
    }

    // The reply line to request id, "" when none came.
    std::string reply(const char* id) const {
        std::string key = std::string("\"id\":\"") + id + "\"";
        size_t at = port.out.rfind(key);
        if (at == std::string::npos) return "";
        size_t start = port.out.rfind('\n', at);
        start = start == std::string::npos ? 0 : start + 1;
        size_t end = port.out.find('\n', at);
        return port.out.substr(start, end == std::string::npos ? std::string::npos : end - start);
    }
};

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

}  // namespace

int main() {
    Rig r;
    // The caps name roles; a fresh device has none.
    assert(has(r.port.out, "\"role\""));
    std::string line = r.deviceLine(4);
    assert(!line.empty());
    assert(!has(line, "\"operator\"") && !has(line, "\"kid\""));

    // Both roles from the link.
    r.port.out.clear();
    r.cmd(
        "{\"ns\":\"game\",\"cmd\":\"role\",\"id\":\"r1\",\"n\":4,\"operator\":true,\"kid\":true}");
    line = r.reply("r1");
    assert(has(line, "\"ev\":\"role\"") && has(line, "\"operator\":true") &&
           has(line, "\"kid\":true"));
    r.run(200);
    line = r.deviceLine(4);
    assert(has(line, "\"operator\":true") && has(line, "\"kid\":true"));

    // A role left out stays.
    r.port.out.clear();
    r.cmd("{\"ns\":\"game\",\"cmd\":\"role\",\"id\":\"r2\",\"n\":4,\"kid\":false}");
    line = r.reply("r2");
    assert(has(line, "\"operator\":true") && has(line, "\"kid\":false"));

    // Wrong fields and numbers.
    r.port.out.clear();
    r.cmd("{\"ns\":\"game\",\"cmd\":\"role\",\"id\":\"r3\",\"n\":9,\"kid\":true}");
    line = r.reply("r3");
    assert(has(line, "\"bad_field\"") && has(line, "\"field\":\"n\""));
    r.cmd("{\"ns\":\"game\",\"cmd\":\"role\",\"id\":\"r4\",\"n\":4,\"operator\":1}");
    line = r.reply("r4");
    assert(has(line, "\"bad_field\"") && has(line, "\"field\":\"operator\""));

    // The hub's own change reaches the line.
    r.port.out.clear();
    assert(r.bridge.setRole(4, 0, 1) == Bridge::Err::None);
    r.run(200);
    line = r.deviceLine(4);
    assert(!line.empty() && !has(line, "\"operator\"") && has(line, "\"kid\":true"));

    // Another number: the roles go along.
    assert(r.bridge.setRole(4, 1, -1) == Bridge::Err::None);
    r.port.out.clear();
    r.admit(7);
    line = r.deviceLine(7);
    assert(has(line, "\"operator\":true") && has(line, "\"kid\":true"));
    const Bridge::Device* d = r.bridge.device(7);
    assert(d && d->operates && d->kid);

    // Without a session.
    r.cmd("{\"ns\":\"game\",\"cmd\":\"end\",\"id\":\"e\"}");
    r.run(2000);
    r.port.out.clear();
    r.cmd("{\"ns\":\"game\",\"cmd\":\"role\",\"id\":\"r5\",\"n\":7,\"kid\":true}");
    assert(has(r.reply("r5"), "\"no_session\""));

    printf("link_role_test: ok\n");
    return 0;
}
