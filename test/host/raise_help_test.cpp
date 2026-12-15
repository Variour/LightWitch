// Host test: Melden (owner, 2026-12-15) and the help key (#603).
// - Melden is a race round with kState2Raise: the big button raises the
//   hand, the bridge echoes each raised hand's place in line, the centre key
//   held takes it down, a hand raised again goes to the end of the line;
//   `answering` calls a device on, its hand goes down, it raises none until
//   the turn moves on; the buzzer lights the ring yellow, the next in line
//   the column too, the called one green.
// - The help key: R1 marks at once, Up + Down held kHelpComboMs mark on
//   boards without R1, at most one mark per kHelpGapMs; the ring blinks
//   twice. A member sends the mark in its QuizStatus, the bridge passes
//   each running number on once (Listener::onHelp).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/raise_help_test.cpp -o /tmp/rht && /tmp/rht
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <deque>
#include <vector>

#include "../../src/fleet/HelpKey.h"
#include "../../src/game/Bridge.h"
#include "../../src/game/GameRender.h"

using namespace game;

namespace {

const uint16_t kSession = 9;
const uint8_t kChannel = 6;
const int kDevices = 3;

struct Frame {
    std::vector<uint8_t> d;
    bool fromBridge;
};

struct Heard : Bridge::Listener {
    std::vector<std::pair<uint16_t, uint8_t>> help;
    void onJoin(const Bridge::JoinInfo&) override {}
    void onAdmitted(const ReqId&, const uint8_t*, uint16_t) override {}
    void onAdmitTimeout(const ReqId&, const uint8_t*, uint16_t) override {}
    void onSessionEnded(const ReqId&) override {}
    void onTeacher(uint16_t, const uint8_t*, uint8_t, bool) override {}
    void onHelp(uint16_t n, const uint8_t*, uint8_t seq) override { help.push_back({n, seq}); }
};

// A bridge and kDevices members (numbers 1-3) on one lossless air.
struct Air {
    Bridge bridge;
    Heard heard;
    Participant dev[kDevices];
    uint8_t mac[kDevices][6];
    std::deque<Frame> q;
    uint32_t now = 1000;
    uint16_t round = 0;

    void begin() {
        Bridge::Io bio;
        bio.send = [this](const uint8_t* d, size_t len) {
            q.push_back({std::vector<uint8_t>(d, d + len), true});
        };
        bio.setChannel = [](uint8_t) {};
        bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        bridge.begin(bio, &heard);
        assert(bridge.session(kSession, kChannel, 0, /*login=*/false, now) == Bridge::Err::None);
        for (int i = 0; i < kDevices; i++) {
            uint8_t m[6] = {0x10, 0x20, 0x30, 0x40, 0x50, (uint8_t)(0x60 + i)};
            memcpy(mac[i], m, 6);
            Participant::Io io;
            io.send = [this](const uint8_t* d, size_t len) {
                q.push_back({std::vector<uint8_t>(d, d + len), false});
            };
            io.setChannel = [](uint8_t) {};
            io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
            io.restart = [] {};
            dev[i].begin(io, mac[i], (uint16_t)(i + 1), kSession, kChannel,
                         Participant::Naming::Named, now);
            QuizInviteMsg inv{};
            inv.h.type = kMsgQuizInvite;
            inv.h.proto = kProto;
            inv.session = kSession;
            inv.channel = kChannel;
            dev[i].onFrame((const uint8_t*)&inv, sizeof(inv), -40, now);
            QuizAdmitMsg a{};
            a.h.type = kMsgQuizAdmit;
            a.h.proto = kProto;
            a.session = kSession;
            memcpy(a.mac, mac[i], 6);
            a.number = (uint16_t)(i + 1);
            dev[i].onFrame((const uint8_t*)&a, sizeof(a), -40, now);
            assert(dev[i].state() == Participant::State::Member);
            dev[i].onRawLage(Lage::Hochkant, now);
        }
        run(kLageSettleMs + 100);
        // The bridge knows every device from its status.
        run(kStatusPeriodMs + kStatusJitterMs + 100);
        for (int i = 0; i < kDevices; i++) assert(bridge.device((uint16_t)(i + 1))->macKnown);
    }

    void run(uint32_t ms) {
        uint32_t end = now + ms;
        while ((int32_t)(now - end) < 0) {
            now += 5;
            bridge.tick(now);
            for (Participant& p : dev) p.tick(now);
            while (!q.empty()) {
                Frame f = q.front();
                q.pop_front();
                if (f.fromBridge) {
                    for (Participant& p : dev) p.onFrame(f.d.data(), f.d.size(), -40, now);
                } else {
                    bridge.onFrame(f.d.data(), f.d.size(), -40, now);
                }
            }
        }
    }

    void raiseRound() {
        Bridge::RoundCmd c;
        c.round = ++round;
        c.type = RoundType::Race;
        c.phase = Phase::Open;
        c.keyMask = 1u << (uint8_t)Key::Buzz;
        setKeyColor(c.keyColor, (uint8_t)Key::Buzz, (uint8_t)Color::White);
        c.raise = true;
        bool changed = false;
        assert(bridge.round(c, now, changed) == Bridge::Err::None);
        run(300);
        for (Participant& p : dev) assert(p.round().raise && p.round().id == round);
    }

    void press(int i, Key k) {
        dev[i].onKey(k, true, now, now);
        run(60);
        dev[i].onKey(k, false, now, now);
        run(300);
    }

    void hold(int i, Key k, uint32_t ms) {
        dev[i].onKey(k, true, now, now);
        run(ms);
        dev[i].onKey(k, false, now, now);
        run(300);
    }

    uint16_t place(int i) const { return bridge.raisePlace((uint16_t)(i + 1)); }
};

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

Rgb ringColour(const Participant& p, uint32_t now) {
    Rgb px[kLedCount];
    renderParticipant(p, now, px);
    return px[kZones.ring[0]];
}

Rgb columnColour(const Participant& p, uint32_t now) {
    Rgb px[kLedCount];
    renderParticipant(p, now, px);
    return px[kZones.columnLed(kZones.columnCount / 2, false)];
}

void raiseOrder() {
    Air a;
    a.begin();
    a.raiseRound();
    Rgb yellow = colorRgb(Color::Yellow);
    // Open, nobody raised: the ring glows faint yellow.
    assert(same(ringColour(a.dev[0], a.now), scaleRgb(yellow, kLevelDimmed)));

    a.press(1, Key::Buzz);
    a.press(0, Key::Buzz);
    a.press(2, Key::Buzz);
    assert(a.place(1) == 1 && a.place(0) == 2 && a.place(2) == 3);
    assert(a.dev[1].raisePlace() == 1 && a.dev[0].raisePlace() == 2 && a.dev[2].raisePlace() == 3);
    // Raised: ring yellow; the next in line also the column.
    assert(same(ringColour(a.dev[0], a.now), yellow));
    assert(!same(columnColour(a.dev[0], a.now), yellow));
    assert(same(columnColour(a.dev[1], a.now), yellow));

    // A second press changes nothing.
    a.press(0, Key::Buzz);
    assert(a.place(0) == 2);

    // The centre key held takes the hand down; the others move up.
    a.hold(1, Key::Enter, kReleaseHoldMs + 50);
    assert(a.dev[1].value() == kNoValue && a.place(1) == 0);
    assert(a.place(0) == 1 && a.place(2) == 2 && a.dev[0].raisePlace() == 1);

    // Raised again: to the end of the line.
    a.press(1, Key::Buzz);
    assert(a.place(1) == 3);

    // Called on: the hand goes down, ring and column green, the next one
    // moves up; a press while called raises nothing.
    assert(a.bridge.answering(1, 0, a.now) == Bridge::Err::None);
    a.run(300);
    assert(a.dev[0].calledMe() && a.dev[0].value() == kNoValue && a.place(0) == 0);
    Rgb green = colorRgb(Color::Green);
    assert(same(ringColour(a.dev[0], a.now), green) && same(columnColour(a.dev[0], a.now), green));
    assert(a.place(2) == 1 && a.place(1) == 2 && a.dev[2].raisePlace() == 1);
    a.press(0, Key::Buzz);
    assert(a.dev[0].value() == kNoValue && a.place(0) == 0);

    // The next one called: the first may raise again, at the end.
    assert(a.bridge.answering(3, 0, a.now) == Bridge::Err::None);
    a.run(300);
    assert(!a.dev[0].calledMe() && a.dev[2].calledMe() && a.place(1) == 1);
    a.press(0, Key::Buzz);
    assert(a.place(0) == 2);

    // The state line names Melden.
    assert(a.bridge.roundModel().raise);
}

void helpKey() {
    // R1: a mark at once, the ring blinks, at most one per kHelpGapMs.
    fleet::HelpKey h;
    h.begin(false);
    assert(h.seq() == 0 && h.report(0) == 0);
    assert(h.onKey(Key::R1, true, 1000));
    assert(h.onKey(Key::R1, false, 1100));
    assert(h.seq() == 1 && h.takeNew() && !h.takeNew());
    assert(h.blinkOn(1000) && !h.blinkOn(1000 + fleet::kHelpBlinkOnMs) &&
           h.blinkOn(1000 + fleet::kHelpBlinkOnMs + fleet::kHelpBlinkOffMs) &&
           !h.blinking(1000 + fleet::kHelpBlinkMs));
    assert(h.report(1000 + kHelpReportMs - 1) == 1 && h.report(1000 + kHelpReportMs) == 0);
    h.onKey(Key::R1, true, 5000);
    assert(h.seq() == 1 && !h.takeNew() && h.blinking(5000));
    h.onKey(Key::R1, true, 1000 + fleet::kHelpGapMs);
    assert(h.seq() == 2 && h.takeNew());
    // Up + Down are no help key on a board with R1.
    assert(!h.onKey(Key::Up, true, 20000) && !h.onKey(Key::Down, true, 20000));
    h.tick(20000 + fleet::kHelpComboMs);
    assert(h.seq() == 2);
    // A random start at boot; the running number skips 0.
    fleet::HelpKey w;
    w.begin(false, 255);
    assert(w.report(0) == 0);
    w.onKey(Key::R1, true, 1000);
    assert(w.seq() == 1 && w.report(1000) == 1);

    // Rev 1: Up + Down held kHelpComboMs, once until one goes up.
    fleet::HelpKey c;
    c.begin(true);
    c.onKey(Key::Up, true, 1000);
    c.onKey(Key::Down, true, 1100);
    c.tick(1100 + fleet::kHelpComboMs - 1);
    assert(c.seq() == 0 && c.hold(1100 + 500).needMs == fleet::kHelpComboMs);
    c.tick(1100 + fleet::kHelpComboMs);
    assert(c.seq() == 1 && c.hold(1100 + fleet::kHelpComboMs).needMs == 0);
    c.tick(1100 + 3 * fleet::kHelpComboMs);
    assert(c.seq() == 1);
    // Let go early: nothing.
    c.onKey(Key::Down, false, 20000);
    c.onKey(Key::Down, true, 20000);
    c.onKey(Key::Down, false, 20000 + 500);
    c.tick(20000 + fleet::kHelpComboMs);
    assert(c.seq() == 1);

    // In a session the mark goes out in the status, once to the listener.
    Air a;
    a.begin();
    a.dev[1].noteHelp(1, a.now);
    a.run(200);
    a.run(kHelpRepeats * kHelpRepeatMs + 100);
    assert(a.heard.help.size() == 1 && a.heard.help[0].first == 2 && a.heard.help[0].second == 1);
    // The regular status repeats it: no second report.
    a.run(kStatusPeriodMs + kStatusJitterMs);
    assert(a.heard.help.size() == 1);
    a.dev[1].noteHelp(2, a.now);
    a.run(200);
    assert(a.heard.help.size() == 2 && a.heard.help[1].second == 2);
}

}  // namespace

int main() {
    raiseOrder();
    helpKey();
    printf("raise_help_test: ok\n");
    return 0;
}
