// The Ablauf a client on the USB link leads, on the hub's screen (#593,
// docs/usb-link.md "The client's Ablauf"): cards with a title and a line,
// what each of them allows, the choices to pick from, and the taps on it. The
// client owns the list. A tap at the hub waits until the client sends the
// list back with the tap's number; the hub knows no rule of the quiz.
//
// Host-testable: no Arduino, no display (test/host/hub_cards_test.cpp).
#pragma once

#include <stdint.h>
#include <string.h>

namespace display {

// What a tap asks the client for. The values travel on the radio
// (HubCmd::Kind::CardDo): append only. The first seven are what a card allows
// (HubCard::can), a bit each.
enum class CardDo : uint8_t {
    Up,
    Down,
    Skip,
    Remove,
    Redraw,
    Category,
    Style,
    Add,
    Undo,
    Open,
};
static constexpr uint8_t kCardDos = 10, kCardCans = 7;
static constexpr const char* kCardDoName[kCardDos] = {
    "up", "down", "skip", "remove", "redraw", "category", "style", "add", "undo", "open"};

// The lists to choose from, and what "In den Ablauf" adds.
enum class CardList : uint8_t { Category, Game, Style, Break };
static constexpr uint8_t kCardLists = 4;
static constexpr const char* kCardListName[kCardLists] = {"category", "game", "style", "break"};
enum class CardAdd : uint8_t { Question, Game, Standings, Break };
static constexpr uint8_t kCardAdds = 4;
static constexpr const char* kCardAddName[kCardAdds] = {"question", "game", "standings", "break"};

struct HubCard {
    enum class Kind : uint8_t { Question, Game, Standings, Break, Step };
    static constexpr uint8_t kKinds = 5;
    static constexpr uint8_t kTitle = 48, kLine = 64;
    static constexpr uint8_t kNow = 1 << 0, kLocked = 1 << 1, kAfter = 1 << 2;
    static constexpr uint8_t kNone = 0xFF;  // no category, no style

    uint8_t key = 0;
    bool here = false;  // its content came; until then its place stays empty
    Kind kind = Kind::Step;
    uint8_t flags = 0;
    uint8_t can = 0;  // bit per CardDo
    uint8_t category = kNone, style = kNone;
    uint32_t styles = 0;  // the styles this question takes, bit per place in the list
    char title[kTitle] = {};
    char line[kLine] = {};

    bool now() const { return (flags & kNow) != 0; }
    bool locked() const { return (flags & kLocked) != 0; }
    bool after() const { return (flags & kAfter) != 0; }
    bool allows(CardDo d) const {
        return !locked() && (uint8_t)d < kCardCans && ((can >> (uint8_t)d) & 1);
    }
};

struct CardChoices {
    static constexpr uint8_t kMax = 32, kLabel = 32;
    uint8_t n = 0;  // entries of the whole list
    uint8_t have = 0;
    char label[kMax][kLabel] = {};
};

// A question's text, only for a card someone opened. It has no solution.
struct CardText {
    static constexpr uint8_t kAnswers = 5, kQuestion = 204, kAnswer = 84;
    uint8_t key = 0;
    uint8_t count = 0;
    char question[kQuestion] = {};
    char answers[kAnswers][kAnswer] = {};
};

// A tap on the list.
struct CardTap {
    static constexpr uint8_t kNoValue = 0xFF;
    CardDo act = CardDo::Open;
    uint8_t key = 0;
    uint8_t value = kNoValue;  // place in the list it was picked from
    CardAdd what = CardAdd::Question;
    bool placed = false;  // after says where, else the client finds the place
    uint8_t after = 0;    // the card the new one goes behind, 0 = comes next

    bool valid() const {
        if ((uint8_t)act >= kCardDos || (uint8_t)what >= kCardAdds) return false;
        return key || act == CardDo::Add || act == CardDo::Undo;
    }
};

// The list as the screen shows it, with what this hub waits for.
struct HubCards {
    static constexpr uint8_t kMax = 12, kTitle = 32, kUndo = 48, kNote = 96;
    enum class Text : uint8_t { None, Asked, Here, Lost };

    bool on = false;
    char title[kTitle] = {};
    uint8_t count = 0;
    HubCard card[kMax];
    uint8_t more = 0;
    bool add = false, free = false;
    char undo[kUndo] = {};
    char why[kNote] = {};
    CardChoices list[kCardLists];

    // A tap of this hub on its way (waitKey: its card, 0 = none); the client
    // left the last one unanswered; why it refused it.
    bool waiting = false, lost = false;
    uint8_t waitKey = 0;
    char note[kNote] = {};
    // The text of the card open here.
    Text state = Text::None;
    CardText text;

    // The place of a card, kMax = it is not in the list.
    uint8_t find(uint8_t key) const {
        for (uint8_t i = 0; key && i < count; i++)
            if (card[i].key == key) return i;
        return kMax;
    }
    bool complete() const {
        for (uint8_t i = 0; i < count; i++)
            if (!card[i].here) return false;
        return true;
    }
    // The cards that come: the running one stands first.
    uint8_t first() const { return count && card[0].here && card[0].now() ? 1 : 0; }
    const CardChoices& choices(CardList l) const { return list[(uint8_t)l]; }

    // The order: cards that stay keep their content, the others go.
    void order(const uint8_t* keys, uint8_t n) {
        if (n > kMax) n = kMax;
        uint8_t kept = 0;
        for (uint8_t i = 0; i < count; i++) {
            bool stays = false;
            for (uint8_t k = 0; k < n; k++) stays |= keys[k] == card[i].key;
            if (stays && kept++ != i) card[kept - 1] = card[i];
        }
        for (uint8_t i = 0; i < n; i++) {
            uint8_t at = i;
            while (at < kept && card[at].key != keys[i]) at++;
            HubCard c;
            c.key = keys[i];
            if (at < kept)
                c = card[at];
            else
                kept++;  // a new one: the rest moves on
            for (uint8_t k = at < kept ? at : (uint8_t)(kept - 1); k > i; k--)
                card[k] = card[k - 1];
            card[i] = c;
        }
        count = n;
    }
};

// ms have gone by since `at`. A frame's time may be a little after the `now`
// of the loop that takes it in, which is no time yet.
inline bool cardsPast(uint32_t now, uint32_t at, uint32_t ms) {
    return (int32_t)(now - at) >= (int32_t)ms;
}

// The list and the taps of one hub, the same on the main hub and on a
// Tutor-Hub: when the screen takes a change over, and how long a tap waits.
class CardsBoard {
   public:
    static constexpr uint32_t kWaitMs = 3000;  // as HubSettings::kWaitMs
    static constexpr uint32_t kSayMs = 4000;   // how long a note or "antwortet nicht" stands
    static constexpr uint32_t kQuietMs = 40;   // lines that belong together have all come

    // The list for the screen, nullptr = none; gen() counts its changes.
    const HubCards* shown() const { return _ready && _l.on ? &_l : nullptr; }
    uint16_t gen() const { return _gen; }
    // Lines or frames still come that belong to the last ones.
    bool settled() const { return !_dirty; }

    void clear() {
        const bool was = _l.on || _ready;
        _l.on = _ready = _dirty = false;
        _empty();
        if (was) _gen++;
    }

   protected:
    HubCards _l;

    void _empty() {
        _l.title[0] = _l.undo[0] = _l.why[0] = _l.note[0] = 0;
        _l.count = _l.more = 0;
        _l.add = _l.free = _l.waiting = _l.lost = false;
        _l.waitKey = 0;
        for (CardChoices& c : _l.list) c.n = c.have = 0;
        _l.state = HubCards::Text::None;
        _l.text = CardText{};
        _sayAt = 0;
    }
    void _changed(uint32_t now) {
        if (!_dirty) _dirtyAt = now;
        _dirty = true;
        _lastAt = now;
    }

    // A tap of this hub, seq its number. False: one waits already, or the
    // list has no such card.
    bool _begin(const CardTap& t, uint32_t now) {
        if (!_l.on || !t.valid()) return false;
        if (t.key && _l.find(t.key) >= HubCards::kMax) return false;
        if (t.act == CardDo::Open) {
            if (_l.state != HubCards::Text::Asked || _l.text.key != t.key) {
                _l.text = CardText{};
                _l.text.key = t.key;
                _l.state = HubCards::Text::Asked;
                _textAt = now;
            }
            _gen++;
            return true;
        }
        if (_l.waiting) return false;
        _l.waiting = true;
        _l.waitKey = t.act == CardDo::Add ? 0 : t.key;
        _l.lost = false;
        _l.note[0] = 0;
        _sayAt = 0;
        _waitAt = now;
        _gen++;
        return true;
    }
    // The client answered it; note: why it refused it, or "". Asked for a
    // text, that is the answer for a card that left.
    void _answered(CardDo act, const char* note, uint32_t now) {
        if (act == CardDo::Open) {
            if (_l.state == HubCards::Text::Asked) _l.state = HubCards::Text::Lost;
        } else {
            _l.waiting = false;
            _l.waitKey = 0;
        }
        _said(note, now);
    }
    void _said(const char* note, uint32_t now) {
        if (note[0]) {
            memset(_l.note, 0, sizeof(_l.note));
            strncpy(_l.note, note, sizeof(_l.note) - 1);
            _sayAt = now ? now : 1;
        }
        _changed(now);
    }
    void _textCame(const CardText& t) {
        if (_l.state == HubCards::Text::None || _l.text.key != t.key) return;
        _l.text = t;
        _l.state = HubCards::Text::Here;
        _gen++;
    }
    // A card with a new content: the text read before is the old one's.
    void _textOld(uint8_t key) {
        if (_l.state != HubCards::Text::Here || _l.text.key != key) return;
        _l.state = HubCards::Text::None;
        _l.text = CardText{};
    }
    // all: everything the list names has come; settle: the longest a change
    // waits for the rest of it.
    void _tick(uint32_t now, bool all, uint32_t settle) {
        if (_l.waiting && cardsPast(now, _waitAt, kWaitMs)) {
            _l.waiting = false;
            _l.waitKey = 0;
            _l.lost = true;
            _sayAt = now ? now : 1;
            _gen++;
        }
        if (_l.state == HubCards::Text::Asked && cardsPast(now, _textAt, kWaitMs)) {
            _l.state = HubCards::Text::Lost;
            _gen++;
        }
        if (_sayAt && cardsPast(now, _sayAt, kSayMs)) {
            _sayAt = 0;
            _l.lost = false;
            _l.note[0] = 0;
            _gen++;
        }
        if (!_dirty) return;
        if (!(all && cardsPast(now, _lastAt, kQuietMs)) && !cardsPast(now, _dirtyAt, settle))
            return;
        _dirty = false;
        _ready = _l.on;
        _gen++;
    }

   private:
    bool _ready = false, _dirty = false;
    uint16_t _gen = 0;
    uint32_t _dirtyAt = 0, _lastAt = 0;
    uint32_t _waitAt = 0, _textAt = 0, _sayAt = 0;
};

// The main hub's side: the client's list, the taps made here and at its
// Tutor-Hubs on their way to the client. HubCardsLink.h reads and writes the
// lines, HubCardsSync.h serves the Tutor-Hubs.
class CardsDesk : public CardsBoard {
   public:
    static constexpr uint32_t kSettleMs = 400;
    // One change and one opened card for this hub and four Tutor-Hubs each.
    static constexpr uint8_t kTaps = 10;

    // A tap for the client. from: display::flowHub of the Tutor-Hub, 0 = this
    // hub; req: the number that hub gave it; name: the hub's name.
    struct Tap {
        CardTap tap;
        uint16_t seq = 0;  // 0 = free
        uint16_t from = 0, req = 0;
        char name[16] = {};
        bool told = false;  // its line went out
        uint32_t at = 0;
    };
    // The answer to a Tutor-Hub's last tap.
    struct Ack {
        uint16_t hub = 0, req = 0;
        char note[HubCards::kNote] = {};
    };

    HubCards& edit() { return _l; }

    // A new client, or the link closed.
    void reset() {
        clear();
        for (Tap& t : _taps) t = Tap{};
        _tutorText = CardText{};
    }
    // `hub flow` took the list off, or put one up.
    void on(bool on, uint32_t now) {
        if (!on) return reset();
        if (!_l.on) {
            _empty();
            _l.on = true;
        }
        _changed(now);
    }
    void changed(uint32_t now) { _changed(now); }
    void cardChanged(uint8_t key, uint32_t now) {
        _textOld(key);
        _changed(now);
    }

    bool tap(const CardTap& t, uint16_t from, uint16_t req, const char* name, uint32_t now) {
        if (!_l.on || !t.valid()) return false;
        if (!from && !_begin(t, now)) return false;
        Tap* slot = nullptr;
        // One at a time per hub: a later one of a Tutor-Hub takes its place.
        for (Tap& s : _taps)
            if (s.seq && s.from == from && (s.tap.act == CardDo::Open) == (t.act == CardDo::Open))
                slot = &s;
        for (Tap& s : _taps)
            if (!s.seq && !slot) slot = &s;
        if (!slot) slot = &_taps[_seq % kTaps];
        *slot = Tap{};
        slot->tap = t;
        if (++_seq == 0) _seq = 1;
        slot->seq = _seq;
        slot->from = from;
        slot->req = req;
        strncpy(slot->name, name && name[0] ? name : "Hub", sizeof(slot->name) - 1);
        slot->at = now;
        return true;
    }
    // The next tap whose line has not gone out, nullptr = none; told() once
    // it has.
    const Tap* next() const {
        const Tap* first = nullptr;
        for (const Tap& t : _taps)
            if (t.seq && !t.told && (!first || (int16_t)(t.seq - first->seq) < 0)) first = &t;
        return first;
    }
    void told(uint16_t seq) {
        for (Tap& t : _taps)
            if (t.seq == seq) t.told = true;
    }

    // The client sent the list with this tap's number.
    void answer(uint16_t seq, const char* note, uint32_t now) {
        for (Tap& t : _taps) {
            if (!t.seq || t.seq != seq) continue;
            if (t.from)
                _ackTo(t, note);
            else
                _answered(t.tap.act, note, now);
            t = Tap{};
            return;
        }
    }
    // `hub text`: for the hubs that opened this card. The client also sends it
    // unasked, when an opened card holds another question.
    void text(const CardText& t) {
        _textCame(t);
        bool tutor = _tutorText.key == t.key;
        for (Tap& s : _taps) {
            if (!s.seq || s.tap.act != CardDo::Open || s.tap.key != t.key) continue;
            if (s.from) tutor = true;
            s = Tap{};
        }
        if (!tutor) return;
        _tutorText = t;
        _tutorTextNo++;
    }

    void tick(uint32_t now) {
        for (Tap& t : _taps)
            if (t.seq && cardsPast(now, t.at, kWaitMs)) t = Tap{};
        _tick(now, _l.complete(), kSettleMs);
    }

    // For the Tutor-Hubs: their answers, and the text one of them opened.
    static constexpr uint8_t kAcks = 4;
    const Ack& ack(uint8_t i) const { return _acks[i]; }
    const CardText& tutorText() const { return _tutorText; }
    uint8_t tutorTextNo() const { return _tutorTextNo; }

   private:
    Tap _taps[kTaps];
    uint16_t _seq = 0;
    Ack _acks[kAcks];
    uint8_t _ackNext = 0;
    CardText _tutorText;
    uint8_t _tutorTextNo = 0;

    void _ackTo(const Tap& t, const char* note) {
        Ack* slot = nullptr;
        for (Ack& a : _acks)
            if (a.hub == t.from) slot = &a;
        for (Ack& a : _acks)
            if (!slot && !a.hub) slot = &a;
        if (!slot) slot = &_acks[_ackNext++ % kAcks];
        slot->hub = t.from;
        slot->req = t.req;
        memset(slot->note, 0, sizeof(slot->note));
        strncpy(slot->note, note, sizeof(slot->note) - 1);
    }
};

}  // namespace display
