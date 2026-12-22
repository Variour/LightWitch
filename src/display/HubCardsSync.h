#pragma once
#include <stdint.h>
#include <string.h>

#include "../game/GameFrames.h"
#include "HubCards.h"

namespace display {

// The client's Ablauf (HubCards.h) on Tutor-Hubs (#593, docs/hub.md "At the
// tutor hub"). The main hub sends the order with a hash of every part, then
// the parts that changed (CardsOut); a Tutor-Hub puts them together, shows
// the list once it is whole and sends its taps (CardsIn), which the main hub
// hands on to the client. HubSync carries the frames and the taps.
//
// Host-testable: no Arduino, no display (test/host/hub_cards_sync_test.cpp).

struct CardsHash {
    uint32_t h = 2166136261u;
    void add(const void* p, size_t n) {
        const uint8_t* b = (const uint8_t*)p;
        for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    }
    void text(const char* s, size_t size) {
        add(s, strnlen(s, size));
        add("", 1);
    }
    // Never 0.
    uint16_t get() const {
        const uint16_t s = (uint16_t)(h ^ (h >> 16));
        return s ? s : 1;
    }

    static uint16_t of(const HubCard& c) {
        if (!c.here) return 0;
        CardsHash x;
        const uint8_t f[6] = {c.key, (uint8_t)c.kind, c.flags, c.can, c.category, c.style};
        x.add(f, sizeof(f));
        x.add(&c.styles, sizeof(c.styles));
        x.text(c.title, sizeof(c.title));
        x.text(c.line, sizeof(c.line));
        return x.get();
    }
    static uint16_t of(const CardChoices& c) {
        if (!c.n) return 0;
        CardsHash x;
        for (uint8_t i = 0; i < c.have; i++) x.text(c.label[i], sizeof(c.label[i]));
        return c.have == c.n ? x.get() : 0;
    }
    static uint16_t of(const HubCards& l) {
        CardsHash x;
        x.text(l.title, sizeof(l.title));
        x.text(l.undo, sizeof(l.undo));
        x.text(l.why, sizeof(l.why));
        return x.get();
    }
};

// A tap as an action of the radio (HubCmd CardDo: a, b and mac).
struct CardAct {
    static constexpr uint16_t kNone = 0xFFFF;
    static void pack(const CardTap& t, uint8_t& a, uint16_t& b, uint8_t mac[6]) {
        a = (uint8_t)t.act;
        b = t.value == CardTap::kNoValue ? kNone : t.value;
        memset(mac, 0, 6);
        mac[0] = t.key;
        mac[1] = (uint8_t)t.what;
        mac[2] = t.after;
        mac[3] = t.placed ? 1 : 0;
    }
    static CardTap parse(uint8_t a, uint16_t b, const uint8_t mac[6]) {
        CardTap t;
        t.act = (CardDo)a;
        t.value = b < CardTap::kNoValue ? (uint8_t)b : CardTap::kNoValue;
        t.key = mac[0];
        t.what = (CardAdd)mac[1];
        t.after = mac[2];
        t.placed = mac[3] != 0;
        return t;
    }
};

// ── Main hub ────────────────────────────────────────────────────────────────
class CardsOut {
   public:
    static constexpr uint32_t kGapMs = 100;     // between two frames
    static constexpr uint32_t kAgainMs = 500;   // a changed part again, each time twice as late
    static constexpr uint32_t kEveryMs = 5000;  // then the order
    static constexpr uint32_t kDataMs = 9000;   // and each part
    static constexpr uint8_t kCopies = 6;
    static constexpr uint8_t kNoteCopies = 4;  // a note later than that says nothing any more
    static constexpr uint8_t kTextCopies = 4;  // at once: someone waits for it

    // The Tutor-Hubs left: everything goes out anew once there is one.
    void stop() { *this = CardsOut{}; }

    // One frame at most into out (HubSyncHead left to the caller, at least
    // game::kMaxFrameLen bytes); returns its length, 0 = nothing to send.
    // l: the list, nullptr = none. Call sent() once it is out.
    size_t next(const HubCards* l, const CardsDesk& desk, uint8_t* out, uint32_t now) {
        if (_any && !cardsPast(now, _lastAt, kGapMs)) return 0;
        if (!l && !_on) return 0;
        if (l && !desk.settled()) return 0;
        if (!_on) {
            // What was said before the Tutor-Hubs came is not for them.
            for (uint8_t i = 0; i < CardsDesk::kAcks; i++) {
                _notes[i] = Item{};
                _notes[i].hash = _noteHash(desk.ack(i));
            }
            _textNo = desk.tutorTextNo();
        }
        _what = What::Order;
        const size_t len = _order(l, desk, out);
        CardsHash x;
        x.add(out + sizeof(game::HubFlowHead), len - sizeof(game::HubFlowHead));
        if (_head.due(x.get(), now, kEveryMs)) return len;
        if (!l) {
            // Taken off, and said so.
            if (!_head.left) stop();
            return 0;
        }
        if (const size_t n = _note(desk, out, now)) return n;
        // What is new before the second copies.
        for (const uint32_t every : {uint32_t{0}, kDataMs}) {
            if (const size_t n = _text(desk, out, every)) return n;
            if (const size_t n = _data(*l, out, now, every)) return n;
            if (_words.due(CardsHash::of(*l), now, every)) return _wordsOf(*l, out);
            for (_list = 0; _list < kCardLists; _list++) {
                Item& i = _lists[_list];
                const uint16_t h = CardsHash::of(l->list[_list]);
                if (h != i.hash) _from = 0;
                if (h && i.due(h, now, every)) return _labels(l->list[_list], h, out);
            }
        }
        return 0;
    }
    void sent(uint32_t now) {
        _any = true;
        _lastAt = now;
        switch (_what) {
            case What::Order:
                _on = true;
                return _head.out(now);
            case What::Note:
                return _notes[_noteAt].out(now);
            case What::Text:
                if (++_part < _parts) return;
                _part = 0;
                if (++_textSent >= kTextCopies) _textNo = _texting;
                return;
            case What::Data:
                for (uint8_t i = 0; i < HubCards::kMax; i++)
                    if ((_packed >> i) & 1) _cards[i].out(now);
                return;
            case What::Words:
                return _words.out(now);
            case What::Labels:
                _from = _upTo;
                if (!_whole) return;
                _from = 0;
                return _lists[_list].out(now);
        }
    }

   private:
    enum class What : uint8_t { Order, Note, Text, Data, Words, Labels };
    // A part: goes out kCopies times when it changed, soon at first and then
    // ever later, and is slowly repeated after that.
    struct Item {
        uint32_t at = 0;
        uint16_t hash = 0;
        uint8_t left = 0;
        uint8_t key = 0;
        // every 0: only what has not gone out yet.
        bool due(uint16_t h, uint32_t now, uint32_t every) {
            if (h != hash) {
                hash = h;
                left = kCopies;
                return true;
            }
            // Its first copy may have found no room yet.
            if (left == kCopies) return true;
            if (!every) return false;
            const uint32_t again = kAgainMs << (kCopies - 1 - left);
            return cardsPast(now, at, left && again < every ? again : every);
        }
        void out(uint32_t now) {
            at = now;
            if (left) left--;
        }
    };
    What _what = What::Order;
    bool _any = false, _on = false;
    uint32_t _lastAt = 0;
    Item _head, _words, _cards[HubCards::kMax], _lists[kCardLists];
    uint16_t _packed = 0;          // the cards in the frame, a bit each
    uint8_t _list = 0;             // the list in the frame
    uint8_t _from = 0, _upTo = 0;  // its labels in the frame: from the first to before the last
    uint8_t _fromOf = 0;           // the list _from counts in
    bool _whole = false;
    Item _notes[CardsDesk::kAcks];
    uint8_t _noteAt = 0;
    uint8_t _textNo = 0, _texting = 0, _textSent = 0, _part = 0, _parts = 0;

    static size_t _order(const HubCards* l, const CardsDesk& desk, uint8_t* out) {
        game::HubCardsMsg& m = *(game::HubCardsMsg*)out;
        m.f.part = (uint8_t)game::HubFlowPart::Cards;
        m.flags = 0;
        m.more = 0;
        m.words = 0;
        memset(m.labels, 0, sizeof(m.labels));
        m.count = 0;
        m.each = sizeof(game::HubCardsEntry);
        static_assert(CardsDesk::kAcks == game::kHubFlowAcks, "an ack per Tutor-Hub");
        for (uint8_t i = 0; i < game::kHubFlowAcks; i++)
            m.ack[i] = {desk.ack(i).hub, desk.ack(i).req};
        if (!l) return game::kHubCardsHeadLen;
        m.flags = (uint8_t)(game::kHubCardsOn | (l->add ? game::kHubCardsAdd : 0) |
                            (l->free ? game::kHubCardsFree : 0));
        m.more = l->more;
        m.words = CardsHash::of(*l);
        for (uint8_t i = 0; i < kCardLists; i++) m.labels[i] = CardsHash::of(l->list[i]);
        static_assert(HubCards::kMax == game::kHubCards, "a place per card");
        m.count = l->count;
        for (uint8_t i = 0; i < l->count; i++)
            m.card[i] = {l->card[i].key, CardsHash::of(l->card[i])};
        return game::kHubCardsHeadLen + (size_t)m.count * sizeof(game::HubCardsEntry);
    }

    static uint16_t _noteHash(const CardsDesk::Ack& a) {
        CardsHash h;
        h.add(&a.hub, sizeof(a.hub));
        h.add(&a.req, sizeof(a.req));
        return h.get();
    }
    // Why the client refused a tap, to the hub it was made at.
    size_t _note(const CardsDesk& desk, uint8_t* out, uint32_t now) {
        for (uint8_t i = 0; i < CardsDesk::kAcks; i++) {
            const CardsDesk::Ack& a = desk.ack(i);
            if (!a.hub || !a.note[0]) continue;
            const uint16_t h = _noteHash(a);
            if (_notes[i].hash == h && _notes[i].left <= kCopies - kNoteCopies) continue;
            if (!_notes[i].due(h, now, kEveryMs)) continue;
            _what = What::Note;
            _noteAt = i;
            const char* t[1] = {a.note};
            return _wordsMsg(a.hub, a.req, t, 1, out);
        }
        return 0;
    }
    size_t _wordsOf(const HubCards& l, uint8_t* out) {
        _what = What::Words;
        const char* t[3] = {l.title, l.undo, l.why};
        return _wordsMsg(0, 0, t, 3, out);
    }
    static size_t _wordsMsg(uint16_t hub, uint16_t seq, const char* const* text, uint8_t n,
                            uint8_t* out) {
        game::HubCardsWordsMsg& m = *(game::HubCardsWordsMsg*)out;
        static_assert(sizeof(m.data) >= HubCards::kTitle + HubCards::kUndo + HubCards::kNote,
                      "all words in one frame");
        m.f.part = (uint8_t)game::HubFlowPart::CardWords;
        m.hub = hub;
        m.seq = seq;
        m.len = 0;
        for (uint8_t i = 0; i < n; i++) {
            const size_t l = strlen(text[i]);
            memcpy(m.data + m.len, text[i], l);
            m.len = (uint8_t)(m.len + l);
            m.data[m.len++] = game::kHubTextSep;
        }
        return offsetof(game::HubCardsWordsMsg, data) + m.len;
    }

    // The cards that are due, as many as fit, the next ones first.
    size_t _data(const HubCards& l, uint8_t* out, uint32_t now, uint32_t every) {
        // The parts sent go with the key, wherever the card stands now.
        for (uint8_t i = 0; i < l.count; i++) {
            if (_cards[i].key == l.card[i].key) continue;
            Item was;
            uint8_t at = (uint8_t)(i + 1);
            while (at < HubCards::kMax && _cards[at].key != l.card[i].key) at++;
            if (at < HubCards::kMax) was = _cards[at];
            if (at >= HubCards::kMax) at = HubCards::kMax - 1;
            for (uint8_t k = at; k > i; k--) _cards[k] = _cards[k - 1];
            was.key = l.card[i].key;
            _cards[i] = was;
        }
        for (uint8_t i = l.count; i < HubCards::kMax; i++) _cards[i] = Item{};
        game::HubCardsPackMsg& m = *(game::HubCardsPackMsg*)out;
        _packed = 0;
        m.len = 0;
        for (uint8_t i = 0; i < l.count; i++) {
            const HubCard& c = l.card[i];
            if (!c.here || !_cards[i].due(CardsHash::of(c), now, every)) continue;
            const uint8_t t = (uint8_t)strlen(c.title), n = (uint8_t)strlen(c.line);
            static_assert(
                sizeof(game::HubCardHead) + HubCard::kTitle + HubCard::kLine <= sizeof(m.data),
                "a card in one frame");
            if (m.len + sizeof(game::HubCardHead) + t + n > sizeof(m.data)) continue;
            const game::HubCardHead h = {c.key,   (uint8_t)c.kind, c.flags, c.can, c.category,
                                         c.style, c.styles,        t,       n};
            memcpy(m.data + m.len, &h, sizeof(h));
            memcpy(m.data + m.len + sizeof(h), c.title, t);
            memcpy(m.data + m.len + sizeof(h) + t, c.line, n);
            m.len = (uint8_t)(m.len + sizeof(h) + t + n);
            _packed |= (uint16_t)(1u << i);
        }
        if (!_packed) return 0;
        _what = What::Data;
        m.f.part = (uint8_t)game::HubFlowPart::CardData;
        return offsetof(game::HubCardsPackMsg, data) + m.len;
    }

    // The labels of a list from _from on, as many as fit.
    size_t _labels(const CardChoices& c, uint16_t hash, uint8_t* out) {
        game::HubCardsLabelsMsg& m = *(game::HubCardsLabelsMsg*)out;
        _what = What::Labels;
        m.f.part = (uint8_t)game::HubFlowPart::CardLabels;
        m.list = _list;
        m.hash = hash;
        m.n = c.n;
        if (_list != _fromOf || _from >= c.have) _from = 0;
        m.from = _from;
        m.len = 0;
        uint8_t i = _from;
        for (; i < c.have; i++) {
            const size_t l = strlen(c.label[i]);
            if (m.len + 1 + l > sizeof(m.data)) break;
            m.data[m.len++] = (uint8_t)l;
            memcpy(m.data + m.len, c.label[i], l);
            m.len = (uint8_t)(m.len + l);
        }
        _upTo = i;
        _fromOf = _list;
        _whole = i >= c.have;
        return offsetof(game::HubCardsLabelsMsg, data) + m.len;
    }

    // The text of the card a Tutor-Hub opened: question and answers, each
    // ended by kHubTextSep, in parts.
    size_t _text(const CardsDesk& desk, uint8_t* out, uint32_t every) {
        if (desk.tutorTextNo() == _textNo || !desk.tutorText().key) return 0;
        const CardText& t = desk.tutorText();
        if (_texting != desk.tutorTextNo()) {
            _texting = desk.tutorTextNo();
            _part = _textSent = 0;
        }
        if (_textSent && !every) return 0;
        char all[sizeof(CardText)];
        size_t len = 0;
        auto put = [&](const char* s) {
            const size_t l = strlen(s);
            memcpy(all + len, s, l);
            len += l;
            all[len++] = game::kHubTextSep;
        };
        put(t.question);
        for (uint8_t i = 0; i < t.count; i++) put(t.answers[i]);
        _what = What::Text;
        _parts = (uint8_t)((len + game::kHubTextPart - 1) / game::kHubTextPart);
        game::HubFlowTextMsg& m = *(game::HubFlowTextMsg*)out;
        m.f.part = (uint8_t)game::HubFlowPart::CardText;
        m.offer = (uint16_t)(t.key | _texting << 8);
        m.part = _part;
        m.parts = _parts;
        m.count = t.count;
        m.correct = 0;
        const size_t at = (size_t)_part * game::kHubTextPart;
        const size_t l = len - at < game::kHubTextPart ? len - at : game::kHubTextPart;
        m.len = (uint8_t)l;
        memcpy(m.text, all + at, l);
        return game::kHubFlowTextHeadLen + l;
    }
};

// ── Tutor-Hub ───────────────────────────────────────────────────────────────
class CardsIn : public CardsBoard {
   public:
    static constexpr uint32_t kSettleMs = 1500;                  // the radio's parts take longer
    static constexpr uint32_t kGoneMs = 4 * CardsOut::kEveryMs;  // no order heard for this long

    // self: this hub (display::flowHub).
    void begin(uint16_t self) { _self = self; }
    // Another session or hub followed: nothing known.
    void reset() {
        clear();
        _order = game::HubCardsMsg{};
        _req = _openReq = _noteOf = 0;
        _have = 0;
        _textOf = 0;
        for (Labels& g : _labels) g = Labels{};
        _at = 0;
    }

    void onFrame(const uint8_t* d, size_t len, uint32_t now) {
        if (len < sizeof(game::HubFlowHead)) return;
        switch ((game::HubFlowPart)d[offsetof(game::HubFlowHead, part)]) {
            case game::HubFlowPart::Cards:
                return _onOrder(d, len, now);
            case game::HubFlowPart::CardData:
                return _onData(d, len, now);
            case game::HubFlowPart::CardLabels:
                return _onLabels(d, len, now);
            case game::HubFlowPart::CardWords:
                return _onWords(d, len, now);
            case game::HubFlowPart::CardText:
                return _onText(d, len);
            default:
                return;
        }
    }

    // A tap at this hub. False: it does not go (no list, one waits already).
    bool act(const CardTap& t, uint32_t now) {
        _acting = t.act == CardDo::Open;
        return _begin(t, now);
    }
    // The seq the tap just taken went out with (HubRequestMsg).
    void sentAs(uint16_t seq) { (_acting ? _openReq : _req) = seq; }

    void tick(uint32_t now) {
        if (_l.on && cardsPast(now, _at, kGoneMs)) reset();
        _tick(now, _whole(), kSettleMs);
    }

   private:
    uint16_t _self = 0;
    game::HubCardsMsg _order = {};  // as sent last: what the parts must match
    uint32_t _at = 0;
    uint16_t _req = 0, _openReq = 0;  // the seq of the taps on their way
    uint16_t _noteOf = 0;             // the tap whose note came
    bool _acting = false;
    char _txt[sizeof(CardText)] = {};
    uint16_t _textOf = 0;
    uint8_t _have = 0;  // parts of the text, a bit each

    // What came of a list to choose from: the parts of hash, a bit per label.
    struct Labels {
        uint16_t hash = 0;
        uint32_t got = 0;
    };
    Labels _labels[kCardLists];

    bool _whole() const {
        if (!_l.on) return true;
        if (CardsHash::of(_l) != _order.words) return false;
        for (uint8_t i = 0; i < kCardLists; i++)
            if (CardsHash::of(_l.list[i]) != _order.labels[i]) return false;
        for (uint8_t i = 0; i < _l.count; i++)
            if (CardsHash::of(_l.card[i]) != _order.card[i].hash) return false;
        return true;
    }

    void _onOrder(const uint8_t* d, size_t len, uint32_t now) {
        if (len < game::kHubCardsHeadLen) return;
        game::HubCardsMsg m;
        memset(&m, 0, sizeof(m));
        memcpy(&m, d, game::kHubCardsHeadLen);
        if (m.each < sizeof(game::HubCardsEntry) || m.count > game::kHubCards ||
            game::kHubCardsHeadLen + (size_t)m.count * m.each > len)
            return;
        uint8_t keys[game::kHubCards];
        for (uint8_t i = 0; i < m.count; i++) {
            memcpy(&m.card[i], d + game::kHubCardsHeadLen + (size_t)i * m.each,
                   sizeof(game::HubCardsEntry));
            keys[i] = m.card[i].key;
        }
        _at = now;
        if (!(m.flags & game::kHubCardsOn)) {
            if (_l.on) reset();
            return;
        }
        memset(&m.f, 0, sizeof(m.f));
        const bool news = memcmp(&m, &_order, sizeof(m)) != 0;
        if (_l.on && !news) return;
        _order = m;
        if (!_l.on) {
            _empty();
            _l.on = true;
        }
        _l.order(keys, m.count);
        _l.more = m.more;
        _l.add = (m.flags & game::kHubCardsAdd) != 0;
        _l.free = (m.flags & game::kHubCardsFree) != 0;
        for (uint8_t i = 0; i < kCardLists; i++)
            if (!m.labels[i]) _l.list[i].n = _l.list[i].have = 0;
        _changed(now);
        for (const game::HubFlowAck& a : m.ack) {
            if (a.hub != _self) continue;
            // Answered with this seq or a later one; one far off is of
            // before a restart.
            if (_l.waiting && _req && (uint16_t)(a.seq - _req) < 64) {
                _req = 0;
                _answered(CardDo::Up, "", now);
            }
            if (_openReq && a.seq == _openReq) {
                _openReq = 0;
                _answered(CardDo::Open, "", now);
            }
        }
    }

    void _onData(const uint8_t* d, size_t len, uint32_t now) {
        const size_t head = offsetof(game::HubCardsPackMsg, data);
        if (!_l.on || len < head) return;
        size_t at = head;
        while (at + sizeof(game::HubCardHead) <= len) {
            game::HubCardHead h;
            memcpy(&h, d + at, sizeof(h));
            at += sizeof(h);
            if (at + h.title + h.line > len || h.title >= HubCard::kTitle ||
                h.line >= HubCard::kLine)
                return;
            HubCard c;
            c.key = h.key;
            c.kind = h.kind < HubCard::kKinds ? (HubCard::Kind)h.kind : HubCard::Kind::Step;
            c.flags = h.flags;
            c.can = h.can;
            c.category = h.category;
            c.style = h.style;
            c.styles = h.styles;
            memcpy(c.title, d + at, h.title);
            memcpy(c.line, d + at + h.title, h.line);
            c.here = true;
            at += (size_t)h.title + h.line;
            const uint8_t i = _l.find(c.key);
            if (i >= HubCards::kMax || CardsHash::of(_l.card[i]) == CardsHash::of(c)) continue;
            _l.card[i] = c;
            _textOld(c.key);
            _changed(now);
        }
    }

    void _onLabels(const uint8_t* d, size_t len, uint32_t now) {
        const size_t head = offsetof(game::HubCardsLabelsMsg, data);
        if (!_l.on || len < head) return;
        game::HubCardsLabelsMsg m;
        memcpy(&m, d, head);
        if (m.list >= kCardLists || m.n > CardChoices::kMax || head + m.len > len) return;
        CardChoices& c = _l.list[m.list];
        if (CardsHash::of(c) == m.hash) return;
        // Its parts come in any order.
        Labels& g = _labels[m.list];
        if (g.hash != m.hash) g = {m.hash, 0};
        c.n = m.n;
        c.have = 0;
        uint8_t i = m.from;
        for (size_t at = head; at < head + m.len && i < c.n; i++) {
            const uint8_t l = d[at++];
            if (l >= CardChoices::kLabel || at + l > len) break;
            memset(c.label[i], 0, CardChoices::kLabel);
            memcpy(c.label[i], d + at, l);
            g.got |= 1u << i;
            at += l;
        }
        while (c.have < c.n && ((g.got >> c.have) & 1)) c.have++;
        _changed(now);
    }

    void _onWords(const uint8_t* d, size_t len, uint32_t now) {
        const size_t head = offsetof(game::HubCardsWordsMsg, data);
        if (!_l.on || len < head) return;
        game::HubCardsWordsMsg m;
        memcpy(&m, d, head);
        if (head + m.len > len) return;
        const char* t = (const char*)d + head;
        size_t left = m.len;
        auto take = [&](char* out, size_t size) {
            size_t n = 0;
            while (n < left && t[n] != game::kHubTextSep) n++;
            memset(out, 0, size);
            memcpy(out, t, n < size ? n : size - 1);
            n = n < left ? n + 1 : left;
            t += n;
            left -= n;
        };
        if (m.hub) {
            if (m.hub != _self || m.seq == _noteOf) return;
            _noteOf = m.seq;
            char note[HubCards::kNote];
            take(note, sizeof(note));
            return _said(note, now);
        }
        take(_l.title, sizeof(_l.title));
        take(_l.undo, sizeof(_l.undo));
        take(_l.why, sizeof(_l.why));
        _changed(now);
    }

    void _onText(const uint8_t* d, size_t len) {
        if (len < game::kHubFlowTextHeadLen) return;
        game::HubFlowTextMsg m;
        memcpy(&m, d, game::kHubFlowTextHeadLen);
        const size_t at = (size_t)m.part * game::kHubTextPart;
        if (!m.parts || m.parts > 8 || m.part >= m.parts || m.count > CardText::kAnswers ||
            game::kHubFlowTextHeadLen + m.len > len || at + m.len > sizeof(_txt))
            return;
        const uint8_t all = (uint8_t)((1u << m.parts) - 1);
        if (m.offer != _textOf) {
            _textOf = m.offer;
            _have = 0;
            memset(_txt, 0, sizeof(_txt));
        } else if (_have == all) {
            return;  // its second copy
        }
        memcpy(_txt + at, d + game::kHubFlowTextHeadLen, m.len);
        _have |= (uint8_t)(1u << m.part);
        if (_have != all) return;
        CardText t;
        t.key = (uint8_t)m.offer;
        t.count = m.count;
        const char* s = _txt;
        const char* const end = _txt + sizeof(_txt);
        for (uint8_t f = 0; f <= t.count; f++) {
            char* out = f ? t.answers[f - 1] : t.question;
            const size_t size = f ? sizeof(t.answers[0]) : sizeof(t.question);
            for (size_t n = 0; s < end && *s != game::kHubTextSep; s++)
                if (n + 1 < size) out[n++] = *s;
            if (s < end) s++;
        }
        _openReq = 0;
        _textCame(t);
    }
};

}  // namespace display
