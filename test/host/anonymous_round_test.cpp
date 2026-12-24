// Host test: anonymous rounds on the device (owner, 2026-12-21; GameConfig.h
// "Anonymous round") on rev 2; anonymous_round_rev1_test.cpp runs the same
// checks on rev 1. The device shows that an answer is in, not which one:
// - choice: with an answer every LED looks the same for each of the answers,
//   before the bridge confirms it, after it, closed and resolved; the ring
//   and the centre key are white, the answer keys dark; Enter shows the
//   result for kPeekMs;
// - votes: every spread of the same number of votes looks the same;
// - scale: the value stands on the column in white for kAnonValueMs after a
//   press, with a confirm key until it is logged in, then no longer;
// - rainbow: resolved, the right step only, until Enter;
// - scenes: $choice is white, a bar of $value follows the scale's rule;
// - a round that is not anonymous keeps its colours.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src test/host/anonymous_round_test.cpp
//   -lmbedcrypto -o /tmp/ar && /tmp/ar
#ifndef BUZZERBOARD_REV
#define BUZZERBOARD_REV 2
#endif

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/game/GameRender.h"

using namespace game;

namespace {

const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x63};
const uint16_t kSession = 100;
const uint16_t kNumber = 4;
const uint16_t kRound = 7;
constexpr uint16_t bit(Key k) { return (uint16_t)(1u << (uint8_t)k); }
const uint16_t kDirs = bit(Key::Up) | bit(Key::Right) | bit(Key::Down) | bit(Key::Left);
const uint16_t kUpDown = bit(Key::Up) | bit(Key::Down);

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool dark(Rgb a) { return same(a, Rgb{}); }
bool white(Rgb a) { return !dark(a) && a.r == a.g && a.g == a.b; }

struct Frame {
    Rgb px[kLedCount] = {};
    Rgb key(Key k) const { return px[logicalLed(Lage::Hochkant, k)]; }
    Rgb column(uint8_t n) const { return px[kZones.columnLed(n, false)]; }
    Rgb ring(uint8_t i) const { return px[kZones.ring[i]]; }
};
bool same(const Frame& a, const Frame& b) {
    for (uint16_t i = 0; i < kLedCount; i++)
        if (!same(a.px[i], b.px[i])) return false;
    return true;
}

// One member, number kNumber, upright, and the state frames of one round.
struct Device {
    Participant p;
    uint32_t now = 1000;
    uint16_t seq = 0;
    RoundType type = RoundType::Choice;
    uint16_t keys = kDirs;
    uint8_t flags = kStateAnonymous;
    uint8_t min = 0, max = 0, look = 0;

    Device() {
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
        p.onRawLage(Lage::Hochkant, now);
        now += kLageSettleMs;
        p.tick(now);
        now += 10000;  // past the admitted ring and the change animation
        p.tick(now);
    }

    void state(Phase phase, uint8_t echo = kNoValue, uint8_t correct = 0) {
        QuizStateMsg m{};
        m.h.type = kMsgQuizState;
        m.h.proto = kProto;
        m.h.flags = flags;
        m.session = kSession;
        m.roundId = kRound;
        m.stateSeq = ++seq;
        m.roundType = (uint8_t)type;
        m.phase = (uint8_t)phase;
        m.keyMask = keys;
        m.scaleMin = min;
        m.scaleMax = max;
        m.scaleLook = look;
        m.correct = correct;
        m.hold = holdByte(Hold::Frei, 0);
        m.echoFirst = kNumber;
        m.echoCount = 1;
        m.echo[0] = echo;
        p.onFrame((const uint8_t*)&m, stateFrameLen(m), -40, now);
        p.tick(now);
        assert(p.round().known && p.round().phase == phase);
        assert(p.round().anonymous == ((flags & kStateAnonymous) != 0));
    }

    // At a fixed time after the last frame, so two devices compare.
    void press(Key k) {
        p.onKey(k, true, now, now);
        p.onKey(k, false, now + 40, now + 40);
        p.tick(now + 40);
        now += kGlowMs + 50;  // past the glow of the press
        p.tick(now);
    }

    void later(uint32_t ms) {
        now += ms;
        state(p.round().phase, p.confirmed() ? p.value() : kNoValue, p.round().correct);
    }

    Frame draw() const {
        Frame f;
        renderParticipant(p, now, f.px);
        return f;
    }
};

void ringWhite(const Frame& f) {
    for (uint8_t i = 0; i < kZones.ringCount; i++) assert(white(f.ring(i)));
}

void choice() {
    Frame first[4];
    for (uint8_t a = 0; a < 4; a++) {
        Device d;
        d.state(Phase::Open);
        // Without an answer the keys show their colours as in every round.
        for (Key k : kAnswerKeys) assert(!dark(d.draw().key(k)));
        d.press(kAnswerKeys[a]);
        assert(d.p.value() == a + 1);
        Frame f[4];
        f[0] = d.draw();
        d.state(Phase::Open, d.p.value());
        assert(d.p.confirmed());
        f[1] = d.draw();
        d.state(Phase::Closed, d.p.value());
        f[2] = d.draw();
        d.state(Phase::Closed, d.p.value(), 2);
        f[3] = d.draw();
        for (uint8_t s = 0; s < 4; s++) {
            if (a == 0) first[s] = f[s];
            assert(same(f[s], first[s]));
            for (Key k : kAnswerKeys) assert(dark(f[s].key(k)));
            assert(white(f[s].key(Key::Enter)));
        }
        ringWhite(f[0]);
        ringWhite(f[1]);
        // Enter shows the own result, the right key after kCelebrateMs, then it
        // is gone again.
        d.press(Key::Enter);
        assert(!dark(d.draw().key(kAnswerKeys[a])));
        d.later(kCelebrateMs);
        assert(!dark(d.draw().key(kAnswerKeys[a])) && !dark(d.draw().key(kAnswerKeys[1])));
        d.later(kPeekMs - kCelebrateMs);
        for (Key k : kAnswerKeys) assert(dark(d.draw().key(k)));
    }
    // No answer: the resolved round looks as with one, the open one invites.
    Device none;
    none.state(Phase::Open);
    assert(!same(none.draw(), first[1]));
    printf("  choice: every answer looks the same, white, until Enter shows the result\n");
}

void visibleChoice() {
    Device d;
    d.flags = 0;
    d.state(Phase::Open);
    d.press(Key::Right);
    d.state(Phase::Open, d.p.value());
    Rgb own = scaleRgb(directionRgb(Key::Right), kLevelGiven);
    assert(same(d.draw().key(Key::Right), own) && same(d.draw().ring(0), own));
    d.state(Phase::Closed, d.p.value());
    assert(same(d.draw().key(Key::Right), scaleRgb(directionRgb(Key::Right), kLevelDimmed)));
    printf("  a round that is not anonymous keeps its colours\n");
}

void votesRound() {
    const Key spreads[3][2] = {{Key::Up, Key::Up}, {Key::Left, Key::Right}, {Key::Down, Key::Left}};
    Frame first[4];
    for (uint8_t s = 0; s < 3; s++) {
        Device d;
        d.type = RoundType::Votes;
        d.max = 3;
        d.state(Phase::Open);
        for (Key k : spreads[s]) d.press(k);
        assert(d.p.votesGiven() == 2);
        Frame f[4];
        f[0] = d.draw();
        d.state(Phase::Open, d.p.value());
        f[1] = d.draw();
        for (Key k : kAnswerKeys) assert(!dark(f[1].key(k)));
        d.press(Key::Up);
        d.state(Phase::Open, d.p.value());
        f[2] = d.draw();
        for (Key k : kAnswerKeys) assert(dark(f[2].key(k)));
        d.state(Phase::Closed, d.p.value());
        f[3] = d.draw();
        for (uint8_t i = 0; i < 4; i++) {
            if (s == 0) first[i] = f[i];
            assert(same(f[i], first[i]));
        }
    }
    printf("  votes: spreads of the same number of votes look the same\n");
}

// The column LEDs of a frame that light brighter than the dark scale.
uint8_t lit(const Device& d, const Frame& f) {
    uint8_t n = 0, steps = (uint8_t)(d.max - d.min + 1);
    for (uint8_t i = 0; i < kZones.columnCount; i++) {
        Rgb base = scaleRgb(d.p.scaleColor(scaleValueAt(steps, d.min == 0, i)), kLevelScale);
        if (same(f.column(i), base)) continue;
        assert(white(f.column(i)));
        n++;
    }
    return n;
}

void scale() {
    Frame first;
    for (uint8_t look : {(uint8_t)0, kScaleMark})
        for (uint8_t n = 1; n <= 4; n++) {
            Device d;
            d.type = RoundType::Scale;
            d.keys = kUpDown;
            d.min = 1;
            d.max = 10;
            d.look = look;
            d.state(Phase::Open);
            for (uint8_t i = 0; i < n; i++) d.press(Key::Up);
            d.state(Phase::Open, d.p.value());
            assert(lit(d, d.draw()) > 0);  // while the player sets it
            ringWhite(d.draw());
            d.now = 60000;
            d.later(0);
            Frame f = d.draw();
            if (look == 0 && n == 1) first = f;
            assert(lit(d, f) == 0 && same(f, first));
            // The next press shows it again; closing hides it at once.
            uint8_t before = d.p.value();
            d.press(Key::Up);
            assert(d.p.value() == before + 1 && lit(d, d.draw()) > 0);
            d.state(Phase::Closed, d.p.value());
            assert(lit(d, d.draw()) == 0);
        }
    printf("  scale: the value in white while it is set, then only the white ring\n");
}

void rainbow() {
    Frame first;
    for (uint8_t n : {1, 3, 6}) {
        Device d;
        d.type = RoundType::Scale;
        d.flags = kStateAnonymous | kStateRainbow;
        d.keys = kUpDown;
        d.min = 1;
        d.max = kRainbowSteps;
        d.look = kScaleMark;
        d.state(Phase::Open);
        for (uint8_t i = 0; i < n; i++) d.press(Key::Up);
        uint8_t own = d.p.value();
        d.state(Phase::Open, own);
        assert(lit(d, d.draw()) > 0);
        d.now = 60000;
        d.later(0);
        assert(lit(d, d.draw()) == 0);
        ringWhite(d.draw());
        // Resolved with a step nobody has: the same for every value.
        d.state(Phase::Closed, own, kRainbowSteps);
        Frame f = d.draw();
        if (n == 1) first = f;
        assert(same(f, first));
        d.press(Key::Enter);
        ColumnSpan g = scaleGroup(kRainbowSteps, false, (uint8_t)(own - 1));
        assert(own + 1 < kRainbowSteps && same(d.draw().column(g.first), kWrongRgb));
        d.later(kPeekMs);
        assert(!same(d.draw().column(g.first), kWrongRgb));
    }
    printf("  rainbow: resolved, the right step only, until Enter shows the result\n");
}

ShowLayer layer(ShowZone z, ShowPattern pat, ShowInk ink, uint8_t level = 0) {
    ShowLayer l{};
    l.zone = (uint8_t)z;
    l.pattern = (uint8_t)pat;
    l.ink = (uint8_t)ink;
    if (ink == ShowInk::Rgb) l.rgb[0] = l.rgb[1] = l.rgb[2] = 255;
    l.level = level;
    return l;
}

void scenes() {
    for (Key k : {Key::Up, Key::Left}) {
        Device d;
        d.state(Phase::Open);
        d.press(k);
        d.state(Phase::Open, d.p.value());
        Rgb px[kLedCount] = {};
        ShowLayer l = layer(ShowZone::Ring, ShowPattern::Fill, ShowInk::Choice);
        renderLayer(d.p, l, true, d.now, px);
        for (uint8_t i = 0; i < kZones.ringCount; i++) assert(white(px[kZones.ring[i]]));
    }
    Device d;
    d.type = RoundType::Scale;
    d.keys = kUpDown;
    d.min = 1;
    d.max = 10;
    d.state(Phase::Open);
    d.press(Key::Up);
    ShowLayer bar = layer(ShowZone::Column, ShowPattern::Bar, ShowInk::Rgb, kShowOwnValue);
    Rgb px[kLedCount] = {};
    renderLayer(d.p, bar, true, d.now, px);
    assert(white(px[kZones.columnLed(0, false)]));
    Rgb after[kLedCount] = {};
    renderLayer(d.p, bar, true, d.now + kAnonValueMs, after);
    assert(dark(after[kZones.columnLed(0, false)]));
    printf("  scenes: $choice white, a bar of $value only while the value is set\n");
}

}  // namespace

int main() {
    printf("anonymous_round_test (rev %d)\n", BUZZERBOARD_REV);
    choice();
    visibleChoice();
    votesRound();
    scale();
    rainbow();
    scenes();
    printf("anonymous_round_test: ok\n");
    return 0;
}
