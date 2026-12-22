// Host test: the Kennenlernfragen (docs/hub.md "Kennenlernfragen",
// src/display/MeetCatalog.h): the walk through a buzzer-library/0, an entry
// at the file's limits (question 95 characters, answers 30, Kategorie 31,
// poles 24, umlauts two bytes each), the three mechanics, the Anlass, the
// draw without repeats, the question that follows an estimate.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/meet_catalog_test.cpp -o /tmp/mct
//   /tmp/mct [workshop-fragen.json]
// With a file it also reads that one and prints its counts.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include <set>
#include <string>
#include <vector>

#include "../../src/display/MeetCatalog.h"

using namespace display;

namespace {

std::string umlauts(int n) {
    std::string s;
    for (int i = 0; i < n; i++) s += "ü";
    return s;
}

struct Deck {
    std::vector<MeetEntry> room = std::vector<MeetEntry>(MeetDeck::kMax);
    MeetDeck deck;
    std::vector<MeetQuestion> q;
    size_t refused = 0, longest = 0;

    bool read(const std::string& text) {
        deck.begin(room.data());
        MeetWalk w;
        if (!w.begin(text.data(), text.size())) return false;
        size_t at = 0, len = 0;
        while (w.next(at, len)) {
            JsonDocument doc;
            MeetQuestion m;
            if (deserializeJson(doc, text.data() + at, len) ||
                !meetParse(doc.as<JsonObjectConst>(), m) ||
                !deck.add(m, meetWhenMask(doc["anlass"]), (uint32_t)at, len)) {
                refused++;
                continue;
            }
            if (len > longest) longest = len;
            q.push_back(m);
        }
        deck.finish();
        return true;
    }
};

std::string entry(const std::string& id, const std::string& mechanic, const std::string& cat,
                  const std::string& round, const std::string& more = "") {
    return "{\"mechanic\":\"" + mechanic + "\",\"unterkategorie\":\"" + cat +
           "\",\"round\":{\"id\":\"" + id + "\"," + round + "}" + more + "}";
}
const std::string kScale = "\"question\":\"Q {]\\\"\",\"type\":\"scale\",\"min\":0,\"max\":9";
const std::string kYesNo = "\"question\":\"Q\",\"answers\":[\"Ja\",\"Nein\"]";

std::string library(const std::vector<std::string>& entries) {
    std::string s =
        "{\n \"format\": \"buzzer-library/0\",\n \"title\": \"T, {x}\",\n \"n\": 12,\n"
        " \"list\": [1, {\"entries\": []}],\n \"entries\": [\n";
    for (size_t i = 0; i < entries.size(); i++) s += (i ? ",\n  " : "  ") + entries[i];
    return s + "\n ]\n}\n";
}

void walk() {
    Deck d;
    assert(d.read(library({entry("a", "meinung", "K", kScale), entry("b", "raum", "K", kYesNo),
                           "{\"mechanic\":\"other\"}", "{}"})));
    assert(d.deck.count() == 2 && d.refused == 2);
    assert(!strcmp(d.q[0].q.question, "Q {]\"") && d.q[0].scale && d.q[1].q.count == 2);
    // Each entry's place reads back as that entry alone.
    const std::string text = library({entry("a", "raum", "K", kYesNo)});
    assert(d.read(text));
    const MeetEntry& e = d.deck.entry(0);
    assert(text[e.at] == '{' && text[e.at + e.len - 1] == '}');

    Deck bad;
    assert(!bad.read(""));
    assert(!bad.read("{\"format\":\"buzzer-round/0\",\"entries\":[]}"));
    assert(!bad.read("{\"entries\":[]}"));
    assert(!bad.read("{\"format\":\"buzzer-library/0\"}"));
    assert(bad.read("\xEF\xBB\xBF{\"format\":\"buzzer-library/0\",\"entries\":[]}"));
    assert(bad.deck.count() == 0);
    // Cut off in the middle: what came whole stays.
    std::string cut = library({entry("a", "raum", "K", kYesNo), entry("b", "raum", "K", kYesNo)});
    cut.resize(cut.size() - 30);
    Deck half;
    assert(half.read(cut) && half.deck.count() == 1);
    puts("  walk ok");
}

void limits() {
    const std::string q95 = umlauts(95), a30 = umlauts(30), p24 = umlauts(24);
    const std::string cat31 = umlauts(15) + "x";  // 31 bytes, the file's longest
    Deck d;
    assert(d.read(library(
        {entry("m1", "meinung", cat31,
               "\"question\":\"" + q95 + "\",\"min\":0,\"max\":9,\"anonymous\":true",
               ",\"pole\":[\"" + p24 + "\",\"" + p24 + "\"],\"anlass\":[\"arbeit\",\"jugend\"]"),
         entry("w1", "minderheit", cat31,
               "\"question\":\"" + q95 + "\",\"answers\":[\"" + a30 + "\",\"" + a30 + "\",\"" +
                   a30 + "\",\"" + a30 + "\"]",
               ",\"anlass\":[\"freizeit\"]"),
         entry("r1", "raum", umlauts(20), "\"question\":\"E\",\"min\":0,\"max\":10")})));
    // A "raum" without answers is no question.
    assert(d.deck.count() == 2 && d.refused == 1);
    const MeetQuestion &m = d.q[0], &w = d.q[1];
    assert(q95 == m.q.question && cat31 == m.q.category);
    assert(m.scale && m.min == 0 && m.max == 9 && m.anonymous && m.q.count == 2);
    assert(p24 == m.q.answers[0] && p24 == m.q.answers[1] && m.q.correct == 0);
    assert(!w.scale && !w.anonymous && w.q.count == 4 && a30 == w.q.answers[3]);
    assert((d.deck.entry(0).flags & 7) == 3 && (d.deck.entry(1).flags & 7) == 4);
    // Too long: cut at a whole character.
    char out[8];
    meetCopy(out, sizeof(out), "aüüüü");
    assert(!strcmp(out, "aüüü"));
    meetCopy(out, sizeof(out), "üüüü");
    assert(!strcmp(out, "üüü"));
    // No Anlass: it fits all; a scale of more steps than the hub counts.
    JsonDocument none;
    assert(meetWhenMask(none["anlass"]) == 7);
    Deck wide;
    assert(wide.read(
        library({entry("x", "meinung", "K", "\"question\":\"Q\",\"min\":0,\"max\":40"),
                 entry("y", "meinung", "K", "\"question\":\"Q\",\"min\":5,\"max\":5"),
                 entry("", "raum", "K", kYesNo), entry(std::string(48, 'i'), "raum", "K", kYesNo),
                 entry(std::string(47, 'i'), "raum", "K", kYesNo)})));
    assert(wide.deck.count() == 1);
    puts("  limits ok");
}

void draws() {
    std::vector<std::string> e;
    for (int i = 0; i < 10; i++)
        e.push_back(
            entry("q" + std::to_string(i), "raum", i < 6 ? "Eins" : "Zwei", kYesNo,
                  i % 2 ? ",\"anlass\":[\"arbeit\"]" : ",\"anlass\":[\"arbeit\",\"jugend\"]"));
    e.push_back(
        entry("s1", "meinung", "Eins", kScale, ",\"danach\":\"t1\",\"anlass\":[\"arbeit\"]"));
    e.push_back(entry("t1", "raum", "Eins", kYesNo, ",\"anlass\":[\"arbeit\"]"));
    e.push_back(
        entry("s2", "meinung", "Zwei", kScale, ",\"danach\":\"gone\",\"anlass\":[\"arbeit\"]"));
    Deck d;
    assert(d.read(library(e)));
    MeetDeck& k = d.deck;
    assert(k.categories() == 2 && !strcmp(k.category(1), "Zwei"));
    // t1 comes only after s1; s2 has nothing that follows.
    const int32_t t1 = k.find(meetHash("t1")), s1 = k.find(meetHash("s1"));
    assert(k.total(0, MeetDeck::kAll) == 12 && k.total(0, 0) == 7 && k.total(1, 0) == 3);
    assert(k.total(2, MeetDeck::kAll) == 0 && k.draw(2, MeetDeck::kAll, -1, 1) == -1);
    assert(k.entry((uint16_t)s1).after == meetHash("t1"));
    assert(k.entry((uint16_t)k.find(meetHash("s2"))).after == 0);
    // Every question asked once before the draw is empty.
    std::set<int32_t> seen;
    uint32_t rnd = 7;
    for (int i = 0; i < 12; i++) {
        rnd = rnd * 1103515245u + 12345u;
        const int32_t at = k.draw(0, MeetDeck::kAll, -1, rnd >> 8);
        assert(at >= 0 && at != t1 && seen.insert(at).second);
        k.setPlayed((uint16_t)at, true);
        k.asked();
    }
    assert(k.open(0, MeetDeck::kAll) == 0 && k.draw(0, MeetDeck::kAll, -1, 3) == -1);
    assert(k.total(0, MeetDeck::kAll) == 12);
    // "Andere Frage": all others before one comes again, never the same twice
    // in a row while there is another.
    for (uint16_t i = 0; i < k.count(); i++) k.setPlayed(i, false);
    k.asked();
    int32_t cur = k.draw(0, 0, -1, 5);
    seen = {cur};
    for (int i = 0; i < 6; i++) {
        const int32_t next = k.draw(0, 0, cur, (uint32_t)i * 977);
        assert(next != cur && seen.insert(next).second && k.entry((uint16_t)next).cat == 0);
        cur = next;
    }
    for (int i = 0; i < 20; i++) {
        const int32_t next = k.draw(0, 0, cur, (uint32_t)i * 31);
        assert(next >= 0 && next != cur);
        cur = next;
    }
    // A single one left stays on offer.
    for (uint16_t i = 0; i < k.count(); i++) k.setPlayed(i, i != (uint16_t)s1);
    assert(k.draw(0, 0, -1, 1) == s1 && k.draw(0, 0, s1, 2) == s1);
    // One that cannot be read never comes.
    k.setBad((uint16_t)s1);
    assert(k.draw(0, 0, s1, 2) == -1 && k.total(0, 0) == 6);
    puts("  draws ok");
}

void full() {
    // More Kategorien than the hub lists: their questions stay out.
    std::vector<std::string> e;
    for (int i = 0; i < kMeetCats + 3; i++)
        e.push_back(entry("c" + std::to_string(i), "raum", "K" + std::to_string(i), kYesNo));
    Deck d;
    assert(d.read(library(e)));
    assert(d.deck.categories() == kMeetCats && d.refused == 3);
    puts("  full ok");
}

// The card's own file: counts only.
void file(const char* path) {
    FILE* f = fopen(path, "rb");
    assert(f);
    std::string text;
    char buf[4096];
    for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;) text.append(buf, n);
    fclose(f);
    Deck d;
    assert(d.read(text));
    size_t cut = 0, scales = 0, anon = 0, after = 0;
    for (const MeetQuestion& m : d.q) {
        cut += strlen(m.q.question) + 1 == sizeof(m.q.question);
        scales += m.scale;
        anon += m.anonymous;
    }
    for (uint16_t i = 0; i < d.deck.count(); i++) after += d.deck.entry(i).after != 0;
    printf(
        "  %s: %u questions, %u Kategorien, %zu refused, %zu scales, %zu anonymous, %zu with "
        "one that follows, longest entry %zu bytes, %zu cut\n",
        path, d.deck.count(), d.deck.categories(), d.refused, scales, anon, after, d.longest, cut);
    for (uint8_t w = 0; w < kMeetWhens; w++)
        printf("    %s: %u\n", kMeetWhenName[w], d.deck.total(w, MeetDeck::kAll));
    assert(!d.refused && !cut);
}

}  // namespace

int main(int argc, char** argv) {
    printf("meet_catalog_test\n");
    walk();
    limits();
    draws();
    full();
    if (argc > 1) file(argv[1]);
    printf("meet_catalog_test: ok\n");
    return 0;
}
