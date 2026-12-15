// Host test: a scene round of presses (owner, 2026-12-15, Video begleiten).
// The link's move rule `log` with display rules: the device shows the state
// `chosen` for kPressShownMs after each own press, then `open` again; a new
// press starts the time again; a closed round shows `closed`.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/press_shown_test.cpp -o /tmp/pst && /tmp/pst
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/game/GameRender.h"

using namespace game;

namespace {

const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x61};
const uint16_t kSession = 100;
const uint16_t kRound = 7;

// The open look, the press look and the closed look of the scene.
const Rgb kOpen{0x33, 0x33, 0x33};
const Rgb kChosen{0xff, 0xff, 0xff};
const Rgb kClosed{0x00, 0x00, 0xff};

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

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
    now += 10000;  // past the admitted ring and the change animation
    p.tick(now);
}

// The move round with only the big button, as a scene action round on the
// buzz key gives it (tools/buzzer-bridge scene.js: type move, rule log).
void moveRound(Participant& p, uint16_t seq, Phase phase, uint32_t now) {
    QuizStateMsg m{};
    m.h.type = kMsgQuizState;
    m.h.proto = kProto;
    m.session = kSession;
    m.roundId = kRound;
    m.stateSeq = seq;
    m.roundType = (uint8_t)RoundType::Move;
    m.phase = (uint8_t)phase;
    m.keyMask = 1u << (uint8_t)Key::Buzz;
    m.hold = holdByte(Hold::Frei, 0);
    p.onFrame((const uint8_t*)&m, stateFrameLen(m), -40, now);
    assert(p.round().known && p.round().id == kRound);
}

ShowLayer ringFill(Rgb c) {
    ShowLayer l{};
    l.zone = (uint8_t)ShowZone::Ring;
    l.pattern = (uint8_t)ShowPattern::Fill;
    l.ink = (uint8_t)ShowInk::Rgb;
    l.rgb[0] = c.r;
    l.rgb[1] = c.g;
    l.rgb[2] = c.b;
    return l;
}

// The display rules: open, chosen and closed each fill the ring.
void show(Participant& p, uint32_t now) {
    QuizShowMsg m{};
    m.h.type = kMsgQuizShow;
    m.h.proto = kProto;
    m.session = kSession;
    m.roundId = kRound;
    m.count[(uint8_t)ShowState::Open] = 1;
    m.count[(uint8_t)ShowState::Chosen] = 1;
    m.count[(uint8_t)ShowState::Closed] = 1;
    // Layers in state order: open, chosen, closed.
    m.layers[0] = ringFill(kOpen);
    m.layers[1] = ringFill(kChosen);
    m.layers[2] = ringFill(kClosed);
    p.onFrame((const uint8_t*)&m, sizeof(m), -40, now);
}

// The colour the scene drew on the ring (the top place), before the
// session's brightness.
Rgb ringAt(const Participant& p, uint32_t now) {
    uint8_t count = 0;
    const ShowLayer* l = p.showLayers(count, now);
    assert(l && count == 1);
    return Rgb{l[0].rgb[0], l[0].rgb[1], l[0].rgb[2]};
}

void press(Participant& p, uint32_t now) {
    p.onKey(Key::Buzz, true, now, now);
    p.onKey(Key::Buzz, false, now + 40, now + 40);
}

void pressShown() {
    Participant p;
    uint32_t now = 1000;
    member(p, now);
    moveRound(p, 1, Phase::Open, now);
    show(p, now);
    assert(p.showState(now) == ShowState::Open);
    assert(same(ringAt(p, now), kOpen));

    press(p, now);
    assert(p.showState(now) == ShowState::Chosen);
    assert(same(ringAt(p, now + kPressShownMs - 1), kChosen));
    assert(p.showState(now + kPressShownMs) == ShowState::Open);
    printf("  a press shows chosen for %u ms, then open\n", (unsigned)kPressShownMs);

    // A second press starts the time again.
    uint32_t again = now + kPressShownMs / 2;
    press(p, again);
    assert(p.showState(now + kPressShownMs) == ShowState::Chosen);
    assert(p.showState(again + kPressShownMs) == ShowState::Open);
    printf("  every press starts the time again\n");

    // The whole device draws the scene: the ring in the press look.
    Rgb px[kLedCount];
    renderParticipant(p, again + 10, px);
    Rgb top = px[kZones.ring[0]];
    assert(top.r == top.g && top.g == top.b && top.r > 0);
    renderParticipant(p, again + kPressShownMs, px);
    Rgb calm = px[kZones.ring[0]];
    assert(calm.r < top.r);
    printf("  the ring lights brighter while a press shows\n");

    // Closed: the round takes no more presses and shows closed.
    moveRound(p, 2, Phase::Closed, again + 100);
    show(p, again + 100);
    assert(p.showState(again + 100) == ShowState::Closed);
    assert(same(ringAt(p, again + 100), kClosed));
    printf("  a closed round shows closed\n");
}

}  // namespace

int main() {
    printf("press_shown_test\n");
    pressShown();
    printf("ok\n");
    return 0;
}
