// Host test: a movement for the dimmed mode lasts fleet::kMotionHoldMs
// (fleet/Motion.h); knocks and typing at the table leave the dimmed mode.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/motion_test.cpp -o /tmp/mt
//   /tmp/mt
#include "../../src/fleet/Motion.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

using fleet::MotionDetect;

static constexpr uint32_t kPollMs = 100;  // game::kLagePollMs

static const float kFlat[3] = {0.0f, 0.0f, 1.0f};

// Feeds one reading; returns 1 for a movement.
static int feed(MotionDetect& m, float x, float y, float z, uint32_t now) {
    float g[3] = {x, y, z};
    return m.feed(g, now) ? 1 : 0;
}

// The device lying flat for n readings from t on; movements seen.
static int rest(MotionDetect& m, uint32_t& t, int n) {
    int moves = 0;
    for (int i = 0; i < n; i++, t += kPollMs) {
        // The sensor's noise at 26 Hz: well under 1 mg.
        float jitter = ((i * 7) % 5 - 2) * 0.0004f;
        moves += feed(m, kFlat[0] + jitter, kFlat[1] - jitter, kFlat[2] + jitter, t);
    }
    return moves;
}

static MotionDetect settled(uint32_t& t) {
    MotionDetect m;
    assert(rest(m, t, 5) == 0);
    return m;
}

static void testRestStaysStill() {
    uint32_t t = 0;
    MotionDetect m = settled(t);
    assert(rest(m, t, 6000) == 0);  // 10 min
}

static void testFirstReadingNeedsGravity() {
    MotionDetect m;
    uint32_t t = 0;
    // No sample yet: zeros are no reference.
    for (int i = 0; i < 5; i++, t += kPollMs) assert(feed(m, 0, 0, 0, t) == 0);
    // The first reading with gravity is the reference.
    assert(rest(m, t, 10) == 0);
}

static void testKnockIsNoMovement() {
    uint32_t t = 0;
    MotionDetect m = settled(t);
    // One reading of a hard knock, then rest.
    assert(feed(m, 0.05f, 0.30f, 1.60f, t) == 0);
    t += kPollMs;
    assert(rest(m, t, 50) == 0);
    // A knock over two readings.
    assert(feed(m, 0.20f, -0.10f, 0.60f, t) == 0);
    t += kPollMs;
    assert(feed(m, -0.15f, 0.10f, 1.40f, t) == 0);
    t += kPollMs;
    assert(rest(m, t, 50) == 0);
}

static void testTypingIsNoMovement() {
    uint32_t t = 0;
    MotionDetect m = settled(t);
    // Keystrokes on every second reading for a minute, 0.2 g each.
    int moves = 0;
    for (int i = 0; i < 600; i++, t += kPollMs) {
        bool stroke = i % 2 == 0;
        moves += feed(m, 0.0f, stroke ? 0.12f : 0.0f, stroke ? 1.16f : 1.0f, t);
    }
    assert(moves == 0);
    // Three strokes in a row, then a still reading.
    for (int i = 0; i < 3; i++, t += kPollMs) assert(feed(m, 0.0f, 0.0f, 1.20f, t) == 0);
    assert(rest(m, t, 20) == 0);
}

static void testTiltIsOneMovement() {
    uint32_t t = 0;
    MotionDetect m = settled(t);
    // Tilted by 20 degrees and held: the fourth reading (300 ms) counts.
    float a = 20.0f * 3.14159265f / 180.0f;
    float y = sinf(a), z = cosf(a);
    int moves = 0;
    uint32_t at = 0;
    for (int i = 0; i < 4; i++, t += kPollMs) {
        if (feed(m, 0.0f, y, z, t)) {
            moves++;
            at = i;
        }
    }
    assert(moves == 1 && at == 3);
    // Held there: no further movement.
    for (int i = 0; i < 100; i++, t += kPollMs) assert(feed(m, 0.0f, y, z, t) == 0);
}

static void testLiftAndPutBack() {
    uint32_t t = 0;
    MotionDetect m = settled(t);
    // Lifted and held for a second: one movement after 300 ms.
    int moves = 0;
    for (int i = 0; i < 10; i++, t += kPollMs) moves += feed(m, 0.0f, 0.25f, 0.95f, t);
    assert(moves == 1);
    // Put back flat: back at the old place counts as a movement once.
    assert(rest(m, t, 50) == 1);
}

static void testHoldIsMeasuredInTime() {
    uint32_t t = 0;
    MotionDetect m = settled(t);
    // Readings at uneven times: the one 300 ms after the first counts.
    assert(feed(m, 0.0f, 0.3f, 0.95f, t) == 0);
    assert(feed(m, 0.0f, 0.3f, 0.95f, t + 150) == 0);
    assert(feed(m, 0.0f, 0.3f, 0.95f, t + 299) == 0);
    assert(feed(m, 0.0f, 0.3f, 0.95f, t + 300) == 1);
}

static void testSlowDriftStaysStill() {
    uint32_t t = 0;
    MotionDetect m = settled(t);
    // A drift of 90 mg over an hour stays under kMotionMg.
    int moves = 0;
    for (int i = 0; i < 36000; i++, t += kPollMs)
        moves += feed(m, 0.09f * i / 36000, 0.0f, 1.0f, t);
    assert(moves == 0);
}

static void testResetTakesANewReference() {
    uint32_t t = 0;
    MotionDetect m = settled(t);
    m.reset();
    // On its side after the reset: the new reference, no movement.
    for (int i = 0; i < 20; i++, t += kPollMs) assert(feed(m, 1.0f, 0.0f, 0.0f, t) == 0);
}

static void testMillisWrap() {
    // The movement starts 150 ms before millis() wraps.
    uint32_t t = 0xFFFFFFFFu - 650;
    MotionDetect m = settled(t);
    int moves = 0;
    for (int i = 0; i < 4; i++, t += kPollMs) moves += feed(m, 0.0f, 0.3f, 0.95f, t);
    assert(moves == 1);
}

int main() {
    static_assert(fleet::kMotionHoldMs == 3 * kPollMs, "the tests count readings 100 ms apart");
    testRestStaysStill();
    testFirstReadingNeedsGravity();
    testKnockIsNoMovement();
    testTypingIsNoMovement();
    testTiltIsOneMovement();
    testLiftAndPutBack();
    testHoldIsMeasuredInTime();
    testSlowDriftStaysStill();
    testResetTakesANewReference();
    testMillisWrap();
    printf("motion_test: all passed\n");
    return 0;
}
