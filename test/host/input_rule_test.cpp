// Host test: the choice answers sit on one key order (game::kAnswerKeys,
// src/game/InputRule.h): up 1, right 2, down 3, left 4, enter 5; a move
// round takes the same values and buzz 6.
#include <assert.h>
#include <stdio.h>

#include "../../src/game/InputRule.h"

using namespace game;

int main() {
    const uint16_t all = 0x3FF;
    InputRule c = presetRule(RoundType::Choice, all, 0, 0, false);
    for (uint8_t i = 0; i < 4; i++) assert(c.valueOf(kAnswerKeys[i]) == i + 1);
    assert(c.valueOf(Key::Up) == 1 && c.valueOf(Key::Right) == 2);
    assert(c.valueOf(Key::Down) == 3 && c.valueOf(Key::Left) == 4);
    assert(c.valueOf(Key::Enter) == 5);
    assert(c.valueOf(Key::Buzz) == 0);

    InputRule m = presetRule(RoundType::Move, all, 0, 0, false);
    for (uint8_t i = 0; i < 4; i++) assert(m.valueOf(kAnswerKeys[i]) == i + 1);
    assert(m.valueOf(Key::Enter) == 5);
    assert(m.valueOf(Key::Buzz) == 6);

    // Only the keys of the mask keep their value.
    uint16_t dirs = (1u << (uint8_t)Key::Up) | (1u << (uint8_t)Key::Left);
    InputRule d = presetRule(RoundType::Choice, dirs, 0, 0, false);
    assert(d.valueOf(Key::Up) == 1 && d.valueOf(Key::Left) == 4);
    assert(d.valueOf(Key::Right) == 0 && d.valueOf(Key::Enter) == 0);

    puts("input_rule_test: ok");
    return 0;
}
