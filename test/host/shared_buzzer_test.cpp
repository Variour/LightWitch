// Host test: Buzzer teilen (owner, 2026-12-21, Share.h,
// docs/shared-buzzers.md): several people at one buzzer.
// - `game share` asks for the number of people; Up and Down set it at the
//   buzzer between rounds, `device` lines carry it, the first round closes
//   the question.
// - Choice, votes and scale: each person answers in turn, the buzzer passes
//   on by itself, the big button skips or passes on at once, the centre key
//   held takes the last answer back. Every person's answer arrives under its
//   own number, also when frames get lost or the gateway restarts.
// - A second press while the buzzer passes on counts for nobody.
// - Anonymous rounds: only sums, white parts, no peek at the result.
// - Every other round takes the buzzer as one.
// - Option off: one player again.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/shared_buzzer_test.cpp -lmbedcrypto -o /tmp/sb && /tmp/sb
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "../../src/game/Bridge.h"
#include "../../src/game/GameRender.h"
#include "../../src/game/GameSounds.h"
#include "../../src/game/Link.h"
#include "../../src/game/Participant.h"
#include "../../src/game/Share.h"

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
    std::unique_ptr<Bridge> bridgeP = std::make_unique<Bridge>();
    std::unique_ptr<Link> linkP = std::make_unique<Link>();
    Bridge& bridge = *bridgeP;
    Link& link = *linkP;
    Port port;
    Participant p[2];
    GameSounds sounds[2];
    std::vector<sound::Cue> cues;
    uint8_t stored[2] = {1, 1};
    std::vector<std::vector<uint8_t>> toDevice, toGateway;
    uint32_t now = 1000;
    bool deaf = false;  // the gateway hears nothing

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
        assert(port.out.find("\"share\"") != std::string::npos);  // the capability
        cmd("{\"ns\":\"game\",\"cmd\":\"session\",\"session\":100,\"channel\":6,\"login\":true}");
        for (uint8_t i = 0; i < 2; i++) {
            begin(i, 0, 0);
            p[i].setCanJoin(true);
        }
        GameSounds::Out out;
        out.play = [this](sound::Cue c, uint32_t) { cues.push_back(c); };
        sounds[0].begin(out);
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
        cmd("{\"ns\":\"game\",\"cmd\":\"session\",\"session\":100,\"channel\":6,\"login\":false}");
        run(kLoginOpenHoldMs + 500);
        port.out.clear();
    }

    void begin(uint8_t i, uint16_t number, uint16_t session) {
        uint8_t mac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, (uint8_t)(0x60 + i)};
        Participant::Io io;
        io.send = [this](const uint8_t* d, size_t len) { toGateway.emplace_back(d, d + len); };
        io.setChannel = [](uint8_t) {};
        io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        io.restart = [] {};
        io.storePeople = [this, i](uint8_t n) { stored[i] = n; };
        p[i] = Participant();
        p[i].begin(io, mac, number, session, 6, Participant::Naming::Named, now, stored[i]);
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
            sounds[0].tick(p[0], now);
            if (!deaf)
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

    int lines(const std::string& text) const {
        int n = 0;
        for (size_t at = port.out.find(text); at != std::string::npos;
             at = port.out.find(text, at + 1))
            n++;
        return n;
    }

    // One round; more: further fields, each with a leading comma.
    void round(uint16_t id, const char* type, const char* phase = "open",
               const std::string& more = "") {
        const std::string keys =
            strcmp(type, "choice") == 0 || strcmp(type, "votes") == 0
                ? "{\"up\":\"green\",\"right\":\"blue\",\"down\":\"red\",\"left\":\"yellow\"}"
            : strcmp(type, "scale") == 0 ? "{\"up\":\"white\",\"down\":\"white\"}"
                                         : "{\"buzz\":\"white\"}";
        cmd("{\"ns\":\"game\",\"cmd\":\"round\",\"id\":\"r\",\"round\":" + std::to_string(id) +
            ",\"type\":\"" + type + "\",\"phase\":\"" + phase + "\",\"keys\":" + keys + more + "}");
        if (lines("\"code\":")) printf("%s", port.out.c_str());
        assert(lines("\"code\":") == 0);
        run(200);
    }

    void idle(uint16_t id) {
        cmd("{\"ns\":\"game\",\"cmd\":\"round\",\"round\":" + std::to_string(id) +
            ",\"type\":\"idle\"}");
        run(200);
    }

    void share(const char* mode) {
        cmd(std::string("{\"ns\":\"game\",\"cmd\":\"share\",\"id\":\"s\",\"mode\":\"") + mode +
            "\"}");
        run(200);
    }

    // Asks, and buzzer 1 sets people.
    void people(uint8_t n) {
        share("ask");
        for (uint8_t i = 1; i < n; i++) press(0, Key::Up);
        run(200);
        assert(p[0].people() == n && bridge.device(1)->people == n);
    }

    // The value the bridge holds for person k at buzzer 1, kNoValue = none.
    uint8_t held(uint8_t k) const {
        const Bridge::Device* dv = bridge.device(share::personNumber(1, k));
        return dv && dv->hasValue ? dv->value : kNoValue;
    }

    Rgb ring(uint8_t place) const {
        Rgb px[kLedCount];
        renderParticipant(p[0], now, px);
        return px[kZones.ringPlaceLed(place)];
    }
    Rgb key(Key k) const {
        Rgb px[kLedCount];
        renderParticipant(p[0], now, px);
        return px[kZones.keyLed(k)];
    }
};

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
// c is hue at some level above off.
bool hue(Rgb c, Rgb full) {
    if (!c.r && !c.g && !c.b) return false;
    return (c.r != 0) == (full.r != 0) && (c.g != 0) == (full.g != 0) &&
           (c.b != 0) == (full.b != 0);
}

void numbers() {
    assert(share::personNumber(1, 1) == 1 && share::personNumber(1, 2) == 501);
    assert(share::personNumber(1, 4) == 503 && share::personNumber(2, 2) == 504);
    assert(share::personNumber(share::kMaxDevice, 4) <= kMaxNumber);
    for (uint16_t n = 1; n <= share::kMaxDevice; n++)
        for (uint8_t k = 1; k <= share::kMaxPeople; k++) {
            const uint16_t p = share::personNumber(n, k);
            assert(share::deviceOf(p) == n && share::personOf(p) == k);
            assert(share::isPerson(p) == (k > 1));
        }
    static_assert(share::kMaxDevice == 166, "docs/shared-buzzers.md");
    assert(!share::canShare(0) && !share::canShare(share::kMaxDevice + 1));
    assert(share::ringPart(2, 1) == 0x0E && share::ringPart(2, 2) == 0xE0);
    assert(share::ringPart(3, 3) == 0x30 && share::ringPart(3, 4) == 0);
    printf("  numbers and ring parts of the persons\n");
}

void setPeople() {
    Rig r;
    // Without the question Up and Down set nothing.
    r.press(0, Key::Up);
    assert(r.p[0].people() == 1 && !r.p[0].peopleOpen(r.now));
    r.share("ask");
    assert(r.lines("\"ev\":\"share\",\"id\":\"s\",\"mode\":\"ask\"") == 1);
    assert(r.lines("\"ev\":\"share\"") == 1);
    assert(r.p[0].peopleOpen(r.now));
    assert(hue(r.ring(0), colorRgb(Color::White)) && hue(r.ring(5), colorRgb(Color::White)));
    assert(hue(r.key(Key::Up), colorRgb(Color::White)));
    r.press(0, Key::Down);
    assert(r.p[0].people() == 1);
    for (int i = 0; i < 5; i++) r.press(0, Key::Up);
    assert(r.p[0].people() == 4 && r.stored[0] == 4);
    assert(hue(r.ring(0), share::personRgb(1)) && hue(r.ring(2), share::personRgb(2)));
    assert(hue(r.ring(4), share::personRgb(3)) && hue(r.ring(6), share::personRgb(4)));
    r.press(0, Key::Down);
    r.press(0, Key::Down);
    r.run(kStatusPeriodMs + kStatusJitterMs);
    assert(r.bridge.device(1)->people == 2 && r.bridge.device(2)->people == 1);
    assert(r.bridge.sharedCount() == 1);
    assert(r.lines("\"n\":1,\"mac\"") >= 1 && r.lines("\"people\":2") >= 1);
    // Persons have no device line of their own.
    assert(r.lines("\"ev\":\"device\",\"n\":501") == 0);
    assert(r.bridge.nextNumber(0) == 1 && r.bridge.nextNumber(2) == 501);
    assert(r.bridge.nextNumber(501) == 0);
    // The first round ends the question.
    r.round(5, "choice");
    assert(r.bridge.shareMode() == share::Mode::On && r.lines("\"mode\":\"on\"") == 1);
    r.idle(6);
    r.press(0, Key::Up);
    assert(r.p[0].people() == 2 && !r.p[0].peopleOpen(r.now));
    assert(hue(r.ring(0), share::personRgb(1)) && hue(r.ring(7), share::personRgb(2)));
    // The other buzzer, played by one, shows no parts.
    Rgb px[kLedCount];
    renderParticipant(r.p[1], r.now, px);
    assert(same(px[kZones.ringPlaceLed(0)], Rgb{}));
    r.cmd("{\"ns\":\"game\",\"cmd\":\"share\",\"id\":\"s\",\"mode\":\"maybe\"}");
    assert(r.lines("\"field\":\"mode\"") == 1);
    printf("  the players set how many they are, the first round starts\n");
}

void choice() {
    Rig r;
    r.people(3);
    r.round(7, "choice");
    assert(r.p[0].sharing() && r.p[0].person() == 1);
    r.press(0, Key::Up);
    assert(r.held(1) == 1 && r.p[0].passing());
    // Pressed again while the buzzer passes on: for nobody.
    r.press(0, Key::Left);
    assert(r.held(1) == 1 && r.held(2) == kNoValue);
    r.run(kSharePassMs);
    assert(r.p[0].person() == 2 && !r.p[0].passing() && r.p[0].value() == kNoValue);
    assert(hue(r.ring(0), share::personRgb(1)) && hue(r.ring(2), share::personRgb(2)));
    // The key of person 1 no longer shows.
    assert(hue(r.key(Key::Up), directionRgb(Key::Up)));
    r.press(0, Key::Right);
    r.run(kSharePassMs);
    assert(r.held(2) == 2 && r.p[0].person() == 3);
    r.press(0, Key::Right);
    r.run(kSharePassMs);
    assert(r.held(3) == 2 && r.p[0].everyoneIn());
    assert(r.held(1) == 1);
    assert(r.lines("\"ev\":\"value\",\"n\":1,\"round\":7,") == 1);
    assert(r.lines("\"ev\":\"value\",\"n\":501,\"round\":7,") == 1);
    assert(r.lines("\"ev\":\"value\",\"n\":502,\"round\":7,") == 1);
    // Every answer is confirmed by its own echo.
    for (uint8_t k = 1; k <= 3; k++) assert(r.p[0].personConfirmed(k));
    // The big button now goes round the persons.
    r.press(0, Key::Buzz);
    assert(r.p[0].person() == 1 && r.p[0].value() == 1);
    // Person 1 changes its mind.
    r.cues.clear();
    r.press(0, Key::Enter, kReleaseHoldMs + 100);
    assert(r.held(1) == kNoValue && r.p[0].person() == 1);
    r.press(0, Key::Down);
    r.run(kSharePassMs);
    assert(r.held(1) == 3 && r.held(2) == 2 && r.held(3) == 2 && r.p[0].everyoneIn());
    printf("  a choice: answer, pass on, take back\n");
}

void result() {
    Rig r;
    r.people(4);
    r.round(8, "choice");
    r.press(0, Key::Right);
    r.run(kSharePassMs);
    r.press(0, Key::Up);
    r.run(kSharePassMs);
    r.press(0, Key::Buzz);  // person 3 is not here
    assert(r.p[0].person() == 4);
    r.press(0, Key::Right);
    r.run(kSharePassMs);
    assert(r.p[0].person() == 3 && !r.p[0].everyoneIn());
    r.cmd(
        "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":\"r\",\"round\":8,\"type\":\"choice\",\"phase\":"
        "\"closed\",\"keys\":{\"up\":\"green\",\"right\":\"blue\",\"down\":\"red\",\"left\":"
        "\"yellow\"},\"correct\":2}");
    r.run(kCelebrateMs + 2000);
    assert(same(r.ring(0), colorRgb(Color::Green)) && same(r.ring(2), kWrongRgb));
    assert(hue(r.ring(4), kNotGivenRgb) && same(r.ring(6), colorRgb(Color::Green)));
    assert(same(r.key(Key::Right), scaleRgb(directionRgb(Key::Right), kLevelRight)));
    assert(same(r.key(Key::Up), Rgb{}));
    // Nobody's result alone counts for the answer review.
    assert(r.p[0].reviewCount() == 0);
    printf("  the result per person\n");
}

void takeBackLast() {
    Rig r;
    r.people(2);
    r.round(9, "choice");
    r.press(0, Key::Up);
    r.run(kSharePassMs);
    assert(r.p[0].person() == 2);
    // Person 1 pressed the wrong key: held, the centre key brings it back.
    r.p[0].onKey(Key::Enter, true, r.now, r.now);
    r.run(300);
    assert(r.p[0].backPerson() == 1);
    r.run(kReleaseHoldMs);
    r.p[0].onKey(Key::Enter, false, r.now, r.now);
    r.run(200);
    assert(r.p[0].person() == 1 && r.held(1) == kNoValue && r.held(2) == kNoValue);
    r.press(0, Key::Down);
    r.run(kSharePassMs);
    assert(r.held(1) == 3 && r.p[0].person() == 2);
    // Only the last one: a second hold right after takes nothing back.
    r.press(0, Key::Enter, kReleaseHoldMs + 100);
    assert(r.held(1) == kNoValue && r.p[0].person() == 1);
    r.press(0, Key::Enter, kReleaseHoldMs + 100);
    assert(r.p[0].person() == 1);
    // First press counts: nothing to take back.
    r.round(10, "choice", "open", ",\"firstOnly\":true");
    r.press(0, Key::Up);
    r.run(kSharePassMs);
    r.press(0, Key::Enter, kReleaseHoldMs + 100);
    assert(r.held(1) == 1 && r.p[0].person() == 2);
    printf("  the last answer comes back\n");
}

void lostFrames() {
    Rig r;
    r.people(2);
    r.round(11, "choice");
    r.deaf = true;
    r.press(0, Key::Up);
    r.run(kSharePassMs);
    r.press(0, Key::Left);
    r.run(kSharePassMs);
    assert(r.held(1) == kNoValue && r.held(2) == kNoValue);
    r.deaf = false;
    r.run(4000);
    assert(r.held(1) == 1 && r.held(2) == 4);
    assert(r.p[0].personConfirmed(1) && r.p[0].personConfirmed(2));
    printf("  lost reports of every person come again\n");
}

void votesRound() {
    Rig r;
    r.people(2);
    r.round(12, "votes", "open", ",\"votes\":3");
    r.press(0, Key::Up);
    r.press(0, Key::Up);
    r.run(kSharePassMs + 500);
    assert(r.p[0].person() == 1);  // one vote left
    r.press(0, Key::Right);
    assert(r.p[0].passing());
    r.run(kSharePassMs);
    assert(r.p[0].person() == 2 && r.p[0].votesGiven() == 0);
    // Two are enough: the big button passes on.
    r.press(0, Key::Left);
    r.press(0, Key::Buzz);
    r.run(500);
    uint8_t c[votes::kAnswers];
    assert(votes::decode(r.held(1), c) && c[0] == 2 && c[1] == 1);
    assert(votes::decode(r.held(2), c) && c[3] == 1 && c[0] == 0);
    printf("  votes per person\n");
}

void scale() {
    Rig r;
    r.people(2);
    // Without a confirm key the steps come to rest.
    r.round(13, "scale", "open", ",\"min\":1,\"max\":10");
    r.press(0, Key::Up);
    r.press(0, Key::Up);
    const uint8_t first = r.p[0].value();
    assert(first != kNoValue);
    r.run(kShareScaleMs - 1000);
    assert(r.p[0].person() == 1 && !r.p[0].passing());
    r.run(1000 + kSharePassMs + 400);
    assert(r.p[0].person() == 2 && r.p[0].value() == kNoValue && r.held(1) == first);
    r.press(0, Key::Down);
    const uint8_t second = r.p[0].value();
    r.press(0, Key::Buzz);  // done at once
    r.run(300);
    assert(r.held(2) == second && r.held(1) == first);
    // With one the centre key logs in and passes on.
    r.round(14, "scale", "open", ",\"min\":1,\"max\":10,\"confirm\":\"enter\"");
    assert(r.p[0].confirmEnter());
    r.press(0, Key::Up);
    r.run(kShareScaleMs + kSharePassMs);
    assert(r.p[0].person() == 1 && r.held(1) == kNoValue);  // it waits for the centre key
    r.press(0, Key::Enter);
    assert(r.p[0].passing());
    r.run(kSharePassMs);
    assert(r.p[0].person() == 2 && r.held(1) != kNoValue);
    printf("  a scale per person\n");
}

void anonymous() {
    Rig r;
    r.people(4);
    r.round(15, "choice", "open", ",\"anonymous\":true");
    r.port.out.clear();
    r.cues.clear();
    const Key keys[4] = {Key::Up, Key::Right, Key::Right, Key::Left};
    for (Key k : keys) {
        r.press(0, k);
        assert(same(r.ring((uint8_t)(2 * r.p[0].person() - 2)), Rgb{}));  // blinks once
        r.run(kShareBlinkMs);
        // White parts, no key in the answer's colour.
        assert(hue(r.ring(0), colorRgb(Color::White)));
        assert(same(r.key(k), Rgb{}));
        r.run(kSharePassMs);
    }
    r.press(1, Key::Up);
    assert(r.lines("\"ev\":\"value\"") == 0);
    assert(r.lines("\"ev\":\"answered\",\"round\":15,\"scope\":\"round\",\"count\":5") == 1);
    // Everyone is in: the big button brings nobody's answer back to the front.
    const uint8_t at = r.p[0].person();
    r.press(0, Key::Buzz);
    assert(r.p[0].person() == at && r.p[0].everyoneIn());
    for (sound::Cue c : r.cues) assert(c != sound::Cue::Lock && c != sound::Cue::Unlock);
    r.round(15, "choice", "closed", ",\"anonymous\":true,\"correct\":2");
    assert(r.lines("\"ev\":\"tally\",\"round\":15,\"scope\":\"round\",\"v\":2,\"count\":2") >= 1);
    // Enter shows no result: the answers belong to several people.
    r.press(0, Key::Enter);
    assert(!r.p[0].peeking(r.now));
    assert(same(r.ring(0), scaleRgb(kWarmWhiteRgb, kLevelFaint)));
    assert(r.lines("\"ev\":\"value\"") == 0);
    printf("  an anonymous round: sums only, all white\n");
}

void oneBuzzer() {
    // A race takes the buzzer as one.
    Rig r;
    r.people(3);
    r.round(16, "race");
    assert(!r.p[0].sharing());
    r.press(0, Key::Buzz);
    r.run(300);
    assert(r.held(1) != kNoValue && r.held(2) == kNoValue);
    printf("  every other round takes the buzzer as one\n");
}

void restarts() {
    Rig r;
    r.people(3);
    r.round(17, "choice");
    r.press(0, Key::Up);
    r.run(kSharePassMs);
    // The buzzer restarts in the middle of the session: its people are kept.
    assert(r.stored[0] == 3);
    r.begin(0, 1, 100);
    r.run(1000);
    r.cmd("{\"ns\":\"game\",\"cmd\":\"admit\",\"mac\":\"10:20:30:40:50:60\",\"n\":1}");
    r.run(6000);
    assert(r.p[0].state() == Participant::State::Member);
    assert(r.p[0].people() == 3 && r.bridge.device(1)->people == 3);
    r.p[0].onRawLage(Lage::Hochkant, r.now);
    r.round(18, "choice");
    r.press(0, Key::Down);
    r.run(kSharePassMs);
    r.press(0, Key::Left);
    r.run(kSharePassMs);
    assert(r.held(1) == 3 && r.held(2) == 4);
    printf("  a restarted buzzer keeps its people\n");
}

void off() {
    Rig r;
    r.people(3);
    r.round(19, "choice");
    r.press(0, Key::Up);
    r.run(kSharePassMs);
    r.press(0, Key::Up);
    r.run(300);
    r.share("off");
    r.run(300);
    assert(r.bridge.shareMode() == share::Mode::Off && r.bridge.nextNumber(2) == 0);
    assert(r.p[0].people() == 1 && !r.p[0].sharing());
    assert(r.p[0].value() == 1 && r.held(1) == 1);
    // On again at once, as after a restart of the gateway: the people are kept.
    r.share("on");
    r.run(1000);
    assert(r.p[0].people() == 3 && r.bridge.device(1)->people == 3);
    r.share("off");
    r.run(kShareForgetMs + kStatusPeriodMs + kStatusJitterMs);
    assert(r.stored[0] == 1 && r.bridge.device(1)->people == 0);
    // The console that connects again hears of the option, on or off.
    for (const char* mode : {"off", "on"}) {
        r.share(mode);
        r.port.out.clear();
        r.cmd("{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0,\"id\":\"h2\"}");
        r.run(100);
        char line[40];
        snprintf(line, sizeof(line), "\"ev\":\"share\",\"mode\":\"%s\"", mode);
        assert(r.lines(line) == 1);
    }
    r.cmd("{\"ns\":\"game\",\"cmd\":\"admit\",\"mac\":\"10:20:30:40:50:62\",\"n\":501}");
    assert(r.lines("\"field\":\"n\"") == 1);
    printf("  off: one player again\n");
}

}  // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    numbers();
    setPeople();
    choice();
    result();
    takeBackLast();
    lostFrames();
    votesRound();
    scale();
    anonymous();
    oneBuzzer();
    restarts();
    off();
    printf("shared_buzzer_test: ok\n");
    return 0;
}
