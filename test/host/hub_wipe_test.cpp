// Host test for Zurücksetzen on the SD card (src/display/HubWipe.h): what
// each level deletes and keeps, on a card with one and with two parts.
#include <assert.h>
#include <stdio.h>

#include <string>
#include <vector>

#include "../../src/display/HubWipe.h"
#include "fake_card.h"

using display::HubReset;
using Wipe = display::HubWipe<FakeFs>;

namespace {

std::vector<uint8_t> mem(Wipe::kBytes);

int run(Wipe& w, FakeFs& pub, FakeFs* priv, HubReset level) {
    w.begin(mem.data());
    assert(w.start(&pub, priv, level));
    int steps = 0;
    uint16_t done = 0;
    while (w.step()) {
        assert(++steps < 20000);
        assert(w.done() >= done && (w.state() == Wipe::State::Counting || w.done() <= w.total()));
        done = w.done();
    }
    return steps;
}

// What came on the card and stays at every level.
void catalog(FakeFs& pub) {
    pub.put("/fragen/quiz.json", "catalog");
    pub.put("/design/stil.json", "look");
    pub.put("/programme/konsole.zip", "zip");
}

void logs(FakeFs& pub, FakeFs& logsAt) {
    logsAt.put("/sitzungen/2026-12-06 1432 Direkt, 8 Teilnehmende/protokoll.csv", "a");
    logsAt.put("/sitzungen/2026-12-06 1432 Direkt, 8 Teilnehmende/gespielt.txt", "0000000a\n");
    logsAt.put("/sitzungen/Ohne Datum 0007 Direkt/protokoll.csv", "b");
    logsAt.put("/gruppen/Schule/sitzungen/2026-10-03 0900 Direkt/gespielt.txt",
               "0000000b\n0000000c\n");
    logsAt.put("/gruppen/Schule/sitzungen/2026-10-04 0900 Direkt/gespielt.txt", "0000000b\n");
    logsAt.put("/gruppen/Schule/sitzungen/2026-10-04 0900 Direkt/protokoll.csv", "c");
    logsAt.put("/gruppen/Schule/gespielt.txt", "00000001\n");
    logsAt.put("/gruppen/Schule/vonvorn.txt", "00000001 1\n");
    logsAt.put("/technik/2026-12-06.csv", "t");
    logsAt.put("/technik/ohne-datum.csv", "t");
    pub.put("/gruppen/Schule/fragen/eigene.json", "own");
    pub.mkdir("/gruppen/Schule/5A");
    pub.put("/ergebnisse/2026-10-04 0900 Direkt/protokoll.csv", "c");
}

bool has(FakeFs& fs, const char* part) {
    for (auto& n : fs.nodes)
        if (n.first.find(part) != std::string::npos) return true;
    return false;
}

void counting() {
    FakeFs card;
    catalog(card);
    logs(card, card);
    const FakeNodes before = card.nodes;
    Wipe w;
    run(w, card, nullptr, HubReset::None);
    assert(w.state() == Wipe::State::Done);
    assert(w.stock().sessions == 4 && w.stock().groups == 2);
    assert(w.stock().released == 1 && w.stock().techDays == 2);
    assert(strcmp(w.stock().oldest, "2026-10-03") == 0);
    assert(card.nodes.size() == before.size());

    FakeFs empty;
    run(w, empty, nullptr, HubReset::None);
    assert(w.state() == Wipe::State::Done && w.stock().sessions == 0 && !w.stock().oldest[0]);
}

// two: a card with two parts, the logs on the private one.
void results(bool two) {
    FakeFs pub, privPart;
    FakeFs& priv = two ? privPart : pub;
    catalog(pub);
    logs(pub, priv);
    pub.put(display::store::kDiagnosis, "days of the technical log");
    Wipe w;
    run(w, pub, nullptr, HubReset::None);
    assert(pub.exists(display::store::kDiagnosis));
    run(w, pub, two ? &priv : nullptr, HubReset::Results);
    assert(w.state() == Wipe::State::Done && w.done() == w.total() && w.total() == 7);
    assert(!pub.exists(display::store::kDiagnosis));
    for (FakeFs* f : {&pub, &priv}) {
        assert(!has(*f, "sitzungen") && !has(*f, "technik") && !has(*f, "ergebnisse"));
        assert(!has(*f, "protokoll.csv"));
    }
    // What was played stays with its level, each play counted as before.
    assert(priv.text("/gespielt.txt") == "0000000a\n");
    assert(priv.text("/gruppen/Schule/gespielt.txt") == "00000001\n0000000b\n0000000c\n0000000b\n");
    assert(priv.text("/gruppen/Schule/vonvorn.txt") == "00000001 1\n");
    if (two) assert(!pub.exists("/gespielt.txt") && !pub.exists("/gruppen/Schule/gespielt.txt"));
    assert(pub.exists("/gruppen/Schule/fragen/eigene.json") && pub.exists("/gruppen/Schule/5A"));
    assert(pub.text("/fragen/quiz.json") == "catalog" && pub.exists("/design/stil.json"));

    // Again: nothing left, the played lists as they are.
    run(w, pub, two ? &priv : nullptr, HubReset::Results);
    assert(w.state() == Wipe::State::Done && w.total() == 0);
    assert(priv.text("/gespielt.txt") == "0000000a\n");
}

void groups(HubReset level) {
    for (bool two : {false, true}) {
        FakeFs pub, privPart;
        FakeFs& priv = two ? privPart : pub;
        catalog(pub);
        logs(pub, priv);
        priv.put("/gespielt.txt", "0000000a\n");
        priv.put("/vonvorn.txt", "0000000a 1\n");
        Wipe w;
        run(w, pub, two ? &priv : nullptr, level);
        assert(w.state() == Wipe::State::Done && w.done() == w.total());
        assert(!has(pub, "gruppen") && !has(priv, "gruppen"));
        assert(!has(priv, "gespielt.txt") && !has(priv, "vonvorn.txt") && !has(priv, "sitzungen"));
        assert(pub.nodes.size() == 6);  // the catalog, the look and the programs
        if (two) assert(priv.nodes.empty());
    }
}

// Logs from before the card had two parts stand on the public one.
void leftovers() {
    FakeFs pub, priv;
    logs(pub, pub);
    Wipe w;
    run(w, pub, &priv, HubReset::Results);
    assert(w.state() == Wipe::State::Done);
    assert(!has(pub, "sitzungen") && !has(pub, "technik"));
    assert(priv.text("/gespielt.txt") == "0000000a\n");
    assert(priv.text("/gruppen/Schule/gespielt.txt") == "0000000b\n0000000c\n0000000b\n");
}

void stopped() {
    FakeFs card;
    logs(card, card);
    Wipe w;
    w.begin(mem.data());
    assert(w.start(&card, nullptr, HubReset::Results));
    for (int i = 0; i < 6; i++) w.step();
    w.stop();
    assert(w.state() == Wipe::State::Failed && !w.step());
    // The next run ends where a run in one go ends.
    run(w, card, nullptr, HubReset::Results);
    assert(w.state() == Wipe::State::Done);
    assert(card.text("/gruppen/Schule/gespielt.txt") == "00000001\n0000000b\n0000000c\n0000000b\n");
    assert(card.text("/gespielt.txt") == "0000000a\n");

    // A count that gives way is no failure; a card that cannot be read is.
    assert(w.start(&card, nullptr, HubReset::None));
    w.step();
    w.stop();
    assert(w.state() == Wipe::State::Idle && !w.step());
    w.refuse(HubReset::Results);
    assert(w.state() == Wipe::State::Failed && !w.busy() && !w.stock().sessions && !w.step());

    // A card that takes no change: the job ends and says so.
    FakeFs locked;
    logs(locked, locked);
    locked.readOnly = true;
    run(w, locked, nullptr, HubReset::Results);
    assert(w.state() == Wipe::State::Failed && has(locked, "protokoll.csv"));
}

// More sessions and groups than the lists at the hub show.
void many() {
    FakeFs card;
    char path[160];
    for (int g = 0; g < 60; g++)
        for (int s = 0; s < 5; s++) {
            snprintf(path, sizeof(path), "/gruppen/g%02d/a/b/c/d/sitzungen/2026-01-%02d x/%s", g,
                     s + 1, "gespielt.txt");
            card.put(path, "00000001\n");
        }
    Wipe w;
    run(w, card, nullptr, HubReset::Results);
    // 300 level folders are more than fit: said, not passed over.
    assert(w.state() == Wipe::State::Failed);
    run(w, card, nullptr, HubReset::Groups);
    assert(w.state() == Wipe::State::Done && card.nodes.empty());
}

void copies() {
    FakeFs a, b;
    std::string big(1000, 'x');
    a.put("/f.csv", big.c_str());
    b.put("/g.csv", "old");
    assert(display::store::copy(a, "/f.csv", b, "/g.csv", false) && b.text("/g.csv") == big);
    assert(display::store::copy(a, "/f.csv", b, "/g.csv", true) && b.text("/g.csv") == big + big);
    assert(!display::store::copy(a, "/none", b, "/h", false) && !b.exists("/h"));
    char p[64];
    display::store::releasedPath("S", p, sizeof(p));
    assert(strcmp(p, "/ergebnisse/S/protokoll.csv") == 0);
    display::store::releasedPath("S", p, sizeof(p), false);
    assert(strcmp(p, "/ergebnisse/S") == 0);
}

}  // namespace

int main() {
    counting();
    results(false);
    results(true);
    groups(HubReset::Groups);
    groups(HubReset::Factory);
    leftovers();
    stopped();
    many();
    copies();
    printf("ok\n");
    return 0;
}
