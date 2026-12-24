// Host test: the resolution of a choice round on the device (owner,
// 2026-12-24; GameConfig.h "Choice rounds").
// - a wrong answer shows orange red alone for kCelebrateMs: the ring, the
//   whole column and the own key; every other LED is dark;
// - then the column goes dark and every right key lights steady green; the
//   own key and the ring stay orange red;
// - a right answer and the right keys show green, whatever their direction;
// - without an answer only the right keys and the violet ring show.
// Every answer against every right answer, in every orientation.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src test/host/choice_result_test.cpp
//   -lmbedcrypto -o /tmp/cr && /tmp/cr
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/game/GameRender.h"

using namespace game;

namespace {

const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x61};
const uint16_t kSession = 100;
const uint16_t kRound = 7;
const uint16_t kNumber = 4;
const uint16_t kDirs = (1u << (uint8_t)Key::Up) | (1u << (uint8_t)Key::Right) |
                       (1u << (uint8_t)Key::Down) | (1u << (uint8_t)Key::Left);

bool dark(Rgb c) { return c.r == 0 && c.g == 0 && c.b == 0; }
bool green(Rgb c) { return c.g > 0 && c.r == 0 && c.b == 0; }
// The orange red of a wrong answer at any level: red leads, a little green.
bool wrong(Rgb c) { return c.r > 0 && c.g * 4 <= c.r && c.b == 0; }
bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

struct Device {
    Participant p;
    uint32_t now = 1000;
    uint16_t seq = 0;
    Rgb px[kLedCount];

    explicit Device(Lage l) {
        Participant::Io io;
        io.send = [](const uint8_t*, size_t) {};
        io.setChannel = [](uint8_t) {};
        io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        io.restart = [] {};
        p.begin(io, kMac, 0, 0, 0, Participant::Naming::None, now);
        p.setCanJoin(true);
        QuizInviteMsg m{};
        m.h.type = kMsgQuizInvite;
        m.h.proto = kProto;
        m.session = kSession;
        m.channel = 6;
        m.color = room::kNone;
        p.onFrame((const uint8_t*)&m, sizeof(m), -40, now);
        p.onKey(Key::Buzz, true, now + 100, now + 100);
        p.onKey(Key::Buzz, false, now + 150, now + 150);
        QuizAdmitMsg a{};
        a.h.type = kMsgQuizAdmit;
        a.h.proto = kProto;
        a.session = kSession;
        memcpy(a.mac, kMac, 6);
        a.number = kNumber;
        p.onFrame((const uint8_t*)&a, sizeof(a), -40, now + 200);
        assert(p.state() == Participant::State::Member);
        now += 300;
        p.onRawLage(l, now);
        now += kLageSettleMs;
        p.tick(now);
        now += 10000;  // past the admitted ring and the change animation
        p.tick(now);
    }

    // rights: bit 0-3 = answers 1-4 are right.
    void state(Phase phase, uint8_t rights = 0) {
        QuizStateMsg m{};
        m.h.type = kMsgQuizState;
        m.h.proto = kProto;
        m.session = kSession;
        m.roundId = kRound;
        m.stateSeq = ++seq;
        m.roundType = (uint8_t)RoundType::Choice;
        m.phase = (uint8_t)phase;
        m.keyMask = kDirs;
        bool multi = false;
        m.correct = correctOfMask(rights, multi);
        if (multi) m.flags2 |= kState2Multi;
        m.hold = holdByte(Hold::Frei, 0);
        m.echoFirst = kNumber;
        m.echoCount = 1;
        m.echo[0] = p.value();
        p.onFrame((const uint8_t*)&m, stateFrameLen(m), -40, now);
        p.tick(now);
        assert(p.round().known && p.round().phase == phase);
    }

    void press(Key k) {
        p.onKey(k, true, now, now);
        p.onKey(k, false, now + 40, now + 40);
        now += kGlowMs + 50;  // past the glow of the press
        p.tick(now);
    }

    void draw(uint32_t at) { renderParticipant(p, at, px); }
    Rgb key(uint8_t a) const { return px[logicalLed(p.inputLage(), kAnswerKeys[a])]; }
};

const Lage kLagen[] = {Lage::Hochkant, Lage::Quer, Lage::QuerLinks};

// own: the answer 0-3, 4 = none; rights as in Device::state().
void check(Lage l, uint8_t own, uint8_t rights) {
    Device d(l);
    d.state(Phase::Open);
    if (own < 4) d.press(physicalKey(d.p.inputLage(), inputOf(kAnswerKeys[own])));
    assert(own < 4 ? d.p.value() == own + 1 : d.p.value() == kNoValue);
    d.state(Phase::Closed);
    d.now += 500;
    d.state(Phase::Closed, rights);
    const bool right = own < 4 && (rights & (1u << own));
    const uint32_t t0 = d.now;
    for (uint32_t t = 0; t < 2 * kWrongWaveMs; t += 20) {
        d.draw(t0 + t);
        const bool fresh = t < kCelebrateMs;
        for (uint8_t a = 0; a < 4; a++) {
            const Rgb c = d.key(a);
            if (a == own)
                assert(right ? green(c) : wrong(c));
            else if (rights & (1u << a) && !(own < 4 && !right && fresh))
                assert(same(c, scaleRgb(colorRgb(Color::Green), kLevelRight)));
            else
                assert(dark(c));
        }
        for (uint8_t i = 0; i < kZones.ringCount; i++) {
            const Rgb c = d.px[kZones.ring[i]];
            if (own == 4)
                assert(c.b > c.r && c.r > 0 && c.g == 0);
            else
                assert(right ? green(c) : wrong(c));
        }
        for (uint8_t n = 0; n < kZones.columnCount; n++) {
            const Rgb c = d.px[kZones.columnLed(n, false)];
            if (own < 4 && !right && fresh)
                assert(same(c, kWrongRgb));
            else if (!right || !fresh)
                assert(dark(c));
        }
    }
}

}  // namespace

int main() {
    unsigned n = 0;
    for (Lage l : kLagen)
        for (uint8_t own = 0; own <= 4; own++)
            for (uint8_t rights = 1; rights < 16; rights++, n++) check(l, own, rights);
    printf("choice_result_test: %u results show green for right and orange red for wrong\n", n);
    return 0;
}
