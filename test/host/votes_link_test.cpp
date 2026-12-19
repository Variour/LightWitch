// Host test: votes rounds on the USB link (Stimmen verteilen, owner
// 2026-12-19). `game round` with type votes and votes 2-6 on 2-4 of the
// directions; every change of a device's votes goes out as a value line
// with `votes` per answer, null once it took them all back; an anonymous
// round sends `answered` (devices with a vote) and, once closed, `tally`
// lines with the votes per answer; the countdown runs; hello names
// `votes`. The hub's view counts the votes per answer.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/votes_link_test.cpp -lmbedcrypto -o /tmp/vlt
//   /tmp/vlt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../src/display/HubView.h"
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

// The gateway (link and bridge) and one buzzer that plays with its name as
// number 4, each hearing what the other sends.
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
        char line[120];
        snprintf(line, sizeof(line),
                 "{\"ns\":\"game\",\"cmd\":\"admit\",\"id\":\"a\",\"mac\":\"%s\",\"n\":4}",
                 kMacText);
        cmd(line);
        run(kAdmittedShowMs + 1500);
        assert(p.state() == Participant::State::Member);
    }

    // Both sides for ms milliseconds in steps of 20 ms, the host pinging
    // every second; the port keeps what the link wrote.
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 20) {
            now += 20;
            if (now % 1000 == 0) cmd("{\"ns\":\"link\",\"cmd\":\"ping\"}");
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

    void edge(Key k, bool down) { p.onKey(k, down, now, now); }

    // A press of key k: down for downMs, then up for upMs.
    void press(Key k, uint32_t downMs = 60, uint32_t upMs = 60) {
        edge(k, true);
        run(downMs);
        edge(k, false);
        run(upMs);
    }

    // The event lines of ev the link wrote since the port was cleared
    // (replies, which carry an id, left out).
    std::vector<std::string> events(const char* ev) const {
        std::vector<std::string> out;
        std::string head = std::string("\"ev\":\"") + ev + "\"";
        size_t at = 0;
        while (at < port.out.size()) {
            size_t end = port.out.find('\n', at);
            if (end == std::string::npos) end = port.out.size();
            std::string line = port.out.substr(at, end - at);
            if (line.find(head) != std::string::npos && line.find("\"id\"") == std::string::npos)
                out.push_back(line);
            at = end + 1;
        }
        return out;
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

const char* const kKeys = "\"keys\":{\"up\":\"white\",\"right\":\"white\",\"down\":\"white\","
                          "\"left\":\"white\"}";

std::string round(const char* id, int round, const char* phase, const char* more) {
    char line[400];
    snprintf(line, sizeof(line),
             "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":\"%s\",\"round\":%d,\"type\":"
             "\"votes\",\"phase\":\"%s\",%s%s}",
             id, round, phase, kKeys, more);
    return line;
}

// Fields the link turns away.
void fields(Rig& r) {
    r.cmd(round("f1", 10, "open", ""));
    assert(has(r.reply("f1"), "\"bad_field\"") && has(r.reply("f1"), "\"field\":\"votes\""));
    r.cmd(round("f2", 10, "open", ",\"votes\":7"));
    assert(has(r.reply("f2"), "\"field\":\"votes\""));
    r.cmd(round("f3", 10, "open", ",\"votes\":1"));
    assert(has(r.reply("f3"), "\"field\":\"votes\""));
    r.cmd(
        "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":\"f4\",\"round\":10,\"type\":\"choice\","
        "\"phase\":\"open\",\"keys\":{\"up\":\"white\",\"down\":\"white\"},\"votes\":3}");
    assert(has(r.reply("f4"), "\"field\":\"votes\""));
    r.cmd(
        "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":\"f5\",\"round\":10,\"type\":\"votes\","
        "\"phase\":\"open\",\"keys\":{\"up\":\"white\",\"enter\":\"white\"},\"votes\":3}");
    assert(has(r.reply("f5"), "\"field\":\"keys\""));
    r.cmd(round("f6", 10, "open", ",\"votes\":3,\"input\":{\"mode\":\"pick\",\"values\":{\"up\":1}}"));
    assert(has(r.reply("f6"), "\"field\":\"input\""));
    r.cmd(round("f7", 10, "open", ",\"votes\":3,\"firstOnly\":true"));
    assert(has(r.reply("f7"), "\"field\":\"firstOnly\""));
}

void press(Rig& r, Key k) { r.press(k, 60, 300); }

}  // namespace

int main() {
    Rig r;
    assert(has(r.reply("h"), "\"votes\""));
    fields(r);

    // Visible: each change goes out with the votes per answer.
    r.port.out.clear();
    r.cmd(round("v1", 11, "open", ",\"votes\":3"));
    r.run(400);
    assert(!has(r.reply("v1"), "\"error\""));
    assert(r.p.round().type == RoundType::Votes && r.p.round().max == 3);
    press(r, Key::Up);
    press(r, Key::Up);
    press(r, Key::Left);
    press(r, Key::Right);  // a full hand: nothing more
    r.run(500);
    std::vector<std::string> values = r.events("value");
    assert(values.size() == 3);
    assert(has(values[0], "\"votes\":[1,0,0,0]") && !has(values[0], "\"v\":"));
    assert(has(values[2], "\"votes\":[2,0,0,1]") && has(values[2], "\"n\":4"));
    assert(r.p.confirmed());
    // The hub's view: the votes per answer, the device counts once.
    static display::HubView view;
    view.fillSession(r.bridge, true, true, 0, r.now);
    assert(view.type == RoundType::Votes && view.max == 3 && view.keyMask == 0x1E);
    assert(view.counts[1] == 2 && view.counts[2] == 0 && view.counts[3] == 0 &&
           view.counts[4] == 1);
    assert(view.answered == 1 && view.valueCount == 0);
    printf("  the hub counts the votes per answer\n");
    // The countdown runs in a votes round.
    r.cmd("{\"ns\":\"game\",\"cmd\":\"countdown\",\"id\":\"c\",\"ms\":10000}");
    assert(has(r.reply("c"), "\"ev\":\"countdown\""));
    // The centre key held takes them all back.
    r.port.out.clear();
    r.edge(Key::Enter, true);
    r.run(kReleaseHoldMs + 100);
    r.edge(Key::Enter, false);
    r.run(500);
    values = r.events("value");
    assert(values.size() == 1 && has(values[0], "\"votes\":null"));
    printf("  value lines name the votes per answer, null when taken back\n");

    // Anonymous: only sums, the votes per answer once closed.
    r.port.out.clear();
    r.cmd(round("a1", 12, "open", ",\"votes\":4,\"anonymous\":true"));
    r.run(400);
    press(r, Key::Down);
    press(r, Key::Right);
    press(r, Key::Down);
    r.run(500);
    assert(r.events("value").empty());
    std::vector<std::string> answered = r.events("answered");
    assert(!answered.empty() && has(answered.back(), "\"count\":1"));
    r.cmd(round("a2", 12, "closed", ",\"votes\":4,\"anonymous\":true"));
    r.run(500);
    std::vector<std::string> tally = r.events("tally");
    bool right = false, down = false;
    for (const std::string& l : tally) {
        if (has(l, "\"v\":2,")) right = has(l, "\"count\":1,");
        if (has(l, "\"v\":3,")) down = has(l, "\"count\":2,");
        assert(has(l, "\"answered\":1"));
    }
    assert(right && down);
    printf("  an anonymous round sends the votes per answer as sums\n");
    printf("ok\n");
    return 0;
}
