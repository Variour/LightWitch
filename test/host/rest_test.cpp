// Host test for the rest state (LightWitch #601, src/fleet/Rest.h). Every
// reading here is SYNTHETIC: a fixed gravity vector plus noise of a chosen
// size, no recording of a device. The test covers the logic (levels,
// hysteresis, hold time, gaps), not whether the thresholds fit real hands
// and tables; `test motion` records that (docs/usb-link.md).
#include "../../src/fleet/Rest.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

using fleet::Rest;
using fleet::RestDetect;

namespace {

struct Synthetic {
    uint32_t seed = 7;
    // Uniform in -1 to 1.
    float noise() {
        seed = seed * 1103515245u + 12345u;
        return (float)((seed >> 8) % 20001) / 10000.0f - 1.0f;
    }
};

// ms of readings every 100 ms: gravity g, noise with the standard deviation
// mg over the three axes together. Returns how often the state changed.
int run(RestDetect& d, Synthetic& s, uint32_t& t, uint32_t ms, const float g[3], float mg) {
    int changes = 0;
    // Three axes, uniform noise: spread = amplitude (sqrt(3) * a / sqrt(3)).
    const float a = mg / 1000.0f;
    for (uint32_t end = t + ms; (int32_t)(end - t) > 0; t += 100) {
        float v[3];
        for (int i = 0; i < 3; i++) v[i] = g[i] + a * s.noise();
        changes += d.feed(v, t);
    }
    return changes;
}

const float kUp[3] = {0, 0, -1};   // flat, the front up
const float kDown[3] = {0, 0, 1};  // flat, the front down
const float kHand[3] = {0, 0.9f, -0.43f};

void levels() {
    RestDetect d;
    Synthetic s;
    uint32_t t = 1000;
    assert(d.rest() == Rest::Unknown);
    // The window (2 s) and the hold (3 s) before the first state.
    run(d, s, t, 4500, kUp, 1);
    assert(d.rest() == Rest::Unknown);
    assert(run(d, s, t, 2000, kUp, 1) == 1);
    assert(d.rest() == Rest::Still);
    run(d, s, t, 8000, kDown, 1);
    assert(d.rest() == Rest::FaceDown);
    run(d, s, t, 8000, kHand, 15);
    assert(d.rest() == Rest::Restless);
    run(d, s, t, 8000, kHand, 60);
    assert(d.rest() == Rest::Held);
    run(d, s, t, 8000, kHand, 400);
    assert(d.rest() == Rest::Carried);
    // Down again over several levels at once.
    run(d, s, t, 8000, kUp, 1);
    assert(d.rest() == Rest::Still);
}

// Between the two thresholds the state stays as it is.
void hysteresis() {
    RestDetect d;
    Synthetic s;
    uint32_t t = 0;
    run(d, s, t, 8000, kUp, 1);
    assert(d.rest() == Rest::Still);
    const float between = (fleet::kRestUpMg[0] + fleet::kRestDownMg[0]) / 2;
    assert(run(d, s, t, 20000, kUp, between) == 0 && d.rest() == Rest::Still);
    run(d, s, t, 8000, kUp, 15);
    assert(d.rest() == Rest::Restless);
    assert(run(d, s, t, 20000, kUp, between) == 0 && d.rest() == Rest::Restless);
}

// A bump shorter than the hold time changes nothing.
void shortBump() {
    RestDetect d;
    Synthetic s;
    uint32_t t = 0;
    run(d, s, t, 8000, kUp, 1);
    assert(run(d, s, t, 600, kUp, 60) == 0);
    assert(run(d, s, t, 10000, kUp, 1) == 0);
    assert(d.rest() == Rest::Still);
}

// After a gap (the sensor rested) the window starts again; the millisecond
// clock may wrap.
void gapAndWrap() {
    RestDetect d;
    Synthetic s;
    uint32_t t = 0xFFFFFFFF - 5000;
    run(d, s, t, 8000, kUp, 1);
    assert(d.rest() == Rest::Still);
    t += 60000;
    float v[3] = {0.9f, 0, 0};
    assert(!d.feed(v, t));  // no spread over the gap
    t += 100;
    run(d, s, t, 8000, kUp, 1);
    assert(d.rest() == Rest::Still);
    d.reset();
    assert(d.rest() == Rest::Unknown);
}

void names() {
    assert(fleet::restName((uint8_t)Rest::Unknown) == nullptr);
    assert(strcmp(fleet::restName((uint8_t)Rest::FaceDown), "face-down") == 0);
    assert(fleet::restName(fleet::kRestCount) == nullptr);
}

}  // namespace

int main() {
    levels();
    hysteresis();
    shortBump();
    gapAndWrap();
    names();
    printf("rest_test: ok\n");
    return 0;
}
