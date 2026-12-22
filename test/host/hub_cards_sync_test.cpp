// Host test for the client's Ablauf on Tutor-Hubs
// (src/display/HubCardsSync.h): the list over a radio that loses frames, a
// tap there with the client's answer, a refusal, the text of a card, and
// the list taken off.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../src/display/HubCardsSync.h"

using namespace display;

namespace {

constexpr uint16_t kSelf = 0x4711, kOther = 0x0815;
// A frame comes in a little after the `now` of the loop that takes it.
constexpr uint32_t kLate = 3;

void put(char* out, size_t size, const std::string& s) {
    assert(s.size() < size);
    memset(out, 0, size);
    memcpy(out, s.data(), s.size());
}

// The client's words into the desk, as HubCardsLink does it.
struct Client {
    CardsDesk& d;
    uint32_t& now;
    void order(const std::vector<uint8_t>& keys, uint16_t seq = 0, const char* note = "") {
        d.on(true, now);
        put(d.edit().title, HubCards::kTitle, "Quiz");
        d.edit().order(keys.data(), (uint8_t)keys.size());
        if (seq) d.answer(seq, note, now);
    }
    void card(uint8_t key, const std::string& title, const std::string& line = "") {
        HubCard c;
        c.key = key;
        c.here = true;
        c.kind = HubCard::Kind::Question;
        c.can = 0x7F;
        c.category = key;
        c.styles = 5;
        put(c.title, sizeof(c.title), title);
        put(c.line, sizeof(c.line), line);
        d.edit().card[d.edit().find(key)] = c;
        d.cardChanged(key, now);
    }
    void labels(CardList l, uint8_t n, const char* what) {
        CardChoices& c = d.edit().list[(uint8_t)l];
        c.n = c.have = n;
        for (uint8_t i = 0; i < n; i++)
            put(c.label[i], CardChoices::kLabel, std::string(what) + " " + std::to_string(i));
        d.changed(now);
    }
    void text(uint8_t key, const std::string& q, const std::vector<std::string>& a) {
        CardText t;
        t.key = key;
        t.count = (uint8_t)a.size();
        put(t.question, sizeof(t.question), q);
        for (size_t i = 0; i < a.size(); i++) put(t.answers[i], sizeof(t.answers[0]), a[i]);
        d.text(t);
    }
};

// A main hub and a Tutor-Hub; lose per cent of the frames get lost.
struct Pair {
    CardsDesk desk;
    CardsOut out;
    CardsIn in;
    uint32_t now = 5000;
    Client client{desk, now};
    unsigned frames = 0, lose = 0, dice = 1;
    size_t longest = 0;
    uint16_t seq = 60;
    bool heard = true;

    Pair() { in.begin(kSelf); }
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 10) {
            now += 10;
            desk.tick(now);
            uint8_t frame[game::kMaxFrameLen] = {};
            const size_t len = out.next(desk.shown(), desk, frame, now);
            if (len) {
                assert(len <= 206 && len >= sizeof(game::HubFlowHead));
                if (len > longest) longest = len;
                out.sent(now);
                frames++;
                dice = dice * 1103515245u + 12345u;
                if (heard && (dice >> 16) % 100 >= lose) in.onFrame(frame, len, now + kLate);
            }
            in.tick(now);
        }
    }
    // A tap at the Tutor-Hub, carried to the main hub.
    bool tap(CardDo act, uint8_t key, uint8_t value = CardTap::kNoValue) {
        CardTap t;
        t.act = act;
        t.key = key;
        t.value = value;
        if (!in.act(t, now)) return false;
        in.sentAs(++seq);
        uint8_t a, mac[6];
        uint16_t b;
        CardAct::pack(t, a, b, mac);
        const CardTap got = CardAct::parse(a, b, mac);
        assert(got.act == act && got.key == key && got.value == value && !got.placed);
        assert(desk.tap(got, kSelf, seq, "Hub 2", now + kLate));
        desk.tick(now);
        return true;
    }
    // Both show the same list.
    bool same() const {
        const HubCards *a = desk.shown(), *b = in.shown();
        if (!a || !b) return a == b;
        if (CardsHash::of(*a) != CardsHash::of(*b) || a->count != b->count) return false;
        if (a->more != b->more || a->add != b->add || a->free != b->free) return false;
        for (uint8_t i = 0; i < a->count; i++)
            if (a->card[i].key != b->card[i].key ||
                CardsHash::of(a->card[i]) != CardsHash::of(b->card[i]))
                return false;
        for (uint8_t i = 0; i < kCardLists; i++)
            if (CardsHash::of(a->list[i]) != CardsHash::of(b->list[i])) return false;
        return true;
    }
    void fill() {
        client.order({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
        desk.edit().more = 9;
        desk.edit().add = true;
        put(desk.edit().undo, HubCards::kUndo, std::string(47, 'u'));
        put(desk.edit().why, HubCards::kNote, std::string(95, 'w'));
        client.labels(CardList::Category, 32, "Eine lange Kategorie");
        client.labels(CardList::Style, 4, "Art");
        for (uint8_t k = 1; k <= 12; k++)
            client.card(k, "Karte " + std::to_string(k), k % 3 ? "Auswahl" : std::string(63, 'l'));
    }
};

void list() {
    Pair p;
    p.run(500);
    assert(!p.frames && !p.in.shown());  // no list, nothing to say
    p.fill();
    // Whole within two seconds, nothing half before.
    uint32_t t = 0;
    for (; !p.in.shown(); t += 10) {
        p.run(10);
        assert(t < 2500);
    }
    assert(p.same() && p.in.settled());
    const HubCards& l = *p.in.shown();
    assert(l.count == 12 && l.more == 9 && l.add && l.card[2].line[62] == 'l');
    assert(l.choices(CardList::Category).have == 32 && l.card[4].styles == 5);
    printf("  whole list after %u ms, longest frame %u bytes\n", (unsigned)t, (unsigned)p.longest);
    // Quiet once it is there: the slow repeats.
    p.run(20000);
    p.frames = 0;
    p.run(10000);
    assert(p.frames < 30);
    // One card changed: only that and the order, shown at once.
    const uint16_t gen = p.in.gen();
    p.client.card(3, "Neu", "Schaetzfrage");
    p.run(400);
    assert(p.same() && p.in.gen() == (uint16_t)(gen + 1));
    assert(strcmp(p.in.shown()->card[2].title, "Neu") == 0);
    // The first goes, one comes at the end; the others keep their content.
    p.client.order({2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13});
    p.client.card(13, "Karte 13");
    p.run(400);
    assert(p.same() && p.in.shown()->card[11].here);
    // A card comes back after the Tutor-Hub forgot it.
    p.client.order({1, 2, 3});
    p.client.card(1, "Karte 1");
    p.run(1500);
    assert(p.same());
    p.client.order({2, 3, 12});
    p.client.card(12, "Karte 12", "Auswahl");
    p.run(400);
    assert(p.same());
    // Taken off.
    p.client.d.on(false, p.now);
    p.run(300);
    assert(!p.in.shown());
    p.run(20000);
    p.frames = 0;
    p.run(10000);
    assert(!p.frames);
}

void lossy() {
    for (unsigned lose : {10u, 20u, 30u}) {
        Pair p;
        p.lose = lose;
        p.fill();
        p.run(20000);
        assert(p.same());
        p.client.card(5, "Andere Frage");
        p.client.order({5, 1, 2, 3});
        p.run(20000);
        assert(p.same());
        // Why a tap was refused comes too, and once.
        assert(p.tap(CardDo::Remove, 5));
        p.client.order({5, 1, 2, 3}, 1, "Nein.");
        p.run(2000);
        assert(strcmp(p.in.shown()->note, "Nein.") == 0);
        p.run(CardsBoard::kSayMs);
        assert(!p.in.shown()->note[0]);
    }
    // Out of reach for long: the list goes; back again it comes whole.
    Pair p;
    p.fill();
    p.run(4000);
    p.heard = false;
    p.run(CardsIn::kGoneMs + 100);
    assert(!p.in.shown());
    p.client.order({3, 4});
    p.run(100);
    p.heard = true;
    p.run(20000);
    assert(p.same() && p.in.shown()->count == 2);
}

void taps() {
    Pair p;
    CardTap none;
    none.key = 1;
    assert(!p.in.act(none, p.now));  // no list yet
    p.fill();
    p.run(4000);
    const HubCards& l = *p.in.shown();
    assert(p.tap(CardDo::Category, 4, 7));
    assert(l.waiting && l.waitKey == 4 && !p.tap(CardDo::Up, 5));
    const CardsDesk::Tap* t = p.desk.next();
    assert(t && t->seq == 1 && t->from == kSelf && t->tap.value == 7);
    assert(strcmp(t->name, "Hub 2") == 0);
    p.desk.told(1);
    assert(!p.desk.next());
    p.run(500);
    assert(l.waiting);
    p.client.order({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 1);
    p.client.card(4, "Karte 4b");
    p.run(400);
    assert(!l.waiting && strcmp(l.card[3].title, "Karte 4b") == 0 && !l.note[0]);
    assert(!p.desk.shown()->waiting && !p.desk.shown()->note[0]);

    // Refused: the sentence shows where it was tapped, once.
    assert(p.tap(CardDo::Remove, 1));
    p.client.order({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, 2, "Die Frage laeuft schon.");
    p.run(400);
    assert(!l.waiting && strcmp(l.note, "Die Frage laeuft schon.") == 0);
    assert(!p.desk.shown()->note[0]);
    p.run(CardsBoard::kSayMs);
    assert(!l.note[0]);
    p.run(15000);
    assert(!l.note[0]);

    // No answer.
    assert(p.tap(CardDo::Up, 5));
    p.run(CardsBoard::kWaitMs + 20);
    assert(!l.waiting && l.lost);
    // Too late then; the next tap is another one.
    p.client.order({1, 2, 3, 5, 4, 6, 7, 8, 9, 10, 11, 12}, 3);
    p.run(400);
    assert(l.card[3].key == 5);

    // One of another Tutor-Hub is no answer to this one.
    assert(p.tap(CardDo::Up, 5));
    CardTap o;
    o.act = CardDo::Down;
    o.key = 6;
    assert(p.desk.tap(o, kOther, 9, "Hub 3", p.now));
    p.client.order({1, 2, 3, 5, 4, 7, 6, 8, 9, 10, 11, 12}, 5, "Nein.");
    p.run(400);
    assert(l.waiting && !l.note[0]);
    p.client.order({1, 2, 5, 3, 4, 7, 6, 8, 9, 10, 11, 12}, 4);
    p.run(400);
    assert(!l.waiting && p.same());
}

void text() {
    Pair p;
    p.fill();
    p.run(4000);
    const HubCards& l = *p.in.shown();
    const std::string q(203, 'q'), a(83, 'a');
    assert(p.tap(CardDo::Open, 6));
    assert(l.state == HubCards::Text::Asked && !l.waiting);
    p.client.text(6, q, {a, a, a, a, a});
    p.run(600);
    assert(l.state == HubCards::Text::Here && l.text.key == 6 && l.text.count == 5);
    assert(q == l.text.question && a == l.text.answers[4]);
    assert(p.desk.shown()->state == HubCards::Text::None);
    // Another question on the card: the old text goes, and its late copy
    // does not come back.
    p.client.card(6, "Karte 6b");
    p.run(600);
    assert(l.state == HubCards::Text::None);
    assert(p.tap(CardDo::Open, 6));
    p.run(1000);
    assert(l.state == HubCards::Text::Asked);
    p.client.text(6, "Neu?", {"Ja", "Nein"});
    p.run(400);
    assert(l.state == HubCards::Text::Here && strcmp(l.text.question, "Neu?") == 0);
    assert(l.text.count == 2 && strcmp(l.text.answers[1], "Nein") == 0 && !l.text.answers[2][0]);
    // The client sends another question under the same card line unasked.
    p.client.text(6, "Anders?", {"Eins", "Zwei", "Drei"});
    p.run(400);
    assert(l.state == HubCards::Text::Here && strcmp(l.text.question, "Anders?") == 0);
    assert(l.text.count == 3 && strcmp(l.text.answers[2], "Drei") == 0);
    // The card left.
    assert(p.tap(CardDo::Open, 7));
    p.client.order({1, 2, 3}, 3, "Diese Karte ist weg.");
    p.run(400);
    assert(l.state == HubCards::Text::Lost && l.note[0]);
}

// A Tutor-Hub that comes later hears nothing of before.
void late() {
    Pair p;
    p.fill();
    p.run(2000);
    assert(p.tap(CardDo::Remove, 1));
    p.client.order({1, 2, 3}, 1, "Nein.");
    p.run(2000);
    p.out.stop();
    p.in = CardsIn();
    p.in.begin(kSelf);
    p.run(2000);
    assert(p.same() && !p.in.shown()->note[0]);
}

}  // namespace

int main() {
    list();
    lossy();
    taps();
    text();
    late();
    printf("hub_cards_sync: ok\n");
    return 0;
}
