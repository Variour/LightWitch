#pragma once
#include <stdint.h>
#include <string.h>

#include "../game/GameConfig.h"
#include "../game/GameTypes.h"
#include "HubView.h"

namespace display {

// The rounds of a session that are over, for the Zeitstrahl in Ablauf and
// for corrections (#589, docs/glossary.md "Corrections").

// One round as it stands: with its last correction. The hub keeps the
// session's own (HubRounds); a saved session's come from its protokoll.csv
// (HubLogRows.h).
struct PastRound {
    uint16_t round;  // the round's id, 0 in a saved session
    uint16_t no;     // as shown and in the log's column Runde
    game::RoundType type;
    uint8_t step;    // as in the flow (kHubPlanRandom, preset | flags), kNoStep: none
    bool raise;      // Melden
    bool catalog;    // a Zufallsfrage
    bool ask;        // has right answers: a choice that is no Abstimmung
    bool anonymous;  // at least one player played it anonymously
    bool struck;     // Gestrichen: it counts nowhere
    bool fixed;      // its result was corrected after the next round started
    bool feedback;   // no round: the counts of the Feedback-Buzzers, a saved one's
    bool told;       // corrected or struck at least once: Tutor-Hubs hear of it
    uint8_t keys;    // choice: its answers, bit v - 1 for the value v
    uint8_t rights;  // choice: the right ones, 0 = not resolved
    uint8_t min, max;
    uint16_t of;        // members that count in it (HubView::inRound)
    uint16_t answered;  // of them with an answer
    uint16_t counts[HubView::kMaxValue + 1];
    uint8_t orderCount;  // race: the arrivals, each with its Urteil (Verdict)
    uint16_t order[HubView::kOrder];
    uint8_t verdict[HubView::kOrder];
    // The question; in a saved session the result as words where the round
    // has none.
    char text[72];

    static constexpr uint8_t kNoStep = 0xFE;

    uint16_t rightCount() const {
        uint16_t n = 0;
        for (uint8_t v = 1; v <= 5; v++)
            if (rights & (1u << (v - 1))) n += counts[v];
        return n;
    }
    bool race() const { return type == game::RoundType::Race && !raise; }
};

// The Urteil on a player of a Schnellrunde (HubView::verdicts).
enum class Verdict : uint8_t { Open = 0, Right = 1, Wrong = 2 };

// A round's verdicts, packed with two bits per arrival (HubStateMsg).
inline uint16_t packVerdicts(const uint8_t* v, uint8_t count) {
    uint16_t bits = 0;
    for (uint8_t i = 0; i < count && i < HubView::kOrder; i++)
        bits |= (uint16_t)((v[i] & 3u) << (2 * i));
    return bits;
}
inline void unpackVerdicts(uint16_t bits, uint8_t* v) {
    for (uint8_t i = 0; i < HubView::kOrder; i++) v[i] = (uint8_t)((bits >> (2 * i)) & 3u);
}

// Gives arrival i the verdict. One player wins a Schnellrunde: a new right
// one opens the one before.
inline void setVerdict(uint8_t* v, uint8_t count, uint8_t i, Verdict verdict) {
    if (i >= count) return;
    if (verdict == Verdict::Right)
        for (uint8_t k = 0; k < count; k++)
            if (v[k] == (uint8_t)Verdict::Right) v[k] = (uint8_t)Verdict::Open;
    v[i] = (uint8_t)verdict;
}

// The verdicts of the running Schnellrunde in the order they were given, so
// the last one can be taken back and any of them changed.
class RaceVerdicts {
   public:
    static constexpr uint8_t kMax = 40;

    void clear() { _count = 0; }
    uint8_t count() const { return _count; }
    Verdict of(uint16_t n) const {
        const uint8_t i = _find(n);
        return i < _count ? _v[i] : Verdict::Open;
    }
    // n is rated: its verdict is now the last one given.
    void set(uint16_t n, Verdict v) {
        _drop(_find(n));
        if (v == Verdict::Open || !n) return;
        if (v == Verdict::Right) _drop(_right());
        if (_count == kMax) _drop(0);
        _n[_count] = n;
        _v[_count++] = v;
    }
    // Takes the last verdict back; returns its player, 0 = there was none.
    uint16_t takeBack() { return _count ? _n[--_count] : 0; }
    uint16_t winner() const {
        const uint8_t i = _right();
        return i < _count ? _n[i] : 0;
    }
    // The last one rated wrong, 0 = none.
    uint16_t lastWrong() const {
        for (uint8_t i = _count; i-- > 0;)
            if (_v[i] == Verdict::Wrong) return _n[i];
        return 0;
    }
    // The round as a program set it: its winner (0 = none), rated wrong or
    // right.
    void seen(uint16_t winner, bool wrong) {
        if (!winner) return clear();
        set(winner, wrong ? Verdict::Wrong : Verdict::Right);
        if (wrong) _drop(_right());
    }

   private:
    uint16_t _n[kMax] = {};
    Verdict _v[kMax] = {};
    uint8_t _count = 0;

    uint8_t _find(uint16_t n) const {
        uint8_t i = 0;
        while (i < _count && _n[i] != n) i++;
        return i;
    }
    uint8_t _right() const {
        uint8_t i = 0;
        while (i < _count && _v[i] != Verdict::Right) i++;
        return i;
    }
    void _drop(uint8_t i) {
        if (i >= _count) return;
        _count--;
        for (; i < _count; i++) {
            _n[i] = _n[i + 1];
            _v[i] = _v[i + 1];
        }
    }
};

// The rounds of the running session. Fed from the view each loop: on a main
// hub with its own session, on a Tutor-Hub with the one it follows. The main
// hub also keeps, in RAM only, each number's answer of the rounds it shows
// per device, so a correction can count the points again; anonymous rounds
// and players leave none.
class HubRounds {
   public:
    static constexpr uint8_t kMax = 24;

    // Every loop, once the view shows the session (after HubSync::fillView).
    void track(const HubView& v) {
        if (!v.session || v.sessionId != _session) {
            if (_count) _gen++;
            // The rounds of the session that ended stay to look at.
            if (v.session) {
                _kept = 0;
                _dropped = 0;
            } else if (_count) {
                _kept = _count;
            }
            _count = 0;
            _fixes = 0;
            _live = 0;
            _session = v.session ? v.sessionId : 0;
            if (!v.session) return;
        }
        const bool tutor = v.role == game::kHubRoleTutor;
        const bool round = v.round && v.type != game::RoundType::Idle &&
                           v.type != game::RoundType::Move && v.opened && !v.practice;
        // The round taken back while open counts nowhere; a Tutor-Hub sees
        // the devices go blank.
        if (_live && (!round || v.round != _live)) {
            const PastRound* p = find(_live);
            if (p && _liveOpen && (tutor ? !round : v.withdrawn == _live)) _remove(_index(_live));
            _live = 0;
        }
        if (tutor) _hear(v);
        if (!round) return;
        const bool closed = v.phase == game::Phase::Closed;
        // An open round counts once somebody answered: a program may start
        // the next one without closing it.
        const uint8_t at = _index(v.round);
        if (at == _count && !closed && !v.answered) return;
        _live = v.round;
        _liveOpen = !closed;
        PastRound p = _of(v);
        if (at < _count) {
            // Reopened after a correction: it stays marked.
            p.struck = _r[at].struck;
            p.fixed = _r[at].fixed;
            p.told = _r[at].told;
            if (memcmp(&p, &_r[at], sizeof(p)) == 0) return;
            _r[at] = p;
        } else {
            if (_count == kMax) {
                _remove(0);
                _dropped++;
            }
            memset(_value[_count], game::kNoValue, kValues);
            _r[_count++] = p;
        }
        _gen++;
    }

    const PastRound* rounds() const { return _r; }
    uint8_t count() const { return _count; }
    // After the session, until the next one: its rounds still in rounds(),
    // and how many it had ("Sitzung beendet", HubEnd).
    uint8_t kept() const { return _kept; }
    uint16_t total() const { return (uint16_t)(_dropped + (_count ? _count : _kept)); }
    // Changes with every change of the list.
    uint16_t gen() const { return _gen; }
    const PastRound* find(uint16_t round) const {
        const uint8_t i = _index(round);
        return i < _count ? &_r[i] : nullptr;
    }

    // Main hub: number n's answer in the round, game::kNoValue = none or
    // anonymous.
    void keepValue(uint16_t round, uint16_t n, uint8_t value) {
        const uint8_t i = _index(round);
        if (i < _count && n < kValues) _value[i][n] = value;
    }
    // Whether number n has a point from the round as it stands.
    bool point(uint16_t round, uint16_t n) const {
        const uint8_t i = _index(round);
        if (i >= _count || n >= kValues || _r[i].struck) return false;
        const uint8_t v = _value[i][n];
        return v >= 1 && v <= 5 && ((_r[i].rights >> (v - 1)) & 1);
    }

    // ── Corrections ──────────────────────────────────────────────────────────
    // Each returns whether the round changed. A struck round is taken back
    // first.
    bool correct(uint16_t round, uint8_t rights, uint32_t now) {
        PastRound* p = _at(round);
        if (!p || p->struck || p->type != game::RoundType::Choice || (rights & ~p->keys) ||
            rights == p->rights)
            return false;
        p->rights = rights;
        p->fixed = true;
        return _tell(*p, now);
    }
    bool verdict(uint16_t round, uint16_t n, Verdict verdict, uint32_t now) {
        PastRound* p = _at(round);
        if (!p || p->struck || !p->race()) return false;
        for (uint8_t i = 0; i < p->orderCount; i++) {
            if (p->order[i] != n || p->verdict[i] == (uint8_t)verdict) continue;
            setVerdict(p->verdict, p->orderCount, i, verdict);
            p->fixed = true;
            return _tell(*p, now);
        }
        return false;
    }
    bool strike(uint16_t round, bool on, uint32_t now) {
        PastRound* p = _at(round);
        if (!p || p->struck == on) return false;
        p->struck = on;
        return _tell(*p, now);
    }

    // Main hub: the view's correction for the Tutor-Hubs (HubView::fix): the
    // last one for kFixShowMs, then every corrected round in turn.
    void fillFix(HubView& v, uint32_t now) const {
        v.fix = HubView::RoundFix{};
        v.fixGen = _fixes;
        if (!_fixes) return;
        const PastRound* p = now - _fixAt < kFixShowMs ? find(_fixRound) : nullptr;
        if (!p) {
            uint8_t n = 0;
            for (uint8_t i = 0; i < _count; i++) n += _r[i].told;
            if (!n) return;
            uint8_t k = (uint8_t)((now / kFixTurnMs) % n);
            for (uint8_t i = 0; i < _count && !p; i++)
                if (_r[i].told && !k--) p = &_r[i];
        }
        v.fix.round = p->round;
        v.fix.rights = p->rights;
        v.fix.struck = p->struck;
        v.fix.verdicts = packVerdicts(p->verdict, p->orderCount);
    }

   private:
    static constexpr uint16_t kValues = game::kMaxNumber + 1;
    static constexpr uint32_t kFixShowMs = 6000;
    static constexpr uint32_t kFixTurnMs = 2000;

    PastRound _r[kMax] = {};
    uint8_t _count = 0;
    uint8_t _kept = 0;
    uint16_t _dropped = 0;  // the session's first ones, the list was full
    uint16_t _gen = 0;
    uint16_t _session = 0;
    uint16_t _live = 0;  // the round tracked now
    bool _liveOpen = false;
    uint8_t _value[kMax][kValues] = {};
    uint8_t _fixes = 0;  // corrections of the session, 0 = none
    uint16_t _fixRound = 0;
    uint32_t _fixAt = 0;

    uint8_t _index(uint16_t round) const {
        uint8_t i = 0;
        while (i < _count && _r[i].round != round) i++;
        return i;
    }
    PastRound* _at(uint16_t round) {
        const uint8_t i = _index(round);
        return round && i < _count ? &_r[i] : nullptr;
    }
    void _remove(uint8_t i) {
        if (i >= _count) return;
        _count--;
        memmove(&_r[i], &_r[i + 1], sizeof(PastRound) * (_count - i));
        memmove(_value[i], _value[i + 1], (size_t)kValues * (_count - i));
        _gen++;
    }

    // The Tutor-Hubs hear of the round from now on.
    bool _tell(PastRound& p, uint32_t now) {
        p.told = true;
        _gen++;
        if (++_fixes == 0) _fixes = 1;
        _fixRound = p.round;
        _fixAt = now;
        return true;
    }

    // Tutor-Hub: a correction the main hub reports.
    void _hear(const HubView& v) {
        PastRound* p = v.fix.round && v.fix.round != v.round ? _at(v.fix.round) : nullptr;
        if (!p) return;
        PastRound n = *p;
        n.rights = v.fix.rights;
        n.struck = v.fix.struck;
        unpackVerdicts(v.fix.verdicts, n.verdict);
        for (uint8_t i = n.orderCount; i < HubView::kOrder; i++) n.verdict[i] = 0;
        if (memcmp(&n, p, sizeof(n)) == 0) return;
        n.fixed = n.fixed || n.rights != p->rights ||
                  memcmp(n.verdict, p->verdict, sizeof(n.verdict)) != 0;
        *p = n;
        _gen++;
    }

    static PastRound _of(const HubView& v) {
        PastRound p;
        memset(&p, 0, sizeof(p));
        p.round = v.round;
        p.no = v.roundNo;
        p.type = v.type;
        p.raise = v.raise;
        p.catalog = v.quizAsking;
        const bool own = v.roundPreset < kHubPresetCount;
        p.step = v.quizAsking ? kHubPlanRandom
                 : own        ? (uint8_t)(v.roundPreset | (v.roundQuiz ? kHubQuiz : 0) |
                                   (v.multi ? kHubMulti : 0) |
                                   (v.type == game::RoundType::Votes ? kHubVotes : 0))
                              : PastRound::kNoStep;
        const bool choice = v.type == game::RoundType::Choice;
        p.ask = choice && !v.roundPoll && (v.quizAsking || !own || v.roundQuiz || v.rights);
        p.anonymous = v.anonymous;
        static const game::Key kKeys[5] = {game::Key::Up, game::Key::Right, game::Key::Down,
                                           game::Key::Left, game::Key::Enter};
        if (choice || v.type == game::RoundType::Votes)
            for (uint8_t i = 0; i < 5; i++)
                if (v.keyMask & (1u << (uint8_t)kKeys[i])) p.keys |= (uint8_t)(1u << i);
        p.rights = choice ? v.rights : 0;
        p.min = v.min;
        p.max = v.max;
        p.of = v.inRound();
        p.answered = v.answered;
        memcpy(p.counts, v.counts, sizeof(p.counts));
        if (p.race()) {
            p.orderCount = v.orderCount;
            memcpy(p.order, v.order, sizeof(uint16_t) * v.orderCount);
            memcpy(p.verdict, v.verdicts, v.orderCount);
        }
        if (v.roundQ) copyText(p.text, sizeof(p.text), v.roundQ->question);
        return p;
    }

   public:
    // s cut to the room in out with "…", never inside an UTF-8 character.
    static void copyText(char* out, size_t cap, const char* s) {
        size_t n = strlen(s);
        const bool cut = n >= cap;
        if (cut) {
            n = cap - 4;
            while (n && ((uint8_t)s[n] & 0xC0) == 0x80) n--;
        }
        memcpy(out, s, n);
        memcpy(out + n, cut ? "…" : "", cut ? 4 : 1);
    }
};

}  // namespace display
