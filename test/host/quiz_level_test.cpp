// Host test of the Fragenstufe (src/display/QuizLevel.h, owner, 2026-12-21:
// Jugend for 12 to 16 years). Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -Werror -I src test/host/quiz_level_test.cpp -o
//   /tmp/quiz_level_test && /tmp/quiz_level_test
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "display/QuizLevel.h"

using namespace display;

int main() {
    // Stored and travelling values: 0 to 2 as before, Jugend behind them.
    assert((uint8_t)QuizLevel::Kinder == 0 && (uint8_t)QuizLevel::Normal == 1);
    assert((uint8_t)QuizLevel::Hardcore == 2 && (uint8_t)QuizLevel::Jugend == 3);
    // The hub lists them by age, each once.
    const char* const kOrder[] = {"Kinder", "Jugend", "Normal", "Hardcore"};
    uint8_t seen = 0;
    for (uint8_t i = 0; i < kQuizLevels; i++) {
        assert(!strcmp(quizLevelName((uint8_t)kQuizLevelOrder[i]), kOrder[i]));
        seen |= (uint8_t)(1u << (uint8_t)kQuizLevelOrder[i]);
    }
    assert(seen == 0x0F);
    // A level this firmware does not know reads as Normal.
    assert(!strcmp(quizLevelName(9), "Normal"));

    // Bonus stays off for the young.
    assert(quizLevelYoung(0) && quizLevelYoung(3) && !quizLevelYoung(1) && !quizLevelYoung(2));

    struct {
        uint8_t flags;
        bool kinder, jugend, normal, hardcore;
    } const kCase[] = {
        {0, false, false, true, false},                  // leicht, for nobody in particular
        {2, false, false, true, true},                   // schwer
        {kQuizForKinder, true, false, true, false},      // an older catalog knows only this
        {1 | kQuizForJugend, false, true, true, false},  //
        {2 | kQuizForJugend, false, true, true, true},   //
        {kQuizForKinder | kQuizForJugend, true, true, true, false},  // both marks
    };
    for (const auto& c : kCase) {
        assert(quizLevelFits(c.flags, QuizLevel::Kinder) == c.kinder);
        assert(quizLevelFits(c.flags, QuizLevel::Jugend) == c.jugend);
        assert(quizLevelFits(c.flags, QuizLevel::Normal) == c.normal);
        assert(quizLevelFits(c.flags, QuizLevel::Hardcore) == c.hardcore);
    }
    puts("quiz_level_test ok");
}
