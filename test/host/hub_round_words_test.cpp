// Host test: a round that is over in words (src/display/HubRoundWords.h), for
// Gespielte Runden and the sheet of a past round on the hub (#589).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_round_words_test.cpp -o /tmp/hrwt &&
//   /tmp/hrwt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/display/HubRoundWords.h"

using namespace display;
using game::RoundType;

namespace {

char out[48];

const char* kind(const PastRound& p) {
    pastKind(p, out, sizeof(out));
    return out;
}

const char* result(const PastRound& p, uint8_t rights = 0) {
    pastResult(p, rights, out, sizeof(out));
    return out;
}

PastRound choice(uint8_t keys) {
    PastRound p{};
    p.round = 5;
    p.type = RoundType::Choice;
    p.step = PastRound::kNoStep;
    p.keys = keys;
    p.of = 9;
    p.answered = 8;
    p.counts[1] = 5;
    p.counts[2] = 2;
    p.counts[3] = 1;
    return p;
}

}  // namespace

int main() {
    // The Feedback-Buzzers' counts from the log.
    PastRound f = {};
    f.step = PastRound::kNoStep;
    f.feedback = true;
    snprintf(f.text, sizeof(f.text), "Rot 2 | Gelb 1 | Grün 11");
    assert(strcmp(kind(f), "Feedback") == 0);
    assert(strcmp(result(f), "Rot 2 | Gelb 1 | Grün 11") == 0);
    PastRound p = choice(0x07);
    assert(strcmp(kind(p), "Abstimmung") == 0);
    assert(strcmp(result(p), "8 Antworten") == 0);
    assert(pastStep(p) == (uint8_t)HubPreset::Choice3);
    // The result counts along with the answers tapped as right.
    assert(strcmp(result(p, 0x01), "5 von 9 richtig") == 0);
    assert(strcmp(result(p, 0x05), "6 von 9 richtig") == 0);
    p.rights = 0x01;
    assert(strcmp(kind(p), "Quizfrage") == 0);
    assert(pastStep(p) == ((uint8_t)HubPreset::Choice3 | kHubQuiz));
    // A Quizfrage whose Auflösung was taken back stays one.
    p.rights = 0;
    p.ask = true;
    assert(strcmp(kind(p), "Quizfrage") == 0);
    // A saved session does not say what a Frage without a right answer was.
    p.round = 0;
    p.ask = false;
    assert(strcmp(kind(p), "Frage") == 0);
    p.catalog = true;
    assert(strcmp(kind(p), "Zufallsfrage") == 0);
    assert(pastStep(p) == kHubPlanRandom);
    p.step = (uint8_t)HubPreset::YesNo;
    assert(pastStep(p) == (uint8_t)HubPreset::YesNo);

    PastRound s{};
    s.round = 6;
    s.type = RoundType::Scale;
    s.step = PastRound::kNoStep;
    s.min = 0;
    s.max = 10;
    s.answered = 4;
    s.counts[0] = 1;
    s.counts[7] = 1;
    s.counts[9] = 2;
    assert(strcmp(kind(s), "Skala 0 bis 10") == 0);
    assert(strcmp(result(s), "Ø 6,3 bei 4 Antworten") == 0);
    s.answered = 1;
    memset(s.counts, 0, sizeof(s.counts));
    assert(strcmp(result(s), "1 Antwort") == 0);

    PastRound r{};
    r.round = 7;
    r.type = RoundType::Race;
    r.order[0] = 3;
    r.order[1] = 7;
    r.orderCount = 2;
    assert(strcmp(kind(r), "Schnellrunde") == 0 && !pastWinner(r) && !pastNobody(r));
    r.verdict[0] = (uint8_t)Verdict::Wrong;
    assert(!pastNobody(r));
    r.verdict[1] = (uint8_t)Verdict::Right;
    assert(pastWinner(r) == 7 && !pastNobody(r));
    r.verdict[1] = (uint8_t)Verdict::Wrong;
    assert(!pastWinner(r) && pastNobody(r));
    r.raise = true;
    r.answered = 1;
    assert(strcmp(kind(r), "Melden") == 0 && strcmp(result(r), "1 Meldung") == 0);

    puts("hub_round_words_test: ok");
    return 0;
}
