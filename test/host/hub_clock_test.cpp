// Host test of the hub round's clock (src/display/HubClock.h, owner,
// 2026-12-21): it closes by itself once everybody has answered, and its time
// can wait for "Zeit starten". Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -Werror -I src test/host/hub_clock_test.cpp -o /tmp/hub_clock_test
//   && /tmp/hub_clock_test
#include <assert.h>
#include <stdio.h>

#include "display/HubClock.h"

using namespace display;

// Members 1..n, the first `done` have answered, their answers numbered seq.
static RoundTally tally(uint16_t n, uint16_t done, uint8_t seq = 1) {
    RoundTally t;
    for (uint16_t i = 1; i <= n; i++) t.add(i, i <= done, i <= done ? seq : 0);
    return t;
}

static void closesOnce() {
    AllAnswered a;
    uint32_t now = 5000;
    // Somebody is missing: nothing runs.
    assert(!a.tick(7, true, true, tally(3, 2), now) && !a.secondsLeft(now));
    // The last answer: 3 s, 2 s, 1 s, zu.
    assert(!a.tick(7, true, true, tally(3, 3), now += 100) && a.secondsLeft(now) == 3);
    assert(!a.tick(7, true, true, tally(3, 3), now += 1000) && a.secondsLeft(now) == 2);
    assert(!a.tick(7, true, true, tally(3, 3), now += 1999) && a.secondsLeft(now) == 1);
    assert(a.tick(7, true, true, tally(3, 3), now += 1));
    // Once: the same round open again stays open.
    assert(!a.tick(7, false, true, tally(3, 3), now += 10));
    for (int i = 0; i < 100; i++)
        assert(!a.tick(7, true, true, tally(3, 3), now += 100) && !a.secondsLeft(now));
    // The next round closes again.
    assert(!a.tick(8, true, true, tally(3, 3), now) && a.secondsLeft(now) == 3);
    assert(a.tick(8, true, true, tally(3, 3), now + 3000));
}

static void changesStartOver() {
    AllAnswered a;
    uint32_t now = 1000;
    assert(!a.tick(1, true, true, tally(4, 4, 1), now));
    // A scale is set step by step: each press starts the 3 s over.
    for (uint8_t s = 2; s < 12; s++) {
        assert(!a.tick(1, true, true, tally(4, 4, s), now += 2000));
        assert(a.secondsLeft(now) == 3);
    }
    // An answer taken back stops it, the new one starts it.
    assert(!a.tick(1, true, true, tally(4, 3), now += 100) && !a.secondsLeft(now));
    assert(!a.tick(1, true, true, tally(4, 4, 12), now += 5000) && a.secondsLeft(now) == 3);
    // Someone joins without an answer.
    assert(!a.tick(1, true, true, tally(5, 4, 12), now += 1000) && !a.secondsLeft(now));
}

static void keptOpen() {
    AllAnswered a;
    assert(!a.tick(1, true, true, tally(2, 2), 0) && a.secondsLeft(0) == 3);
    a.keep();
    assert(!a.secondsLeft(0));
    assert(!a.tick(1, true, true, tally(2, 2, 9), 10000) && !a.secondsLeft(10000));
    // Closed by hand first: opened again it does not close by itself.
    AllAnswered b;
    assert(!b.tick(1, true, true, tally(2, 1), 0));
    assert(!b.tick(1, false, true, tally(2, 1), 10));
    assert(!b.tick(1, true, true, tally(2, 2), 20) && !b.secondsLeft(20));
}

static void notWatched() {
    AllAnswered a;
    // Before "Zeit starten", in the Pause, with nobody there.
    assert(!a.tick(1, true, false, tally(2, 2), 0) && !a.secondsLeft(0));
    assert(!a.tick(1, true, true, tally(0, 0), 9000) && !a.secondsLeft(9000));
    assert(!a.tick(1, true, true, tally(2, 2), 10000) && a.secondsLeft(10000) == 3);
    // A Pause in between: the 3 s run again after it.
    assert(!a.tick(1, true, false, tally(2, 2), 12000) && !a.secondsLeft(12000));
    assert(!a.tick(1, true, true, tally(2, 2), 60000) && a.secondsLeft(60000) == 3);
}

static void overTheWrap() {
    AllAnswered a;
    const uint32_t t = 0xFFFFFFFFu - 1000;
    assert(!a.tick(1, true, true, tally(1, 1), t));
    assert(!a.tick(1, true, true, tally(1, 1), t + 2000) && a.secondsLeft(t + 2000) == 1);
    assert(a.tick(1, true, true, tally(1, 1), t + 3000));
}

static void waitsForReading() {
    // Only with a time, and never in a Schnellrunde: its first press counts.
    assert(RoundWait::waits(true, false, 30) && !RoundWait::waits(false, false, 30));
    assert(!RoundWait::waits(true, false, 0) && !RoundWait::waits(true, true, 30));
    RoundWait w;
    assert(!w.seconds(0) && !w.seconds(5));
    w.begin(5, 30);
    assert(w.seconds(5) == 30 && !w.seconds(6) && !w.seconds(0));
    w.clear();
    assert(!w.seconds(5));
}

int main() {
    closesOnce();
    changesStartOver();
    keptOpen();
    notWatched();
    overTheWrap();
    waitsForReading();
    puts("hub_clock_test ok");
}
