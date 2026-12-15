// Host test: the turn a round or pause asks for (LightWitch #575) and the
// glow of a key that does nothing (owner, 2026-11-14, "Aufglimmen").
// - hold auto takes a new orientation after kLageAutoSettleMs, the other
//   holds after kLageSettleMs;
// - a device in another known orientation shows a light running around the
//   ring, its keys and column stay dark; to flat the whole ring pulses;
// - met between rounds, Enter pulses until it is pressed;
// - a dark key pressed glows white at kLevelGlow for kGlowMs, the buzz key
//   on a dark ring lights the ring; a lit key keeps its colour.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/turn_glow_test.cpp -o /tmp/tgt && /tmp/tgt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/game/GameRender.h"

using namespace game;

namespace {

const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
const uint16_t kSession = 100;

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool dark(Rgb a) { return same(a, Rgb{}); }

// A member of session kSession as number 4, standing upright.
void member(Participant& p, uint32_t& now) {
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
    p.onFrame((const uint8_t*)&m, kInviteLenNoRoom, -40, now);
    p.onKey(Key::Buzz, true, now + 100, now + 100);
    p.onKey(Key::Buzz, false, now + 150, now + 150);
    QuizAdmitMsg a{};
    a.h.type = kMsgQuizAdmit;
    a.h.proto = kProto;
    a.session = kSession;
    memcpy(a.mac, kMac, 6);
    a.number = 4;
    p.onFrame((const uint8_t*)&a, sizeof(a), -40, now + 200);
    assert(p.state() == Participant::State::Member);
    now += 300;
    p.onRawLage(Lage::Hochkant, now);
    now += kLageSettleMs;
    p.tick(now);
    assert(p.lage() == Lage::Hochkant);
    now += 10000;  // past the admitted ring and the change animation
    p.tick(now);
}

void state(Participant& p, uint16_t id, uint16_t seq, RoundType type, Phase phase, Hold hold,
           uint32_t now) {
    QuizStateMsg m{};
    m.h.type = kMsgQuizState;
    m.h.proto = kProto;
    m.session = kSession;
    m.roundId = id;
    m.stateSeq = seq;
    m.roundType = (uint8_t)type;
    m.phase = (uint8_t)phase;
    if (type == RoundType::Choice)
        m.keyMask = (1u << (uint8_t)Key::Up) | (1u << (uint8_t)Key::Right) |
                    (1u << (uint8_t)Key::Down) | (1u << (uint8_t)Key::Left);
    m.hold = holdByte(hold, 0);
    p.onFrame((const uint8_t*)&m, stateFrameLen(m), -40, now);
    assert(p.round().known && p.round().id == id);
}

uint8_t litRing(const Rgb* px) {
    uint8_t n = 0;
    for (uint8_t i = 0; i < kZones.ringCount; i++)
        if (!dark(px[kZones.ring[i]])) n++;
    return n;
}

// The angle of the brightest ring LED at now (0 = top, clockwise).
uint16_t turnAngle(const Participant& p, uint32_t now) {
    Rgb px[kLedCount];
    renderParticipant(p, now, px);
    uint8_t best = 0;
    for (uint8_t i = 1; i < kZones.ringCount; i++) {
        const Rgb &c = px[kZones.ring[i]], &b = px[kZones.ring[best]];
        if (c.r + c.g + c.b > b.r + b.g + b.b) best = i;
    }
    return kZones.ringAngle[best];
}

bool keysDark(const Rgb* px) {
    for (Key k : {Key::Up, Key::Right, Key::Down, Key::Left, Key::Enter})
        if (!dark(px[kZones.keyLed(k)])) return false;
    return true;
}

bool columnDark(const Rgb* px) {
    for (uint8_t i = 0; i < kZones.columnCount; i++)
        if (!dark(px[kZones.columnLed(i, false)])) return false;
    return true;
}

// Hold auto: a new orientation after 1 s; hold free waits 2 s.
void settle() {
    for (Hold h : {Hold::Auto, Hold::Frei}) {
        Participant p;
        uint32_t now = 1000;
        member(p, now);
        state(p, 1, 1, RoundType::Idle, Phase::Closed, h, now);
        uint32_t need = h == Hold::Auto ? kLageAutoSettleMs : kLageSettleMs;
        p.onRawLage(Lage::Quer, now);
        p.tick(now + need - 1);
        assert(p.lage() == Lage::Hochkant);
        p.tick(now + need);
        assert(p.lage() == Lage::Quer);
    }
    static_assert(kLageAutoSettleMs == 1000 && kLageSettleMs == 2000, "owner's times");
    printf("  hold auto takes a new orientation after 1 s, the others after 2 s\n");
}

// An open round asks for quer, the device stands upright: keys and column
// dark, one light runs around the ring and comes round once per
// kLageOfferRunMs; to flat the whole ring pulses.
void locked() {
    Participant p;
    uint32_t now = 1000;
    member(p, now);
    state(p, 1, 1, RoundType::Choice, Phase::Open, Hold::Quer, now);
    assert(p.locked());
    Rgb px[kLedCount];
    uint8_t seen[kMaxRingLeds] = {};
    for (uint32_t t = 0; t < kLageOfferRunMs; t += kLageOfferRunMs / 16) {
        renderParticipant(p, now + t, px);
        assert(keysDark(px) && columnDark(px));
        assert(litRing(px) >= 1 && litRing(px) <= 2);
        for (uint8_t i = 0; i < kZones.ringCount; i++)
            if (!dark(px[kZones.ring[i]])) seen[i] = 1;
    }
    for (uint8_t i = 0; i < kZones.ringCount; i++) assert(seen[i]);
    // Clockwise from the top (hochkant to quer): a tenth of a round later the
    // brightest LED sits right of the top, between 0 and 90 degrees.
    uint32_t top = (now / kLageOfferRunMs + 1) * kLageOfferRunMs;  // the light at the top
    uint16_t on = turnAngle(p, top + kLageOfferRunMs / 10);
    assert(on > 0 && on < 90);
    // quer back to hochkant: counter-clockwise, between 270 and 360 degrees.
    state(p, 3, 3, RoundType::Idle, Phase::Closed, Hold::Frei, now);
    p.onRawLage(Lage::Quer, now);
    p.tick(now + kLageSettleMs);
    assert(p.lage() == Lage::Quer);
    state(p, 4, 4, RoundType::Choice, Phase::Open, Hold::Hochkant, now + kLageSettleMs);
    assert(p.locked());
    top = ((now + kLageSettleMs) / kLageOfferRunMs + 1) * kLageOfferRunMs;
    uint16_t back = turnAngle(p, top + kLageOfferRunMs / 10);
    assert(back > 270 && back < 360);

    state(p, 5, 5, RoundType::Choice, Phase::Open, Hold::Liegend, now + kLageSettleMs);
    assert(p.locked());
    renderParticipant(p, now + kLageSettleMs, px);
    assert(litRing(px) == kZones.ringCount);
    for (uint8_t i = 1; i < kZones.ringCount; i++)
        assert(same(px[kZones.ring[i]], px[kZones.ring[0]]));
    printf("  a locked device shows the turn on the ring, keys and column dark\n");
}

// Between rounds: the light runs too; once the device meets the request the
// ring glows green, then Enter pulses until it is pressed.
void confirm() {
    Participant p;
    uint32_t now = 1000;
    member(p, now);
    state(p, 1, 1, RoundType::Idle, Phase::Closed, Hold::Quer, now);
    p.tick(now);
    now += lageAnimMs(Lage::Hochkant, Lage::Quer);  // the mapping switched at once
    p.tick(now);
    assert(!p.locked() && p.lageRequested() && !p.lageFulfilled());
    Rgb px[kLedCount];
    renderParticipant(p, now, px);
    assert(litRing(px) >= 1);
    assert(!p.turnConfirmShown());

    p.onRawLage(Lage::Quer, now);
    now += kLageSettleMs;
    p.tick(now);
    assert(p.lageFulfilled() && p.turnConfirmShown());
    now += kLageFulfilledShowMs + kLageOfferRunMs;  // past the green ring and the animation
    p.tick(now);
    bool lit = false;
    for (uint32_t t = 0; t < kPulsePeriodMs; t += kPulsePeriodMs / 8) {
        renderParticipant(p, now + t, px);
        if (!dark(px[kZones.keyLed(Key::Enter)])) lit = true;
    }
    assert(lit);
    p.onKey(Key::Enter, true, now, now);
    p.onKey(Key::Enter, false, now + 50, now + 50);
    assert(!p.turnConfirmShown());

    // A real round ends the wait as well.
    Participant q;
    now = 1000;
    member(q, now);
    state(q, 1, 1, RoundType::Idle, Phase::Closed, Hold::Quer, now);
    q.tick(now);
    q.onRawLage(Lage::Quer, now);
    now += kLageSettleMs;
    q.tick(now);
    assert(q.turnConfirmShown());
    state(q, 2, 2, RoundType::Choice, Phase::Announced, Hold::Quer, now);
    state(q, 3, 3, RoundType::Idle, Phase::Closed, Hold::Quer, now);
    assert(!q.turnConfirmShown());
    printf("  met between rounds, Enter pulses until it is pressed\n");
}

// A dark key glows, a lit key keeps its colour, the buzz key lights a dark
// ring; after kGlowMs all is dark again.
void glow() {
    Participant p;
    uint32_t now = 1000;
    member(p, now);
    state(p, 1, 1, RoundType::Idle, Phase::Closed, Hold::Frei, now);
    Rgb px[kLedCount];
    Rgb g = scaleRgb(colorRgb(Color::White), kLevelGlow);
    renderParticipant(p, now, px);
    assert(dark(px[kZones.keyLed(Key::Up)]) && litRing(px) == 0);

    p.onKey(Key::Up, true, now, now);
    renderParticipant(p, now + kGlowMs - 1, px);
    assert(same(px[kZones.keyLed(Key::Up)], g));
    p.onKey(Key::Up, false, now + 20, now + 20);
    renderParticipant(p, now + kGlowMs, px);
    assert(dark(px[kZones.keyLed(Key::Up)]));

    now += 1000;
    p.onKey(Key::Buzz, true, now, now);
    renderParticipant(p, now + 10, px);
    for (uint8_t i = 0; i < kZones.ringCount; i++) assert(same(px[kZones.ring[i]], g));
    p.onKey(Key::Buzz, false, now + 20, now + 20);

    // An open choice round: the answer keys glow kLevelFree white and stay so.
    now += 1000;
    state(p, 2, 2, RoundType::Choice, Phase::Open, Hold::Frei, now);
    p.tick(now);
    renderParticipant(p, now, px);
    Rgb before = px[kZones.keyLed(Key::Left)];
    assert(!dark(before));
    p.onKey(Key::Left, true, now, now);
    renderParticipant(p, now + 10, px);
    assert(!same(px[kZones.keyLed(Key::Left)], g));
    printf("  a dark key glows for %u ms, a lit key keeps its colour\n", (unsigned)kGlowMs);
}

}  // namespace

int main() {
    printf("turn_glow_test\n");
    settle();
    locked();
    confirm();
    glow();
    printf("ok\n");
    return 0;
}
