// Host test: Stimmen verteilen (owner, 2026-12-19), the votes round on a
// buzzer (rev 2; votes_rev1_test.cpp runs the same checks on rev 1).
// - the byte of a spread: every spread of at most 6 votes has its own place,
//   no vote is kNoValue, decode gives the spread back, valid() checks the
//   votes and the keys of the round;
// - the preset: each direction adds a vote, the centre key held takes them
//   all back, a full hand takes no more and shows it;
// - an echo of a spread with bit 7 confirms it and is no race answer;
// - the column shows one group per vote: own votes in their answer colours
//   up, right, down, left, the free ones faintly white; keys and centre as
//   in the concept; closed: the own votes dimmed;
// - the console's countdown runs for a device without a vote.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src test/host/votes_test.cpp -lmbedcrypto -o /tmp/vt && /tmp/vt
#ifndef BUZZERBOARD_REV
#define BUZZERBOARD_REV 2
#endif

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/game/GameRender.h"

using namespace game;

namespace {

const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x62};
const uint16_t kSession = 100;
const uint16_t kNumber = 4;
const uint16_t kDirs = (1u << (uint8_t)Key::Up) | (1u << (uint8_t)Key::Right) |
                       (1u << (uint8_t)Key::Down) | (1u << (uint8_t)Key::Left);

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool dark(Rgb a) { return same(a, Rgb{}); }

// The reports the device sends.
uint8_t g_lastValue = kNoValue;
int g_reports = 0;

void member(Participant& p, uint32_t& now) {
    Participant::Io io;
    io.send = [](const uint8_t* d, size_t len) {
        if (len >= sizeof(QuizReportMsg) && ((const QuizHeader*)d)->type == kMsgQuizReport) {
            QuizReportMsg m;
            memcpy(&m, d, sizeof(m));
            g_lastValue = m.value;
            g_reports++;
        }
    };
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

// The votes round's state at now: max votes on mask, the echo for this
// device (kNoValue = none), countdown ms (0 = none).
void state(Participant& p, uint16_t seq, Phase phase, uint8_t max, uint16_t mask, uint32_t now,
           uint8_t echo = kNoValue, uint16_t countdown = 0, int32_t offsetMs = 0) {
    QuizStateMsg m{};
    m.h.type = kMsgQuizState;
    m.h.proto = kProto;
    m.session = kSession;
    m.roundId = 7;
    m.stateSeq = seq;
    m.roundType = (uint8_t)RoundType::Votes;
    m.phase = (uint8_t)phase;
    m.keyMask = mask;
    m.scaleMax = max;
    m.openOffsetMs = offsetMs;
    m.hold = holdByte(Hold::Frei, 0);
    m.turnMs = countdown;
    m.turnLeftMs = countdown;
    m.echoFirst = kNumber;
    m.echoCount = 1;
    m.echo[0] = echo;
    p.onFrame((const uint8_t*)&m, stateFrameLen(m), -40, now);
    p.tick(now);
}

void press(Participant& p, Key k, uint32_t& now) {
    p.onKey(k, true, now, now);
    p.onKey(k, false, now + 40, now + 40);
    p.tick(now + 40);
    now += 100;
}

uint8_t spread(uint8_t up, uint8_t right, uint8_t down, uint8_t left) {
    const uint8_t c[4] = {up, right, down, left};
    return votes::encode(c);
}

// Every spread of at most kMax votes has its own place, 1-209.
void bytes() {
    bool seen[256] = {};
    int count = 0;
    for (uint8_t a = 0; a <= votes::kMax; a++)
        for (uint8_t b = 0; a + b <= votes::kMax; b++)
            for (uint8_t c = 0; a + b + c <= votes::kMax; c++)
                for (uint8_t d = 0; a + b + c + d <= votes::kMax; d++) {
                    uint8_t v = spread(a, b, c, d);
                    if (a + b + c + d == 0) {
                        assert(v == kNoValue);
                        continue;
                    }
                    assert(v != kNoValue && v != 0 && !seen[v]);
                    seen[v] = true;
                    count++;
                    uint8_t back[4];
                    assert(votes::decode(v, back));
                    assert(back[0] == a && back[1] == b && back[2] == c && back[3] == d);
                    assert(votes::total(v) == a + b + c + d);
                }
    assert(count == 209);
    uint8_t c[4];
    assert(!votes::decode(kNoValue, c) && !votes::decode(0, c) && !votes::decode(210, c));
    assert(votes::total(kNoValue) == 0);
    // Seven votes do not fit.
    assert(spread(7, 0, 0, 0) == kNoValue && spread(3, 4, 0, 0) == kNoValue);
    // The places run in the order of the nested loops.
    assert(spread(0, 0, 0, 1) == 1 && spread(0, 0, 0, 6) == 6 && spread(0, 0, 1, 0) == 7);
    assert(spread(6, 0, 0, 0) == 209);
    // valid(): the votes of the round, only on its keys.
    const uint16_t upDown = (1u << (uint8_t)Key::Up) | (1u << (uint8_t)Key::Down);
    assert(votes::valid(kNoValue, 3, upDown));
    assert(votes::valid(spread(2, 0, 1, 0), 3, upDown));
    assert(!votes::valid(spread(2, 0, 2, 0), 3, upDown));
    assert(!votes::valid(spread(1, 1, 0, 0), 3, upDown));
    assert(!votes::valid(210, 6, kDirs));
    printf("  209 spreads of up to 6 votes, each in its own byte\n");
}

void preset() {
    InputRule r = presetRule(RoundType::Votes, kDirs, 0, 3, false);
    assert(r.mode == InputMode::Spread && r.max == 3 && r.release && !r.firstOnly);
    assert(r.valueOf(Key::Up) == 1 && r.valueOf(Key::Right) == 2 && r.valueOf(Key::Down) == 3 &&
           r.valueOf(Key::Left) == 4 && r.valueOf(Key::Enter) == 0 && r.valueOf(Key::Buzz) == 0);
    // A QuizRules frame does not carry the mode.
    assert(!ruleValid(r, kDirs));
    printf("  the preset: a vote per direction, the centre key takes them back\n");
}

uint32_t opened(Participant& p, uint8_t max, uint16_t mask = kDirs) {
    uint32_t now = 1000;
    member(p, now);
    state(p, 1, Phase::Open, max, mask, now);
    return now + 100;
}

void input() {
    Participant p;
    uint32_t now = opened(p, 3);
    assert(p.value() == kNoValue && p.countdownMe() == false);
    press(p, Key::Up, now);
    assert(p.value() == spread(1, 0, 0, 0) && g_lastValue == p.value());
    press(p, Key::Up, now);
    press(p, Key::Left, now);
    assert(p.value() == spread(2, 0, 0, 1) && p.votesGiven() == 3 && p.votesFull());
    assert(p.lastVote() == 3 && !p.answerLocked());
    // A full hand: nothing goes out, the press shows.
    int reports = g_reports;
    uint32_t at = now;
    press(p, Key::Right, now);
    assert(p.value() == spread(2, 0, 0, 1) && p.votesFullMs() == at);
    p.tick(now);
    assert(g_reports == reports);
    // The centre key held takes every vote back.
    now += 2000;
    p.onKey(Key::Enter, true, now, now);
    p.tick(now + kReleaseHoldMs + 10);
    p.onKey(Key::Enter, false, now + kReleaseHoldMs + 50, now + kReleaseHoldMs + 50);
    assert(p.value() == kNoValue && g_lastValue == kNoValue);
    now += kReleaseHoldMs + 100;
    // And new votes go on.
    press(p, Key::Down, now);
    assert(p.value() == spread(0, 0, 1, 0));
    // Closed: no more votes.
    state(p, 2, Phase::Closed, 3, kDirs, now, p.value());
    press(p, Key::Up, now);
    assert(p.value() == spread(0, 0, 1, 0));
    printf("  a vote per press, a full hand takes none, the centre held takes all back\n");
}

// A spread whose byte has bit 7 set is a vote, not a race answer.
void echo() {
    Participant p;
    uint32_t now = opened(p, 6);
    for (int i = 0; i < 4; i++) press(p, Key::Up, now);
    press(p, Key::Right, now);
    uint8_t v = p.value();
    assert(v == spread(4, 1, 0, 0) && (v & kEchoAnswer));
    assert(!p.confirmed());
    state(p, 2, Phase::Open, 6, kDirs, now, v);
    assert(p.confirmed() && !p.answerGiven() && p.value() == v);
    printf("  an echo of 0x%02X confirms the votes\n", (unsigned)v);
}

// The column: one group per vote from where it starts.
void column() {
    Participant p;
    uint32_t now = opened(p, 3);
    Rgb px[kLedCount];
    uint8_t n = kZones.columnCount;
    auto led = [&](uint8_t i) { return px[kZones.columnLed(i, false)]; };
    renderParticipant(p, now, px);
    // Three free votes: white groups, the first LED of each dark.
    for (uint8_t g = 0; g < 3; g++) {
        ColumnSpan s = columnGroup(n, 3, false, g);
        assert(dark(led(s.first)));
        for (uint8_t i = (uint8_t)(s.first + 1); i < s.end; i++) assert(same(led(i), freeKeyRgb()));
    }
    for (Key k : kAnswerKeys) assert(same(px[kZones.keyLed(k)], freeAnswerRgb(k)));

    press(p, Key::Left, now);
    press(p, Key::Up, now);
    state(p, 2, Phase::Open, 3, kDirs, now, p.value());
    renderParticipant(p, now, px);
    // Up first, then Left, then a free vote, whatever the order of presses.
    ColumnSpan s0 = columnGroup(n, 3, false, 0), s1 = columnGroup(n, 3, false, 1),
               s2 = columnGroup(n, 3, false, 2);
    assert(same(led((uint8_t)(s0.first + 1)), scaleRgb(directionRgb(Key::Up), kLevelGiven)));
    assert(same(led((uint8_t)(s1.first + 1)), scaleRgb(directionRgb(Key::Left), kLevelGiven)));
    assert(same(led((uint8_t)(s2.first + 1)), freeKeyRgb()));
    assert(same(px[kZones.keyLed(Key::Up)], scaleRgb(directionRgb(Key::Up), kLevelGiven)));
    assert(same(px[kZones.keyLed(Key::Right)], freeAnswerRgb(Key::Right)));

    // Unconfirmed: the newest vote pulses, the older one stays.
    press(p, Key::Up, now);
    uint32_t t = now;
    while (pulseLevel(t) == kLevelGiven) t += 7;
    renderParticipant(p, t, px);
    assert(same(led((uint8_t)(s0.first + 1)), scaleRgb(directionRgb(Key::Up), kLevelGiven)));
    assert(same(led((uint8_t)(s1.first + 1)), scaleRgb(directionRgb(Key::Up), pulseLevel(t))));
    assert(same(led((uint8_t)(s2.first + 1)), scaleRgb(directionRgb(Key::Left), kLevelGiven)));

    // Full: keys without a vote go out, the centre is white.
    state(p, 3, Phase::Open, 3, kDirs, now, p.value());
    renderParticipant(p, now, px);
    assert(dark(px[kZones.keyLed(Key::Right)]) && dark(px[kZones.keyLed(Key::Down)]));
    assert(same(px[kZones.keyLed(Key::Left)], scaleRgb(directionRgb(Key::Left), kLevelGiven)));
    Rgb w = scaleRgb(colorRgb(Color::White), kLevelCarouselPeak);
    for (uint8_t i = 0; i < kZones.centreCount; i++)
        if (kZones.centre[i] != kZones.dot) assert(same(px[kZones.centre[i]], w));
    // A press with a full hand flashes the column.
    uint32_t hit = now;
    press(p, Key::Down, now);
    renderParticipant(p, hit + 50, px);
    for (uint8_t i = 0; i < n; i++) assert(same(led(i), colorRgb(Color::White)));
    renderParticipant(p, hit + kVotesFullMs + 10, px);
    assert(dark(led(s0.first)));

    // Closed: the own votes dimmed, no free votes.
    state(p, 4, Phase::Closed, 3, kDirs, now, p.value());
    renderParticipant(p, now + kClosedShowMs + 10, px);
    assert(same(led((uint8_t)(s0.first + 1)), scaleRgb(directionRgb(Key::Up), kLevelDimmed)));
    assert(same(led((uint8_t)(s2.first + 1)), scaleRgb(directionRgb(Key::Left), kLevelDimmed)));
    assert(same(px[kZones.keyLed(Key::Up)], scaleRgb(directionRgb(Key::Up), kLevelDimmed)));
    for (uint8_t i = 0; i < kZones.ringCount; i++) assert(dark(px[kZones.ring[i]]));
    printf("  the column shows %u LEDs as 3 groups, own votes first\n", (unsigned)n);
}

// The centre key: the Farbkarussell while votes are free; the console's
// countdown on the ring of a device without a vote.
void centreAndClock() {
    Participant p;
    uint32_t t0 = opened(p, 3);
    Rgb px[kLedCount];
    renderParticipant(p, t0 + kCarouselFadeMs + 50, px);
    Rgb up = scaleRgb(directionRgb(Key::Up), kLevelCarouselBase);
    assert(!dark(px[kZones.centre[0]]));
    assert(px[kZones.centre[0]].g >= up.g && px[kZones.centre[0]].r == 0);
    uint32_t now = t0 + 2000;
    state(p, 2, Phase::Open, 3, kDirs, now, kNoValue, 10000);
    assert(p.countdownMe());
    press(p, Key::Down, now);
    assert(!p.countdownMe());
    printf("  the centre turns while votes are free; the countdown counts devices without one\n");
}

}  // namespace

int main() {
    printf("votes_test (rev %d)\n", BUZZERBOARD_REV);
    bytes();
    preset();
    input();
    echo();
    column();
    centreAndClock();
    printf("ok\n");
    return 0;
}
