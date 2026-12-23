// Host test: the pause of the session (owner, 2026-12-21, docs/glossary.md
// "Pause").
// - `game pause` stops the round's clock and the countdown; answers pressed
//   meanwhile do not count, given ones stay, one on its way still arrives.
//   After it the time left runs on and press times leave the pause out.
// - The members show their keys for trying out, faint the round's keys,
//   bright a held one, and report held keys and orientation (`live`).
// - The Presenter-Buzzer: the centre key held starts and ends it, Buzz ends
//   it, and the hold of that press reaches no console. A short press of the
//   centre key goes out on its release.
// - A new round ends the pause; the link names every change (`pause`) and
//   repeats a running pause after `link hello`.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/pause_test.cpp -lmbedcrypto -o /tmp/pt && /tmp/pt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../src/game/Bridge.h"
#include "../../src/game/GameRender.h"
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

// The gateway (link and bridge) and two buzzers, numbers 1 and 2.
struct Rig {
    Bridge bridge;
    Link link;
    Port port;
    Participant p[2];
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
        cmd("{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0,\"id\":\"h\"}");
        assert(port.out.find("\"pause\"") != std::string::npos);  // the capability
        cmd("{\"ns\":\"game\",\"cmd\":\"session\",\"session\":100,\"channel\":6,\"login\":true}");
        for (uint8_t i = 0; i < 2; i++) {
            uint8_t mac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, (uint8_t)(0x60 + i)};
            Participant::Io io;
            io.send = [this](const uint8_t* d, size_t len) { toGateway.emplace_back(d, d + len); };
            io.setChannel = [](uint8_t) {};
            io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
            io.restart = [] {};
            p[i].begin(io, mac, 0, 0, 0, Participant::Naming::Named, now);
            p[i].setCanJoin(true);
        }
        run(500);
        for (uint8_t i = 0; i < 2; i++) press(i, Key::Buzz);
        run(500);
        cmd("{\"ns\":\"game\",\"cmd\":\"admit\",\"mac\":\"10:20:30:40:50:60\",\"n\":1}");
        cmd("{\"ns\":\"game\",\"cmd\":\"admit\",\"mac\":\"10:20:30:40:50:61\",\"n\":2}");
        run(kAdmittedShowMs + 1500);
        for (uint8_t i = 0; i < 2; i++) {
            assert(p[i].state() == Participant::State::Member);
            p[i].onRawLage(Lage::Hochkant, now);
        }
        // Login closed: `live` lines come only from a pause.
        cmd("{\"ns\":\"game\",\"cmd\":\"session\",\"session\":100,\"channel\":6,\"login\":false}");
        run(kLoginOpenHoldMs + 500);
        port.out.clear();
    }

    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 20) {
            now += 20;
            if (now % 1000 == 0) cmd("{\"ns\":\"link\",\"cmd\":\"ping\"}");
            bridge.tick(now);
            for (const auto& f : toDevice)
                for (Participant& d : p) d.onFrame(f.data(), f.size(), -40, now);
            toDevice.clear();
            for (Participant& d : p) d.tick(now);
            for (const auto& f : toGateway) bridge.onFrame(f.data(), f.size(), -40, now);
            toGateway.clear();
            link.tick(now);
        }
    }

    void cmd(const std::string& line) {
        for (char c : line + "\n") link.feedByte((uint8_t)c, now);
        link.tick(now);
    }

    void press(uint8_t i, Key k, uint32_t downMs = 60, uint32_t upMs = 100) {
        p[i].onKey(k, true, now, now);
        run(downMs);
        p[i].onKey(k, false, now, now);
        run(upMs);
    }

    // How many lines the link wrote since the port was cleared hold text.
    int lines(const char* text) const {
        int n = 0;
        for (size_t at = port.out.find(text); at != std::string::npos;
             at = port.out.find(text, at + 1))
            n++;
        return n;
    }

    void choice(uint16_t id, const char* phase = "open") {
        char line[240];
        snprintf(line, sizeof(line),
                 "{\"ns\":\"game\",\"cmd\":\"round\",\"round\":%u,\"type\":\"choice\",\"phase\":"
                 "\"%s\",\"keys\":{\"up\":\"green\",\"right\":\"blue\",\"down\":\"red\"}}",
                 id, phase);
        cmd(line);
        run(200);
    }

    void pause(bool on) {
        cmd(on ? "{\"ns\":\"game\",\"cmd\":\"pause\",\"id\":\"p\",\"on\":true}"
               : "{\"ns\":\"game\",\"cmd\":\"pause\",\"id\":\"p\",\"on\":false}");
        run(200);
    }
};

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

void clockStands() {
    Rig r;
    r.choice(7);
    r.cmd("{\"ns\":\"game\",\"cmd\":\"countdown\",\"ms\":10000}");
    r.press(0, Key::Up);
    assert(r.bridge.device(1)->value == 1);
    r.run(2000);
    const int32_t before = r.bridge.stateInfo(r.now).sinceOpenMs;
    r.port.out.clear();
    r.pause(true);
    assert(r.lines("\"ev\":\"pause\",\"id\":\"p\",\"on\":true,\"by\":\"program\"") == 1);
    assert(r.lines("\"ev\":\"pause\"") == 1);  // the reply names the change, no second line
    assert(r.bridge.paused() && r.p[0].round().paused && r.p[1].locked());

    // Trying the keys answers nothing and shows as `live`; the given answer
    // stays.
    r.run(30000);
    r.press(0, Key::Down);
    r.press(1, Key::Right);
    r.run(500);
    assert(r.bridge.device(1)->value == 1 && !r.bridge.device(2)->hasValue);
    assert(r.lines("\"ev\":\"value\"") == 0);
    assert(r.lines("\"ev\":\"live\",\"n\":2,\"keys\":[\"right\"]") >= 1);
    const int32_t during = r.bridge.stateInfo(r.now).sinceOpenMs;
    assert(during - before < 60);

    // On: the time left runs on, the press time leaves the pause out.
    r.pause(false);
    assert(!r.bridge.paused() && !r.p[1].round().paused && !r.p[1].locked());
    assert(r.p[1].countdownMe() && r.p[1].round().deadlineKnown);
    int32_t left = (int32_t)(r.p[1].round().deadline - r.now);
    assert(left > 6500 && left < 8000);
    r.press(1, Key::Right);
    assert(r.bridge.device(2)->value == 2);
    assert(r.bridge.device(2)->t > before && r.bridge.device(2)->t < before + 800);
    assert(!r.bridge.device(2)->late);
    printf("  the clock stands, trying keys answers nothing, the rest of the time runs on\n");
}

void onItsWay() {
    // Pressed before the pause, heard after it began: it counts.
    Rig r;
    r.choice(8);
    r.p[0].onKey(Key::Up, true, r.now, r.now);
    r.toGateway.clear();  // the first copy is lost
    assert(r.bridge.pause(true, Bridge::PauseBy::Hub, r.now + 1) == Bridge::Err::None);
    r.now += 1;
    r.run(2000);
    assert(r.bridge.device(1)->hasValue && r.bridge.device(1)->value == 1);
    // The hub started it: the console gets a line of its own.
    assert(r.lines("\"ev\":\"pause\",\"on\":true,\"by\":\"hub\"") == 1);
    printf("  an answer pressed before the pause still arrives\n");
}

void keysShown() {
    Rig r;
    r.choice(9);
    r.pause(true);
    Rgb px[kLedCount];
    renderParticipant(r.p[0], r.now, px);
    assert(same(px[kZones.keyLed(Key::Up)], scaleRgb(directionRgb(Key::Up), kLevelFaint)));
    assert(same(px[kZones.keyLed(Key::Left)], Rgb{}));  // not in this round
    r.p[0].onKey(Key::Left, true, r.now, r.now);
    r.run(2000);
    renderParticipant(r.p[0], r.now, px);
    assert(same(px[kZones.keyLed(Key::Left)], scaleRgb(directionRgb(Key::Left), kLevelBright)));
    r.p[0].onKey(Key::Left, false, r.now, r.now);
    r.p[0].onKey(Key::Buzz, true, r.now, r.now);
    r.run(100);
    renderParticipant(r.p[0], r.now, px);
    assert(same(px[kZones.ring[0]], colorRgb(Color::White)));
    r.p[0].onKey(Key::Buzz, false, r.now, r.now);
    printf("  the round's keys glow, a held key lights\n");
}

void presenter() {
    Rig r;
    r.p[1].setTeacher(true, 0);
    r.run(kStatusPeriodMs + kStatusJitterMs + 200);
    assert(r.bridge.device(2)->teacher);
    r.choice(10);
    r.port.out.clear();

    // The centre key held 1 s: the pause, no `teacher` line.
    r.press(1, Key::Enter, kTeacherHoldMs + 100);
    assert(r.bridge.paused() && r.bridge.pauseBy() == Bridge::PauseBy::Presenter);
    assert(r.lines("\"ev\":\"pause\",\"on\":true,\"by\":\"presenter\"") == 1);
    assert(r.lines("\"ev\":\"teacher\"") == 0);
    Rgb px[kLedCount];
    for (Rgb& c : px) c = Rgb{};
    renderTeacherKeys(r.p[1], r.now, px);
    for (Key k : kLitKeys) assert(same(px[kZones.keyLed(k)], Rgb{}));

    // Another key rests; Buzz held 1 s ends the pause and nothing else.
    r.press(1, Key::Right, kTeacherHoldMs + 100);
    assert(r.bridge.paused() && r.lines("\"ev\":\"teacher\"") == 0);
    r.press(1, Key::Buzz, kTeacherHoldMs + 100);
    assert(!r.bridge.paused() && r.lines("\"ev\":\"teacher\"") == 0);
    assert(r.lines("\"ev\":\"pause\",\"on\":false,\"by\":\"presenter\"") == 1);
    // The next hold is the console's again.
    r.press(1, Key::Buzz, kTeacherHoldMs + 100);
    assert(r.lines("\"ev\":\"teacher\"") == 1);

    // The centre key held again starts it, and once more ends it.
    r.press(1, Key::Enter, kTeacherHoldMs + 100);
    assert(r.bridge.paused());
    r.press(1, Key::Enter, kTeacherHoldMs + 100);
    assert(!r.bridge.paused());

    // A short press of the centre key goes out on its release, once.
    const uint32_t seen = r.p[1].teacherPressMs();
    r.p[1].onKey(Key::Enter, true, r.now, r.now);
    r.run(200);
    r.p[1].onKey(Key::Enter, false, r.now, r.now);
    r.run(200);
    assert(r.p[1].teacherPressMs() != seen && !r.bridge.paused());
    printf("  the Presenter-Buzzer starts and ends the pause\n");
}

void ends() {
    Rig r;
    r.choice(11);
    r.pause(true);
    r.port.out.clear();
    // A console that connects again hears of the pause.
    r.cmd("{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0,\"id\":\"h2\"}");
    r.run(100);
    assert(r.lines("\"ev\":\"pause\",\"on\":true,\"by\":\"program\"") == 1);
    // The round closes at the moment the clock stands at.
    r.choice(11, "closed");
    assert(r.bridge.paused());
    Bridge::StateInfo s = r.bridge.stateInfo(r.now);
    assert(s.closedValid && s.closedAtMs == s.sinceOpenMs);
    // A new round ends it.
    r.choice(12);
    assert(!r.bridge.paused() && !r.p[0].round().paused);
    assert(r.lines("\"ev\":\"pause\",\"on\":false}") == 1);
    r.press(0, Key::Up);
    assert(r.bridge.device(1)->value == 1);
    // Without a session there is none.
    r.cmd("{\"ns\":\"game\",\"cmd\":\"end\"}");
    r.run(kEndReleaseMs + 200);
    r.cmd("{\"ns\":\"game\",\"cmd\":\"pause\",\"id\":\"q\",\"on\":true}");
    assert(r.lines("\"code\":\"no_session\"") == 1 && !r.bridge.paused());
    r.cmd("{\"ns\":\"game\",\"cmd\":\"pause\",\"id\":\"q\"}");
    assert(r.lines("\"field\":\"on\"") == 1);
    printf("  a new round and the end of the session end the pause\n");
}

void gameHold() {
    // A program names how its game is held; the hub that started the pause
    // learns it from the same command.
    Rig r;
    assert(r.bridge.pause(true, Bridge::PauseBy::Hub, r.now) == Bridge::Err::None);
    assert(r.bridge.pauseHold() == Hold::Frei);
    r.cmd("{\"ns\":\"game\",\"cmd\":\"pause\",\"id\":\"p\",\"on\":true,\"hold\":\"quer\"}");
    assert(r.bridge.paused() && r.bridge.pauseBy() == Bridge::PauseBy::Hub);
    assert(r.bridge.pauseHold() == Hold::Quer);
    r.pause(false);
    assert(r.bridge.pauseHold() == Hold::Frei);
    r.cmd("{\"ns\":\"game\",\"cmd\":\"pause\",\"id\":\"p\",\"on\":true,\"hold\":\"fest\"}");
    r.cmd("{\"ns\":\"game\",\"cmd\":\"pause\",\"id\":\"p\",\"on\":true,\"hold\":3}");
    assert(r.lines("\"field\":\"hold\"") == 2 && !r.bridge.paused());
    printf("  a program names how its game is held\n");
}

}  // namespace

int main() {
    clockStands();
    onItsWay();
    keysShown();
    presenter();
    ends();
    gameHold();
    printf("pause_test: ok\n");
    return 0;
}
