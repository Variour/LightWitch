// Host test: the Farbkarussell of an open choice round (owner, 2026-12-15;
// GameConfig.h kCarousel*) on rev 2, the centre key's three LEDs.
// choice_carousel_rev1_test.cpp runs the same checks on rev 1's one LED.
// - the centre cycles through the colours of the round's answer keys in
//   answer order, one per step, fading from the colour before;
// - its LEDs stay between the base and the peak level, a light runs around
//   them clockwise from the top once per step (rev 1: one pulse per step);
// - the answer key whose colour the centre shows glows up, the others stay
//   at kLevelFree;
// - an answer: the centre shows its colour steadily, turning white while
//   held toward the release;
// - no Farbkarussell before the start or when the centre key is an answer;
// - a press of the centre glows; a status dot with a warning keeps it.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src test/host/choice_carousel_test.cpp -lmbedcrypto -o /tmp/cc && /tmp/cc
#ifndef BUZZERBOARD_REV
#define BUZZERBOARD_REV 2
#endif

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/game/GameRender.h"

using namespace game;

namespace {

const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x61};
const uint16_t kSession = 100;
const uint16_t kDirs = (1u << (uint8_t)Key::Up) | (1u << (uint8_t)Key::Right) |
                       (1u << (uint8_t)Key::Down) | (1u << (uint8_t)Key::Left);

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool dark(Rgb a) { return same(a, Rgb{}); }
int sum(Rgb a) { return a.r + a.g + a.b; }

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

// An open choice round with the keys of mask, opened offsetMs before now
// (negative: it opens in -offsetMs).
void choice(Participant& p, uint16_t id, uint16_t mask, uint32_t now, int32_t offsetMs = 0) {
    QuizStateMsg m{};
    m.h.type = kMsgQuizState;
    m.h.proto = kProto;
    m.session = kSession;
    m.roundId = id;
    m.stateSeq = id;
    m.roundType = (uint8_t)RoundType::Choice;
    m.phase = (uint8_t)Phase::Open;
    m.keyMask = mask;
    m.openOffsetMs = offsetMs;
    m.hold = holdByte(Hold::Frei, 0);
    p.onFrame((const uint8_t*)&m, stateFrameLen(m), -40, now);
    p.tick(now);
    assert(p.round().known && p.round().id == id && p.round().phase == Phase::Open);
}

// A fresh member in an open choice round with mask, opened at the returned
// time.
uint32_t opened(Participant& p, uint16_t mask) {
    uint32_t now = 1000;
    member(p, now);
    choice(p, 1, mask, now);
    return now;
}

// The gateway repeats the round's state at now (the round's start stays),
// then the frame at now.
void show(Participant& p, uint16_t mask, uint32_t now, Rgb* px) {
    choice(p, 1, mask, now);
    renderParticipant(p, now, px);
}

// The colour the centre shows: its brightest LED's, scaled back to full.
bool hue(Rgb c, Rgb dir) {
    // c is dir scaled by one level: the channels keep dir's proportions.
    long cr = c.r, cg = c.g, cb = c.b;
    long top = dir.r > dir.g ? (dir.r > dir.b ? dir.r : dir.b) : (dir.g > dir.b ? dir.g : dir.b);
    long ctop = dir.r == top ? cr : dir.g == top ? cg : cb;
    if (ctop == 0) return false;
    auto near = [&](long cv, long dv) { return labs(cv * top - dv * ctop) <= top * 2; };
    return near(cr, dir.r) && near(cg, dir.g) && near(cb, dir.b);
}

void zones() {
#if BUZZERBOARD_REV >= 2
    assert(kZones.centreCount == 3);
    // LED33 above, LED32 (the window, status dot) right, LED34 below.
    assert(kZones.centre[0] == 32 && kZones.centre[1] == 31 && kZones.centre[2] == 33);
    assert(kZones.centre[1] == kZones.dot && kZones.centre[2] == kZones.twin);
#else
    assert(kZones.centreCount == 1 && kZones.centre[0] == kZones.keyLed(Key::Enter));
#endif
    printf("  %u centre LEDs, clockwise from the top\n", (unsigned)kZones.centreCount);
}

// The colours run in answer order, one per step, fading from the one before.
void colours() {
    Participant p;
    uint32_t t0 = opened(p, kDirs);
    Rgb px[kLedCount];
    const Key order[4] = {Key::Up, Key::Right, Key::Down, Key::Left};
    for (uint32_t s = 0; s < 6; s++) {
        uint32_t at = t0 + s * kCarouselStepMs + kCarouselFadeMs + 50;
        show(p, kDirs, at, px);
        Rgb want = directionRgb(order[s % 4]);
        for (uint8_t i = 0; i < kZones.centreCount; i++) assert(hue(px[kZones.centre[i]], want));
    }
    // Halfway through the fade from Left (yellow) to Up (green): both in it.
    uint32_t mid = t0 + 4 * kCarouselStepMs + kCarouselFadeMs / 2;
    show(p, kDirs, mid, px);
    Rgb c = px[kZones.centre[0]];
    assert(c.r > 0 && c.g > 0 && c.b == 0 && c.g > c.r);

    // Up and Down only: green, red, green.
    Participant q;
    uint32_t u0 = opened(q, (1u << (uint8_t)Key::Up) | (1u << (uint8_t)Key::Down));
    const Key two[3] = {Key::Up, Key::Down, Key::Up};
    for (uint32_t s = 0; s < 3; s++) {
        renderParticipant(q, u0 + s * kCarouselStepMs + kCarouselFadeMs + 50, px);
        assert(hue(px[kZones.centre[0]], directionRgb(two[s])));
    }
    printf("  the centre shows the answer colours in answer order, %u ms each\n",
           (unsigned)kCarouselStepMs);
}

// Base to peak, a light once around per step (rev 1: one pulse per step).
void wave() {
    Participant p;
    uint32_t t0 = opened(p, kDirs);
    Rgb px[kLedCount];
    uint32_t s1 = t0 + 2 * kCarouselStepMs;  // the step of Down (red)
    Rgb dir = directionRgb(Key::Down);
    Rgb base = scaleRgb(dir, kLevelCarouselBase), peak = scaleRgb(dir, kLevelCarouselPeak);
    for (uint32_t in = kCarouselFadeMs; in < kCarouselStepMs; in += 37) {
        show(p, kDirs, s1 + in, px);
        for (uint8_t i = 0; i < kZones.centreCount; i++) {
            int v = sum(px[kZones.centre[i]]);
            assert(v >= sum(base) - 1 && v <= sum(peak) + 1);
        }
    }
#if BUZZERBOARD_REV >= 2
    // Clockwise from the top: each LED is the brightest in its third of the step.
    for (uint8_t i = 0; i < 3; i++) {
        uint32_t at = s1 + i * kCarouselStepMs / 3 + 20;
        if (at - s1 < kCarouselFadeMs) at = s1 + kCarouselStepMs + i * kCarouselStepMs / 3 + 20;
        show(p, kDirs, at, px);
        for (uint8_t j = 0; j < 3; j++)
            if (j != i) assert(sum(px[kZones.centre[i]]) > sum(px[kZones.centre[j]]));
    }
    // Right on an LED: it at the peak, the other two at the base.
    show(p, kDirs, s1 + 2 * kCarouselStepMs / 3 + 1, px);
    assert(sum(px[kZones.centre[2]]) >= sum(peak) - 2);
    assert(sum(px[kZones.centre[0]]) <= sum(base) + 2);
#else
    show(p, kDirs, s1 + kCarouselStepMs / 2, px);
    assert(same(px[kZones.centre[0]], peak));
    show(p, kDirs, s1 + kCarouselStepMs, px);  // next step starts at the base
    assert(sum(px[kZones.centre[0]]) <= sum(scaleRgb(directionRgb(Key::Down), kLevelCarouselBase)));
#endif
    printf("  the centre holds %u and rises to %u in a light once around per step\n",
           (unsigned)kLevelCarouselBase, (unsigned)kLevelCarouselPeak);
}

// The answer key whose colour the centre shows glows up, the others stay.
void keys() {
    Participant p;
    uint32_t t0 = opened(p, kDirs);
    Rgb px[kLedCount];
    renderParticipant(p, t0 + kCarouselStepMs + kCarouselStepMs / 2, px);  // blue, mid-step
    assert(same(px[kZones.keyLed(Key::Right)],
                scaleRgb(directionRgb(Key::Right), kLevelCarouselKey)));
    for (Key k : {Key::Up, Key::Down, Key::Left})
        assert(same(px[kZones.keyLed(k)], freeAnswerRgb(k)));
    renderParticipant(p, t0 + kCarouselStepMs, px);  // start of the step: still kLevelFree
    assert(same(px[kZones.keyLed(Key::Right)], freeAnswerRgb(Key::Right)));
    printf("  the answer key of the centre's colour glows up to %u\n",
           (unsigned)kLevelCarouselKey);
}

// An answer: the centre in its colour, steady; held toward the release it
// turns white and brightens.
void answer() {
    Participant p;
    uint32_t t0 = opened(p, kDirs);
    uint32_t now = t0 + 2500;
    p.onKey(Key::Right, true, now, now);
    p.onKey(Key::Right, false, now + 40, now + 40);
    p.tick(now + 40);
    assert(p.value() == 2);
    Rgb own = scaleRgb(directionRgb(Key::Right), kLevelCarouselPeak);
    Rgb px[kLedCount];
    for (uint32_t t = 50; t < 3000; t += 333) {
        show(p, kDirs, now + t, px);
        for (uint8_t i = 0; i < kZones.centreCount; i++) assert(same(px[kZones.centre[i]], own));
        for (Key k : {Key::Up, Key::Down, Key::Left}) assert(dark(px[kZones.keyLed(k)]));
    }
    now += 3000;
    p.onKey(Key::Enter, true, now, now);
    show(p, kDirs, now + kReleaseHoldMs / 2, px);
    Rgb half = blendRgb(own, colorRgb(Color::White),
                        (uint8_t)(255u * (kReleaseHoldMs / 2) / kReleaseHoldMs));
    for (uint8_t i = 0; i < kZones.centreCount; i++) assert(same(px[kZones.centre[i]], half));
    printf("  an answer: the centre steady in its colour, white toward the release\n");
}

// Off before the start and when the centre key is an answer itself.
void off() {
    Participant p;
    uint32_t now = 1000;
    member(p, now);
    choice(p, 1, kDirs, now, -500);
    Rgb px[kLedCount];
    renderParticipant(p, now + 100, px);
    assert(dark(px[kZones.keyLed(Key::Enter)]));
    renderParticipant(p, now + 600, px);
    assert(!dark(px[kZones.keyLed(Key::Enter)]));

    Participant q;
    uint32_t t0 = opened(q, kDirs | (1u << (uint8_t)Key::Enter));
    renderParticipant(q, t0 + 1500, px);
    assert(dark(px[kZones.keyLed(Key::Enter)]));
    if (kZones.twin != kNoLed) assert(dark(px[kZones.twin]));
    printf("  no Farbkarussell before the start or with the centre key as an answer\n");
}

// A press of the centre glows white; a status dot with a warning keeps it.
void glowAndDot() {
    Participant p;
    uint32_t t0 = opened(p, kDirs);
    Rgb px[kLedCount];
    uint32_t now = t0 + 1500;
    p.onKey(Key::Enter, true, now, now);
    p.onKey(Key::Enter, false, now + 30, now + 30);
    Rgb g = scaleRgb(colorRgb(Color::White), kLevelGlow);
    renderParticipant(p, now + 50, px);
    assert(same(px[kZones.keyLed(Key::Enter)], g));
    if (kZones.twin != kNoLed) assert(same(px[kZones.twin], g));
    renderParticipant(p, now + kGlowMs + 10, px);
    assert(!same(px[kZones.keyLed(Key::Enter)], g) && !dark(px[kZones.keyLed(Key::Enter)]));

#if BUZZERBOARD_REV >= 2
    // No gateway for kNoGatewayWarnMs: the dot blinks orange, the side LEDs
    // keep the Farbkarussell.
    Participant q;
    uint32_t u0 = opened(q, kDirs);
    uint32_t late = u0 + kNoGatewayWarnMs + 100;  // first half of a blink second
    while (!blinkOn(late)) late += 100;
    renderParticipant(q, late, px);
    assert(same(px[kZones.dot], scaleRgb(colorRgb(Color::Orange), kLevelDimmed)));
    assert(!dark(px[kZones.centre[0]]) && !dark(px[kZones.centre[2]]));
    assert(!same(px[kZones.centre[0]], px[kZones.dot]));
#endif
    printf("  a press of the centre glows, a warning keeps the status dot\n");
}

}  // namespace

int main() {
    printf("choice_carousel_test (rev %d)\n", BUZZERBOARD_REV);
    zones();
    colours();
    wave();
    keys();
    answer();
    off();
    glowAndDot();
    printf("ok\n");
    return 0;
}
