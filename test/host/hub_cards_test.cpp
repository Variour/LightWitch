// Host test for the client's Ablauf on the hub (src/display/HubCards.h,
// HubCardsLink.h): the list from the lines of the USB link, what a line out
// of its limits does, when the screen takes a change over, and the way of a
// tap to the client and back.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/hub_cards_test.cpp -lmbedcrypto -o /tmp/hct
//   /tmp/hct
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>

#include "../../src/display/HubCardsLink.h"
#include "../../src/game/Bridge.h"

using namespace display;

namespace {

struct Port : game::Link::Writer {
    std::string out;
    int room = 4096;
    int availableForWrite() override { return room; }
    void write(const char* data, size_t len) override { out.append(data, len); }
};

// The namespace `hub` with the Ablauf alone.
struct Hub : game::Link::Extension {
    HubCardsLink cards;
    Scope scope(const char* ns) const override {
        return strcmp(ns, "hub") == 0 ? Scope::Bridge : Scope::None;
    }
    const char* names() const override { return "hub"; }
    void addSpaces(JsonObject) override {}
    void onHello() override { cards.desk().reset(); }
    void command(game::Link& link, const char*, const char* cmd, JsonObjectConst o,
                 const game::ReqId& id, uint32_t now) override {
        assert(cards.command(link, cmd, o, id, now));
    }
    void flushTable(game::Link& link, uint32_t) override { cards.flush(link); }
};

struct Rig {
    game::Bridge bridge;
    game::Link link;
    Port port;
    Hub hub;
    uint32_t now = 1000;

    Rig() {
        static const uint8_t mac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x01};
        game::Bridge::Io bio;
        bio.send = [](const uint8_t*, size_t) {};
        bio.setChannel = [](uint8_t) {};
        bio.enterQuiet = [] {};
        bio.leaveQuiet = [] {};
        bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        game::Link::Io lio;
        lio.fwBuild = [] { return 1u; };
        static caps::Ident ident{};
        lio.ident = []() -> const caps::Ident& { return ident; };
        bridge.begin(bio, &link);
        link.begin(&bridge, &port, lio, mac);
        link.setExtension(&hub);
        say("{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0,\"id\":\"h\"}");
    }
    CardsDesk& desk() { return hub.cards.desk(); }
    const HubCards& l() { return *desk().shown(); }
    // One line in, everything the hub wrote since then out.
    std::string say(const std::string& line) {
        port.out.clear();
        for (char c : line + "\n") link.feedByte((uint8_t)c, now);
        link.tick(now);
        return port.out;
    }
    // A command of the namespace; true = it was taken.
    bool cmd(const std::string& c, const std::string& fields) {
        const std::string out =
            say("{\"ns\":\"hub\",\"cmd\":\"" + c + "\",\"id\":7," + fields + "}");
        assert(out.find("\"id\":7") != std::string::npos);
        const bool ok = out.find("\"ev\":\"" + c + "\"") != std::string::npos;
        assert(ok != (out.find("\"ev\":\"error\"") != std::string::npos));
        return ok;
    }
    // Refused for this field.
    bool bad(const std::string& c, const std::string& fields, const char* field) {
        assert(!cmd(c, fields));
        return port.out.find("\"code\":\"bad_field\"") != std::string::npos &&
               port.out.find(std::string("\"field\":\"") + field + "\"") != std::string::npos;
    }
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 10) {
            now += 10;
            if (now % 1000 == 0)
                for (char c : std::string("{\"ns\":\"link\",\"cmd\":\"ping\"}\n"))
                    link.feedByte((uint8_t)c, now);
            desk().tick(now);
            link.tick(now);
        }
    }
    // A list of two questions and what they are picked from.
    void fill() {
        assert(cmd("flow", "\"title\":\"Quiz\",\"keys\":[4,5],\"more\":3,\"add\":true"));
        assert(cmd("choices",
                   "\"of\":\"category\",\"from\":0,\"n\":3,\"labels\":[\"Erde\",\"Musik\"]"));
        assert(cmd("choices", "\"of\":\"category\",\"from\":2,\"n\":3,\"labels\":[\"Sport\"]"));
        assert(cmd("card",
                   "\"key\":4,\"kind\":\"question\",\"title\":\"Erde: Fl\u00fcsse\",\"now\":true,"
                   "\"locked\":true"));
        assert(cmd("card",
                   "\"key\":5,\"kind\":\"question\",\"title\":\"Musik\",\"line\":\"Auswahl\","
                   "\"can\":[\"up\",\"skip\",\"category\",\"later\"],\"after\":true,"
                   "\"category\":1,\"style\":0,\"styles\":[0,2],\"color\":3"));
        run(60);
    }
};

void list() {
    Rig r;
    assert(!r.desk().shown());
    r.fill();
    const HubCards& l = r.l();
    assert(strcmp(l.title, "Quiz") == 0 && l.count == 2 && l.more == 3 && l.add && !l.free);
    assert(l.card[0].now() && l.card[0].locked() && !l.card[0].allows(CardDo::Up));
    assert(strcmp(l.card[0].title, "Erde: Fl\xc3\xbcsse") == 0 && l.first() == 1);
    const HubCard& c = l.card[1];
    assert(c.kind == HubCard::Kind::Question && strcmp(c.line, "Auswahl") == 0 && c.after());
    assert(c.allows(CardDo::Up) && c.allows(CardDo::Skip) && c.allows(CardDo::Category));
    assert(!c.allows(CardDo::Down) && !c.allows(CardDo::Remove) && !c.allows(CardDo::Add));
    assert(c.category == 1 && c.style == 0 && c.styles == 5);
    const CardChoices& k = l.choices(CardList::Category);
    assert(k.n == 3 && k.have == 3 && strcmp(k.label[2], "Sport") == 0);

    // A card that stays keeps its content, whatever its place; one that is
    // not named any more is gone.
    assert(r.cmd("flow", "\"title\":\"Quiz\",\"keys\":[9,5,4]"));
    assert(r.cmd("card", "\"key\":9,\"kind\":\"later\",\"title\":\"Neu\""));
    r.run(60);
    assert(l.count == 3 && l.card[0].kind == HubCard::Kind::Step && !l.add && l.more == 0);
    assert(strcmp(l.card[1].title, "Musik") == 0 && l.card[2].now() && l.first() == 0);
    assert(r.cmd("flow", "\"title\":\"Quiz\",\"keys\":[4]"));
    assert(r.cmd("flow", "\"title\":\"Quiz\",\"keys\":[5,4]"));
    assert(!l.card[0].here && strcmp(l.card[1].title, "Erde: Fl\xc3\xbcsse") == 0);
    assert(!r.cmd("card", "\"key\":9,\"kind\":\"step\",\"title\":\"Weg\""));
    assert(r.port.out.find("\"code\":\"unknown_card\"") != std::string::npos);

    // Off, and a new client.
    assert(r.cmd("flow", "\"title\":null"));
    assert(!r.desk().shown());
    r.fill();
    r.desk().reset();
    assert(!r.desk().shown());
}

void order() {
    HubCards l;
    auto set = [&](std::initializer_list<uint8_t> keys) {
        uint8_t k[HubCards::kMax], n = 0;
        for (uint8_t x : keys) k[n++] = x;
        l.order(k, n);
    };
    auto is = [&](std::initializer_list<int> keys) {
        uint8_t i = 0;
        for (int x : keys) {
            const HubCard& c = l.card[i++];
            if (c.key != abs(x) || c.here != (x > 0)) return false;
            if (c.here && c.title[0] != 'a' + c.key) return false;
        }
        return i == l.count;
    };
    auto fill = [&] {
        for (uint8_t i = 0; i < l.count; i++) {
            l.card[i].here = true;
            l.card[i].title[0] = (char)('a' + l.card[i].key);
        }
    };
    set({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12});
    fill();
    set({12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11});
    assert(is({12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}));
    set({2, 3, 13, 4, 5, 6, 7, 8, 9, 10, 11, 14});
    assert(is({2, 3, -13, 4, 5, 6, 7, 8, 9, 10, 11, -14}));
    fill();
    set({14, 3});
    assert(is({14, 3}));
    set({5, 3, 6, 14, 7});
    assert(is({-5, 3, -6, 14, -7}));
    set({});
    assert(l.count == 0);
    set({21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32});
    assert(l.count == 12 && !l.card[0].here && l.card[11].key == 32);
}

void limits() {
    Rig r;
    r.fill();
    const uint16_t gen = r.desk().gen();
    const std::string t = "\"title\":\"Quiz\",";
    assert(r.bad("flow", "\"keys\":[1]", "title"));
    assert(r.bad("flow", "\"title\":\"\",\"keys\":[1]", "title"));
    assert(r.bad("flow", "\"title\":\"" + std::string(32, 'x') + "\",\"keys\":[1]", "title"));
    assert(r.bad("flow", "\"title\":\"Quiz\"", "keys"));
    assert(r.bad("flow", t + "\"keys\":[1,2,3,4,5,6,7,8,9,10,11,12,13]", "keys"));
    assert(r.bad("flow", t + "\"keys\":[1,2,1]", "keys"));
    assert(r.bad("flow", t + "\"keys\":[0]", "keys"));
    assert(r.bad("flow", t + "\"keys\":[256]", "keys"));
    assert(r.bad("flow", t + "\"keys\":[1],\"more\":256", "more"));
    assert(r.bad("flow", t + "\"keys\":[1],\"add\":1", "add"));
    assert(r.bad("flow", t + "\"keys\":[1],\"seq\":0", "seq"));
    assert(r.bad("flow", t + "\"keys\":[1],\"undo\":\"" + std::string(48, 'x') + "\"", "undo"));
    assert(r.bad("flow", t + "\"keys\":[1],\"why\":\"\"", "why"));
    assert(r.bad("flow", t + "\"keys\":[1],\"note\":4", "note"));
    const std::string q = "\"key\":5,\"kind\":\"question\",";
    assert(r.bad("card", "\"kind\":\"question\",\"title\":\"A\"", "key"));
    assert(r.bad("card", "\"key\":5,\"title\":\"A\"", "kind"));
    assert(r.bad("card", q + "\"title\":\"\"", "title"));
    assert(r.bad("card", q + "\"title\":\"" + std::string(48, 'x') + "\"", "title"));
    assert(r.bad("card", q + "\"title\":\"A\",\"line\":\"" + std::string(64, 'x') + "\"", "line"));
    assert(r.bad("card", q + "\"title\":\"A\",\"can\":\"up\"", "can"));
    assert(r.bad("card", q + "\"title\":\"A\",\"category\":32", "category"));
    assert(r.bad("card", q + "\"title\":\"A\",\"styles\":[40]", "styles"));
    assert(r.bad("choices", "\"of\":\"song\",\"from\":0,\"n\":0,\"labels\":[]", "of"));
    assert(r.bad("choices", "\"of\":\"game\",\"from\":1,\"n\":2,\"labels\":[\"A\"]", "from"));
    assert(r.bad("choices", "\"of\":\"game\",\"from\":0,\"n\":33,\"labels\":[\"A\"]", "n"));
    assert(
        r.bad("choices", "\"of\":\"game\",\"from\":0,\"n\":1,\"labels\":[\"A\",\"B\"]", "labels"));
    assert(r.bad("choices", "\"of\":\"game\",\"from\":0,\"n\":1,\"labels\":[\"\"]", "labels"));
    assert(r.bad("text", "\"key\":5,\"answers\":[]", "question"));
    assert(r.bad("text",
                 "\"key\":5,\"question\":\"A\",\"answers\":[\"1\",\"2\",\"3\",\"4\",\"5\",\"6\"]",
                 "answers"));
    // None of these changed anything.
    r.run(1000);
    assert(r.desk().gen() == gen && r.l().count == 2 && strcmp(r.l().card[1].title, "Musik") == 0);
    // The longest texts fit.
    assert(r.cmd("flow", "\"title\":\"" + std::string(31, 't') + "\",\"keys\":[5],\"undo\":\"" +
                             std::string(47, 'u') + "\",\"why\":\"" + std::string(95, 'w') + "\""));
    assert(r.cmd("card", q + "\"title\":\"" + std::string(47, 'c') + "\",\"line\":\"" +
                             std::string(63, 'l') + "\""));
    r.run(60);
    assert(strlen(r.l().why) == 95 && strlen(r.l().undo) == 47 && strlen(r.l().card[0].line) == 63);
}

// Lines that belong together show at once.
void settle() {
    Rig r;
    r.fill();
    const uint16_t gen = r.desk().gen();
    assert(r.cmd("flow", "\"title\":\"Quiz\",\"keys\":[4,5,6]"));
    r.run(200);
    assert(r.desk().gen() == gen && !r.desk().settled());  // 6 has no content yet
    assert(r.cmd("card", "\"key\":6,\"kind\":\"break\",\"title\":\"Pause\""));
    r.run(60);
    assert(r.desk().gen() == (uint16_t)(gen + 1) && r.desk().settled() && r.l().complete());
    // One that never comes holds nothing up for long.
    assert(r.cmd("flow", "\"title\":\"Quiz\",\"keys\":[4,5,7]"));
    r.run(CardsDesk::kSettleMs + 20);
    assert(r.desk().gen() == (uint16_t)(gen + 2) && !r.l().card[2].here);
}

CardTap tapOf(CardDo act, uint8_t key, uint8_t value = CardTap::kNoValue) {
    CardTap t;
    t.act = act;
    t.key = key;
    t.value = value;
    return t;
}

void taps() {
    Rig r;
    assert(!r.desk().tap(tapOf(CardDo::Up, 5), 0, 0, "Hub 1", r.now));  // no list
    r.fill();
    r.port.out.clear();
    assert(r.desk().tap(tapOf(CardDo::Category, 5, 2), 0, 0, "Hub \"1\"", r.now));
    r.link.tick(r.now);
    assert(r.port.out ==
           "{\"ns\":\"hub\",\"ev\":\"flow\",\"seq\":1,\"do\":\"category\",\"key\":5,\"value\":2,"
           "\"src\":\"hub\",\"name\":\"Hub \\\"1\\\"\"}\n");
    assert(r.l().waiting && r.l().waitKey == 5);
    // One at a time, on a card the list has.
    assert(!r.desk().tap(tapOf(CardDo::Up, 5), 0, 0, "Hub 1", r.now));
    r.run(100);
    // Another answer leaves it waiting; its own ends that.
    assert(r.cmd("flow", "\"title\":\"Quiz\",\"keys\":[4,5],\"seq\":9"));
    assert(r.l().waiting);
    assert(r.cmd("flow", "\"title\":\"Quiz\",\"keys\":[4,5],\"seq\":1"));
    r.run(60);
    assert(!r.l().waiting && !r.l().note[0] && !r.l().lost);

    // Refused, with a sentence that stands for a while.
    assert(!r.desk().tap(tapOf(CardDo::Up, 77), 0, 0, "Hub 1", r.now));
    assert(r.desk().tap(tapOf(CardDo::Remove, 5), 0, 0, "Hub 1", r.now));
    assert(r.cmd("flow",
                 "\"title\":\"Quiz\",\"keys\":[4,5],\"seq\":2,\"note\":\"L\u00e4uft schon.\""));
    r.run(60);
    assert(!r.l().waiting && strcmp(r.l().note, "L\xc3\xa4uft schon.") == 0);
    r.run(CardsBoard::kSayMs);
    assert(!r.l().note[0]);

    // Added behind a card, and as the next one.
    r.port.out.clear();
    CardTap t = tapOf(CardDo::Add, 0, 1);
    t.what = CardAdd::Break;
    t.placed = true;
    t.after = 5;
    assert(r.desk().tap(t, 0, 0, "Hub 1", r.now));
    r.link.tick(r.now);
    assert(r.port.out.find("\"do\":\"add\",\"what\":\"break\",\"value\":1,\"after\":5,") !=
           std::string::npos);
    // Without an answer the list comes back and says so.
    r.run(CardsBoard::kWaitMs - 100);
    assert(r.l().waiting && !r.l().lost);
    r.run(200);
    assert(!r.l().waiting && r.l().lost);
    r.run(CardsBoard::kSayMs);
    assert(!r.l().lost);

    // A full port: the line goes out later.
    r.port.room = 0;
    r.port.out.clear();
    assert(r.desk().tap(tapOf(CardDo::Undo, 0), 0, 0, "Hub 1", r.now));
    r.run(50);
    assert(r.port.out.empty());
    r.port.room = 4096;
    r.run(20);
    assert(r.port.out.find("\"seq\":4,\"do\":\"undo\",\"src\":\"hub\"") != std::string::npos);
}

void text() {
    Rig r;
    r.fill();
    const std::string words = "\"question\":\"Wie hei\u00dft es?\",\"answers\":[\"Eins\",\"Zwei\"]";
    // Not asked for: taken and not shown.
    assert(r.cmd("text", "\"key\":5," + words));
    assert(r.l().state == HubCards::Text::None);
    assert(r.desk().tap(tapOf(CardDo::Open, 5), 0, 0, "Hub 1", r.now));
    assert(!r.l().waiting && r.l().state == HubCards::Text::Asked);
    assert(r.cmd("text", "\"key\":4," + words));
    assert(r.l().state == HubCards::Text::Asked);
    assert(r.cmd("text", "\"key\":5," + words));
    assert(r.l().state == HubCards::Text::Here && r.l().text.count == 2);
    assert(strcmp(r.l().text.answers[1], "Zwei") == 0);
    // The card has another question now.
    assert(r.cmd("card", "\"key\":5,\"kind\":\"question\",\"title\":\"Sport\""));
    assert(r.l().state == HubCards::Text::None && !r.l().text.question[0]);
    // It left meanwhile: the list says why in place of the text.
    assert(r.desk().tap(tapOf(CardDo::Open, 5), 0, 0, "Hub 1", r.now));
    assert(r.cmd("flow", "\"title\":\"Quiz\",\"keys\":[4],\"seq\":2,\"note\":\"Schon weg.\""));
    r.run(60);
    assert(r.l().state == HubCards::Text::Lost && r.l().note[0]);
    // No answer.
    assert(r.desk().tap(tapOf(CardDo::Open, 4), 0, 0, "Hub 1", r.now));
    r.run(CardsBoard::kWaitMs + 20);
    assert(r.l().state == HubCards::Text::Lost && !r.l().lost);
}

// Taps of the Tutor-Hubs go their own way.
void tutors() {
    Rig r;
    r.fill();
    r.port.out.clear();
    assert(r.desk().tap(tapOf(CardDo::Down, 5), 0x1234, 77, "Hub 2", r.now));
    assert(r.desk().tap(tapOf(CardDo::Up, 5), 0, 0, "Hub 1", r.now));
    r.link.tick(r.now);
    assert(r.port.out.find(
               "\"seq\":1,\"do\":\"down\",\"key\":5,\"src\":\"tutor\",\"name\":\"Hub 2\"") !=
           std::string::npos);
    assert(r.port.out.find("\"seq\":2,\"do\":\"up\"") != std::string::npos);
    assert(r.cmd("flow", "\"title\":\"Quiz\",\"keys\":[5,4],\"seq\":1,\"note\":\"Nein.\""));
    r.run(60);
    const CardsDesk::Ack& a = r.desk().ack(0);
    assert(a.hub == 0x1234 && a.req == 77 && strcmp(a.note, "Nein.") == 0);
    assert(r.l().waiting && !r.l().note[0]);  // this hub's own is still on its way
    // The text one of them opened is not for this screen.
    assert(r.desk().tap(tapOf(CardDo::Open, 5), 0x1234, 78, "Hub 2", r.now));
    assert(r.cmd("text", "\"key\":5,\"question\":\"A\",\"answers\":[]"));
    assert(r.l().state == HubCards::Text::None);
    assert(r.desk().tutorText().key == 5 && r.desk().tutorTextNo() == 1);
    // Sent again for a new question it goes there too, another card's does not.
    assert(r.cmd("text", "\"key\":5,\"question\":\"B\",\"answers\":[]"));
    assert(r.desk().tutorTextNo() == 2 && strcmp(r.desk().tutorText().question, "B") == 0);
    assert(r.cmd("text", "\"key\":4,\"question\":\"C\",\"answers\":[]"));
    assert(r.desk().tutorTextNo() == 2 && r.l().state == HubCards::Text::None);
}

}  // namespace

int main() {
    list();
    order();
    limits();
    settle();
    taps();
    text();
    tutors();
    printf("hub_cards: ok\n");
    return 0;
}
