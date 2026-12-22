#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "HubRounds.h"

namespace display {

// A round that is over in words and marks, for Gespielte Runden on the hub's
// screen (#589). Pure: no names of devices, those come from the caller.

// The round as a step of the flow, for its Symbol: its own, or from a saved
// session the one its kind and its answers make.
inline uint8_t pastStep(const PastRound& p) {
    if (p.step != PastRound::kNoStep) return p.step;
    if (p.catalog) return kHubPlanRandom;
    const uint8_t n = game::maskCount(p.keys);
    const HubPreset answers = n <= 2   ? HubPreset::YesNo
                              : n == 3 ? HubPreset::Choice3
                                       : HubPreset::Choice4;
    switch (p.type) {
        case game::RoundType::Race:
            return (uint8_t)(p.raise ? HubPreset::Raise : HubPreset::Race);
        case game::RoundType::Scale:
            return (uint8_t)HubPreset::Scale;
        case game::RoundType::Votes:
            return (uint8_t)((uint8_t)answers | kHubVotes);
        case game::RoundType::Choice:
            return (uint8_t)((uint8_t)answers | (p.rights ? kHubQuiz : 0));
        default:
            return PastRound::kNoStep;
    }
}

// What was played: "Quizfrage", "Skala 1 bis 10". A saved session does not
// say whether a Frage without a right answer was meant to have one.
inline void pastKind(const PastRound& p, char* out, size_t cap) {
    const char* s = "Runde";
    switch (p.type) {
        case game::RoundType::Race:
            s = p.raise ? "Melden" : "Schnellrunde";
            break;
        case game::RoundType::Scale:
            snprintf(out, cap, "Skala %u bis %u", p.min, p.max);
            return;
        case game::RoundType::Votes:
            s = "Stimmen verteilen";
            break;
        case game::RoundType::Letgo:
            s = "Loslassen";
            break;
        case game::RoundType::Choice:
            s = p.catalog  ? "Zufallsfrage"
                : p.rights ? "Quizfrage"
                : !p.round ? "Frage"
                : p.ask    ? "Quizfrage"
                           : "Abstimmung";
            break;
        default:
            if (p.feedback) s = "Feedback";
            break;
    }
    snprintf(out, cap, "%s", s);
}

// How it went with rights as its right answers: "6 von 9 richtig",
// "Ø 6,4 bei 8 Antworten", "8 Antworten". A Schnellrunde has its winner
// instead (pastWinner), a saved one its text; Feedback its counts.
inline void pastResult(const PastRound& p, uint8_t rights, char* out, size_t cap) {
    if (p.type == game::RoundType::Choice && rights) {
        PastRound r = p;
        r.rights = rights;
        snprintf(out, cap, "%u von %u richtig", r.rightCount(), p.of);
        return;
    }
    if (p.feedback) {
        snprintf(out, cap, "%s", p.text);
        return;
    }
    char answers[24];
    const char* one = p.raise ? "1 Meldung" : "1 Antwort";
    if (p.answered == 1)
        snprintf(answers, sizeof(answers), "%s", one);
    else
        snprintf(answers, sizeof(answers), "%u %s", p.answered,
                 p.raise ? "Meldungen" : "Antworten");
    uint32_t n = 0, sum = 0;
    if (p.type == game::RoundType::Scale)
        for (uint8_t v = 0; v <= HubView::kMaxValue; v++) {
            n += p.counts[v];
            sum += (uint32_t)p.counts[v] * v;
        }
    if (n) {
        const uint32_t tenth = (sum * 10 + n / 2) / n;
        snprintf(out, cap, "Ø %lu,%lu bei %s", (unsigned long)(tenth / 10),
                 (unsigned long)(tenth % 10), answers);
    } else {
        snprintf(out, cap, "%s", answers);
    }
}

// The player rated right in a Schnellrunde, 0 = none.
inline uint16_t pastWinner(const PastRound& p) {
    for (uint8_t i = 0; i < p.orderCount; i++)
        if (p.verdict[i] == (uint8_t)Verdict::Right) return p.order[i];
    return 0;
}

// Whether every arrival was rated wrong.
inline bool pastNobody(const PastRound& p) {
    bool wrong = p.orderCount != 0;
    for (uint8_t i = 0; i < p.orderCount; i++) wrong &= p.verdict[i] == (uint8_t)Verdict::Wrong;
    return wrong;
}

}  // namespace display
