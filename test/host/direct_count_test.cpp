// Host test: counting in direct mode (owner, 2026-12-18). `game count` turns
// it on for a device; the gateway sends it in QuizLocal's list (entry
// counting). The first press of the buzz key goes out at once as its two
// key edges, the presses after it come as one `count` line every
// kCountReportMs until a report time passes without a press. Other keys
// keep their edges, a counted press sends no edge, counting off reports the
// presses still counted.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/direct_count_test.cpp -lmbedcrypto -o /tmp/dct
//   /tmp/dct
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

// The gateway (link and bridge) and one buzzer that plays with its name as
// number 4, each hearing what the other sends.
struct Rig {
    Bridge bridge;
    Link link;
    Port port;
    Participant p;
    std::vector<std::vector<uint8_t>> toDevice, toGateway;
    uint32_t now = 1000;
    int rawFrames = 0;   // QuizRaw frames the buzzer sent
    uint16_t local = 0;  // the list entry counting of the newest QuizLocal
    bool localSeen = false;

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
            for (const auto& f : toDevice) {
                if (f[0] == kMsgQuizLocal && quizFrameLenOk(f.data(), f.size())) {
                    local = localCounting(f.data(), f.size());
                    localSeen = true;
                }
                p.onFrame(f.data(), f.size(), -40, now);
            }
            toDevice.clear();
            p.tick(now);
            for (const auto& f : toGateway) {
                if (f[0] == kMsgQuizRaw) rawFrames++;
                bridge.onFrame(f.data(), f.size(), -40, now);
            }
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

    // The presses all `count` lines report.
    int counted() const {
        int sum = 0;
        for (const std::string& l : events("count")) {
            size_t at = l.find("\"presses\":");
            assert(at != std::string::npos && l.find("\"key\":\"buzz\"") != std::string::npos);
            sum += atoi(l.c_str() + at + 10);
        }
        return sum;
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

// QuizLocal's list: written only with a bit set, found after unknown
// entries, a full frame fits the largest quiz frame, older receivers take it.
void frameList() {
    QuizLocalMsg m{};
    m.h.type = kMsgQuizLocal;
    m.h.proto = kProto;
    m.count = kLocalPerFrame;
    for (uint8_t i = 0; i < kLocalPerFrame; i++) {
        m.entries[i].number = (uint16_t)(i + 1);
        m.entries[i].holdKey = kNoHoldKey;
    }
    assert(localFrameWithCounting(m, 0) == localFrameLen(m));
    size_t len = localFrameWithCounting(m, 0x0101);
    assert(len == sizeof(QuizLocalMsg) && len <= kMaxFrameLen);
    const uint8_t* d = (const uint8_t*)&m;
    assert(quizFrameLenOk(d, len));
    assert(localCounting(d, len) == 0x0101);
    assert(localCounting(d, localFrameLen(m)) == 0);
    QuizLocalMsg old;
    assert(decodeFrame(d, len, kMsgQuizLocal, old) && old.count == kLocalPerFrame);
    assert(old.entries[8].number == 9);

    // An entry of a later type before counting is skipped; a cut entry
    // counts as none.
    m.count = 1;
    uint8_t buf[64] = {};
    memcpy(buf, &m, localFrameLen(m));
    size_t at = localFrameLen(m);
    const uint8_t later[] = {9, 3, 0xAA, 0xBB, 0xCC, kLocalListCounting, 2, 0x01, 0x00};
    memcpy(buf + at, later, sizeof(later));
    assert(quizFrameLenOk(buf, at + sizeof(later)));
    assert(localCounting(buf, at + sizeof(later)) == 1);
    assert(localCounting(buf, at + sizeof(later) - 1) == 0);
}

}  // namespace

int main() {
    frameList();

    Rig r;
    // The caps name counting.
    std::string hello = r.reply("h");
    assert(has(hello, "\"count\""));

    // Counting needs direct mode.
    r.cmd("{\"ns\":\"game\",\"cmd\":\"count\",\"id\":\"c0\",\"n\":4,\"on\":true}");
    assert(has(r.reply("c0"), "\"bad_phase\""));
    r.cmd("{\"ns\":\"game\",\"cmd\":\"direct\",\"id\":\"d\",\"n\":4,\"on\":true}");
    r.run(600);
    assert(r.p.direct());

    // Without counting every edge goes out.
    r.port.out.clear();
    for (int i = 0; i < 4; i++) r.press(Key::Buzz);
    r.run(200);
    assert(r.events("raw").size() == 8 && r.events("count").empty());

    // Wrong fields.
    r.cmd("{\"ns\":\"game\",\"cmd\":\"count\",\"id\":\"c1\",\"n\":4}");
    assert(has(r.reply("c1"), "\"bad_field\"") && has(r.reply("c1"), "\"field\":\"on\""));
    r.cmd("{\"ns\":\"game\",\"cmd\":\"count\",\"id\":\"c2\",\"n\":0,\"on\":true}");
    assert(has(r.reply("c2"), "\"bad_field\"") && has(r.reply("c2"), "\"field\":\"n\""));

    // On: the gateway names the device in QuizLocal's list.
    r.localSeen = false;
    r.cmd("{\"ns\":\"game\",\"cmd\":\"count\",\"id\":\"c3\",\"n\":4,\"on\":true}");
    std::string line = r.reply("c3");
    assert(has(line, "\"ev\":\"count\"") && has(line, "\"n\":4"));
    r.run(100);
    assert(r.localSeen && r.local == 1);
    // ... and again after every QuizState.
    r.localSeen = false;
    r.run(1500);
    assert(r.localSeen && r.local == 1);

    // Eight quick presses: the first as its two edges, at once; the other
    // seven counted, reported every kCountReportMs.
    r.port.out.clear();
    r.rawFrames = 0;
    r.edge(Key::Buzz, true);
    r.run(20);
    assert(r.events("raw").size() == 1 && has(r.events("raw")[0], "\"edge\":\"down\""));
    r.run(40);
    r.edge(Key::Buzz, false);
    r.run(60);
    for (int i = 0; i < 7; i++) r.press(Key::Buzz);
    r.run(kCountReportMs * 3);
    std::vector<std::string> raw = r.events("raw");
    assert(raw.size() == 2 && has(raw[1], "\"edge\":\"up\""));
    assert(r.counted() == 7);
    assert(r.events("count").size() == 2);
    // four sends of the buzzer instead of sixteen, each at most kRawRepeats times
    assert(r.rawFrames <= 4 * kRawRepeats);

    // A report time without a press ended the run: the next press goes out
    // at once again.
    r.port.out.clear();
    r.edge(Key::Buzz, true);
    r.run(20);
    assert(r.events("raw").size() == 1);
    r.run(40);
    r.edge(Key::Buzz, false);
    r.run(kCountReportMs * 3);
    assert(r.events("raw").size() == 2 && r.events("count").empty());

    // Other keys keep their edges while the buzzer counts.
    r.port.out.clear();
    r.press(Key::Buzz);
    r.press(Key::Buzz);
    r.press(Key::Up);
    r.press(Key::Buzz);
    r.run(kCountReportMs * 3);
    raw = r.events("raw");
    assert(raw.size() == 4);
    assert(has(raw[2], "\"key\":\"up\"") && has(raw[3], "\"key\":\"up\""));
    assert(r.counted() == 2);

    // A counted press held long sends no edge, also not when it is let go.
    r.port.out.clear();
    r.press(Key::Buzz);
    r.edge(Key::Buzz, true);
    r.run(kCountReportMs * 4);
    r.edge(Key::Buzz, false);
    r.run(200);
    assert(r.events("raw").size() == 2 && r.counted() == 1);
    // A first press held long goes out with both edges.
    r.port.out.clear();
    r.press(Key::Buzz, kCountReportMs * 3, 100);
    assert(r.events("raw").size() == 2 && r.events("count").empty());

    // Off: the presses still counted come at once; the release of a counted
    // press stays back.
    r.port.out.clear();
    r.press(Key::Buzz);
    r.edge(Key::Buzz, true);
    r.run(40);
    r.cmd("{\"ns\":\"game\",\"cmd\":\"count\",\"id\":\"c4\",\"n\":4,\"on\":false}");
    r.run(100);
    assert(r.counted() == 1 && r.local == 0);
    r.edge(Key::Buzz, false);
    r.run(100);
    assert(r.events("raw").size() == 2);
    // Every edge goes out again.
    r.port.out.clear();
    for (int i = 0; i < 3; i++) r.press(Key::Buzz);
    r.run(kCountReportMs * 2);
    assert(r.events("raw").size() == 6 && r.events("count").empty());

    // Out of direct mode the device forgets counting.
    r.cmd("{\"ns\":\"game\",\"cmd\":\"count\",\"id\":\"c5\",\"n\":4,\"on\":true}");
    r.run(100);
    r.cmd("{\"ns\":\"game\",\"cmd\":\"direct\",\"id\":\"d2\",\"n\":4,\"on\":false}");
    r.run(kDirectHoldMs + 600);
    assert(!r.p.direct());
    r.cmd("{\"ns\":\"game\",\"cmd\":\"direct\",\"id\":\"d3\",\"n\":4,\"on\":true}");
    r.run(600);
    assert(r.p.direct());
    r.port.out.clear();
    for (int i = 0; i < 3; i++) r.press(Key::Buzz);
    r.run(kCountReportMs * 2);
    assert(r.events("raw").size() == 6 && r.events("count").empty());

    printf("direct_count_test: ok\n");
    return 0;
}
