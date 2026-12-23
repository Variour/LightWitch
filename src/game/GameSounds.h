#pragma once
#include <stdint.h>

#include <functional>

#include "../sound/Cues.h"
#include "Participant.h"

// The participant's own game sounds (docs/sound.md, "Spieltöne"): watches the
// participant every tick and plays a cue when something changes for this
// device. Changes nothing in the participant. A device without a piezo
// plays none of them (the sound player's part).
//
// Personal cues (who pressed, how it went) stay off in an anonymous round and
// for a player who plays anonymously (owner, 2026-12-08).
//
// Töne of the session (owner, 2026-12-16, QuizState kState2Tones): Alle
// plays every cue, Nur Sieger only `right` and `winner`, Aus none. Join
// waits for the session's first state, so it follows the session's Töne.
//
// The vibration motor (docs/vibration.md) gets every cue through feel,
// whatever the session's Töne: only the person holding the device feels it.
// An anonymous player feels the own input go in (lock, unlock, the own
// turn), like the LEDs show the own choice; results stay off.
namespace game {

class GameSounds {
   public:
    struct Out {
        std::function<void(sound::Cue, uint32_t holdMs)> play;
        std::function<void(sound::Cue)> stop;
        std::function<void(sound::Cue)> feel;  // the vibration motor; unset without one
    };

    void begin(const Out& out) { _out = out; }

    // Ticks between the warning ticks of a countdown, and how long before the
    // end they start.
    static constexpr uint32_t kTickEveryMs = 1000;
    static constexpr uint32_t kTickFromMs = 5000;

    void tick(const Participant& p, uint32_t now) {
        using S = Participant::State;
        const Participant::Round& r = p.round();
        bool member = p.state() == S::Member;
        bool anon = r.anonymous || p.naming() == Participant::Naming::Anonymous;
        bool first = !_seen;

        if (r.known) _tones = r.tones;
        // Join and leave.
        if (_seen && member && _state != S::Member) _joinDue = true;
        if (!member) _joinDue = false;
        if (_joinDue && r.known) {
            _joinDue = false;
            _play(sound::Cue::Join);
        }
        if (_seen && p.state() == S::Leaving && _state != S::Leaving) _play(sound::Cue::Leave);
        _state = p.state();
        _seen = true;
        if (first) _holdDoneMs = p.holdDoneMs();
        if (!member) {
            _resetRound();
            _holding = false;
            return;
        }

        // A round starts and ends.
        bool running = r.known && r.type != RoundType::Idle;
        bool open = running && !r.paused && r.phase == Phase::Open && r.startKnown &&
                    (int32_t)(now - r.startMs) >= 0;
        if (running && (r.id != _roundId || !_roundKnown)) {
            _roundKnown = true;
            _roundId = r.id;
            _open = false;
            _confirmed = p.confirmed();
            _val = p.value();
            _locked = p.answerLocked();
            _answering = p.answeringMe();
            _outcome = Participant::Outcome::Unanswered;
            _tickAt = 0;
        }
        if (!running) {
            _resetRound();
        } else {
            if (open && !_open) _play(sound::Cue::Start);
            if (!open && _open && r.phase == Phase::Closed) _play(sound::Cue::End);
            _open = open;
            _input(p, r, anon);
            _result(p, r, anon);
            _countdown(p, r, now);
        }

        // A hold toward a command or taking the answer back (owner,
        // 2026-12-07: every hold shows at once how far it is).
        Participant::HoldView hv = p.holdView(now);
        bool holding = hv.needMs > 0 && hv.heldMs < hv.needMs;
        if (holding && !_holding) _play(sound::Cue::Hold, hv.needMs - hv.heldMs);
        if (!holding && _holding && p.holdDoneMs() == _holdDoneMs && _out.stop)
            _out.stop(sound::Cue::Hold);
        _holding = holding;
        if (p.holdDoneMs() != _holdDoneMs) {
            _play(sound::Cue::Done);
            _holdDoneMs = p.holdDoneMs();
        }
        _directMode(p, now);
    }

   private:
    Out _out;
    bool _seen = false;
    bool _joinDue = false;  // admitted, the join cue waits for the first state
    Tones _tones = Tones::All;
    Participant::State _state = Participant::State::Normal;
    bool _roundKnown = false;
    uint16_t _roundId = 0;
    bool _open = false;
    bool _confirmed = false;
    uint8_t _val = kNoValue;
    bool _locked = false;
    uint8_t _person = 1;
    bool _answering = false;
    Participant::Outcome _outcome = Participant::Outcome::Unanswered;
    uint32_t _tickAt = 0;  // the next warning tick, 0 = none
    bool _holding = false;
    uint32_t _holdDoneMs = 0;
    uint32_t _deadline = 0;  // the deadline the ticks count toward
    bool _full = false;      // direct mode: the beat's full moment shows
    bool _rated = false;     // a rating shows
    BeatRating _rating = BeatRating::Miss;
    bool _directHold = false;
    bool _directDone = false;

    void _play(sound::Cue c, uint32_t holdMs = 0) {
        if (_out.feel) _out.feel(c);
        if (_out.play && allowed(_tones, c)) _out.play(c, holdMs);
    }
    // Personal input cues: an anonymous player only feels them.
    void _personal(sound::Cue c, bool anon) {
        if (!anon)
            _play(c);
        else if (_out.feel)
            _out.feel(c);
    }

   public:
    // Whether Töne t lets cue c play.
    static bool allowed(Tones t, sound::Cue c) {
        switch (t) {
            case Tones::All:
                return true;
            case Tones::Winners:
                return c == sound::Cue::Right || c == sound::Cue::Winner;
            default:
                return false;
        }
    }

   private:
    void _resetRound() {
        _roundKnown = false;
        _open = false;
        _tickAt = 0;
    }

    // The own answer goes in (lock) or is taken back (unlock); the race
    // turn comes to this device (buzz).
    void _input(const Participant& p, const Participant::Round& r, bool anon) {
        bool confirmed = p.confirmed();
        uint8_t val = p.value();
        bool locked = p.answerLocked();
        // Melden: called on sounds like the race turn.
        bool answering = p.answeringMe() || p.calledMe();
        bool hands = r.type == RoundType::Choice || r.raise;  // a raised hand locks like an answer
        // Buzzer teilen: a turn passing on is no answer of the next person.
        const uint8_t person = p.sharing() ? p.person() : 1;
        const bool passed = person != _person;
        _person = person;
        // Anonymous: _personal lets the own input be felt, without its sound.
        if (!passed && r.phase == Phase::Open) {
            if (hands && confirmed && !_confirmed && val != kNoValue)
                _personal(sound::Cue::Lock, anon);
            else if (r.type == RoundType::Scale && p.confirmEnter() && locked && !_locked)
                _personal(sound::Cue::Lock, anon);
            if ((hands || r.type == RoundType::Scale) && _val != kNoValue && val == kNoValue &&
                !answering)
                _personal(sound::Cue::Unlock, anon);
            if (answering && !_answering) _personal(sound::Cue::Buzz, anon);
        }
        _confirmed = confirmed;
        _val = val;
        _locked = locked;
        _answering = answering;
    }

    // The round's result for this device, once the answer review counts it:
    // right, wrong, or the race won.
    void _result(const Participant& p, const Participant::Round& r, bool anon) {
        if (anon || !r.reviewNoted || p.reviewCount() == 0) return;
        Participant::Outcome o = p.reviewOutcome(p.reviewCount() - 1);
        if (o == _outcome) return;
        _outcome = o;
        if (o == Participant::Outcome::Right)
            _play(r.type == RoundType::Race ? sound::Cue::Winner : sound::Cue::Right);
        else if (o == Participant::Outcome::Wrong)
            _play(sound::Cue::Wrong);
    }

    // Direct mode (docs/buzzer-api/direct.md): a click on every full moment
    // of the beat, the rating of each press, and the hold the game asked for.
    void _directMode(const Participant& p, uint32_t now) {
        if (!p.direct()) {
            _full = _rated = _directHold = false;
            return;
        }
        const Beat& b = p.beat();
        bool full = b.ringFull(now);
        if (full && !_full) _play(sound::Cue::Beat);
        _full = full;
        BeatRating r;
        bool rated = b.ringRating(now, r) && r != BeatRating::Double;
        if (rated && (!_rated || r != _rating))
            _play(r == BeatRating::Perfect ? sound::Cue::Perfect
                  : r == BeatRating::Good  ? sound::Cue::Good
                                           : sound::Cue::Miss);
        _rated = rated;
        if (rated) _rating = r;
        uint16_t fill = p.holdFill(now, 1);
        bool filling = fill != Participant::kHoldNone && fill != Participant::kHoldDone;
        bool done = fill == Participant::kHoldDone;
        if (filling && !_directHold)
            _play(sound::Cue::Hold, p.holdMs() - (uint32_t)fill * p.holdMs() / 256);
        if (done && !_directDone) _play(sound::Cue::Done);
        if (!filling && !done && _directHold && _out.stop) _out.stop(sound::Cue::Hold);
        _directHold = filling;
        _directDone = done;
    }

    // The last seconds of an answer time tick on the devices that still owe
    // an answer.
    void _countdown(const Participant& p, const Participant::Round& r, uint32_t now) {
        bool counting = (p.countdownMe() || p.answerOpen(now)) && r.deadlineKnown && !r.paused;
        if (!counting) {
            _tickAt = 0;
            return;
        }
        if (r.deadline != _deadline) {
            _deadline = r.deadline;
            _tickAt = 0;
        }
        int32_t left = (int32_t)(r.deadline - now);
        if (left <= 0) {
            _tickAt = 0;
            return;
        }
        if (_tickAt == 0) {
            // The next full second before the end, within kTickFromMs.
            uint32_t l = (uint32_t)left;
            uint32_t first = l > kTickFromMs ? kTickFromMs : (l / kTickEveryMs) * kTickEveryMs;
            if (first == 0) return;
            _tickAt = r.deadline - first;
        }
        if ((int32_t)(now - _tickAt) >= 0) {
            _play(sound::Cue::Tick);
            _tickAt += kTickEveryMs;
            if ((int32_t)(r.deadline - _tickAt) <= 0) _tickAt = r.deadline;  // stop at the end
        }
    }
};

}  // namespace game
