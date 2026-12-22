// Host test of Diagnose speichern (src/display/HubDiag.h): the file has what
// helps, and nothing of answers, session logs, groups, networks or keys.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "display/HubDiag.h"
#include "fake_card.h"

using namespace display;
using Diag = HubDiag<FakeFs>;

namespace {

// Stands in every text that must stay out of the file.
#define SECRET "GEHEIM"

std::unique_ptr<HubView> view;
std::unique_ptr<HubTrace::Answer> answer;
diag::Facts facts;
diag::Crash crash;

bool part(uint8_t i, diag::Sink& out) {
    if (i == 0)
        diag::hubPart(*view, facts, out);
    else if (i == 1)
        diag::devicesPart(*view, out);
    else if (i == 2)
        diag::tracePart(*answer, 60000, out);
    else
        return false;
    return true;
}

void fill() {
    view.reset(new HubView());
    HubView& v = *view;
    // Every text of the view the file has no use for.
    strcpy(v.linkClient, SECRET);
    v.group = SECRET;
    for (auto& g : v.groups) g = SECRET;
    v.groupCount = 3;
    for (auto& s : v.sessName) s = SECRET;
    v.sessCount = 3;
    strcpy(v.joinName, SECRET);
    strcpy(v.selfName, SECRET);
    strcpy(v.mainName, SECRET);
    strcpy(v.otherName, SECRET);
    for (auto& r : v.rooms) strcpy(r.name, SECRET);
    strcpy(v.callFrom, SECRET);
    strcpy(v.helpName, SECRET);
    static HubWlanView w;
    strcpy(w.names[0], SECRET);
    w.stored = 1;
    v.wlan = &w;
    v.joinAvailable = v.joinKeyed = true;
    v.netId[0] = 0x3c, v.netId[1] = 0x91;
    v.devCount = 2;
    for (uint8_t i = 0; i < 2; i++) {
        HubDev& d = v.dev[i];
        d.mac[0] = 2, d.mac[5] = (uint8_t)(0x10 + i);
        d.n = (uint16_t)(i + 1);
        d.state = HubDev::State::Nearby;
        d.battery = 57;
        d.reported = true;
        d.ident.board = caps::kBoardBuzzerRev2;
    }
    strcpy(v.dev[0].name, "Wal");
    strcpy(v.dev[1].name, SECRET);  // plays anonymously
    v.dev[1].anonymous = true;

    answer.reset(new HubTrace::Answer());
    memset(answer.get(), 0, sizeof(*answer));
    answer->used = true;
    answer->number = 7;
    answer->crash = true;
    strcpy(answer->reason, "LoadProhibited");
    answer->crashPc = 0x42001234;

    crash = {};
    strcpy(crash.when, "2026-12-20 18:30");
    strcpy(crash.fw, "1.2.3");
    strcpy(crash.reason, "StoreProhibited");
    crash.depth = 2;
    crash.bt[0] = 0x40381111, crash.bt[1] = 0x42002222;
    facts = {};
    strcpy(facts.when, "2026-12-22 14:05:00");
    facts.clock = "Uhr-Chip";
    facts.zone = "CET-1CEST";
    strcpy(facts.fw, "1.3.0");
    facts.board = "Hub S3";
    facts.crash = &crash;
}

const char* const kHead = "\xEF\xBB\xBFZeit;Ger\xC3\xA4t;Art;Text;Verloren;Wegwechsel\r\n";

void card(FakeFs& pub, FakeFs& priv) {
    pub.put("/fragen/quiz.json", SECRET);
    pub.put("/gruppen/" SECRET "/fragen/eigene.json", SECRET);
    pub.put("/ergebnisse/" SECRET "/protokoll.csv", SECRET);
    priv.put("/sitzungen/2026-12-21 1900 " SECRET "/protokoll.csv", SECRET);
    for (const char* day : {"17", "18", "19", "20", "21"}) {
        const std::string text =
            std::string(kHead) + "2026-12-" + day + " 10:00:00;Hub;start;Tag" + day + ";;\r\n";
        priv.put(("/technik/2026-12-" + std::string(day) + ".csv").c_str(), text.c_str());
    }
    priv.put("/technik/ohne-datum.csv", "x;Hub;start;Undatiert;;\r\n");
    priv.put("/technik/" SECRET ".txt", SECRET);
}

std::string write(FakeFs& pub, FakeFs& priv, Diag::State want = Diag::State::Done) {
    auto d = std::make_unique<Diag>();
    assert(d->start(&pub, &priv, part) && d->busy() && !d->start(&pub, &priv, part));
    int steps = 0;
    uint8_t pct = 0;
    while (d->step()) {
        assert(++steps < 10000 && d->percent() >= pct && d->percent() < 100);
        pct = d->percent();
    }
    assert(d->state() == want && !d->busy());
    if (want == Diag::State::Done) assert(d->percent() == 100);
    return pub.text(store::kDiagnosis);
}

bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

void content(bool two) {
    FakeFs pub, privPart;
    FakeFs& priv = two ? privPart : pub;
    card(pub, priv);
    const size_t files = pub.nodes.size();
    std::string t = write(pub, priv);
    assert(!has(t, SECRET));
    for (const char* s :
         {"Firmware: 1.3.0", "Board: Hub S3", "StoreProhibited", "0x42002222", "Uhr: Uhr-Chip",
          "Funknetz: 3c91", "Nr. 1 Wal", "Nr. 2 anonym", "02:00:00:00:00:10", "Akku 57 %",
          "Ereignisse von Nr. 7", "LoadProhibited", "0x42001234", "Tag19", "Tag20", "Tag21",
          "Undatiert", "== Ende =="})
        if (!has(t, s)) fprintf(stderr, "missing: %s\n", s), assert(false);
    // The last three days, the oldest first.
    assert(!has(t, "Tag17") && !has(t, "Tag18") && t.find("Tag19") < t.find("Tag21"));
    assert(pub.nodes.size() == files + 1);  // one file, on the part the laptop gets
    if (two) assert(!privPart.exists(store::kDiagnosis));

    // Again: in its place, not behind it.
    assert(write(pub, priv) == t && pub.nodes.size() == files + 1);
}

// What a program wrote beside its marker goes, the number stays.
void markers() {
    auto row = [](const char* in) {
        char r[diag::kLine];
        strcpy(r, in);
        diag::techRow(r);
        return std::string(r);
    };
    assert(row("t;Hub;marke;Marke Nr. 3 vom Programm;;") ==
           "t;Hub;marke;Marke Nr. 3 vom Programm;;");
    assert(row("t;Hub;marke;Marke Nr. 3 vom Programm: " SECRET ";1;2") ==
           "t;Hub;marke;Marke Nr. 3 vom Programm;;");
    assert(row("t;Hub;marke;\"Marke Nr. 3 vom Programm: a; \"\"" SECRET "\"\"\";;") ==
           "t;Hub;marke;Marke Nr. 3 vom Programm;;");
    assert(row("t;Hub;marke;" SECRET ";;").empty());
    assert(row("t;Nr. 1;akku;80 %;;") == "t;Nr. 1;akku;80 %;;");
}

void longDay() {
    FakeFs c;
    std::string text = kHead;
    char line[64];
    int n = 0;
    while (text.size() < 3 * diag::kDayBytes) {
        snprintf(line, sizeof(line), "2026-12-21;Hub;funk;Zeile %06d;;\r\n", n++);
        text += line;
        // A row longer than any the hub writes is left out.
        if (n % 5000 == 0) text += std::string(2000, 'x') + SECRET + "\r\n";
    }
    c.put("/technik/2026-12-21.csv", text.c_str());
    const std::string t = write(c, c);
    assert(!has(t, SECRET) && has(t, "Verloren;Wegwechsel") && has(t, "das Ende"));
    assert(!has(t, "Zeile 000000") && t.size() < diag::kDayBytes + 8000);
    snprintf(line, sizeof(line), "Zeile %06d", n - 1);
    assert(has(t, line));
    // Whole rows only.
    for (size_t at = 0; (at = t.find("Zeile ", at)) != std::string::npos; at++)
        assert(t.compare(at - 20, 20, "026-12-21;Hub;funk;Z", 19) == 0 ||
               t.compare(at - 20, 20, "2026-12-21;Hub;funk;") == 0);
}

void trouble() {
    // No technical log yet: the head alone.
    FakeFs empty;
    assert(has(write(empty, empty), "== Ende =="));
    // A full card leaves no half file.
    FakeFs c;
    card(c, c);
    c.small = true;
    c.room = 800;
    write(c, c, Diag::State::Failed);
    assert(!c.exists(store::kDiagnosis));
    // The card goes on the way.
    auto d = std::make_unique<Diag>();
    c.small = false;
    assert(d->start(&c, &c, part));
    d->step();
    d->stop();
    assert(d->state() == Diag::State::Failed && !d->step());
    assert(!d->start(nullptr, &c, part));
    assert(diag::isDay("2026-12-21.csv") && !diag::isDay("ohne-datum.csv") &&
           !diag::isDay("2026-12-2x.csv"));
}

}  // namespace

int main() {
    fill();
    content(false);
    content(true);
    markers();
    longDay();
    trouble();
    puts("hub_diag_test ok");
}
