// Host test: the Hall key logic (src/buttons/HallKey.h): travel along the
// calibrated line, the press and release thresholds, the checks before a
// calibration is stored, and the mean and noise of a measurement.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hall_key_test.cpp -o /tmp/hkt
//   /tmp/hkt
#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "../../src/buttons/HallKey.h"

using namespace hall;

namespace {

// TMAG5273 x2 at +-133 mT.
constexpr float kCpm = 32768.0f / 133.0f;

Calibration cal(int16_t restZ, int16_t pressedZ) {
    Calibration c;
    c.rest[0] = 0;
    c.rest[1] = 0;
    c.rest[2] = restZ;
    c.pressed[0] = 0;
    c.pressed[1] = 0;
    c.pressed[2] = pressedZ;
    return c;
}

uint8_t travelAt(const Calibration& c, int16_t x, int16_t y, int16_t z) {
    const int16_t raw[3] = {x, y, z};
    return travel(c, raw);
}

void testTravel() {
    Calibration c = cal(100, 1100);
    assert(travelAt(c, 0, 0, 100) == 0);
    assert(travelAt(c, 0, 0, 1100) == 255);
    assert(travelAt(c, 0, 0, 600) == 128);   // half way: 127.5 rounds up
    assert(travelAt(c, 0, 0, -500) == 0);    // beyond rest
    assert(travelAt(c, 0, 0, 3000) == 255);  // beyond pressed
    // Only the share along rest -> pressed counts.
    assert(travelAt(c, 500, -300, 600) == 128);
    // A falling field (south pole toward the sensor) works the same.
    Calibration s = cal(-100, -1100);
    assert(travelAt(s, 0, 0, -600) == 128);
    // Rest and pressed on top of each other: no travel.
    Calibration z = cal(100, 100);
    assert(travelAt(z, 0, 0, 5000) == 0);
    // Rest and pressed apart on two axes.
    Calibration d;
    d.pressed[0] = 1000;
    d.pressed[2] = 1000;
    assert(travelAt(d, 500, 0, 500) == 128);
    assert(travelAt(d, 1000, 0, 0) == 128);  // projection onto the diagonal
}

void testThresholds() {
    assert(pctToTravel(0) == 0);
    assert(pctToTravel(100) == 255);
    assert(pctToTravel(kDefaultPressPct) == 140);
    assert(pctToTravel(kDefaultReleasePct) == 89);

    HallKey k;
    const int16_t rest[3] = {0, 0, 0};
    // Without a calibration the key stays up.
    assert(!k.calibrated());
    assert(!k.update(rest));
    assert(!k.down());

    Calibration c = cal(0, 2550);  // 10 counts per travel step
    k.setCalibration(&c);
    assert(k.calibrated());
    auto at = [&](int16_t travelStep) {
        const int16_t raw[3] = {0, 0, (int16_t)(travelStep * 10)};
        return k.update(raw);
    };
    assert(!at(139) && !k.down() && k.travel() == 139);
    assert(at(140) && k.down());  // press at 55 %
    assert(!at(200) && k.down());
    assert(!at(90) && k.down());    // still down above 35 %
    assert(at(89) && !k.down());    // released at 35 %
    assert(!at(139) && !k.down());  // the band: no new press below 55 %
    assert(at(140) && k.down());
    // A new calibration starts with the key up.
    k.setCalibration(&c);
    assert(!k.down() && k.travel() == 0);
    k.setCalibration(nullptr);
    assert(!k.calibrated());
    const int16_t full[3] = {0, 0, 2550};
    assert(!k.update(full) && !k.down());
}

void testCheck() {
    // 1000 counts = 4.06 mT apart, noise 10 counts: ratio 100.
    Calibration c = cal(0, 1000);
    assert(check(c, kCpm, 10.0f) == Check::Ok);
    assert(check(c, kCpm, 49.0f) == Check::Ok);     // ratio 20.4
    assert(check(c, kCpm, 51.0f) == Check::Noise);  // ratio 19.6
    assert(check(c, 0.0f, 1.0f) == Check::Span);
    // 200 counts = 0.81 mT: below 1 mT.
    assert(check(cal(0, 200), kCpm, 1.0f) == Check::Span);
    assert(check(cal(0, 247), kCpm, 1.0f) == Check::Ok);  // 1.003 mT

    Calibration t = c;
    t.pressPct = 96;
    assert(check(t, kCpm, 1.0f) == Check::Thresholds);
    t = c;
    t.releasePct = 4;
    assert(check(t, kCpm, 1.0f) == Check::Thresholds);
    t = c;
    t.pressPct = 44;  // band 9 %
    assert(check(t, kCpm, 1.0f) == Check::Thresholds);
    t.pressPct = 45;  // band 10 %
    assert(check(t, kCpm, 1.0f) == Check::Ok);
    t = c;
    t.version = kCalVersion + 1;
    assert(check(t, kCpm, 1.0f) == Check::Version);

    assert(strcmp(checkName(Check::Ok), "ok") == 0);
    assert(strcmp(checkName(Check::Span), "cal_span") == 0);
    assert(strcmp(checkName(Check::Noise), "cal_noise") == 0);
    assert(strcmp(checkName(Check::Thresholds), "cal_thresholds") == 0);
    assert(strcmp(checkName(Check::Version), "cal_version") == 0);
}

void testNoise() {
    Calibration c = cal(0, 1000);
    // Only the noise along the span (Z) counts.
    const float var[3] = {100.0f, 100.0f, 4.0f};
    assert(fabsf(noiseAlong(c, var) - 2.0f) < 1e-4f);
    // On the diagonal of X and Z: half of each variance.
    Calibration d;
    d.pressed[0] = 1000;
    d.pressed[2] = 1000;
    const float var2[3] = {8.0f, 100.0f, 0.0f};
    assert(fabsf(noiseAlong(d, var2) - 2.0f) < 1e-4f);
    // No span, no noise along it.
    const float var3[3] = {1.0f, 1.0f, 1.0f};
    assert(noiseAlong(cal(5, 5), var3) == 0.0f);
}

void testAverage() {
    Average a;
    assert(a.count() == 0);
    const int16_t r1[3] = {10, -5, 1000};
    const int16_t r2[3] = {12, -5, 1001};
    const int16_t r3[3] = {14, -5, 1002};
    a.add(r1);
    float v[3];
    a.variance(v);
    assert(v[0] == 0.0f);  // one reading: no variance yet
    a.add(r2);
    a.add(r3);
    assert(a.count() == 3);
    int16_t m[3];
    a.mean(m);
    assert(m[0] == 12 && m[1] == -5 && m[2] == 1001);
    a.variance(v);
    assert(fabsf(v[0] - 4.0f) < 1e-4f);
    assert(fabsf(v[1]) < 1e-6f);
    assert(fabsf(v[2] - 1.0f) < 1e-4f);
    a.reset();
    assert(a.count() == 0);
    // Large readings near full scale keep their precision.
    for (int i = 0; i < 1000; i++) {
        const int16_t r[3] = {32000, (int16_t)(32000 + (i % 2)), -32000};
        a.add(r);
    }
    a.mean(m);
    assert(m[0] == 32000 && (m[1] == 32000 || m[1] == 32001) && m[2] == -32000);
    a.variance(v);
    assert(fabsf(v[1] - 0.25025f) < 1e-3f);
}

}  // namespace

int main() {
    static_assert(sizeof(Calibration) == 15, "NVS blob");
    testTravel();
    testThresholds();
    testCheck();
    testNoise();
    testAverage();
    printf("hall_key_test: ok\n");
    return 0;
}
