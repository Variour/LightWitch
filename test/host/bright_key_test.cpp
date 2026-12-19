// Host test: Helligkeit stellen in a session (owner, 2026-12-17,
// fleet/BrightKey.h, fleet::renderBright).
// - R2 opens it (rev 2), Links + Rechts held kBrightComboMs open it (rev 1);
//   a round that uses a side key keeps R2.
// - Hoch steps up, Runter down through kBrightnessSteps, within the steps.
// - It closes after kBrightIdleMs without a key, with R2, with any other
//   key (which goes on to the round) and when a round opens.
// - The column shows the step; Hoch lights green at the step above, Runter
//   red at the step below.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/bright_key_test.cpp -o /tmp/bkt && /tmp/bkt
#include <assert.h>
#include <stdio.h>

#include "../../src/fleet/BrightKey.h"
#include "../../src/fleet/FleetRender.h"

using fleet::BrightKey;
using game::Key;

namespace {

struct Edge {
    bool taken;
    int8_t step;
};

Edge key(BrightKey& b, Key k, bool pressed, uint32_t now, bool side = false) {
    int8_t step = 0;
    bool taken = b.onKey(k, pressed, side, now, step);
    return {taken, step};
}

void steps() {
    using fleet::brightIndex;
    using fleet::brightStep;
    using fleet::kBrightnessSteps;
    using fleet::kBrightStepCount;
    const uint8_t lowest = kBrightnessSteps[0];
    const uint8_t highest = kBrightnessSteps[kBrightStepCount - 1];
    for (uint8_t i = 0; i < kBrightStepCount; i++) {
        assert(brightIndex(kBrightnessSteps[i]) == i);
        if (i + 1 < kBrightStepCount)
            assert(brightStep(kBrightnessSteps[i], 1) == kBrightnessSteps[i + 1]);
        if (i > 0) assert(brightStep(kBrightnessSteps[i], -1) == kBrightnessSteps[i - 1]);
    }
    // At the ends it stays; the LEDs never go off in a session.
    assert(brightStep(highest, 1) == highest);
    assert(brightStep(lowest, -1) == lowest);
    assert(brightStep(0, -1) == lowest);
    // A level between two steps goes to the next step in that direction.
    const uint8_t mid = (uint8_t)(kBrightnessSteps[3] + 1);
    assert(mid < kBrightnessSteps[4]);
    assert(brightIndex(mid) == 3);
    assert(brightStep(mid, 1) == kBrightnessSteps[4]);
    assert(brightStep(mid, -1) == kBrightnessSteps[3]);
}

// Rev 2: R2 opens it.
void rev2() {
    BrightKey b;
    b.begin(false);
    uint32_t t = 1000;
    assert(!b.open());
    // Up and Down go to the round while it is closed.
    assert(!key(b, Key::Up, true, t).taken);
    assert(!key(b, Key::Up, false, t).taken);

    Edge e = key(b, Key::R2, true, t);
    assert(e.taken && e.step == 0 && b.open());
    assert(key(b, Key::R2, false, t + 50).taken);
    e = key(b, Key::Up, true, t + 100);
    assert(e.taken && e.step == 1);
    assert(key(b, Key::Up, false, t + 150).taken);
    e = key(b, Key::Down, true, t + 200);
    assert(e.taken && e.step == -1);
    assert(key(b, Key::Down, false, t + 250).taken);

    // A step keeps it open for kBrightIdleMs from that step.
    b.tick(t + 200 + fleet::kBrightIdleMs - 1);
    assert(b.open());
    b.tick(t + 200 + fleet::kBrightIdleMs);
    assert(!b.open());

    // R2 closes it again and takes the press.
    t = 10000;
    assert(key(b, Key::R2, true, t).taken && b.open());
    assert(key(b, Key::R2, false, t + 10).taken);
    assert(key(b, Key::R2, true, t + 20).taken && !b.open());
    assert(key(b, Key::R2, false, t + 30).taken);

    // Another key closes it and goes on to the round.
    t = 20000;
    key(b, Key::R2, true, t);
    key(b, Key::R2, false, t + 10);
    assert(b.open());
    assert(!key(b, Key::Left, true, t + 20).taken && !b.open());
    assert(!key(b, Key::Left, false, t + 30).taken);

    // A round that opens closes it.
    t = 30000;
    key(b, Key::R2, true, t);
    assert(b.open());
    b.close();
    assert(!b.open());
    key(b, Key::R2, false, t + 10);

    // A round with a side key (or direct mode) keeps R2.
    t = 40000;
    assert(!key(b, Key::R2, true, t, true).taken && !b.open());
    assert(!key(b, Key::R2, false, t + 10, true).taken);

    // Links + Rechts do nothing on rev 2.
    t = 50000;
    key(b, Key::Left, true, t);
    key(b, Key::Right, true, t);
    b.tick(t + fleet::kBrightComboMs + 10);
    assert(!b.open() && b.hold(t + 100).needMs == 0);

    // Out of the session: closed.
    b.reset();
    key(b, Key::R2, true, 60000);
    assert(b.open());
    b.reset();
    assert(!b.open());
}

// Rev 1: Links + Rechts held kBrightComboMs open it; the keys go on to the
// round as the help key's combination does.
void rev1() {
    BrightKey b;
    b.begin(true);
    uint32_t t = 1000;
    assert(!key(b, Key::R2, true, t).taken && !b.open());
    key(b, Key::R2, false, t);

    assert(!key(b, Key::Left, true, t).taken);
    assert(!key(b, Key::Right, true, t + 100).taken);
    BrightKey::Hold h = b.hold(t + 600);
    assert(h.needMs == fleet::kBrightComboMs && h.heldMs == 500);
    b.tick(t + 100 + fleet::kBrightComboMs - 1);
    assert(!b.open());
    b.tick(t + 100 + fleet::kBrightComboMs);
    assert(b.open() && b.hold(t + 3000).needMs == 0);
    t += 100 + fleet::kBrightComboMs;

    // Letting go of Links and Rechts goes to the round; it stays open.
    assert(!key(b, Key::Left, false, t + 10).taken);
    assert(!key(b, Key::Right, false, t + 20).taken);
    assert(b.open());
    Edge e = key(b, Key::Up, true, t + 30);
    assert(e.taken && e.step == 1);
    key(b, Key::Up, false, t + 40);
    b.tick(t + 30 + fleet::kBrightIdleMs);
    assert(!b.open());

    // Released early: nothing.
    t = 20000;
    key(b, Key::Left, true, t);
    key(b, Key::Right, true, t);
    key(b, Key::Right, false, t + fleet::kBrightComboMs - 10);
    b.tick(t + fleet::kBrightComboMs + 10);
    assert(!b.open() && b.hold(t + fleet::kBrightComboMs + 10).needMs == 0);
    key(b, Key::Left, false, t + fleet::kBrightComboMs + 20);

    // Held on after it opened and closed: it opens once per hold.
    t = 30000;
    key(b, Key::Left, true, t);
    key(b, Key::Right, true, t);
    b.tick(t + fleet::kBrightComboMs);
    assert(b.open());
    b.tick(t + fleet::kBrightComboMs + fleet::kBrightIdleMs);
    assert(!b.open());
    b.tick(t + 3 * fleet::kBrightComboMs + fleet::kBrightIdleMs);
    assert(!b.open());
}

void render() {
    using fleet::kBrightnessSteps;
    using fleet::kBrightStepCount;
    using fleet::RgbFine;
    uint8_t before = 0;
    for (uint8_t i = 0; i < kBrightStepCount; i++) {
        const uint8_t lvl = kBrightnessSteps[i];
        RgbFine px[game::kLedCount];
        fleet::renderBright(lvl, px);
        // The column: white at the level from LED1, one more part per step,
        // full at the top step.
        const uint16_t v = dither::fine(lvl);
        uint8_t lit = 0;
        for (uint8_t n = 0; n < game::kScoreCount; n++) {
            RgbFine c = px[fleet::columnLedFromLed1(n)];
            if (c.r == 0 && c.g == 0 && c.b == 0) break;
            assert(c.r == v && c.g == v && c.b == v);
            lit++;
        }
        for (uint8_t n = lit; n < game::kScoreCount; n++) {
            RgbFine c = px[fleet::columnLedFromLed1(n)];
            assert(c.r == 0 && c.g == 0 && c.b == 0);
        }
        assert(lit >= 1);
        if (i + 1 == kBrightStepCount) assert(lit == game::kScoreCount);
        if (i > 0) assert(lit > before);
        before = lit;

        // Hoch green at the step above, Runter red at the step below.
        RgbFine up = px[game::kLedUp], down = px[game::kLedDown];
        const uint8_t above = fleet::brightStep(lvl, 1), below = fleet::brightStep(lvl, -1);
        const game::Rgb g = game::colorRgb(game::Color::Green),
                        r = game::colorRgb(game::Color::Red);
        assert(up.r == dither::scale(g.r, dither::fine(above)));
        assert(up.g == dither::scale(g.g, dither::fine(above)) && up.g > 0);
        assert(down.r == dither::scale(r.r, dither::fine(below)) && down.r > 0);
        assert(down.g == dither::scale(r.g, dither::fine(below)));
        if (i + 1 < kBrightStepCount) assert(up.g > dither::scale(g.g, v));
        if (i > 0) assert(down.r < dither::scale(r.r, v));
    }
}

}  // namespace

int main() {
    steps();
    rev2();
    rev1();
    render();
    printf("bright_key_test: ok\n");
    return 0;
}
