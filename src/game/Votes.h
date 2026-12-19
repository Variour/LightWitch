#pragma once
#include <stdint.h>

#include "GameTypes.h"
#include "InputRule.h"

// Stimmen verteilen (owner, 2026-12-19): the votes of one player on the
// answers up, right, down and left (kAnswerKeys order) travel as one byte,
// where a choice round carries the answer (QuizReport.value, QuizState echo).
// The byte is the spread's place in the list of all spreads with at most
// kVotesMax votes, counted in the order of four nested loops over up, right,
// down and left, each from 0. Place 0, no vote, goes as kNoValue. With
// kVotesMax 6 there are 210 places. Plain C++, builds on the host.
namespace game {
namespace votes {

static constexpr uint8_t kAnswers = 4;
static constexpr uint8_t kMin = 2;  // votes per player a round gives
static constexpr uint8_t kMax = 6;
static constexpr uint8_t kStandard = 3;

// The byte of spread c (votes per answer); kNoValue for no vote or a spread
// of more than kMax votes.
inline uint8_t encode(const uint8_t c[kAnswers]) {
    uint16_t place = 0;
    for (uint8_t a = 0; a <= kMax; a++)
        for (uint8_t b = 0; a + b <= kMax; b++)
            for (uint8_t d = 0; a + b + d <= kMax; d++)
                for (uint8_t e = 0; a + b + d + e <= kMax; e++, place++)
                    if (a == c[0] && b == c[1] && d == c[2] && e == c[3])
                        return place == 0 ? kNoValue : (uint8_t)place;
    return kNoValue;
}

// The spread of byte v into c; false (c all 0) for kNoValue and for a byte
// past the last place.
inline bool decode(uint8_t v, uint8_t c[kAnswers]) {
    for (uint8_t i = 0; i < kAnswers; i++) c[i] = 0;
    if (v == kNoValue || v == 0) return false;
    uint16_t place = 0;
    for (uint8_t a = 0; a <= kMax; a++)
        for (uint8_t b = 0; a + b <= kMax; b++)
            for (uint8_t d = 0; a + b + d <= kMax; d++)
                for (uint8_t e = 0; a + b + d + e <= kMax; e++, place++)
                    if (place == v) {
                        c[0] = a;
                        c[1] = b;
                        c[2] = d;
                        c[3] = e;
                        return true;
                    }
    return false;
}

// The votes in byte v, 0 for kNoValue and an unknown byte.
inline uint8_t total(uint8_t v) {
    uint8_t c[kAnswers];
    if (!decode(v, c)) return 0;
    return (uint8_t)(c[0] + c[1] + c[2] + c[3]);
}

// A byte a round of max votes on the answer keys keyMask (QuizState) takes:
// no vote, or at most max votes, none on a key the round does not free.
inline bool valid(uint8_t v, uint8_t max, uint16_t keyMask) {
    if (v == kNoValue) return true;
    uint8_t c[kAnswers];
    if (!decode(v, c)) return false;
    uint8_t sum = 0;
    for (uint8_t i = 0; i < kAnswers; i++) {
        if (c[i] && !(keyMask & (1u << (uint8_t)kAnswerKeys[i]))) return false;
        sum = (uint8_t)(sum + c[i]);
    }
    return sum <= max;
}

}  // namespace votes
}  // namespace game
