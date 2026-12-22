// Host test: the keys that start the way to another hub, and its lights
// (src/fleet/MoveKey.h, FleetRender.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/move_key_test.cpp -o /tmp/mkt && /tmp/mkt
#include <stdio.h>

#include <initializer_list>

#include "fleet/FleetRender.h"
#include "fleet/MoveKey.h"

static int fails = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
            ++fails;                                                     \
        }                                                                \
    } while (0)

using fleet::kMoveHoldMs;
using fleet::MoveKey;
using game::Key;

// How often it goes off from now on for ms.
static int run(MoveKey& m, uint32_t& now, uint32_t ms, bool counts = true) {
    int n = 0;
    for (uint32_t t = 0; t < ms; t += 10) n += m.tick(counts, now += 10);
    return n;
}

static void testHold() {
    for (uint32_t now : {1000u, 0u - 3000u}) {
        MoveKey m;
        m.onKey(Key::Buzz, true, true, now);
        CHECK(run(m, now, 8000) == 0 && m.heldMs(now) == 0);
        m.onKey(Key::Enter, true, true, now);
        CHECK(run(m, now, 4900) == 0 && m.heldMs(now) == 4900);
        CHECK(run(m, now, 200) == 1);
        // Once per hold, however long.
        CHECK(run(m, now, 20000) == 0 && m.heldMs(now) == 0);
        m.onKey(Key::Buzz, false, true, now);
        m.onKey(Key::Buzz, true, true, now);
        CHECK(run(m, now, 6000) == 0);  // Mitte never went up
        m.onKey(Key::Buzz, false, true, now);
        m.onKey(Key::Enter, false, true, now);
        m.onKey(Key::Enter, true, true, now);
        m.onKey(Key::Buzz, true, true, now);
        CHECK(run(m, now, 6000) == 1);
    }
}

static void testNot() {
    uint32_t now = 1000;
    MoveKey m;
    // Released early: nothing, and the time starts again.
    m.onKey(Key::Enter, true, true, now);
    m.onKey(Key::Buzz, true, true, now);
    CHECK(run(m, now, 4000) == 0);
    m.onKey(Key::Enter, false, true, now);
    m.onKey(Key::Enter, true, true, now);
    CHECK(run(m, now, 4000) == 0);
    m.onKey(Key::Enter, false, true, now);
    m.onKey(Key::Buzz, false, true, now);
    // Something lies on the buzzer: a third key.
    m.onKey(Key::Left, true, true, now);
    m.onKey(Key::Enter, true, true, now);
    m.onKey(Key::Buzz, true, true, now);
    CHECK(run(m, now, 6000) == 0);
    m.onKey(Key::Left, false, true, now);
    CHECK(run(m, now, 6000) == 0);
    m.onKey(Key::Enter, false, true, now);
    m.onKey(Key::Buzz, false, true, now);
    // Or one that comes in the middle.
    m.onKey(Key::Enter, true, true, now);
    m.onKey(Key::Buzz, true, true, now);
    run(m, now, 3000);
    m.onKey(Key::R1, true, true, now);
    m.onKey(Key::R1, false, true, now);
    CHECK(run(m, now, 6000) == 0);
    m.onKey(Key::Enter, false, true, now);
    m.onKey(Key::Buzz, false, true, now);
    // Down since the start, as after leaving a session with the same keys.
    m.onKey(Key::Enter, true, false, now);
    m.onKey(Key::Buzz, true, false, now);
    CHECK(run(m, now, 6000) == 0);
    m.onKey(Key::Enter, false, true, now);
    m.onKey(Key::Buzz, false, true, now);
    // In a session, and still held when it ends.
    m.onKey(Key::Enter, true, true, now);
    m.onKey(Key::Buzz, true, true, now);
    CHECK(run(m, now, 6000, false) == 0);
    CHECK(run(m, now, 6000) == 0);
}

// A key edge newer than the loop's now is no hold of 49 days.
static void testEdgeAhead() {
    MoveKey m;
    m.onKey(Key::Enter, true, true, 1005);
    m.onKey(Key::Buzz, true, true, 1007);
    CHECK(!m.tick(true, 1000) && m.heldMs(1000) == 1);
}

static int lit(const game::Rgb* px, const uint8_t* at, uint8_t n) {
    int c = 0;
    for (uint8_t i = 0; i < n; i++)
        if (px[at[i]].r || px[at[i]].g || px[at[i]].b) c++;
    return c;
}

static void testLights() {
    const game::LedZones& z = game::kBuzzerboardZones;
    game::Rgb px[game::kLedCount];
    uint8_t col[game::kScoreCount];
    for (uint8_t i = 0; i < game::kScoreCount; i++) col[i] = fleet::columnLedFromLed1(i);
    fleet::MoveView v;
    v.light = fleet::MoveLight::Open;
    v.ofMs = 300000;
    v.leftMs = 300000;
    fleet::renderMove(v, 0, px, 128);
    CHECK(lit(px, col, game::kScoreCount) == game::kScoreCount);
    v.leftMs = 150000;
    fleet::renderMove(v, 0, px, 128);
    CHECK(lit(px, col, game::kScoreCount) == (game::kScoreCount + 1) / 2);
    v.leftMs = 1;
    fleet::renderMove(v, 0, px, 128);
    CHECK(lit(px, col, game::kScoreCount) == 1 && lit(px, z.ring, z.ringCount) == z.ringCount);
    // "No" is two red blinks, whenever it begins.
    v = {};
    v.light = fleet::MoveLight::No;
    int blinks = 0;
    bool was = false;
    for (v.forMs = 0; v.forMs < 1600; v.forMs += 10) {
        fleet::renderMove(v, 12345, px, 128);
        const bool on = lit(px, z.ring, z.ringCount) == z.ringCount;
        CHECK(!on || (px[z.ring[0]].r && !px[z.ring[0]].g && !px[z.ring[0]].b));
        CHECK(lit(px, col, game::kScoreCount) == 0);
        blinks += on && !was;
        was = on;
    }
    CHECK(blinks == 2 && !was);
    v.light = fleet::MoveLight::Check;
    fleet::renderMove(v, 700, px, 128);
    const int head = lit(px, z.ring, z.ringCount);
    CHECK(head > 0 && head < z.ringCount && lit(px, col, game::kScoreCount) == 0);
}

int main() {
    testHold();
    testNot();
    testEdgeAhead();
    testLights();
    if (fails) printf("%d failed\n", fails);
    return fails ? 1 : 0;
}
