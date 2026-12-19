// Host test: a choice with several right answers (owner, 2026-12-19,
// mehrere richtige). The masks of game::rightMask, `correct` as a list in
// `game round`, the radio bit kState2Multi, and the buzzer that counts its
// answer right when it is one of them.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/multi_right_test.cpp -lmbedcrypto -o /tmp/mrt
//   /tmp/mrt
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

// The gateway (link and bridge) and one buzzer that plays with its name.
struct Rig {
    Bridge bridge;
    Link link;
    Port port;
    Participant p;
    std::vector<std::vector<uint8_t>> toDevice, toGateway;
    uint32_t now = 1000;
    uint8_t flags2 = 0;  // of the last QuizState the device got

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

    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 20) {
            now += 20;
            bridge.tick(now);
            for (const auto& f : toDevice) {
                QuizHeader h;
                if (quizFrameLenOk(f.data(), f.size())) {
                    memcpy(&h, f.data(), sizeof(h));
                    QuizStateMsg m;
                    if (h.type == kMsgQuizState &&
                        decodeFrame(f.data(), f.size(), kMsgQuizState, m))
                        flags2 = m.flags2;
                }
                p.onFrame(f.data(), f.size(), -40, now);
            }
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

    std::string reply(const char* id) const {
        std::string key = std::string("\"id\":\"") + id + "\"";
        size_t at = port.out.rfind(key);
        if (at == std::string::npos) return "";
        size_t start = port.out.rfind('\n', at);
        start = start == std::string::npos ? 0 : start + 1;
        size_t end = port.out.find('\n', at);
        return port.out.substr(start, end == std::string::npos ? std::string::npos : end - start);
    }

    void press(Key k) {
        p.onKey(k, true, now, now);
        run(60);
        p.onKey(k, false, now, now);
        run(300);
    }
};

bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

const char* const kKeys4 =
    "\"keys\":{\"up\":\"white\",\"right\":\"white\",\"down\":\"white\",\"left\":\"white\"}";

std::string round(const char* id, uint16_t no, const char* phase, const char* extra) {
    char line[320];
    snprintf(line, sizeof(line),
             "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":\"%s\",\"round\":%u,\"type\":\"choice\","
             "\"phase\":\"%s\",%s%s}",
             id, no, phase, kKeys4, extra);
    return line;
}

}  // namespace

int main() {
    // The masks.
    assert(rightMask(3, false) == 0x04 && rightMask(0, false) == 0);
    assert(rightMask(0x05, true) == 0x05 && rightMask(0xFF, true) == 0x1F);
    assert(rightAnswer(0x05, true, 1) && !rightAnswer(0x05, true, 2) && rightAnswer(0x05, true, 3));
    assert(rightAnswer(2, false, 2) && !rightAnswer(2, false, 3) && !rightAnswer(0x05, true, 0));
    assert(maskCount(0) == 0 && maskCount(0x05) == 2 && maskCount(0x1F) == 5);
    // Auflösen: one mark, with mehrere richtige two or more.
    assert(!marksResolve(0, false) && marksResolve(0x04, false));
    assert(!marksResolve(0x04, true) && marksResolve(0x05, true) && marksResolve(0x1F, true));
    assert(!marksResolve(0x20, false));
    bool multi = true;
    assert(correctOfMask(0x04, multi) == 3 && !multi);  // one answer: its value
    assert(correctOfMask(0x0A, multi) == 0x0A && multi);
    assert(correctOfMask(0, multi) == 0 && !multi);

    Rig r;
    assert(has(r.port.out, "\"multi\""));  // in the hello's caps

    // Answer 1 (up), then the round closes with 1 and 3 right.
    r.cmd(round("o", 501, "open", ""));
    r.run(300);
    r.press(Key::Up);
    assert(r.p.value() == 1);
    r.port.out.clear();
    r.cmd(round("c", 501, "closed", ",\"correct\":[3,1,3]"));
    assert(!has(r.reply("c"), "\"error\""));
    r.run(600);
    const Bridge::RoundModel& m = r.bridge.roundModel();
    assert(m.multi && m.correct == 0x05);
    assert(r.flags2 & kState2Multi);
    assert(r.p.round().multi && r.p.round().correct == 0x05);
    assert(r.p.showState(r.now) == ShowState::Right);

    // The same round with 2 and 4 right: the own answer is wrong.
    r.cmd(round("c2", 501, "closed", ",\"correct\":[2,4]"));
    r.run(600);
    assert(r.p.round().multi && r.p.round().correct == 0x0A);
    assert(r.p.showState(r.now) == ShowState::Wrong);

    // A list of one is the plain value: no mask on the radio.
    r.cmd(round("c3", 501, "closed", ",\"correct\":[1]"));
    r.run(600);
    assert(!r.bridge.roundModel().multi && r.bridge.roundModel().correct == 1);
    assert(!(r.flags2 & kState2Multi));
    assert(!r.p.round().multi && r.p.round().correct == 1);
    assert(r.p.showState(r.now) == ShowState::Right);

    // Lists the round cannot take.
    r.port.out.clear();
    r.cmd(round("e1", 501, "closed", ",\"correct\":[1,5]"));  // no centre key
    assert(has(r.reply("e1"), "\"bad_field\""));
    r.cmd(round("e2", 501, "closed", ",\"correct\":[]"));
    assert(has(r.reply("e2"), "\"bad_field\""));
    r.cmd(round("e3", 502, "open", ",\"correct\":[1,3]"));
    assert(has(r.reply("e3"), "\"bad_field\""));

    printf("multi_right_test: ok\n");
    return 0;
}
