// Host test: "Sitzung beendet" and "Mitnehmen" at the hub (src/display/
// HubEnd.h, HubSessionText.h, HubTake.h): what the hub keeps of the session it
// led, the places with ties, the words of a session, and which step takes a
// result to the laptop.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_end_test.cpp -o /tmp/het && /tmp/het
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "../../src/display/HubEnd.h"
#include "../../src/display/HubTake.h"

using display::EndPlace;
using display::EndPlayer;
using display::HubDev;
using display::HubEnd;
using display::HubRounds;
using display::HubSessionText;
using display::HubView;
using display::LogEnd;
using display::SessionEnd;
using display::TakeIn;
using display::TakeStep;

namespace {

HubDev& dev(HubView& v, uint16_t n, const char* name, uint8_t score, bool anonymous = false) {
    HubDev& d = v.dev[v.devCount++];
    d = HubDev{};
    d.n = n;
    d.avatar = (uint8_t)(n + 20);
    d.inSession = true;
    d.score = score;
    d.anonymous = anonymous;
    snprintf(d.name, sizeof(d.name), "%s", name);
    return d;
}

// One closed round with four answers.
void round(HubView& v, uint16_t id, uint8_t rights) {
    v.type = game::RoundType::Choice;
    v.phase = game::Phase::Closed;
    v.opened = true;
    v.round = v.roundNo = id;
    v.keyMask = 1u << (uint8_t)game::Key::Up | 1u << (uint8_t)game::Key::Down;
    v.rights = rights;
    v.answered = 4;
}

// A hub's loop over the view: as main.cpp has it.
struct Hub {
    std::unique_ptr<HubRounds> rounds{new HubRounds};
    std::unique_ptr<HubEnd> end{new HubEnd};
    LogEnd log;
    void loop(const HubView& v) {
        rounds->track(v);
        end->track(v, *rounds, log);
    }
};

void ends() {
    std::unique_ptr<HubView> v(new HubView);
    Hub h;
    h.loop(*v);
    assert(!h.end->get());

    v->session = true;
    v->sessionId = 9;
    v->sdState = 1;
    dev(*v, 3, "Wal", 4);
    dev(*v, 1, "Koi", 2);
    dev(*v, 2, "Unke", 4);
    dev(*v, 4, "Rose", 0);
    dev(*v, 5, "Geheim", 0, true);
    dev(*v, 6, "Geheim", 1, true);
    dev(*v, 7, "Chef", 9).teacher = true;
    dev(*v, 8, "Gast", 9).inSession = false;
    round(*v, 1, 1);
    h.loop(*v);
    round(*v, 2, 0);
    h.loop(*v);
    assert(!h.end->get());

    // The end: the log closed its file in the same pass.
    v->session = false;
    v->devCount = 0;
    h.log.seconds = 29 * 60;
    h.log.members = 6;
    h.log.rounds = 2;
    snprintf(h.log.name, sizeof(h.log.name), "2026-12-21 1432 Direkt");
    snprintf(h.log.level, sizeof(h.log.level), "Schule/5A");
    h.loop(*v);
    const SessionEnd* e = h.end->get();
    const uint16_t gen = h.end->gen();
    assert(e && gen && e->rounds == 2 && e->members == 6 && e->points && !e->partial);
    assert(e->store == SessionEnd::Store::Card && strcmp(e->level, "Schule/5A") == 0);
    assert(h.rounds->count() == 0 && h.rounds->kept() == 2);
    // Without teachers, guests and the anonymous one without points; an
    // anonymous one keeps neither name nor figure.
    assert(e->count == 5 && e->anonymous == 1);
    assert(e->player[0].n == 2 && e->player[0].place == 1);
    assert(e->player[1].n == 3 && e->player[1].place == 1);
    assert(e->player[2].n == 1 && e->player[2].place == 3);
    assert(e->player[3].n == 6 && e->player[3].place == 4 && e->player[3].anonymous);
    assert(!e->player[3].name[0] && !e->player[3].avatar && !e->player[3].nameNo);
    assert(e->player[4].place == 5);
    char s[80];
    display::endtext::summary(*e, s, sizeof(s));
    assert(strcmp(s, "29 min, 6 Teilnehmende, 2 Runden") == 0);

    // It stays until the next session starts; that one without a round has
    // no page.
    h.loop(*v);
    assert(h.end->get() == e && h.end->gen() == gen);
    v->session = true;
    v->sessionId = 10;
    v->type = game::RoundType::Idle;
    v->round = 0;
    h.loop(*v);
    assert(!h.end->get() && h.end->gen() != gen);
    v->session = false;
    h.log = LogEnd{};
    h.loop(*v);
    assert(!h.end->get() && h.rounds->kept() == 0);
    puts("ends ok");
}

// What the card has of it.
void stores() {
    auto end = [](uint16_t written, bool failed, uint8_t sd, bool resumed) {
        std::unique_ptr<HubView> v(new HubView);
        Hub h;
        v->session = true;
        v->sessionId = 9;
        v->sdState = sd;
        dev(*v, 1, "Koi", 0);
        for (uint16_t i = 1; i <= HubRounds::kMax + 2; i++) {
            round(*v, i, 0);
            h.loop(*v);
        }
        v->session = false;
        h.log.rounds = written;
        h.log.failed = failed;
        h.log.resumed = resumed;
        h.loop(*v);
        const SessionEnd* e = h.end->get();
        // The rounds the hub's list had no room for count too.
        assert(e && e->rounds >= HubRounds::kMax + 2 && !e->points);
        assert(e->partial == resumed);
        return e->store;
    };
    using S = SessionEnd::Store;
    assert(end(HubRounds::kMax + 2, false, 1, false) == S::Card);
    assert(end(40, false, 1, true) == S::Card);
    assert(end(12, false, 1, false) == S::Part);
    assert(end(HubRounds::kMax + 2, true, 0, false) == S::Part);
    assert(end(0, true, 0, false) == S::None);
    assert(end(0, true, 1, false) == S::Full);
    puts("stores ok");
}

SessionEnd scores(std::initializer_list<uint8_t> list) {
    SessionEnd e = {};
    for (uint8_t s : list) {
        e.player[e.count].n = (uint16_t)(e.count + 1);
        e.player[e.count++].score = s;
    }
    display::endPlaces(e.player, e.count);
    return e;
}

void places() {
    EndPlace top[3];
    SessionEnd e = scores({3, 7, 5, 5, 1});
    assert(display::endTop(e, top) == 2);
    assert(top[0].place == 1 && top[0].count == 1 && top[0].score == 7 && top[0].first == 0);
    assert(top[1].place == 2 && top[1].count == 2 && top[1].first == 1);
    assert(e.player[3].place == 4 && e.player[4].place == 5);

    e = scores({5, 5, 4, 4, 4, 1});
    assert(display::endTop(e, top) == 2);
    assert(top[0].count == 2 && top[1].place == 3 && top[1].count == 3);

    e = scores({2, 2, 2, 2});
    assert(display::endTop(e, top) == 1 && top[0].count == 4);

    // Without a point nobody has a place.
    e = scores({3, 0, 0});
    assert(display::endTop(e, top) == 1 && top[0].count == 1);
    e = scores({0, 0});
    assert(display::endTop(e, top) == 0);
    e = scores({});
    assert(display::endTop(e, top) == 0);
    puts("places ok");
}

std::string holds(const char* name) {
    char when[40], what[96];
    HubSessionText::label(name, when, sizeof(when), what, sizeof(what));
    return std::string(when) + "|" + what;
}

void words() {
    assert(holds("2026-12-06 1432 Direkt, 8 Teilnehmende, 29 min, 12 Runden") ==
           "06.12.2026, 14:32|12 Runden, 8 Teilnehmende, 29 min, Direkt");
    assert(holds("2026-12-06 1432 Direkt, 1 Person, 1 min, 1 Runde (2)") ==
           "06.12.2026, 14:32|1 Runde, 1 Person, 1 min, Direkt (2)");
    assert(holds("Ohne Datum 0007 Showtime, 8 Teilnehmende, 29 min, 3 Runden") ==
           "Ohne Datum, Nr. 7|3 Runden, 8 Teilnehmende, 29 min, Showtime");
    assert(holds("2026-12-06 1432 Standalone-Sitzung, 8 Teilnehmende, 7 Runden") ==
           "06.12.2026, 14:32|7 Runden, 8 Teilnehmende, Direkt");
    assert(holds("2026-12-06 1432") == "06.12.2026, 14:32|");
    assert(holds("Eigener Ordner") == "Eigener Ordner|");
    // Too little room cuts the words, never writes past them.
    char when[8], what[8];
    HubSessionText::label("2026-12-06 1432 Direkt, 8 Teilnehmende, 12 Runden", when, sizeof(when),
                          what, sizeof(what));
    assert(strlen(when) == 7 && strlen(what) == 7);

    // The Feedback-Buzzers' counts (docs/room-games.md).
    {
        char w[32], h[80];
        HubSessionText::label("2026-12-22 1418 Feedback, 14 Rückmeldungen", w, sizeof(w), h,
                              sizeof(h));
        assert(!strcmp(w, "22.12.2026, 14:18") && !strcmp(h, "Feedback, 14 Rückmeldungen"));
    }

    char t[24];
    auto min = [&](uint32_t s) {
        HubSessionText::duration(s, t, sizeof(t));
        return std::string(t);
    };
    assert(min(20) == "unter 1 min" && min(60) == "1 min" && min(29 * 60 + 10) == "29 min");
    assert(min(3600) == "1 h 00 min" && min(3 * 3600 + 5 * 60) == "3 h 05 min");

    char d[384];
    HubSessionText::remove("06.12.2026, 14:32", 5, true, d, sizeof(d));
    assert(strstr(d, "auch die Tabelle im Ordner ergebnisse") && strstr(d, "5 Quizfragen"));
    HubSessionText::remove("06.12.2026, 14:32", 1, false, d, sizeof(d));
    assert(!strstr(d, "ergebnisse") && strstr(d, "Ihre Quizfrage gilt"));
    HubSessionText::remove("06.12.2026, 14:32", 0, false, d, sizeof(d));
    assert(!strstr(d, "Quizfrage"));
    puts("words ok");
}

void takes() {
    // S3 hub, a card with two parts: released, waits, the laptop gets it, back.
    TakeIn t = {};
    t.drive = t.card = true;
    assert(takeStep(t) == TakeStep::Release);
    t.failed = true;
    assert(takeStep(t) == TakeStep::Failed);
    t.released = true;
    assert(takeStep(t) == TakeStep::Plug);
    t.offer = true;
    assert(takeStep(t) == TakeStep::Give);
    // One part: asks once, also before a laptop is there.
    t.allLogs = true;
    assert(takeStep(t) == TakeStep::Ask);
    t.offer = false;
    assert(takeStep(t) == TakeStep::Ask);
    t.told = true;
    assert(takeStep(t) == TakeStep::Plug);
    // At the laptop the hub has no card; back it asks, also with the cable
    // still in, and does not hand the card over again.
    t.atLaptop = t.away = true;
    t.card = false;
    assert(takeStep(t) == TakeStep::There);
    t.atLaptop = false;
    assert(takeStep(t) == TakeStep::NoCard);
    t.card = t.offer = true;
    assert(takeStep(t) == TakeStep::Back);
    // C5 hub: the card reader.
    t = {};
    t.card = t.released = t.offer = t.allLogs = true;
    assert(takeStep(t) == TakeStep::Reader);
    t.card = false;
    assert(takeStep(t) == TakeStep::NoCard);
    puts("takes ok");
}

}  // namespace

// Buzzer teilen: every person at a shared buzzer stands on its own.
void shared() {
    std::unique_ptr<HubView> v(new HubView);
    Hub hub;
    v->session = true;
    v->sessionId = 9;
    dev(*v, 1, "Fuchs", 2).people = 2;
    dev(*v, 2, "Wal", 3);
    v->playCount = v->devCount;
    HubDev& second = v->dev[v->playCount++];
    second = v->dev[0];
    second.n = game::share::personNumber(1, 2);
    second.person = 2;
    second.score = 4;
    round(*v, 1, 1);
    hub.loop(*v);
    v->session = false;
    hub.loop(*v);
    const SessionEnd* e = hub.end->get();
    assert(e && e->count == 3);
    assert(e->player[0].n == second.n && e->player[0].person == 2 && e->player[0].place == 1);
    assert(e->player[1].n == 2 && e->player[1].person == 0);
    assert(e->player[2].n == 1 && e->player[2].person == 1 && e->player[2].place == 3);
}

int main() {
    ends();
    shared();
    stores();
    places();
    words();
    takes();
    puts("ok");
    return 0;
}
