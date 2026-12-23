#pragma once
// What a short press of the Presenter-Buzzer does at the hub (owner,
// 2026-12-08, variant A; docs/hub.md "Presenter-Buzzer"), in one place. Buzz
// does what the hub's amber button does (owner, 2026-12-17: "Weiter" too):
// HubGame acts on it (onTeacher) and the Presenter-Zeile (owner, 2026-12-17)
// shows it on the pages of the session, on a Tutor-Hub too. Pure: no hub,
// no bridge, no clock.

#include <stdint.h>

#include "../game/GameTypes.h"

namespace display {

enum class PresenterDo : uint8_t {
    None,
    PlanGo,     // Ablauf: "Als Nächstes" starts (Stellen)
    PlanSkip,   // Ablauf: "Als Nächstes" moves to the end of the flow
    PlanBack,   // Ablauf: the last step comes back to the front
    Offer,      // the question or the kind of round offered starts
    OfferStep,  // another question or kind of round is offered
    CallOn,     // Melden: the next hand (Drannehmen)
    Close,      // as the hub's "Runde schließen": a Zufallsfrage resolves, Melden
                // ends, a round with an answer marked right resolves
    Withdraw,   // the open round is taken back: it counts nowhere
    Mark,       // open: that answer marked right, the same again takes it out; also
                // closed without a result while answers are marked
    Reopen,     // closed: open again
    SetRight,   // closed: that answer is right
    Resolve,    // closed Zufallsfrage: the catalog's answer
    Weiter,     // as the hub's "Weiter" after a round: the flow's next step, the
                // Zufallsquiz's next question, else Bereit
    Unresolve,  // resolved: the result goes, closed again
    Change,     // resolved: that answer right instead, the right one again takes it back
    RateRight,  // Schnellrunde: the one asked is right (Ja)
    RateWrong,  // Schnellrunde: the one asked is wrong (Nein), the next fastest's turn
    RateBack,   // Schnellrunde: the last Urteil goes, its player is asked again (#589)
    // With a console the held keys are the console's (usb-link.md,
    // "Presenter-Buzzer"); the hub leaves the presses alone.
    Next,  // the console's next step
    Back,  // the console's step back
    // Pause (owner, 2026-12-21): Mitte held for 1 s starts and ends it, with
    // and without a console, Buzz ends it; the bridge acts on both
    // (Bridge::_pauseKey).
    Pause,
    Resume,  // Weiter after the pause
    // "Zeit starten" (owner, 2026-12-21): the open round's time waits until
    // the question was read aloud.
    StartTime,
};

enum class PresenterStage : uint8_t { Ready, Open, Closed, Resolved };

// Bereit: what Buzz starts.
enum class PresenterReady : uint8_t {
    Offer = 0,  // the kind of round offered (PresenterCtx::offer)
    Flow = 1,   // "Als Nächstes" in Ablauf
    Quiz = 2,   // the Zufallsfrage offered
};

// The hub's state as the Presenter-Buzzer's keys see it.
struct PresenterCtx {
    PresenterStage stage = PresenterStage::Ready;
    PresenterReady ready = PresenterReady::Offer;
    uint8_t offer = 0;      // Bereit, Offer: the HubPreset Buzz starts
    bool flowMore = false;  // Bereit, Flow: more than one step, Left and Right turn it
    bool choice = false;    // a choice round (not Melden)
    bool raise = false;     // Melden
    bool vote = false;      // an Abstimmung: it has no right answer
    // A Quizfrage with mehrere richtige (owner, 2026-12-19): each direction
    // turns its answer on and off; closed, Buzz resolves with the marks.
    bool multi = false;
    bool marked = false;    // answers marked right (game::marksResolve), not resolved yet
    bool catalog = false;   // the Zufallsfrage asked from the catalog
    bool pending = false;   // the round waits to start
    bool judge = false;     // Schnellrunde, closed: someone to rate ("Ist Wal richtig?")
    bool judged = false;    // Schnellrunde: an Urteil was given
    uint16_t keyMask = 0;   // the round's answer keys (game::Key bits)
    bool paused = false;    // the session pauses: only Buzz acts, it ends the pause
    bool waits = false;     // open: the time waits for "Zeit starten"
    bool practice = false;  // the Proberunde: Buzz goes on to the first round
};

inline uint16_t presenterKeyBit(game::Key k) { return (uint16_t)(1u << (uint8_t)k); }

inline bool presenterDirection(game::Key k) {
    return k == game::Key::Up || k == game::Key::Right || k == game::Key::Down ||
           k == game::Key::Left;
}

// A short press of key k without a console.
inline PresenterDo presenterDo(const PresenterCtx& c, game::Key k) {
    using game::Key;
    if (c.paused) return k == Key::Buzz ? PresenterDo::Resume : PresenterDo::None;
    const bool dir = presenterDirection(k);
    // A right answer exists: a choice that is no Abstimmung (owner,
    // 2026-12-17), on one of the round's answer keys.
    const bool answer = dir && c.choice && !c.vote && (c.keyMask & presenterKeyBit(k));
    if (c.practice && c.stage != PresenterStage::Ready)
        return k == Key::Buzz ? PresenterDo::Weiter : PresenterDo::None;
    switch (c.stage) {
        case PresenterStage::Ready:
            if (k == Key::Buzz)
                return c.ready == PresenterReady::Flow ? PresenterDo::PlanGo : PresenterDo::Offer;
            if (k != Key::Left && k != Key::Right) return PresenterDo::None;
            if (c.ready != PresenterReady::Flow) return PresenterDo::OfferStep;
            if (!c.flowMore) return PresenterDo::None;
            return k == Key::Right ? PresenterDo::PlanSkip : PresenterDo::PlanBack;
        case PresenterStage::Open:
            // The time first, as the hub's amber button; then Buzz closes.
            if (k == Key::Buzz && c.waits && !c.pending) return PresenterDo::StartTime;
            // Melden: Buzz calls on the next hand, Mitte ends it as "Beenden".
            if (k == Key::Buzz) return c.raise ? PresenterDo::CallOn : PresenterDo::Close;
            if (k == Key::Enter) return c.raise ? PresenterDo::Close : PresenterDo::Withdraw;
            return answer && !c.catalog && !c.pending ? PresenterDo::Mark : PresenterDo::None;
        case PresenterStage::Closed:
            // Mitte goes one step back: a Schnellrunde's last Urteil, then
            // the round opens again.
            if (k == Key::Enter) return c.judged ? PresenterDo::RateBack : PresenterDo::Reopen;
            // Schnellrunde (owner, 2026-12-18): Oben Ja, Unten Nein, as the
            // hub's buttons; the hub has no amber button then.
            if (c.judge)
                return k == Key::Up     ? PresenterDo::RateRight
                       : k == Key::Down ? PresenterDo::RateWrong
                                        : PresenterDo::None;
            if (k == Key::Buzz)
                return c.catalog && c.choice ? PresenterDo::Resolve
                       : c.marked            ? PresenterDo::Close
                                             : PresenterDo::Weiter;
            // Marked during the question (owner, 2026-12-19): a direction
            // turns its answer on and off until the Auflösung.
            if (answer && (c.multi || c.marked)) return PresenterDo::Mark;
            return answer ? PresenterDo::SetRight : PresenterDo::None;
        case PresenterStage::Resolved:
            if (k == Key::Buzz) return PresenterDo::Weiter;
            if (k == Key::Enter) return c.judged ? PresenterDo::RateBack : PresenterDo::Unresolve;
            return answer ? PresenterDo::Change : PresenterDo::None;
    }
    return PresenterDo::None;
}

// A key held for 1 s with the console connected (usb-link.md,
// "Presenter-Buzzer"; the console's _teacherKey): an answer key of a closed
// choice marks it right and resolves, Buzz calls on the next hand in Melden
// and closes an open round, Right and Left step the console, Mitte pauses.
inline PresenterDo presenterHoldDo(const PresenterCtx& c, game::Key k) {
    using game::Key;
    if (c.paused) return PresenterDo::None;
    if (presenterDirection(k) && c.stage == PresenterStage::Closed && c.choice && !c.vote &&
        (c.keyMask & presenterKeyBit(k)))
        return c.multi ? PresenterDo::Mark : PresenterDo::SetRight;
    if (k == Key::Buzz) {
        if (c.raise) return PresenterDo::CallOn;
        return c.stage == PresenterStage::Open ? PresenterDo::Close : PresenterDo::None;
    }
    if (k == Key::Right) return PresenterDo::Next;
    if (k == Key::Left) return PresenterDo::Back;
    return k == Key::Enter ? PresenterDo::Pause : PresenterDo::None;
}

// One entry of the Presenter-Zeile: the keys (game::Key bits) that do the
// same.
struct PresenterHint {
    uint16_t keys = 0;
    PresenterDo does = PresenterDo::None;
};

// The Presenter-Zeile: Buzz, Mitte, then the directions, each kind of action
// once with all its keys. Returns the number of hints (at most 4).
inline uint8_t presenterHints(const PresenterCtx& c, bool hold, PresenterHint* out) {
    using game::Key;
    static const Key kOrder[] = {Key::Buzz, Key::Enter, Key::Right, Key::Left, Key::Up, Key::Down};
    uint8_t n = 0;
    for (Key k : kOrder) {
        const PresenterDo d = hold ? presenterHoldDo(c, k) : presenterDo(c, k);
        if (d == PresenterDo::None) continue;
        uint8_t i = 0;
        while (i < n && out[i].does != d) i++;
        if (i == n) {
            if (n == 4) continue;
            out[n] = PresenterHint{};
            out[n++].does = d;
        }
        out[i].keys |= presenterKeyBit(k);
    }
    return n;
}

}  // namespace display
