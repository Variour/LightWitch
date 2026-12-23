// Host test: the Presenter-Buzzer's keys at the hub (docs/hub.md
// "Presenter-Buzzer", src/display/PresenterKeys.h). HubGame acts on
// presenterDo, the Presenter-Zeile shows presenterHints, so both say the
// same:
// - Bereit with a flow in Ablauf: Buzz Stellen, Right Überspringen, Left
//   Vorige (only with more than one step); without: Buzz starts the offer,
//   Left and Right offer another.
// - Offen: Buzz starts a time that waits for the reading (owner,
//   2026-12-21), then acts as "Runde schließen" (Melden: the next hand, Mitte ends it),
//   Mitte takes it back, an answer key marks it right in a choice, never in
//   an Abstimmung (owner, 2026-12-17) or a Zufallsfrage.
// - Geschlossen: Mitte opens again, Buzz resolves a Zufallsfrage, else Weiter
//   as at the hub; an answer key sets the right one, never in an Abstimmung.
// - Aufgelöst: Buzz Weiter, Mitte takes the result back, an answer key
//   changes it.
// - With the console the held keys are its: Right Weiter, Left Zurück, Buzz
//   closes, an answer key of a closed choice sets the right one first.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/presenter_keys_test.cpp -o /tmp/pkt && /tmp/pkt
#include <assert.h>
#include <stdio.h>

#include <initializer_list>

#include "../../src/display/PresenterKeys.h"

using namespace display;
using game::Key;
using D = PresenterDo;

namespace {

uint16_t bits(std::initializer_list<Key> keys) {
    uint16_t m = 0;
    for (Key k : keys) m |= presenterKeyBit(k);
    return m;
}

PresenterCtx choice(PresenterStage st) {
    PresenterCtx c;
    c.stage = st;
    c.choice = true;
    c.keyMask = bits({Key::Up, Key::Right, Key::Down, Key::Left});
    return c;
}

void ready() {
    PresenterCtx c;
    c.ready = PresenterReady::Flow;
    c.flowMore = true;
    assert(presenterDo(c, Key::Buzz) == D::PlanGo);
    assert(presenterDo(c, Key::Right) == D::PlanSkip);
    assert(presenterDo(c, Key::Left) == D::PlanBack);
    assert(presenterDo(c, Key::Enter) == D::None);
    assert(presenterDo(c, Key::Up) == D::None);
    c.flowMore = false;
    assert(presenterDo(c, Key::Buzz) == D::PlanGo);
    assert(presenterDo(c, Key::Right) == D::None);
    assert(presenterDo(c, Key::Left) == D::None);

    c.ready = PresenterReady::Offer;
    assert(presenterDo(c, Key::Buzz) == D::Offer);
    assert(presenterDo(c, Key::Right) == D::OfferStep);
    assert(presenterDo(c, Key::Left) == D::OfferStep);
    c.ready = PresenterReady::Quiz;
    assert(presenterDo(c, Key::Buzz) == D::Offer);
    assert(presenterDo(c, Key::Left) == D::OfferStep);
    puts("ready ok");
}

void open() {
    PresenterCtx c = choice(PresenterStage::Open);
    assert(presenterDo(c, Key::Buzz) == D::Close);
    assert(presenterDo(c, Key::Enter) == D::Withdraw);
    assert(presenterDo(c, Key::Up) == D::Mark);
    assert(presenterDo(c, Key::Left) == D::Mark);
    // Ja / Nein: only its answer keys.
    c.keyMask = bits({Key::Up, Key::Down});
    assert(presenterDo(c, Key::Up) == D::Mark);
    assert(presenterDo(c, Key::Right) == D::None);
    c = choice(PresenterStage::Open);
    c.vote = true;
    assert(presenterDo(c, Key::Up) == D::None);
    assert(presenterDo(c, Key::Buzz) == D::Close);
    c = choice(PresenterStage::Open);
    c.catalog = true;
    assert(presenterDo(c, Key::Up) == D::None);
    c = choice(PresenterStage::Open);
    c.pending = true;
    assert(presenterDo(c, Key::Up) == D::None);
    assert(presenterDo(c, Key::Buzz) == D::Close);

    PresenterCtx m;
    m.stage = PresenterStage::Open;
    m.raise = true;
    assert(presenterDo(m, Key::Buzz) == D::CallOn);
    assert(presenterDo(m, Key::Enter) == D::Close);
    assert(presenterDo(m, Key::Up) == D::None);
    puts("open ok");
}

void closedAndResolved() {
    PresenterCtx c = choice(PresenterStage::Closed);
    assert(presenterDo(c, Key::Enter) == D::Reopen);
    assert(presenterDo(c, Key::Buzz) == D::Weiter);
    assert(presenterDo(c, Key::Down) == D::SetRight);
    c.catalog = true;
    assert(presenterDo(c, Key::Buzz) == D::Resolve);
    assert(presenterDo(c, Key::Down) == D::SetRight);
    c = choice(PresenterStage::Closed);
    c.vote = true;
    assert(presenterDo(c, Key::Down) == D::None);
    assert(presenterDo(c, Key::Buzz) == D::Weiter);
    // Mehrere richtige: each direction turns its answer on and off, Buzz
    // resolves once one is marked (game::marksResolve, owner 2026-12-19).
    c = choice(PresenterStage::Closed);
    c.multi = true;
    assert(presenterDo(c, Key::Down) == D::Mark);
    assert(presenterHoldDo(c, Key::Down) == D::Mark);
    assert(presenterDo(c, Key::Buzz) == D::Weiter);
    c.marked = true;
    assert(presenterDo(c, Key::Buzz) == D::Close);
    c.multi = false;
    assert(presenterDo(c, Key::Buzz) == D::Close);
    // Marked during the question, closed by the time: a direction goes on
    // marking (owner 2026-12-19).
    assert(presenterDo(c, Key::Down) == D::Mark);

    c = choice(PresenterStage::Resolved);
    assert(presenterDo(c, Key::Buzz) == D::Weiter);
    assert(presenterDo(c, Key::Enter) == D::Unresolve);
    assert(presenterDo(c, Key::Right) == D::Change);
    c.vote = true;
    assert(presenterDo(c, Key::Right) == D::None);

    // Schnellrunde: no answer keys.
    PresenterCtx r;
    r.stage = PresenterStage::Resolved;
    assert(presenterDo(r, Key::Up) == D::None);
    assert(presenterDo(r, Key::Buzz) == D::Weiter);
    puts("closed, resolved ok");
}

// Schnellrunde, "Ist Wal richtig?" (owner, 2026-12-18): Oben Ja, Unten Nein;
// Buzz waits for the verdict, Mitte opens again, after an Urteil it takes that
// one back first (#589).
void judge() {
    PresenterCtx r;
    r.stage = PresenterStage::Closed;
    r.judge = true;
    assert(presenterDo(r, Key::Up) == D::RateRight);
    assert(presenterDo(r, Key::Down) == D::RateWrong);
    assert(presenterDo(r, Key::Left) == D::None);
    assert(presenterDo(r, Key::Right) == D::None);
    assert(presenterDo(r, Key::Buzz) == D::None);
    assert(presenterDo(r, Key::Enter) == D::Reopen);
    PresenterHint h[4];
    assert(presenterHints(r, false, h) == 3);
    assert(h[0].does == D::Reopen);
    assert(h[1].does == D::RateRight && h[1].keys == presenterKeyBit(Key::Up));
    assert(h[2].does == D::RateWrong && h[2].keys == presenterKeyBit(Key::Down));
    // Nobody left to rate: Weiter as the hub's button.
    r.judge = false;
    assert(presenterDo(r, Key::Up) == D::None);
    assert(presenterDo(r, Key::Buzz) == D::Weiter);

    r.judged = true;
    assert(presenterDo(r, Key::Enter) == D::RateBack);
    r.judge = true;
    assert(presenterDo(r, Key::Enter) == D::RateBack);
    assert(presenterDo(r, Key::Down) == D::RateWrong);
    r.stage = PresenterStage::Resolved;
    r.judge = false;
    assert(presenterDo(r, Key::Enter) == D::RateBack);
    assert(presenterDo(r, Key::Buzz) == D::Weiter);
    assert(presenterHints(r, false, h) == 2);
    assert(h[0].does == D::Weiter && h[1].does == D::RateBack);
    puts("judge ok");
}

void holds() {
    PresenterCtx c = choice(PresenterStage::Open);
    assert(presenterHoldDo(c, Key::Buzz) == D::Close);
    assert(presenterHoldDo(c, Key::Right) == D::Next);
    assert(presenterHoldDo(c, Key::Left) == D::Back);
    assert(presenterHoldDo(c, Key::Up) == D::None);
    assert(presenterHoldDo(c, Key::Enter) == D::Pause);
    c.stage = PresenterStage::Closed;
    assert(presenterHoldDo(c, Key::Right) == D::SetRight);
    assert(presenterHoldDo(c, Key::Buzz) == D::None);
    c.vote = true;
    assert(presenterHoldDo(c, Key::Right) == D::Next);
    PresenterCtx m;
    m.stage = PresenterStage::Open;
    m.raise = true;
    assert(presenterHoldDo(m, Key::Buzz) == D::CallOn);
    puts("holds ok");
}

// The pause: Buzz ends it, with and without a console; every other key rests.
void pause() {
    PresenterCtx c = choice(PresenterStage::Closed);
    c.paused = true;
    for (Key k : {Key::Up, Key::Right, Key::Down, Key::Left, Key::Enter}) {
        assert(presenterDo(c, k) == D::None);
        assert(presenterHoldDo(c, k) == D::None);
    }
    assert(presenterDo(c, Key::Buzz) == D::Resume);
    PresenterHint h[4];
    assert(presenterHints(c, false, h) == 1 && h[0].does == D::Resume);
    puts("pause ok");
}

// "Zeit starten" (owner, 2026-12-21): Buzz starts the time that waits, the
// next one closes; the Proberunde takes only Buzz.
void timeWaits() {
    PresenterCtx c = choice(PresenterStage::Open);
    c.waits = true;
    assert(presenterDo(c, Key::Buzz) == D::StartTime);
    assert(presenterDo(c, Key::Enter) == D::Withdraw);
    assert(presenterDo(c, Key::Up) == D::Mark);
    PresenterHint h[4];
    assert(presenterHints(c, false, h) == 3);
    assert(h[0].does == D::StartTime && h[0].keys == presenterKeyBit(Key::Buzz));
    c.waits = false;
    assert(presenterDo(c, Key::Buzz) == D::Close);
    c.paused = c.waits = true;
    assert(presenterDo(c, Key::Buzz) == D::Resume);
    puts("time waits ok");
}

void practice() {
    PresenterCtx c = choice(PresenterStage::Open);
    c.vote = c.practice = true;
    PresenterHint h[4];
    assert(presenterDo(c, Key::Buzz) == D::Weiter);
    for (Key k : {Key::Up, Key::Right, Key::Down, Key::Left, Key::Enter})
        assert(presenterDo(c, k) == D::None);
    assert(presenterHints(c, false, h) == 1 && h[0].does == D::Weiter);
    puts("practice ok");
}

void hints() {
    PresenterHint h[4];
    PresenterCtx c = choice(PresenterStage::Open);
    uint8_t n = presenterHints(c, false, h);
    assert(n == 3);
    assert(h[0].does == D::Close && h[0].keys == bits({Key::Buzz}));
    assert(h[1].does == D::Withdraw && h[1].keys == bits({Key::Enter}));
    assert(h[2].does == D::Mark && h[2].keys == bits({Key::Up, Key::Right, Key::Down, Key::Left}));

    PresenterCtx f;
    f.ready = PresenterReady::Flow;
    f.flowMore = true;
    n = presenterHints(f, false, h);
    assert(n == 3);
    assert(h[0].does == D::PlanGo && h[1].does == D::PlanSkip && h[2].does == D::PlanBack);

    PresenterCtx o;
    n = presenterHints(o, false, h);
    assert(n == 2);
    assert(h[1].does == D::OfferStep && h[1].keys == bits({Key::Left, Key::Right}));

    c.stage = PresenterStage::Closed;
    n = presenterHints(c, true, h);
    assert(n == 2 && h[0].does == D::Pause && h[1].does == D::SetRight);
    puts("hints ok");
}

}  // namespace

int main() {
    ready();
    open();
    closedAndResolved();
    judge();
    holds();
    pause();
    timeWaits();
    practice();
    hints();
    puts("presenter_keys_test: all ok");
    return 0;
}
