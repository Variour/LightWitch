// Host test: the LED picture of Buzzerboard rev 2 (GameConfig.h "LEDs"): its
// zones, the ring's 8 places on its 8 LEDs, the result waves, ENTER's two
// side LEDs, the column's 21 places one per LED, direct mode's places, and
// the fleet's frames. rev1_leds_test.cpp checks the same picture on rev 1.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/rev2_leds_test.cpp -o /tmp/r2 && /tmp/r2
#define BUZZERBOARD_REV 2

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/fleet/FleetRender.h"
#include "../../src/game/GameRender.h"

using namespace game;

namespace {

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool dark(Rgb a) { return same(a, Rgb{}); }

void clear(Rgb* px) {
    for (uint16_t i = 0; i < kLedCount; i++) px[i] = Rgb{};
}

// Chain indices as on the board (LEDn - 1).
void zones() {
    static_assert(kLedCount == 36 && kScoreCount == 21 && kRingCount == 8, "rev 2 chain");
    assert(kZones.count == 36 && kZones.columnCount == 21 && kZones.ringCount == 8);
    assert(kZones.columnLed(0, false) == 0 && kZones.columnLed(20, false) == 20);
    assert(kZones.columnLed(0, true) == 20);
    // ring clockwise from the lower left: LED22-29
    for (uint8_t i = 0; i < 8; i++) assert(kZones.ring[i] == 21 + i);
    // places clockwise from the top: LED25 (top), LED26 (upper right) ... LED24 (upper left)
    assert(kZones.ringPlaceLed(0) == 24 && kZones.ringPlaceLed(1) == 25);
    assert(kZones.ringPlaceLed(4) == 28 && kZones.ringPlaceLed(7) == 23);
    for (uint8_t k = 0; k < 8; k++) assert(kZones.ringAngle[kZones.ringPlace[k]] == 45 * k);
    assert(kZones.dot == 31);  // ENTER's window
    assert(kZones.keyLed(Key::Up) == 29 && kZones.keyLed(Key::Left) == 30);
    assert(kZones.keyLed(Key::Enter) == 32 && kZones.twin == 33 && kZones.twinOf == 32);
    assert(kZones.keyLed(Key::Right) == 34 && kZones.keyLed(Key::Down) == 35);
    assert(kZones.keyLed(Key::Buzz) == kNoLed && kZones.keyLed(Key::L1) == kNoLed);
    Rgb px[kLedCount];
    clear(px);
    px[kZones.keyLed(Key::Enter)] = Rgb{1, 2, 3};
    showTwin(kZones, px);
    assert(same(px[33], Rgb{1, 2, 3}));
    printf("  zones match the rev 2 chain\n");
}

// The brightest ring LED (chain index).
uint8_t brightest(const Rgb* px) {
    uint8_t best = kZones.ring[0];
    for (uint8_t i = 0; i < kZones.ringCount; i++) {
        const Rgb& c = px[kZones.ring[i]];
        const Rgb& b = px[best];
        if (c.r + c.g + c.b > b.r + b.g + b.b) best = kZones.ring[i];
    }
    return best;
}

// The clock lights places clockwise from the top, a mark shows its two
// colours in opposite quarters.
void ring() {
    Rgb px[kLedCount];
    clear(px);
    Rgb c{10, 20, 30};
    ringClock(kZones, px, 3, c);
    assert(same(px[24], c) && same(px[25], c) && same(px[26], c));
    assert(dark(px[27]) && dark(px[23]) && dark(px[21]));
    clear(px);
    ringClock(kZones, px, 8, c);
    for (uint8_t i = 21; i < 29; i++) assert(same(px[i], c));
    assert(ringClockPlaces(1000, 1000) == 8 && ringClockPlaces(500, 1000) == 4);
    assert(ringClockPlaces(501, 1000) == 5 && ringClockPlaces(1, 1000) == 1);
    assert(ringClockPlaces(0, 1000) == 0 && ringClockPlaces(-5, 1000) == 0);
    assert(ringClockPlaces(5, 0) == 8);

    clear(px);
    renderMark(1, kLevelBright, px);
    Rgb a = colorRgb(markColorA(1)), b = colorRgb(markColorB(1));
    for (uint8_t i : {24, 25, 28, 21})
        assert(same(px[i], a));  // top, upper right, bottom, lower left
    for (uint8_t i : {26, 27, 22, 23}) assert(same(px[i], b));
    printf("  the ring's 8 places run clockwise from the top\n");
}

// Moving light follows the angle: on an LED it lights that LED, between two
// it fades from one to the other.
void waves() {
    Rgb px[kLedCount];
    Rgb base{0, 10, 0}, peak{0, 210, 0};
    clear(px);
    ringWave(kZones, px, 0.0f, 1, base, peak);
    assert(same(px[24], peak));
    for (uint8_t i = 21; i < 29; i++)
        if (i != 24) assert(same(px[i], base));
    clear(px);
    ringWave(kZones, px, 22.5f, 1, base, peak);
    assert(px[24].g == px[25].g && px[24].g > 100 && px[24].g < 120);
    clear(px);
    ringWave(kZones, px, -45.0f, 2, base, peak);  // two heads: upper left and lower right
    assert(same(px[23], peak) && same(px[27], peak) && same(px[24], base));

    // The result: a flash in the full colour, then the wave.
    clear(px);
    renderResultRing(RingResult::Wrong, 10, px);
    for (uint8_t i = 21; i < 29; i++) assert(same(px[i], kWrongRgb));
    clear(px);
    renderResultRing(RingResult::None, 10, px);
    for (uint8_t i = 21; i < 29; i++) assert(same(px[i], kNotGivenRgb));
    clear(px);
    renderResultRing(RingResult::Wrong, kWrongWaveMs, px);
    assert(same(px[24], scaleRgb(kWrongFullRgb, kLevelLowWavePeak)));
    assert(same(px[28], scaleRgb(kWrongFullRgb, kLevelLowWaveBase)));

    // Right turns clockwise with two heads, wrong and none counterclockwise.
    clear(px);
    renderResultRing(RingResult::Right, 2 * kRightWaveMs, px);
    assert(brightest(px) == 24 || brightest(px) == 28);
    clear(px);
    renderResultRing(RingResult::Right, 2 * kRightWaveMs + kRightWaveMs / 8, px);
    assert(brightest(px) == 25 || brightest(px) == 21);
    clear(px);
    renderResultRing(RingResult::Wrong, kWrongWaveMs + kWrongWaveMs / 8, px);
    assert(brightest(px) == 23);
    clear(px);
    renderResultRing(RingResult::None, kNoneWaveMs + kNoneWaveMs / 8, px);
    assert(brightest(px) == 23);
    assert(same(px[27], scaleRgb(kNotGivenRgb, kLevelLowWaveBase)));
    printf("  results flash, then right turns clockwise, wrong and none against it\n");
}

// The column's 21 places, one per LED: scales of up to 21 steps, a scale
// from 0 with the 0 on its own LED, the rainbow.
void scales() {
    static_assert(kColumnValues == 21 && kRainbowSteps == 21, "21 places");
    for (uint8_t steps = 2; steps <= kColumnValues; steps++)
        for (bool zero : {false, true}) {
            uint8_t end = 0;
            for (uint8_t v = 0; v < steps; v++) {
                ColumnSpan g = columnGroup(21, steps, zero, v);
                assert(g.first == end && g.end > g.first);
                for (uint8_t n = g.first; n < g.end; n++)
                    assert(columnValueAt(21, steps, zero, n) == v);
                end = g.end;
            }
            assert(end == 21);
        }
    // owner, 2026-11-14: A-H in 3, 2, 3, 3, 2, 3, 2, 3; 0-3 in 1 + 7, 6, 7
    const uint8_t ah[] = {3, 2, 3, 3, 2, 3, 2, 3};
    for (uint8_t v = 0; v < 8; v++) {
        ColumnSpan g = columnGroup(21, 8, false, v);
        assert(g.end - g.first == ah[v]);
    }
    const uint8_t z3[] = {1, 7, 6, 7};
    for (uint8_t v = 0; v < 4; v++) {
        ColumnSpan g = columnGroup(21, 4, true, v);
        assert(g.end - g.first == z3[v]);
    }
    for (uint8_t v = 0; v < 21; v++) {
        ColumnSpan g = scaleGroup(kRainbowSteps, false, v);
        assert(g.first == v && g.end == v + 1);
    }
    printf("  21 places one per LED, groups after the owner's rule\n");
}

// Direct mode: the column's 21 places and the ring's 8 places on the LEDs.
void direct() {
    static_assert(kDirectColumn == 21 && kDirectRing == 8, "direct places");
    uint8_t d[kDirectPixels][3] = {};
    Rgb px[kLedCount];
    for (uint8_t i = 0; i < kDirectColumn; i++) d[i][0] = (uint8_t)(10 + i);
    for (uint8_t k = 0; k < kDirectRing; k++) d[kDirectColumn + k][1] = (uint8_t)(100 + k);
    clear(px);
    renderDirectColumn(&d[0][0], px);
    renderDirectRing(&d[kDirectColumn][0], px);
    for (uint8_t n = 0; n < 21; n++) assert(px[n].r == 10 + n);
    for (uint8_t k = 0; k < 8; k++) assert(px[kZones.ringPlaceLed(k)].g == 100 + k);
    printf("  direct mode's places show one per LED\n");
}

// A member: both ENTER side LEDs show the same, the dot sits in ENTER's
// window, the admitted ring takes all 8 LEDs.
void member() {
    const uint8_t mac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
    Participant p;
    Participant::Io io;
    io.send = [](const uint8_t*, size_t) {};
    io.setChannel = [](uint8_t) {};
    io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
    io.restart = [] {};
    p.begin(io, mac, 0, 0, 0, Participant::Naming::None, 0);
    p.setCanJoin(true);
    QuizInviteMsg m{};
    m.h.type = kMsgQuizInvite;
    m.h.proto = kProto;
    m.session = 100;
    m.channel = 6;
    m.color = room::kNone;
    p.onFrame((const uint8_t*)&m, sizeof(m), -40, 1000);
    p.onKey(Key::Buzz, true, 1100, 1100);
    p.onKey(Key::Buzz, false, 1150, 1150);
    QuizAdmitMsg a{};
    a.h.type = kMsgQuizAdmit;
    a.h.proto = kProto;
    a.session = 100;
    memcpy(a.mac, mac, 6);
    a.number = 4;
    a.color = (uint8_t)Color::Yellow;
    p.onFrame((const uint8_t*)&a, sizeof(a), -40, 1200);
    assert(p.state() == Participant::State::Member);

    Rgb px[kLedCount];
    renderParticipant(p, 1300, px);
    Rgb y = colorRgb(Color::Yellow);
    for (uint8_t i = 0; i < 8; i++) assert(same(px[kZones.ring[i]], y));
    assert(same(px[kZones.dot], scaleRgb(colorRgb(Color::White), kLevelFaint)));
    assert(same(px[32], px[33]));

    Rgb ring[kRingCount];
    assert(!renderInviteOverlay(p, 1300, ring));  // members show no invite
    printf("  a member lights all 8 ring LEDs and both ENTER side LEDs\n");
}

// Fleet frames stay on their zones: the update chase runs over all 8 ring
// LEDs, the gateway's own colours and the battery level fill 21 LEDs.
void fleetFrames() {
    Rgb px[kLedCount];
    bool seen[kLedCount] = {};
    for (uint32_t t = 0; t < 8 * fleet::kRingChaseMs; t += fleet::kRingChaseMs) {
        fleet::renderUpdate(0, t, px, 255);
        for (uint8_t i = 21; i < 29; i++)
            if (!dark(px[i])) seen[i] = true;
        for (uint8_t i = 0; i < 21; i++) assert(dark(px[i]));
    }
    for (uint8_t i = 21; i < 29; i++) assert(seen[i]);

    fleet::Look look{};
    look.count = fleet::kLookLeds;
    for (uint8_t i = 0; i < fleet::kLookLeds; i++) look.rgb[i][0] = (uint8_t)(10 * i);
    assert(fleet::lookAt(look, 0).r == 0 && fleet::lookAt(look, 20).r == 230);
    fleet::renderGateway(look, 0, 255, px);
    for (uint8_t i = 21; i < kLedCount; i++) assert(dark(px[i]));

    fleet::RgbFine f[kLedCount];
    fleet::renderLevel(100, 0, 0, f, 255);
    for (uint8_t i = 0; i < 21; i++) assert(f[i].r || f[i].g);
    assert(f[kStatusDot].r || f[kStatusDot].g);
    for (uint8_t i = 21; i < 29; i++) assert(!f[i].r && !f[i].g && !f[i].b);
    printf("  fleet frames use the rev 2 column and ring\n");
}

}  // namespace

int main() {
    printf("rev2_leds_test\n");
    zones();
    ring();
    waves();
    scales();
    direct();
    member();
    fleetFrames();
    printf("ok\n");
    return 0;
}
