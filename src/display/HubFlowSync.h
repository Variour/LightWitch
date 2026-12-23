#pragma once
#include <stdint.h>
#include <string.h>

#include "../game/GameFrames.h"
#include "HubFlow.h"
#include "HubView.h"
#include "QuizLevel.h"

namespace display {

// The Ablauf on Tutor-Hubs (#593, docs/hub.md "At the tutor hub"). The main
// hub sends the list of its own session (FlowOut) when it changes and slowly
// repeated; a Tutor-Hub shows it and changes it (FlowIn). A change made there
// shows at once as waiting and counts once the main hub took it up; without
// an answer it is taken back. HubSync carries the frames and the actions.
//
// Host-testable: no Arduino, no display (test/host/hub_flow_sync_test.cpp).

// The list to show, whoever keeps it: the hub's own Ablauf (flowOf), later
// the one of a console.
struct FlowSource {
    bool on = false;  // there is a list a Tutor-Hub may change
    uint8_t count = 0, max = 0;
    const uint8_t* step = nullptr;
    const uint8_t* set = nullptr;
    const uint8_t* id = nullptr;
    const uint16_t* by = nullptr;
    bool quiz = false;   // a Zufallsquiz goes on after the steps
    bool empty = false;  // no question left
    uint8_t state = 0;   // HubView::quizState
    uint8_t level = 0;   // HubView::quizLevel
    uint8_t cat = 0xFF;  // the allowed Kategorie, its name and what is open
    const char* catName = "";
    uint16_t open = 0;
    const QuizQuestion* offer = nullptr;  // the question offered next
    bool closed = false;                  // its text stays hidden (Bedienen, #573)
};

inline FlowSource flowOf(const HubView& v) {
    FlowSource f;
    f.on = v.session && v.leads && !v.console;
    f.count = v.planCount;
    f.max = HubView::kPlanMax;
    f.step = v.plan;
    f.set = v.planSet;
    f.id = v.planId;
    f.by = v.planBy;
    f.quiz = v.quizOn && !v.quizOnce;
    f.empty = v.quizEmpty;
    f.state = v.quizState;
    f.level = v.quizLevel;
    f.cat = v.quizCat;
    f.open = v.quizAll.open;
    for (uint8_t i = 0; i < v.quizCatCount; i++)
        if (v.quizCats[i].id == v.quizCat) {
            f.catName = v.quizCats[i].name;
            f.open = v.quizCats[i].open;
        }
    f.offer = v.nextQ;
    f.closed = v.operating;
    return f;
}

inline uint32_t flowFnv(const void* p, size_t n, uint32_t h = 2166136261u) {
    const uint8_t* b = (const uint8_t*)p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}

// Names the question offered: never 0.
inline uint16_t flowOffer(const QuizQuestion* q) {
    if (!q) return 0;
    const uint32_t h = flowFnv(q->question, strnlen(q->question, sizeof(q->question)),
                               flowFnv(q->id, strnlen(q->id, sizeof(q->id))));
    const uint16_t s = (uint16_t)(h ^ (h >> 16));
    return s ? s : 1;
}

// The flow's commands on the list the main hub keeps (HubGame), its own or a
// Tutor-Hub's. mac[0] names the card, so one that moved or left meanwhile is
// still the one meant (HubView.h HubCmd PlanAdd).
template <uint8_t N>
struct FlowDo {
    static uint16_t by(const HubCmd& c) {
        return c.tutor ? (uint16_t)(c.mac[1] | c.mac[2] << 8) : 0;
    }
    // The card's place: by its id, else place i; N = it left.
    static uint8_t place(const Flow<N>& f, const HubCmd& c, uint8_t i) {
        if (c.mac[0]) return f.find(c.mac[0]);
        return i < f.count ? i : N;
    }
    // PlanAdd: before the card named, by its number, or at an end. Returns
    // the new card's place, N = the list is full.
    static uint8_t add(Flow<N>& f, const HubCmd& c) {
        uint8_t at = f.find(c.mac[0]);
        if (at >= N) at = PlanAddArg::at(c.b);
        if (at == 0xFF) at = PlanAddArg::front(c.b) ? 0 : f.count;
        if (at > f.count) at = f.count;
        if (!f.insert(at, c.a, PlanAddArg::set(c.b))) return N;
        f.by[at] = by(c);
        return at;
    }
    static void move(Flow<N>& f, const HubCmd& c) {
        const uint8_t to = f.move(place(f, c, c.a), (uint8_t)c.b);
        if (to < f.count) f.by[to] = by(c);
    }
    // PlanGo: the card seen as the next one still is.
    static bool goes(const Flow<N>& f, const HubCmd& c) {
        return f.count && (!c.mac[0] || c.mac[0] == f.id[0]);
    }
    // QuizSkip: the question seen is still offered.
    static bool skips(const HubCmd& c, const QuizQuestion* offer) {
        return !c.b || c.b == flowOffer(offer);
    }
};

// A question as one text and back: category, question, answers 1-4 and
// solution, each ended by game::kHubTextSep.
struct FlowText {
    static constexpr size_t kMax = (size_t)game::kHubTextPart * game::kHubTextParts;

    static size_t pack(const QuizQuestion& q, char* out, size_t cap) {
        size_t n = 0;
        auto put = [&](const char* s, size_t max) {
            size_t l = strnlen(s, max);
            if (n + l + 1 > cap) l = n + 1 < cap ? cap - n - 1 : 0;
            memcpy(out + n, s, l);
            n += l;
            if (n < cap) out[n++] = game::kHubTextSep;
        };
        put(q.category, sizeof(q.category));
        put(q.question, sizeof(q.question));
        for (uint8_t i = 0; i < 4; i++) put(i < q.count ? q.answers[i] : "", sizeof(q.answers[i]));
        put(q.solution, sizeof(q.solution));
        return n;
    }
    static void parse(const char* txt, size_t total, QuizQuestion& q) {
        memset(&q, 0, sizeof(q));
        char* fields[7] = {q.category,   q.question,   q.answers[0], q.answers[1],
                           q.answers[2], q.answers[3], q.solution};
        const size_t caps[7] = {sizeof(q.category),   sizeof(q.question),   sizeof(q.answers[0]),
                                sizeof(q.answers[1]), sizeof(q.answers[2]), sizeof(q.answers[3]),
                                sizeof(q.solution)};
        uint8_t f = 0;
        size_t at = 0;
        for (size_t i = 0; i < total && f < 7; i++) {
            const char c = txt[i];
            if (c == game::kHubTextSep) {
                f++;
                at = 0;
                continue;
            }
            if (c == 0) break;
            if (at + 1 < caps[f]) fields[f][at++] = c;
        }
    }
};

// ── Main hub ────────────────────────────────────────────────────────────────
class FlowOut {
   public:
    static constexpr uint32_t kGapMs = 200;     // between two frames
    static constexpr uint32_t kAgainMs = 400;   // a changed list goes out kCopies times
    static constexpr uint32_t kEveryMs = 6000;  // then the list
    static constexpr uint32_t kWordMs = 12000;  // and each word
    static constexpr uint8_t kCopies = 3;

    // The Tutor-Hubs left, or the list: everything goes out anew once there
    // is one again.
    void stop() {
        _hash = 0;
        _left = 0;
        _asked = 0;
        for (Word& w : _word) w = Word{};
    }

    // A Tutor-Hub's action the main hub took up (HubRequestMsg seq): the next
    // list says so.
    void took(uint16_t hub, uint16_t seq) {
        game::HubFlowAck* slot = nullptr;
        for (game::HubFlowAck& a : _ack) {
            if (a.hub == hub) {
                slot = &a;
                break;
            }
            if (!slot && !a.hub) slot = &a;
        }
        if (!slot) slot = &_ack[_ackNext++ % game::kHubFlowAcks];
        *slot = {hub, seq};
    }

    // A Tutor-Hub asks for the text of the question named offer.
    void ask(uint16_t offer) {
        if (_asked == offer) return;  // on its way
        _asked = offer;
        _part = _parts = 0;
    }

    // One frame at most into out (HubSyncHead left to the caller, at least
    // game::kMaxFrameLen bytes); returns its length, 0 = nothing to send.
    // Call sent() once it is out.
    size_t next(const FlowSource& f, uint8_t* out, uint32_t now) {
        if (!f.on) {
            stop();
            return 0;
        }
        if (_any && now - _lastAt < kGapMs) return 0;
        const uint16_t offer = flowOffer(f.offer);
        _what = What::List;
        game::HubFlowMsg& m = *(game::HubFlowMsg*)out;
        const size_t len = _list(f, offer, m);
        const uint32_t hash =
            flowFnv(out + sizeof(game::HubSyncHead), len - sizeof(game::HubSyncHead));
        if (hash != _hash) {
            _hash = hash;
            _left = kCopies;
            return len;
        }
        if (_left ? now - _listAt >= kAgainMs : now - _listAt >= kEveryMs) return len;
        // The text a Tutor-Hub asked for, then the words.
        if (_asked) {
            if (_asked != offer || f.closed)
                _asked = 0;
            else
                return _text(*f.offer, offer, out);
        }
        const char* words[2] = {f.catName ? f.catName : "", f.offer ? f.offer->category : ""};
        const uint16_t of[2] = {f.cat, offer};
        for (uint8_t i = 0; i < 2; i++) {
            Word& w = _word[i];
            if (!words[i][0]) continue;
            const uint32_t h = flowFnv(words[i], strlen(words[i]), of[i] + 1u);
            if (h != w.hash) {
                w.hash = h;
                w.left = 2;
            } else if (now - w.at < (w.left ? kAgainMs : kWordMs)) {
                continue;
            }
            game::HubFlowWordMsg& t = *(game::HubFlowWordMsg*)out;
            _what = i ? What::Offer : What::Cat;
            t.f.part = (uint8_t)game::HubFlowPart::Word;
            t.what = i;
            t.of = of[i];
            size_t l = strlen(words[i]);
            if (l > sizeof(t.text)) l = sizeof(t.text);
            t.len = (uint8_t)l;
            memcpy(t.text, words[i], l);
            return game::kHubFlowWordHeadLen + l;
        }
        return 0;
    }
    void sent(uint32_t now) {
        _any = true;
        _lastAt = now;
        switch (_what) {
            case What::List:
                _listAt = now;
                if (_left) _left--;
                return;
            case What::Cat:
            case What::Offer: {
                Word& w = _word[_what == What::Offer];
                w.at = now;
                if (w.left) w.left--;
                return;
            }
            case What::Text:
                if (++_part >= _parts) _asked = 0;
                return;
        }
    }

   private:
    enum class What : uint8_t { List, Cat, Offer, Text };
    struct Word {
        uint32_t hash = 0, at = 0;
        uint8_t left = 0;
    };
    What _what = What::List;
    bool _any = false;
    uint32_t _lastAt = 0, _listAt = 0, _hash = 0;
    uint8_t _left = 0;
    Word _word[2];
    uint16_t _asked = 0;  // the text wanted, 0 = none
    uint8_t _part = 0, _parts = 0;
    game::HubFlowAck _ack[game::kHubFlowAcks] = {};
    uint8_t _ackNext = 0;

    size_t _list(const FlowSource& f, uint16_t offer, game::HubFlowMsg& m) const {
        m.f.part = (uint8_t)game::HubFlowPart::List;
        m.flags =
            (uint8_t)((f.quiz ? game::kHubFlowQuiz : 0) | (f.empty ? game::kHubFlowEmpty : 0));
        m.catalog = (uint8_t)((f.state & 0x03) | (f.level & 0x07) << 2);
        m.cat = f.cat;
        m.open = f.open;
        m.offer = offer;
        m.max = f.max < game::kHubFlowSteps ? f.max : game::kHubFlowSteps;
        m.count = f.count < game::kHubFlowSteps ? f.count : game::kHubFlowSteps;
        m.each = sizeof(game::HubFlowStep);
        memcpy(m.ack, _ack, sizeof(m.ack));
        for (uint8_t i = 0; i < m.count; i++) m.step[i] = {f.id[i], f.step[i], f.set[i], f.by[i]};
        return game::kHubFlowHeadLen + (size_t)m.count * sizeof(game::HubFlowStep);
    }
    size_t _text(const QuizQuestion& q, uint16_t offer, uint8_t* out) {
        char text[FlowText::kMax];
        const size_t len = FlowText::pack(q, text, sizeof(text));
        _parts = (uint8_t)((len + game::kHubTextPart - 1) / game::kHubTextPart);
        _what = What::Text;
        game::HubFlowTextMsg& m = *(game::HubFlowTextMsg*)out;
        m.f.part = (uint8_t)game::HubFlowPart::Question;
        m.offer = offer;
        m.part = _part;
        m.parts = _parts;
        m.count = q.count > 4 ? 4 : q.count;
        m.correct = q.correct;
        const size_t at = (size_t)_part * game::kHubTextPart;
        size_t l = at < len ? len - at : 0;
        if (l > game::kHubTextPart) l = game::kHubTextPart;
        m.len = (uint8_t)l;
        memcpy(m.text, text + at, l);
        return game::kHubFlowTextHeadLen + l;
    }
};

// ── Tutor-Hub ───────────────────────────────────────────────────────────────
class FlowIn {
   public:
    using List = Flow<game::kHubFlowSteps>;
    static constexpr uint32_t kWaitMs = 3000;  // as HubSettings::kWaitMs
    static constexpr uint32_t kLostMs = 4000;  // how long "antwortet nicht" stands
    static constexpr uint32_t kAskMs = 1500;   // an incomplete text is asked for again
    static constexpr uint8_t kOps = 6;

    // self: this hub (flowHub).
    void begin(uint16_t self) { _self = self; }
    // Another session or hub followed: nothing known.
    void clear() {
        _known = _quiz = _empty = false;
        _base.count = _shown.count = _ops = 0;
        _grey = _lostAt = 0;
        _offer = 0;
        _nameOf = 0xFFFF;
        _text = _want = _wantNext = _nextAsk = false;
        _have = 0;
    }
    bool known() const { return _known; }
    uint16_t offer() const { return _offer; }

    // The actions of the Ablauf this hub sends (HubSync::forwards).
    static bool acts(HubCmd::Kind k) {
        switch (k) {
            case HubCmd::Kind::PlanAdd:
            case HubCmd::Kind::PlanMove:
            case HubCmd::Kind::PlanGo:
            case HubCmd::Kind::PlanEdit:
            case HubCmd::Kind::QuizSkip:
            case HubCmd::Kind::FlowAsk:
                return true;
            default:
                return false;
        }
    }

    // A frame of the main hub followed.
    void onFrame(const uint8_t* d, size_t len, uint32_t now) {
        if (len < sizeof(game::HubFlowHead)) return;
        switch ((game::HubFlowPart)d[offsetof(game::HubFlowHead, part)]) {
            case game::HubFlowPart::List:
                return _onList(d, len);
            case game::HubFlowPart::Word:
                return _onWord(d, len);
            case game::HubFlowPart::Question:
                return _onText(d, len, now);
            default:  // the client's Ablauf (HubCardsSync.h)
                return;
        }
    }

    // An action of this hub's screen on the list it shows: completes c for the
    // radio and shows it as waiting. False: it does not go (no list, a step
    // the main hub has not taken in yet, too many waiting).
    bool act(HubCmd& c, uint32_t now) {
        if (!_known) return false;
        if (c.kind == HubCmd::Kind::FlowAsk) {
            if (!_offer) return false;
            c.b = _offer;
            if (!_want) _wantAt = now;
            _want = true;
            _askAt = now;
            return true;
        }
        if (_ops >= kOps) return false;
        switch (c.kind) {
            case HubCmd::Kind::PlanAdd: {
                // Back at its place: named by the step it stood before.
                const uint8_t at = PlanAddArg::at(c.b);
                c.mac[0] = at < _shown.count ? _shown.id[at] : 0;
                if (_shown.count >= _max) return false;
                break;
            }
            case HubCmd::Kind::PlanGo:
                if (!_shown.count) return false;
                c.mac[0] = _shown.id[0];
                if (!c.mac[0]) return false;
                break;
            case HubCmd::Kind::QuizSkip:
                if (!_offer) return false;
                c.b = _offer;
                // Read here already: the next one's text comes along.
                _wantNext = _text;
                break;
            default:
                if (!c.mac[0] || _shown.find(c.mac[0]) >= _shown.count) return false;
        }
        Op& o = _op[_ops++];
        o.cmd = c;
        o.at = now;
        o.seq = 0;
        o.named = false;
        _replay();
        return true;
    }
    // The seq the action just taken by act() went out with.
    void sentAs(uint16_t seq) {
        if (!_ops || _op[_ops - 1].named) return;
        _op[_ops - 1].seq = seq;
        _op[_ops - 1].named = true;
    }

    // From the loop: takes back what the main hub left unanswered. Returns
    // the text to ask for, 0 = none; free: no action is on its way.
    uint16_t tick(bool free, uint32_t now) {
        bool late = false;
        for (uint8_t i = 0; i < _ops;) {
            if (now - _op[i].at < kWaitMs) {
                i++;
                continue;
            }
            _drop(i);
            late = true;
        }
        if (_want && !_text && now - _wantAt >= kWaitMs) {
            _want = false;
            late = true;
        }
        if (late) {
            _lostAt = now ? now : 1;
            _wantNext = false;
            _replay();
        }
        if (_lostAt && now - _lostAt >= kLostMs) _lostAt = 0;
        if (!_offer || !free) return 0;
        if (_nextAsk) {
            _nextAsk = false;
            _want = true;
            _wantAt = _askAt = now;
            return _offer;
        }
        if (_want && !_text && now - _askAt >= kAskMs) {
            _askAt = now;
            return _offer;
        }
        return 0;
    }

    // The list into the view of a Tutor-Hub that shows the main hub's session.
    void fill(HubView& v) const {
        v.planShared = _known && !v.console;
        v.planGrey = 0;
        v.planLost = _lostAt != 0;
        v.offerText = 0;
        v.planCount = 0;
        v.quizOn = v.quizOnce = v.quizOffer = v.quizEmpty = false;
        v.quizCatCount = 0;
        v.nextQ = v.quizQ = nullptr;
        if (!v.planShared) return;
        v.planCount = _shown.count < HubView::kPlanMax ? _shown.count : HubView::kPlanMax;
        for (uint8_t i = 0; i < v.planCount; i++) {
            v.plan[i] = _shown.step[i];
            v.planSet[i] = _shown.set[i];
            v.planId[i] = _shown.id[i];
            v.planBy[i] = _shown.by[i] == _self ? kFlowBySelf : _shown.by[i];
        }
        v.planGrey = (uint16_t)(_grey & 0xFFFF);
        v.quizOn = _quiz;
        v.quizState = _state;
        v.quizLevel = _level;
        v.quizCat = _cat;
        v.quizEmpty = _empty;
        v.quizAll = {HubView::kQuizAll, _open, _open, "Alle Kategorien", 0};
        if (_cat != HubView::kQuizAll) {
            v.quizCats[0] = {_cat, _open, _open, _nameOf == _cat ? _name[_nameAt] : "", 0};
            v.quizCatCount = 1;
        }
        if (!_offer) return;
        v.quizOffer = true;
        v.nextQ = &_q;
        v.offerText = _text ? 2 : _want ? 1 : 0;
    }

    // The list as shown and its waiting steps, a bit each.
    const List& shown() const { return _shown; }
    uint32_t grey() const { return _grey; }
    bool lost() const { return _lostAt != 0; }

   private:
    struct Op {
        HubCmd cmd;
        uint32_t at;
        uint16_t seq;
        bool named;
    };
    uint16_t _self = 0;
    bool _known = false;
    List _base, _shown;  // the main hub's list; with the changes waiting
    uint32_t _grey = 0;
    Op _op[kOps] = {};
    uint8_t _ops = 0;
    uint32_t _lostAt = 0;
    uint8_t _max = HubView::kPlanMax;
    bool _quiz = false, _empty = false;
    uint8_t _state = 0, _level = 0, _cat = HubView::kQuizAll;
    uint16_t _open = 0;
    // The Kategorie's name in one of two buffers: the display reads the one
    // the view points to while the other takes the next name.
    char _name[2][32] = {};
    uint8_t _nameAt = 0;
    uint16_t _nameOf = 0xFFFF;
    // The question offered: its category, once asked for its text.
    uint16_t _offer = 0;
    QuizQuestion _q = {};
    bool _text = false, _want = false, _wantNext = false, _nextAsk = false;
    uint32_t _wantAt = 0, _askAt = 0;
    char _txt[FlowText::kMax] = {};
    uint8_t _have = 0;

    void _drop(uint8_t i) {
        for (uint8_t k = i + 1; k < _ops; k++) _op[k - 1] = _op[k];
        _ops--;
    }

    // The main hub's list with the waiting changes on top, in order.
    void _replay() {
        _shown = _base;
        uint8_t marked[kOps] = {};
        for (uint8_t k = 0; k < _ops; k++) {
            const HubCmd& c = _op[k].cmd;
            const uint8_t i = _shown.find(c.mac[0]);
            switch (c.kind) {
                case HubCmd::Kind::PlanAdd: {
                    const uint8_t before = _shown.count;
                    const uint8_t at = PlanAddArg::at(c.b) != 0xFF && i < before ? i
                                       : PlanAddArg::front(c.b)                  ? 0
                                                                                 : before;
                    if (!_shown.insert(at, c.a, PlanAddArg::set(c.b))) break;
                    _shown.id[at] = 0;
                    _shown.by[at] = _self;
                    break;
                }
                case HubCmd::Kind::PlanMove:
                    // One on its way out stays in sight until it is.
                    if (i < _shown.count && c.b != 2) _shown.move(i, (uint8_t)c.b);
                    marked[k] = c.mac[0];
                    break;
                case HubCmd::Kind::PlanEdit:
                    _shown.edit(i, c.a, (uint8_t)(c.b >> 8));
                    marked[k] = c.mac[0];
                    break;
                case HubCmd::Kind::PlanGo:
                    marked[k] = c.mac[0];
                    break;
                case HubCmd::Kind::QuizSkip:
                    marked[k] = _shown.count ? _shown.id[0] : 0;
                    break;
                default:
                    break;
            }
        }
        _grey = 0;
        for (uint8_t i = 0; i < _shown.count; i++) {
            bool grey = !_shown.id[i];
            for (uint8_t k = 0; k < _ops && !grey; k++) grey = marked[k] == _shown.id[i];
            if (grey) _grey |= 1u << i;
        }
        // A Zufallsquiz without steps shows its next question as the only card.
        for (uint8_t k = 0; k < _ops && !_shown.count; k++)
            if (_op[k].cmd.kind == HubCmd::Kind::QuizSkip) _grey = 1;
    }

    void _onList(const uint8_t* d, size_t len) {
        if (len < game::kHubFlowHeadLen) return;
        game::HubFlowMsg m;
        memset(&m, 0, sizeof(m));
        memcpy(&m, d, game::kHubFlowHeadLen);
        if (m.each < sizeof(game::HubFlowStep) || m.count > game::kHubFlowSteps ||
            game::kHubFlowHeadLen + (size_t)m.count * m.each > len)
            return;
        List l;
        for (uint8_t i = 0; i < m.count; i++) {
            game::HubFlowStep s;
            memcpy(&s, d + game::kHubFlowHeadLen + (size_t)i * m.each, sizeof(s));
            l.step[i] = s.step;
            l.set[i] = s.set;
            l.id[i] = s.id;
            l.by[i] = s.by;
        }
        l.count = m.count;
        _base = l;
        _known = true;
        _max = m.max;
        _quiz = (m.flags & game::kHubFlowQuiz) != 0;
        _empty = (m.flags & game::kHubFlowEmpty) != 0;
        _state = m.catalog & 0x03;
        _level = (m.catalog >> 2) & 0x07;
        if (_level >= kQuizLevels) _level = (uint8_t)QuizLevel::Normal;
        _cat = m.cat;
        _open = m.open;
        if (m.offer != _offer) {
            _offer = m.offer;
            memset(&_q, 0, sizeof(_q));
            _text = _want = false;
            _have = 0;
            _nextAsk = _wantNext && _offer;
            if (_offer) _wantNext = false;
        }
        for (const game::HubFlowAck& a : m.ack) {
            if (a.hub != _self) continue;
            for (uint8_t i = 0; i < _ops;) {
                // Taken up with this seq or a later one; one far off is of
                // before a restart.
                if (_op[i].named && (uint16_t)(a.seq - _op[i].seq) < 64)
                    _drop(i);
                else
                    i++;
            }
        }
        _replay();
    }

    void _onWord(const uint8_t* d, size_t len) {
        if (len < game::kHubFlowWordHeadLen) return;
        game::HubFlowWordMsg m;
        memcpy(&m, d, game::kHubFlowWordHeadLen);
        const size_t l = m.len;
        if (l > sizeof(m.text) || game::kHubFlowWordHeadLen + l > len) return;
        const char* text = (const char*)d + game::kHubFlowWordHeadLen;
        if (m.what == 0) {
            const size_t n = l < sizeof(_name[0]) ? l : sizeof(_name[0]) - 1;
            const char* old = _name[_nameAt];
            if (_nameOf == m.of && strlen(old) == n && memcmp(old, text, n) == 0) return;
            _nameAt ^= 1;
            memset(_name[_nameAt], 0, sizeof(_name[0]));
            memcpy(_name[_nameAt], text, n);
            _nameOf = m.of;
        } else if (m.what == 1 && m.of == _offer && _offer && !_text) {
            const size_t n = l < sizeof(_q.category) ? l : sizeof(_q.category) - 1;
            memset(_q.category, 0, sizeof(_q.category));
            memcpy(_q.category, text, n);
        }
    }

    void _onText(const uint8_t* d, size_t len, uint32_t now) {
        // Also what another Tutor-Hub asked for: only this one's own shows.
        if (len < game::kHubFlowTextHeadLen || !_want || _text) return;
        game::HubFlowTextMsg m;
        memcpy(&m, d, game::kHubFlowTextHeadLen);
        const size_t l = m.len;
        if (!_offer || m.offer != _offer || !m.parts || m.parts > game::kHubTextParts ||
            m.part >= m.parts || l > game::kHubTextPart || game::kHubFlowTextHeadLen + l > len)
            return;
        if (!_have) memset(_txt, 0, sizeof(_txt));
        memcpy(_txt + (size_t)m.part * game::kHubTextPart, d + game::kHubFlowTextHeadLen, l);
        _have |= (uint8_t)(1u << m.part);
        _wantAt = now;
        if (_have != (uint8_t)((1u << m.parts) - 1)) return;
        FlowText::parse(_txt, (size_t)m.parts * game::kHubTextPart, _q);
        _q.count = m.count > 4 ? 4 : m.count;
        _q.correct = m.correct;
        _text = true;
        _want = false;
    }
};

}  // namespace display
