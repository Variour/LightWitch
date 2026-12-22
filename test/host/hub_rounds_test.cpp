// Host test: the session's rounds that are over and their corrections (#589;
// src/display/HubRounds.h): what the view leaves of each round, the right
// answers, verdicts and Streichen of an earlier one, the points that follow,
// a Tutor-Hub that hears of them, and the verdicts of a running Schnellrunde.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_rounds_test.cpp -o /tmp/hrt && /tmp/hrt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <memory>

#include "../../src/display/HubRounds.h"
#include "../../src/display/HubSync.h"

using display::HubCmd;
using display::HubPreset;
using display::HubRounds;
using display::HubSync;
using display::HubView;
using display::PastRound;
using display::RaceVerdicts;
using display::Verdict;
using game::Key;
using game::Phase;
using game::RoundType;

namespace {

uint16_t key(Key k) { return (uint16_t)(1u << (uint8_t)k); }

HubView session() {
    HubView v;
    v.session = true;
    v.sessionId = 77;
    v.members = v.present = 5;
    return v;
}

// A Quizfrage with 4 Antworten, closed and resolved.
void choice(HubView& v, uint16_t id, uint16_t no, uint8_t rights) {
    v.type = RoundType::Choice;
    v.phase = Phase::Closed;
    v.opened = true;
    v.round = id;
    v.roundNo = no;
    v.keyMask = key(Key::Up) | key(Key::Right) | key(Key::Down) | key(Key::Left);
    v.roundPreset = (uint8_t)HubPreset::Choice4;
    v.roundQuiz = true;
    v.rights = rights;
    memset(v.counts, 0, sizeof(v.counts));
    v.counts[1] = 3;
    v.counts[2] = 1;
    v.answered = 4;
    v.orderCount = 0;
}

void race(HubView& v, uint16_t id, uint16_t no) {
    v.type = RoundType::Race;
    v.phase = Phase::Closed;
    v.opened = true;
    v.round = id;
    v.roundNo = no;
    v.keyMask = key(Key::Buzz);
    v.roundPreset = (uint8_t)HubPreset::Race;
    v.roundQuiz = false;
    v.rights = 0;
    memset(v.counts, 0, sizeof(v.counts));
    v.order[0] = 3;
    v.order[1] = 7;
    v.order[2] = 2;
    v.orderCount = 3;
    v.answered = 3;
    memset(v.verdicts, 0, sizeof(v.verdicts));
    v.verdicts[0] = (uint8_t)Verdict::Wrong;
    v.verdicts[1] = (uint8_t)Verdict::Right;
}

void idle(HubView& v, uint16_t id) {
    v.type = RoundType::Idle;
    v.phase = Phase::Closed;
    v.opened = false;
    v.round = id;
}

uint8_t points(const HubRounds& r, uint16_t n) {
    uint8_t p = 0;
    for (uint8_t i = 0; i < r.count(); i++) p += r.point(r.rounds()[i].round, n);
    return p;
}

void keeps() {
    auto r = std::make_unique<HubRounds>();
    HubView v = session();
    idle(v, 1);
    r->track(v);
    assert(r->count() == 0);

    // An open round comes in once somebody answered, and goes when it is
    // taken back.
    choice(v, 100, 1, 0);
    v.phase = Phase::Open;
    v.answered = 0;
    r->track(v);
    assert(r->count() == 0);
    v.answered = 2;
    r->track(v);
    assert(r->count() == 1);
    v.withdrawn = 100;
    idle(v, 2);
    r->track(v);
    assert(r->count() == 0);

    choice(v, 101, 1, 1u << 0);
    r->track(v);
    const uint16_t gen = r->gen();
    r->track(v);
    assert(r->gen() == gen);  // nothing new
    race(v, 102, 2);
    r->track(v);
    assert(r->count() == 2 && r->gen() != gen);
    const PastRound& a = r->rounds()[0];
    assert(a.round == 101 && a.no == 1 && a.ask && a.keys == 0x0F && a.rights == 1);
    assert(a.of == 5 && a.answered == 4 && a.rightCount() == 3 && !a.fixed && !a.struck);
    const PastRound& b = r->rounds()[1];
    assert(b.race() && b.orderCount == 3 && b.order[1] == 7 && b.verdict[1] == 1);

    // An Abstimmung asks for no right answer; Melden is no Schnellrunde.
    choice(v, 103, 3, 0);
    v.roundQuiz = false;
    r->track(v);
    assert(!r->find(103)->ask);
    race(v, 104, 4);
    v.raise = true;
    r->track(v);
    assert(!r->find(104)->race());
    v.raise = false;

    // More rounds than fit: the oldest goes, with its answers.
    for (uint16_t i = 0; i < HubRounds::kMax; i++) {
        choice(v, (uint16_t)(200 + i), (uint16_t)(5 + i), 1);
        r->track(v);
        r->keepValue((uint16_t)(200 + i), 9, i == 3 ? 1 : 2);
    }
    assert(r->count() == HubRounds::kMax && !r->find(101) && r->rounds()[0].round == 200);
    assert(r->point(203, 9) && !r->point(204, 9));
    choice(v, 300, 40, 1);
    r->track(v);
    assert(!r->find(200) && r->point(203, 9) && points(*r, 9) == 1);

    // The session ends: its rounds stay to look at ("Sitzung beendet"), with
    // how many it had in all; they take no correction any more.
    const uint16_t all = r->total(), last = r->gen();
    assert(all > HubRounds::kMax && !r->kept());
    HubView out;
    r->track(out);
    assert(r->count() == 0 && r->kept() == HubRounds::kMax && r->total() == all);
    assert(r->gen() != last && r->rounds()[HubRounds::kMax - 1].round == 300);
    assert(!r->find(300) && !r->strike(300, true, 1000));
    const uint16_t ended = r->gen();
    r->track(out);
    assert(r->kept() == HubRounds::kMax && r->gen() == ended);

    // Another session starts empty.
    v.sessionId = 78;
    idle(v, 9);
    r->track(v);
    assert(r->count() == 0 && r->kept() == 0 && r->total() == 0);
    puts("keeps ok");
}

void corrects() {
    auto r = std::make_unique<HubRounds>();
    HubView v = session();
    choice(v, 101, 1, 1u << 0);
    r->track(v);
    r->keepValue(101, 1, 1);
    r->keepValue(101, 2, 2);
    r->keepValue(101, 3, game::kNoValue);  // anonymous or no answer
    race(v, 102, 2);
    r->track(v);
    idle(v, 103);
    r->track(v);
    assert(points(*r, 1) == 1 && points(*r, 2) == 0 && points(*r, 3) == 0);

    // Another right answer, then two of them, then none.
    assert(!r->correct(101, 1u << 0, 1000));  // as it is
    assert(!r->correct(101, 1u << 4, 1000));  // no answer of the round
    assert(!r->correct(999, 1u << 1, 1000));
    assert(!r->correct(102, 1u << 0, 1000));  // a Schnellrunde
    assert(r->correct(101, 1u << 1, 1000));
    assert(points(*r, 1) == 0 && points(*r, 2) == 1 && r->find(101)->fixed);
    assert(r->find(101)->rightCount() == 1);
    assert(r->correct(101, 3, 1000));
    assert(points(*r, 1) == 1 && points(*r, 2) == 1 && r->find(101)->rightCount() == 4);
    assert(r->correct(101, 0, 1000) && points(*r, 2) == 0);
    assert(r->correct(101, 3, 1000));

    // Streichen: no points, no other correction, until it is taken back.
    assert(r->strike(101, true, 1000) && !r->strike(101, true, 1000));
    assert(points(*r, 1) == 0 && !r->correct(101, 1, 1000));
    assert(r->strike(101, false, 1000) && points(*r, 1) == 1);
    // Taking a Streichen back is no correction of the result.
    assert(r->strike(102, true, 1000) && r->strike(102, false, 1000) && !r->find(102)->fixed);

    // Verdicts: one player wins.
    assert(!r->verdict(102, 9, Verdict::Right, 1000));  // did not press
    assert(!r->verdict(101, 3, Verdict::Right, 1000));
    assert(r->verdict(102, 3, Verdict::Right, 1000));
    const PastRound& b = *r->find(102);
    assert(b.verdict[0] == 1 && b.verdict[1] == 0 && b.fixed);
    assert(r->verdict(102, 7, Verdict::Wrong, 1000) && b.verdict[0] == 1 && b.verdict[1] == 2);
    assert(r->verdict(102, 7, Verdict::Open, 1000) && b.verdict[1] == 0);
    puts("corrects ok");
}

// The main hub's corrections reach a Tutor-Hub that saw the rounds, each in
// turn and the newest first.
void tutor() {
    auto a = std::make_unique<HubRounds>(), t = std::make_unique<HubRounds>();
    HubView v = session();
    auto both = [&]() {
        a->track(v);
        HubView w = v;
        w.role = game::kHubRoleTutor;
        t->track(w);
    };
    choice(v, 101, 1, 1u << 0);
    both();
    race(v, 102, 2);
    both();
    choice(v, 103, 3, 1u << 0);
    both();
    idle(v, 104);
    both();
    HubView w = v;
    a->fillFix(w, 0);
    assert(!w.fix.round && !w.fixGen);

    assert(a->correct(101, 1u << 1, 10000));
    assert(a->verdict(102, 3, Verdict::Right, 10000));
    a->fillFix(w, 10100);
    assert(w.fix.round == 102 && w.fixGen == 2);
    w.role = game::kHubRoleTutor;
    t->track(w);
    assert(t->find(102)->verdict[0] == 1 && t->find(102)->verdict[1] == 0 && t->find(102)->fixed);
    assert(!t->find(101)->fixed);
    for (uint32_t now = 20000; now < 26000; now += 500) {
        a->fillFix(w, now);
        t->track(w);
    }
    assert(t->find(101)->rights == 1u << 1 && t->find(101)->fixed && !t->find(103)->fixed);
    const uint16_t gen = t->gen();
    t->track(w);
    assert(t->gen() == gen);

    assert(a->strike(103, true, 30000));
    a->fillFix(w, 30000);
    t->track(w);
    assert(t->find(103)->struck && !t->find(103)->fixed);
    assert(a->strike(103, false, 31000));
    a->fillFix(w, 31000);
    t->track(w);
    assert(!t->find(103)->struck && !t->find(103)->fixed);

    // A Tutor-Hub sends them on; they name their round, so a new round does
    // not drop them.
    assert(HubSync::forwards(HubCmd::Kind::PastCorrect));
    assert(HubSync::forwards(HubCmd::Kind::PastVerdict));
    assert(HubSync::forwards(HubCmd::Kind::PastStrike));
    assert(HubSync::forwards(HubCmd::Kind::VerdictBack));
    assert(!HubSync::forwards(HubCmd::Kind::LogCorrect));
    assert(HubSync::mainOnly(HubCmd::Kind::LogCorrect) && HubSync::mainOnly(HubCmd::Kind::LogOpen));
    assert(HubSync::mainOnly(HubCmd::Kind::LogRound) && !HubSync::forwards(HubCmd::Kind::LogRound));
    puts("tutor ok");
}

void verdicts() {
    RaceVerdicts j;
    assert(!j.takeBack() && !j.winner() && !j.lastWrong());
    j.set(3, Verdict::Wrong);
    j.set(7, Verdict::Wrong);
    j.set(2, Verdict::Right);
    assert(j.winner() == 2 && j.lastWrong() == 7 && j.of(3) == Verdict::Wrong);
    // The first one was right after all and wins, the other one is open.
    j.set(3, Verdict::Right);
    assert(j.winner() == 3 && j.of(2) == Verdict::Open && j.count() == 2);
    // Back step by step.
    assert(j.takeBack() == 3 && !j.winner() && j.lastWrong() == 7);
    assert(j.takeBack() == 7 && !j.takeBack());
    // A program rates with the round's winner.
    j.seen(3, true);
    j.seen(7, false);
    assert(j.of(3) == Verdict::Wrong && j.winner() == 7);
    j.seen(7, true);
    assert(!j.winner() && j.count() == 2);
    j.seen(0, false);
    assert(!j.count());
    // More players than fit: the oldest verdict goes.
    for (uint16_t n = 1; n <= RaceVerdicts::kMax + 1; n++) j.set(n, Verdict::Wrong);
    assert(j.count() == RaceVerdicts::kMax && j.of(1) == Verdict::Open);

    uint8_t v[HubView::kOrder] = {2, 1, 0, 2, 0, 0, 0, 1}, w[HubView::kOrder];
    display::unpackVerdicts(display::packVerdicts(v, HubView::kOrder), w);
    assert(memcmp(v, w, sizeof(v)) == 0);
    display::unpackVerdicts(display::packVerdicts(v, 2), w);
    assert(w[0] == 2 && w[1] == 1 && w[3] == 0);
    puts("verdicts ok");
}

}  // namespace

int main() {
    keeps();
    corrects();
    tutor();
    verdicts();
    puts("ok");
    return 0;
}
