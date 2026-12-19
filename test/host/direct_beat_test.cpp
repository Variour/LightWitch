// Host test: the beat of direct mode, its base and the fill to the middle
// (game/Beat.h, renderColumnCenter in game/GameRender.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/direct_beat_test.cpp -o /tmp/dbt
//   /tmp/dbt
#include <assert.h>
#include <stdio.h>

#include "../../src/game/GameRender.h"

using namespace game;

static LocalEntry entry(uint8_t gen, uint16_t period, uint8_t flags) {
    LocalEntry e{};
    e.number = 1;
    e.beatGen = gen;
    e.flags = flags;
    e.period = period;
    e.perfect = 100;
    e.good = 220;
    e.beatRgb[0] = 0x40;
    e.beatRgb[1] = 0x80;
    e.beatRgb[2] = 0xFF;
    e.beatKeys = 1u << (uint8_t)Key::Buzz;
    e.holdKey = kNoHoldKey;
    return e;
}

static bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

// Without a base the column fills from empty to full over each period.
static void fillUp() {
    Beat b;
    b.apply(entry(1, 1000, kBeatRestart), 0);
    assert(b.on() && !b.center());
    assert(b.fill(0, 24) == 0);
    assert(b.fill(500, 24) == 12 * 256);
    assert(b.fill(999, 24) > 23 * 256);
    // the next period starts empty again
    assert(b.fill(1000, 24) == 0);
}

// The base stays lit: each period fills from it to full.
static void base() {
    Beat b;
    b.apply(entry(1, 1000, kBeatRestart | (uint8_t)(16 << kBeatBaseShift)), 0);
    uint32_t want = 24u * 256u * 16u / kBeatBaseMax;
    assert(b.fill(0, 24) == want);
    assert(b.fill(1000, 24) == want);
    assert(b.fill(500, 24) == want + (24u * 256u - want) / 2);
    // a stronger base with the next gen counts at once, the period stays
    b.apply(entry(2, 1000, (uint8_t)(kBeatBaseMax << kBeatBaseShift)), 1200);
    assert(b.fill(1200, 24) == 24 * 256);
    // the same gen again changes nothing
    b.apply(entry(2, 1000, 0), 1300);
    assert(b.fill(1300, 24) == 24 * 256);
}

// Both ends fill toward the middle; the middle shows white until reached.
static void center() {
    Beat b;
    b.apply(entry(1, 1000, kBeatRestart | kBeatCenter), 0);
    assert(b.center());
    const uint8_t n = kZones.columnCount, half = (uint8_t)((n + 1) / 2);
    const Rgb c{0x40, 0x80, 0xFF}, white = colorRgb(Color::White);
    Rgb px[kLedCount];

    for (Rgb& v : px) v = Rgb{};
    renderColumnCenter(b.fill(0, half), c, px);
    assert(same(px[kZones.columnLed(0, false)], Rgb{}));
    assert(same(px[kZones.columnLed(0, true)], Rgb{}));
    assert(same(px[kZones.columnLed(half - 1, false)], white));
    assert(same(px[kZones.columnLed(half - 1, true)], white));

    for (Rgb& v : px) v = Rgb{};
    renderColumnCenter(b.fill(500, half), c, px);
    for (uint8_t i = 0; i < half / 2; i++) {
        assert(same(px[kZones.columnLed(i, false)], c));
        assert(same(px[kZones.columnLed(i, true)], c));
    }
    assert(same(px[kZones.columnLed(half - 1, false)], white));

    for (Rgb& v : px) v = Rgb{};
    renderColumnCenter((uint16_t)(half * 256), c, px);
    for (uint8_t i = 0; i < n; i++) assert(same(px[kZones.columnLed(i, false)], c));
}

// Rated presses stay the same whatever the fill.
static void rating() {
    Beat b;
    b.apply(entry(1, 1000, kBeatRestart | kBeatCenter | (uint8_t)(8 << kBeatBaseShift)), 0);
    Beat::Press p{};
    assert(b.press(Key::Buzz, 1050, p));
    assert(p.rating == BeatRating::Perfect && p.offset == 50 && p.beat == 1);
    assert(b.press(Key::Buzz, 1900, p));
    assert(p.rating == BeatRating::Perfect && p.offset == -100 && p.beat == 2);
}

int main() {
    fillUp();
    base();
    center();
    rating();
    printf("direct_beat_test: ok\n");
    return 0;
}
