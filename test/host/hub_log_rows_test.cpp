// Host test: protokoll.csv read back and corrected (#589;
// src/display/HubLogRows.h): the rounds of a session from its rows, the last
// row of a round counts, and the row a correction appends. Placeholder texts
// only.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_log_rows_test.cpp -o /tmp/hlr && /tmp/hlr
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../../src/display/HubLogRows.h"

using display::LogCol;
using display::LogFix;
using display::LogRow;
using display::PastRound;
using display::Verdict;
using game::RoundType;

namespace {

const char* const kHead =
    "\xEF\xBB\xBFUhrzeit;Minute;Runde;Art;Anonym;Anwesend;Abgegeben;Ergebnis;Richtig;"
    "Richtig (Anzahl);Katalog-ID;Kategorie;Frage;Antworten;Lösung;Eintrag;Geändert;Vorher;Quelle";
const char* const kChoice =
    "14:03:10;1:05;3;Auswahl (4);;9;8;Hoch 5 | Rechts 2 | Runter 1 | Links 0;Hoch;5;;;;;;Runde;;;"
    "hub";
const char* const kCatalog =
    "14:05:00;2:55;4;Auswahl (3);ja;9;9;Hoch 5 | Rechts 3 | Runter 1;Rechts: Zwei;3;x-1;Kat;"
    "\"Frage; mit \"\"Zeichen\"\"\";Hoch: Eins | noch eins | Rechts: Zwei | Runter: Drei;Loes;"
    "Runde;;;hub";

PastRound read(const std::vector<std::string>& rows) {
    PastRound p = {};
    for (const std::string& s : rows) {
        std::vector<char> line(s.begin(), s.end());
        line.push_back(0);
        LogRow row;
        assert(row.parse(line.data()));
        display::roundFromRow(row, p);
    }
    return p;
}

// The row a correction of `last` appends, "" = none.
std::string fix(const std::string& last, LogFix::What what, uint8_t rights = 0,
                const char* result = "") {
    std::vector<char> line(last.begin(), last.end());
    line.push_back(0);
    LogRow row;
    assert(row.parse(line.data()));
    char tmp[200], out[1200];
    const size_t n = display::logFixRow(row, LogFix{what, rights, result, "14:20:00", "hub"}, tmp,
                                        sizeof(tmp), out, sizeof(out));
    if (!n) return "";
    assert(n == strlen(out) && n > 2 && out[n - 2] == '\r' && out[n - 1] == '\n');
    return std::string(out, n - 2);
}

void parses() {
    LogRow row;
    std::vector<char> h(kHead, kHead + strlen(kHead) + 1);
    assert(!row.parse(h.data()));
    char empty[1] = "";
    assert(!row.parse(empty));
    char other[] = "gespielt;1;2";
    assert(!row.parse(other));

    PastRound p = read({kChoice});
    assert(p.no == 3 && p.type == RoundType::Choice && p.ask && p.keys == 0x0F);
    assert(p.of == 9 && p.answered == 8 && p.counts[1] == 5 && p.counts[4] == 0);
    assert(p.rights == 1 && p.rightCount() == 5 && !p.fixed && !p.struck && !p.anonymous);
    p = read({kCatalog});
    assert(p.catalog && p.anonymous && p.keys == 0x07 && p.rights == 2);
    assert(strcmp(p.text, "Frage; mit \"Zeichen\"") == 0);

    p = read({"14:06:00;3:55;5;Ja / Nein;;9;9;Hoch 5 | Runter 4;;;;;;;;Runde;;;hub"});
    assert(p.keys == 0x05 && !p.rights && p.type == RoundType::Choice);
    p = read({"14:06:00;3:55;6;Skala 1-10;;9;3;Ø 6,3 (4: 1 | 5: 1 | 10: 1);;;;;;;;Runde;;;hub"});
    assert(p.type == RoundType::Scale && p.min == 1 && p.max == 10);
    assert(p.counts[4] == 1 && p.counts[5] == 1 && p.counts[10] == 1);
    p =
        read({"14:06:00;3:55;7;Schnellrunde;;9;3;Wal (3) falsch, Unke (2) richtig;;;;;;;;Runde;;;"
              "hub"});
    assert(p.race() && strcmp(p.text, "Wal (3) falsch, Unke (2) richtig") == 0);
    p =
        read({"14:06:00;3:55;8;Abstimmung (3), 3 Stimmen;;9;9;Hoch 12 | Rechts 9 | Runter 3 (24 "
              "von 27 Stimmen);;;;;;;;Runde;;;hub"});
    assert(p.type == RoundType::Votes && p.counts[1] == 12 && p.counts[3] == 3 && !p.ask);
    p = read({"14:06:00;3:55;9;Melden;;9;0;2 Meldungen;;;;;;;;Runde;;;hub"});
    assert(p.raise && !p.race());
    // A log from before the columns of #589.
    p =
        read({"14:06:00;3:55;10;Auswahl (4);;9;8;Hoch 5 | Rechts 2 | Runter 1 | Links 0;Hoch+Links;"
              "5;;;;;"});
    assert(p.rights == 0x09 && !p.fixed);
    puts("parses ok");
}

void corrects() {
    // Another right answer: its count from the sums, the old one in Vorher.
    std::string a = fix(kChoice, LogFix::What::Right, 1u << 1);
    assert(a ==
           "14:03:10;1:05;3;Auswahl (4);;9;8;Hoch 5 | Rechts 2 | Runter 1 | Links 0;Rechts;2;;;;;;"
           "Korrektur;14:20:00;Hoch;hub");
    PastRound p = read({kChoice, a});
    assert(p.fixed && p.rights == 2 && p.rightCount() == 2);
    // Several, then none.
    std::string b = fix(a, LogFix::What::Right, 0x05);
    assert(b.find(";Hoch+Runter;6;") != std::string::npos);
    std::string c = fix(b, LogFix::What::Right, 0);
    assert(c.find("Links 0;;;;;;;;Korrektur;14:20:00;Hoch+Runter;hub") != std::string::npos);
    assert(fix(c, LogFix::What::Right, 1).find(";keine;hub") != std::string::npos);
    assert(fix(kChoice, LogFix::What::Right, 1).empty());        // as it is
    assert(fix(kChoice, LogFix::What::Right, 1u << 4).empty());  // no such answer

    // A catalog question names the answer; the other texts stay as they were.
    std::string q = fix(kCatalog, LogFix::What::Right, 1);
    assert(q.find(";Hoch: Eins | noch eins;5;x-1;Kat;\"Frage; mit \"\"Zeichen\"\"\";") !=
           std::string::npos);
    assert(q.find(";Korrektur;14:20:00;Rechts: Zwei;hub") != std::string::npos);
    assert(read({kCatalog, q}).rights == 1);
    q = fix(kCatalog, LogFix::What::Right, 1u << 2);
    assert(q.find(";Runter: Drei;1;") != std::string::npos);

    // Streichen and back: the row keeps its values, the round counts nowhere.
    std::string s = fix(kChoice, LogFix::What::Strike);
    assert(s.find(";Hoch;5;;;;;;Gestrichen;14:20:00;;hub") != std::string::npos);
    p = read({kChoice, s});
    assert(p.struck && !p.fixed && p.rights == 1);
    assert(fix(s, LogFix::What::Strike).empty() && fix(s, LogFix::What::Right, 2).empty());
    std::string u = fix(s, LogFix::What::Unstrike);
    assert(u.find("Streichen zurückgenommen;14:20:00;;hub") != std::string::npos);
    p = read({kChoice, s, u});
    assert(!p.struck && !p.fixed && p.rights == 1);
    assert(fix(kChoice, LogFix::What::Unstrike).empty());
    // Corrected before: stays marked through a Streichen.
    p = read({kChoice, a, fix(a, LogFix::What::Strike)});
    assert(p.struck && p.fixed && p.rights == 2);

    // Other verdicts.
    const char* race =
        "14:06:00;3:55;7;Schnellrunde;;9;3;Wal (3) falsch, Unke (2) richtig;;;;;;;;Runde;;;hub";
    std::string r = fix(race, LogFix::What::Result, 0, "Wal (3) richtig");
    assert(r ==
           "14:06:00;3:55;7;Schnellrunde;;9;3;Wal (3) richtig;;;;;;;;Korrektur;14:20:00;"
           "Wal (3) falsch, Unke (2) richtig;hub");
    assert(fix(race, LogFix::What::Right, 1).empty());

    // A row from before #589 gets the new columns.
    std::string o = fix("14:06:00;3:55;10;Ja / Nein;;9;8;Hoch 5 | Runter 3;Hoch;5;;;;;",
                        LogFix::What::Right, 4);
    assert(o ==
           "14:06:00;3:55;10;Ja / Nein;;9;8;Hoch 5 | Runter 3;Runter;3;;;;;;Korrektur;"
           "14:20:00;Hoch;hub");
    puts("corrects ok");
}

void fields() {
    char line[32];
    size_t at = display::logField(line, sizeof(line), 0, "a;b", false);
    at = display::logField(line, sizeof(line), at, "c", true);
    assert(at == strlen(line) && strcmp(line, "\"a;b\";c\r\n") == 0);
    // Too long a text is cut, the line stays whole.
    char small[16];
    at = display::logField(small, sizeof(small), 0, "abcdefghijklmnopqrstuvwxyz", true);
    assert(at < sizeof(small) && small[at] == 0 && small[at - 1] == '\n');
    puts("fields ok");
}

// A round's texts in full, for its result at the hub.
void details() {
    std::vector<char> line(kCatalog, kCatalog + strlen(kCatalog) + 1);
    LogRow row;
    assert(row.parse(line.data()));
    display::RoundDetail d = {};
    display::detailFromRow(row, d);
    assert(strcmp(d.question, "Frage; mit \"Zeichen\"") == 0);
    assert(strcmp(d.result, "Hoch 5 | Rechts 3 | Runter 1") == 0);
    // The separator inside a text stays in it.
    assert(strcmp(d.answer[0], "Eins | noch eins") == 0 && strcmp(d.answer[1], "Zwei") == 0);
    assert(strcmp(d.answer[2], "Drei") == 0 && !d.answer[3][0] && !d.answer[4][0]);

    // A round of the hub's own has none; a long text ends on a whole letter.
    line.assign(kChoice, kChoice + strlen(kChoice) + 1);
    assert(row.parse(line.data()));
    display::detailFromRow(row, d);
    assert(!d.question[0] && !d.answer[0][0]);
    std::string text = "Hoch: ";
    for (int i = 0; i < 60; i++) text += "\xC3\xA4";
    row.set(LogCol::Answers, text.c_str());
    display::detailFromRow(row, d);
    const size_t n = strlen(d.answer[0]);
    assert(n == 82 && (uint8_t)d.answer[0][n - 1] == 0xA4);
    puts("details ok");
}

}  // namespace

// The Feedback-Buzzers' counts as a row of their own.
void feedback() {
    char line[600];
    const uint16_t counts[3] = {2, 1, 11};
    size_t n = display::feedbackRow(line, sizeof(line), "16:20:00", 7500, counts, 7);
    assert(n == strlen(line));
    assert(strcmp(line,
                  "16:20:00;125:00;1;Feedback;ja;;14;Rot 2 | Gelb 1 | Grün 11;;;;;;;;Runde;;;"
                  "hub\r\n") == 0);
    PastRound p = read({std::string(line, n - 2)});
    assert(p.feedback && p.type == RoundType::Idle && p.answered == 14 && p.anonymous);
    assert(strcmp(p.text, "Rot 2 | Gelb 1 | Grün 11") == 0);
    // Two buzzers: the colour that was not there is not in it.
    display::feedbackRow(line, sizeof(line), "", 0, counts, 5);
    assert(strcmp(line, ";0:00;1;Feedback;ja;;13;Rot 2 | Grün 11;;;;;;;;Runde;;;hub\r\n") == 0);
    // It can be struck, its counts stay as they are.
    assert(!fix(std::string(line, strlen(line) - 2), LogFix::What::Strike).empty());
    puts("feedback ok");
}

int main() {
    parses();
    feedback();
    details();
    corrects();
    fields();
    puts("ok");
    return 0;
}
