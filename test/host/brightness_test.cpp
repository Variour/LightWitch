// Host test: the brightness model (led/Brightness.h), the zones of the
// Buzzerboard (GameConfig.h) and the brightness test picture (USB
// `test light`, fleet/FactoryTest.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/brightness_test.cpp -o /tmp/bt
//   /tmp/bt
#include "../../src/led/Brightness.h"

#include <assert.h>
#include <stdio.h>

#include "../../src/fleet/FactoryTest.h"

using brightness::Ladder;

namespace {

// Fine values as LED steps, rounded down to a quarter.
float steps(uint32_t v) { return (float)(v / 64) / 4.0f; }

// The ladder of an ungained zone at the device brightness steps of the
// report (owner, 2026-12-19): Grund, Aktiv, Highlight in LED steps.
void ladderSteps() {
    Ladder l = brightness::ladder(3, 255);
    assert(steps(l.base) == 0.5f && steps(l.active) == 1.0f && steps(l.highlight) == 3.0f);
    l = brightness::ladder(10, 255);
    assert(steps(l.base) == 0.5f && steps(l.active) == 3.0f && steps(l.highlight) == 10.0f);
    l = brightness::ladder(38, 255);
    assert(steps(l.base) == 0.75f && steps(l.active) == 11.25f && steps(l.highlight) == 38.0f);
    l = brightness::ladder(255, 255);
    assert(steps(l.base) == 2.5f && steps(l.active) == 77.0f && steps(l.highlight) == 255.0f);
    l = brightness::ladder(0, 255);
    assert(l.base == 0 && l.active == 0 && l.highlight == 0);

    // Every brightness and gain: the stages stay apart and ordered, each at
    // its floor or above.
    for (int lvl = 1; lvl <= 255; lvl++)
        for (int gain = 8; gain <= 255; gain++) {
            l = brightness::ladder((uint8_t)lvl, (uint8_t)gain);
            assert(l.base >= brightness::kBaseMin && l.active >= brightness::kActiveMin);
            assert(l.highlight >= brightness::kHighlightMin && l.highlight <= brightness::kFineMax);
            assert(l.active >= 2 * l.base && l.highlight >= 3 * l.active);
        }
    printf("  Grund, Aktiv and Highlight stay apart from brightness 3 to 255\n");
}

// The drawn brightness names the stage; between stages a straight line; a
// colour keeps its hue at every brightness.
void shownValues() {
    Ladder l = brightness::ladder(64, 255);
    assert(brightness::shown(0, l) == 0);
    assert(brightness::shown(brightness::kBase, l) == l.base);
    assert(brightness::shown(brightness::kActive, l) == l.active);
    assert(brightness::shown(brightness::kHighlight, l) == l.highlight);
    uint32_t last = 0;
    for (int m = 1; m <= 255; m++) {
        uint32_t v = brightness::shown((uint8_t)m, l);
        assert(v >= last && v >= brightness::kBaseMin);
        last = v;
    }
    // Above Aktiv without a floor in the way the curve is the device
    // brightness itself.
    assert(brightness::shown(191, l) == 191u * 64 * 256 / 255 ||
           brightness::shown(191, l) + 1 == 191u * 64 * 256 / 255);

    // Orange at the lowest brightness stays orange: no channel goes up to a
    // whole step on its own.
    uint16_t q[3];
    brightness::fine(77, 19, 0, brightness::ladder(3, 255), q);
    assert(q[0] == 256 && q[1] == 256u * 19 / 77 && q[2] == 0);
    brightness::fine(13, 3, 0, brightness::ladder(3, 255), q);
    assert(q[0] == 128 && q[1] == 128u * 3 / 13 && q[2] == 0);
    printf("  stages by the drawn brightness, hue kept at the floors\n");
}

// The zone gain dims a zone in proportion, a lit pixel stays at Grund's
// floor, a gain of 255 changes nothing.
void gains() {
    Ladder full = brightness::ladder(255, 255);
    Ladder half = brightness::ladder(255, 128);
    assert(half.highlight == 255u * 128 * 256 / 255);
    assert(half.active * 2 / full.active == 1);
    uint16_t r = 1000, g = 500, b = 0;
    brightness::gainFine(r, g, b, 255);
    assert(r == 1000 && g == 500 && b == 0);
    brightness::gainFine(r, g, b, 51);
    assert(r == 200 && g == 100 && b == 0);
    r = 200, g = 0, b = 0;
    brightness::gainFine(r, g, b, 8);
    assert(r == brightness::kBaseMin);
    r = 100, g = 50, b = 0;
    brightness::gainFine(r, g, b, 8);
    assert(r == 100 && g == 50);
    printf("  zone gain in proportion, never below Grund's floor\n");
}

// Every LED has one zone; each board has every zone.
void zones() {
    uint8_t count[game::kLightZones] = {};
    for (uint16_t i = 0; i < game::kLedCount; i++) count[(uint8_t)game::lightZone(i)]++;
    assert(count[(uint8_t)game::LightZone::Column] == game::kScoreCount);
    assert(count[(uint8_t)game::LightZone::Ring] == game::kRingCount);
    assert(count[(uint8_t)game::LightZone::Directions] == 4);
    assert(count[(uint8_t)game::LightZone::Dot] == 1);
    assert(count[(uint8_t)game::LightZone::Centre] ==
           (game::kLedEnterTwin == game::kNoLed ? 1 : 2));
    assert(game::lightZone(game::kStatusDot) == game::LightZone::Dot);
    for (uint8_t z = 0; z < game::kLightZones; z++)
        assert(game::zoneGains().v[z] == game::kZoneGain[z]);
    printf("  %u LEDs in five zones\n", (unsigned)game::kLedCount);
}

// `test light`: white at a stage in every zone, Links and Rechts choose the
// zone (dark for a moment), Hoch and Runter change its gain by a tenth,
// Mitte steps the stage; the end gives the gains back.
void testPicture() {
    using game::Key;
    fleet::FactoryTest t;
    t.begin({});
    assert(t.startLight({}, 1000, 0));
    assert(t.takesKeys() && !t.startKeys({}, 1000));
    assert(t.lightZone() == 0 && t.lightStage() == brightness::kHighlight);

    fleet::RgbFine px[game::kLedCount];
    const uint16_t col = fleet::columnLedFromLed1(0);
    t.lightFrame(1000, px, 64);
    assert(px[col].r == 0 && px[game::kLedUp].r == 64u * 256);
    t.lightFrame(1000 + fleet::kTestLightMarkMs, px, 64);
    assert(px[col].r == 64u * 256 && px[col].g == px[col].r && px[col].b == px[col].r);

    assert(t.onKey(Key::Right, 2000) && t.lightZone() == 1);
    assert(t.onKey(Key::Left, 2000) && t.onKey(Key::Left, 2000) && t.lightZone() == 4);
    assert(t.onKey(Key::Right, 2000) && t.lightZone() == 0);
    assert(t.onKey(Key::Down, 2000) && game::zoneGains().v[0] == 230);
    assert(t.onKey(Key::Down, 2000) && game::zoneGains().v[0] == 207);
    assert(t.onKey(Key::Up, 2000) && game::zoneGains().v[0] == 227);
    for (int i = 0; i < 60; i++) t.onKey(Key::Down, 2000);
    assert(game::zoneGains().v[0] == fleet::kTestLightGainMin);
    for (int i = 0; i < 60; i++) t.onKey(Key::Up, 2000);
    assert(game::zoneGains().v[0] == 255);
    t.onKey(Key::Down, 2000);
    t.lightFrame(5000, px, 255);
    assert(px[col].r == 230u * 256 && px[game::kLedUp].r == 255u * 256);

    assert(t.onKey(Key::Enter, 2000) && t.lightStage() == brightness::kActive);
    t.lightFrame(5000, px, 255);
    assert(px[game::kLedUp].r == brightness::ladder(255, 255).active);
    assert(t.onKey(Key::Enter, 2000) && t.lightStage() == brightness::kBase);
    assert(t.onKey(Key::Enter, 2000) && t.lightStage() == brightness::kHighlight);
    assert(t.onKey(Key::Buzz, 2000) && t.lightZone() == 0);

    game::ZoneGains last{};
    assert(!t.endKeys() && t.endLight(last));
    assert(last.v[0] == 230 && last.v[1] == 255);
    assert(game::zoneGains().v[0] == game::kZoneGain[0] && !t.running());

    // A closed link ends it without a result, the gains back too.
    assert(t.startLight({}, 3000, 20) && t.lightLevel() == 20);
    t.onKey(Key::Down, 3000);
    assert(game::zoneGains().v[0] == 230);
    t.abort();
    assert(game::zoneGains().v[0] == game::kZoneGain[0] && !t.running());
    printf("  test picture: zones, gains by a tenth, stages, gains back at the end\n");
}

}  // namespace

int main() {
    printf("brightness_test\n");
    ladderSteps();
    shownValues();
    gains();
    zones();
    testPicture();
    printf("ok\n");
    return 0;
}
