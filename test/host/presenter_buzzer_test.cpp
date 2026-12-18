// Host test: the keys the Presenter-Buzzer lights (GameRender
// renderTeacherKeys). A closed Schnellrunde waiting for Ja or Nein lights
// Up and Down in their colours and leaves Buzz dark (owner, 2026-12-18);
// rated right, or with nobody left to answer, Buzz (Weiter) lights again.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/presenter_buzzer_test.cpp -o /tmp/pbt && /tmp/pbt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/game/GameRender.h"

using namespace game;

namespace {

const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x61};
const uint16_t kSession = 100;

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool dark(Rgb a) { return same(a, Rgb{}); }

// The Presenter-Buzzer of session kSession as number 9.
void presenter(Participant& p, uint32_t& now) {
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
    a.number = 9;
    p.onFrame((const uint8_t*)&a, sizeof(a), -40, now + 200);
    assert(p.state() == Participant::State::Member);
    p.setTeacher(true, 0);
    now += 10000;
    p.tick(now);
}

// A Schnellrunde, closed: turn answers now (0 = nobody), winner rated
// (wrong: winnerWrong).
void race(Participant& p, uint16_t seq, uint16_t turn, uint16_t winner, bool wrong, uint32_t now) {
    QuizStateMsg m{};
    m.h.type = kMsgQuizState;
    m.h.proto = kProto;
    m.session = kSession;
    m.roundId = 7;
    m.stateSeq = seq;
    m.roundType = (uint8_t)RoundType::Race;
    m.phase = (uint8_t)Phase::Closed;
    m.h.flags = wrong ? kStateWinnerWrong : 0;
    m.winner = winner;
    m.turn = turn;
    p.onFrame((const uint8_t*)&m, stateFrameLen(m), -40, now);
    assert(p.round().known && p.round().type == RoundType::Race);
}

// A key without an LED on this board (the big key) shows nothing either way.
bool lit(const Rgb* px, Key k, Rgb c) {
    return kZones.keyLed(k) == kNoLed || same(px[kZones.keyLed(k)], c);
}
bool off(const Rgb* px, Key k) { return kZones.keyLed(k) == kNoLed || dark(px[kZones.keyLed(k)]); }
void clear(Rgb* px) {
    for (uint16_t i = 0; i < kLedCount; i++) px[i] = Rgb{};
}

void judge() {
    Participant p;
    uint32_t now = 1000;
    presenter(p, now);
    Rgb px[kLedCount];

    // "Ist Wal richtig?": Up green, Down red, Buzz dark.
    race(p, 1, 2, 0, false, now);
    clear(px);
    renderTeacherKeys(p, now, px);
    assert(lit(px, Key::Up, freeAnswerRgb(Key::Up)));
    assert(lit(px, Key::Down, freeAnswerRgb(Key::Down)));
    assert(off(px, Key::Buzz));
    assert(lit(px, Key::Enter, freeKeyRgb()));

    // Nein: the next fastest answers, still to rate.
    race(p, 2, 5, 2, true, now);
    clear(px);
    renderTeacherKeys(p, now, px);
    assert(lit(px, Key::Up, freeAnswerRgb(Key::Up)) && off(px, Key::Buzz));

    // Ja: rated right, Buzz goes on (Weiter).
    race(p, 3, 0, 5, false, now);
    clear(px);
    renderTeacherKeys(p, now, px);
    assert(off(px, Key::Up) && off(px, Key::Down));
    assert(lit(px, Key::Buzz, freeKeyRgb()));

    // Keiner richtig: nobody left, Buzz goes on.
    race(p, 4, 0, 5, true, now);
    clear(px);
    renderTeacherKeys(p, now, px);
    assert(off(px, Key::Up) && lit(px, Key::Buzz, freeKeyRgb()));
    printf("  a Schnellrunde to rate lights Up and Down, not Buzz\n");
}

}  // namespace

int main() {
    judge();
    printf("presenter_buzzer_test: ok\n");
    return 0;
}
