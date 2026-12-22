#pragma once
#include <stdint.h>

namespace display {

// The Fragenstufe of the Zufallsfragen (docs/glossary.md, docs/hub.md "Quiz
// mode"). Kinder and Jugend take only entries marked "kinder" or "jugend"
// (owner, 2026-12-07 and 2026-12-21; an entry may carry both), Normal takes
// everything, Hardcore the difficulty "schwer". The values are stored and
// travel, so a new level goes at the end; the hub lists them by age.
enum class QuizLevel : uint8_t { Kinder = 0, Normal = 1, Hardcore = 2, Jugend = 3 };
static constexpr uint8_t kQuizLevels = 4;
static constexpr QuizLevel kQuizLevelOrder[kQuizLevels] = {QuizLevel::Kinder, QuizLevel::Jugend,
                                                           QuizLevel::Normal, QuizLevel::Hardcore};

// A catalog entry's flags: its difficulty in the low bits, then what it is
// marked for.
static constexpr uint8_t kQuizHardMask = 0x03;  // 0 leicht, 1 mittel, 2 schwer
static constexpr uint8_t kQuizForKinder = 1 << 2;
static constexpr uint8_t kQuizForJugend = 1 << 6;

inline const char* quizLevelName(uint8_t l) {
    static const char* const kName[kQuizLevels] = {"Kinder", "Normal", "Hardcore", "Jugend"};
    return kName[l < kQuizLevels ? l : (uint8_t)QuizLevel::Normal];
}

// Bonus categories stay off for the young (#592).
inline bool quizLevelYoung(uint8_t l) {
    return l == (uint8_t)QuizLevel::Kinder || l == (uint8_t)QuizLevel::Jugend;
}

inline bool quizLevelFits(uint8_t flags, QuizLevel l) {
    switch (l) {
        case QuizLevel::Kinder:
            return flags & kQuizForKinder;
        case QuizLevel::Jugend:
            return flags & kQuizForJugend;
        case QuizLevel::Hardcore:
            return (flags & kQuizHardMask) == 2;
        default:
            return true;
    }
}

}  // namespace display
