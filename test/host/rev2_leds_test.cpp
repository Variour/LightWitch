// Host test: the LED picture of Buzzerboard rev 2 (GameConfig.h "LEDs"): its
// zones, the ring with 8 LEDs, ENTER's two side LEDs, the 21 column LEDs for
// scales of up to 24 steps and the rainbow, direct mode's rev 1 layout on the
// rev 2 LEDs, and the fleet's frames.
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
    // clockwise from the top: LED25 (top), LED26 (upper right) ... LED24 (upper left)
    assert(kZones.ringClockwise(0) == 24 && kZones.ringClockwise(1) == 25);
    assert(kZones.ringClockwise(7) == 23);
    // above the buzz key: upper left, top, upper right
    assert(kZones.ring[kZones.ringUpperFirst] == 23 && kZones.ringUpperCount == 3);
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

// The ring lights clockwise from the top, a mark alternates its two colours.
void ring() {
    Rgb px[kLedCount];
    clear(px);
    Rgb c{10, 20, 30};
    ringClockwise(kZones, px, 3, c);
    assert(same(px[24], c) && same(px[25], c) && same(px[26], c));
    assert(dark(px[27]) && dark(px[23]) && dark(px[21]));
    clear(px);
    ringClockwise(kZones, px, 8, c);
    for (uint8_t i = 21; i < 29; i++) assert(same(px[i], c));

    clear(px);
    renderMark(1, kLevelBright, px);
    Rgb a = colorRgb(markColorA(1)), b = colorRgb(markColorB(1));
    for (uint8_t i = 0; i < 8; i++) assert(same(px[kZones.ring[i]], i % 2 ? b : a));
    printf("  the ring runs clockwise from the top over 8 LEDs\n");
}

// Scales of up to 24 steps on 21 column LEDs.
void scales() {
    for (uint8_t steps = 2; steps <= kScaleMaxSteps; steps++) {
        uint8_t last = 0;
        for (uint8_t k = 1; k <= steps; k++) {
            uint8_t f = scaleFill(k, steps);
            assert(f >= 1 && f <= kZones.columnCount && f >= last);
            last = f;
        }
        if (steps > kZones.columnCount) assert(last == kZones.columnCount);
    }
    assert(scaleFill(1, 10) == 2 && scaleFill(10, 10) == 20);  // proposal 3: equal steps
    assert(scaleFill(7, 21) == 7);
    assert(scaleFill(1, 24) == 1 && scaleFill(24, 24) == 21);

    assert(rainbowLed(0) == 0 && rainbowLed(kRainbowSteps - 1) == 20);
    for (uint8_t s = 1; s < kRainbowSteps; s++) assert(rainbowLed(s) >= rainbowLed(s - 1));
    assert(same(rainbowAt(0), kRainbow[0]) && same(rainbowAt(20), kRainbow[kRainbowSteps - 1]));
    printf("  24 scale and rainbow steps fit the 21 column LEDs\n");
}

// Direct mode keeps the rev 1 layout; rev 2 spreads it over its LEDs.
void direct() {
    uint8_t d[kDirectPixels][3] = {};
    Rgb px[kLedCount];

    // one colour on the whole column stays that colour on every LED
    for (uint8_t i = 0; i < kDirectColumn; i++) d[i][0] = 200;
    clear(px);
    renderDirectColumn(&d[0][0], px);
    for (uint8_t n = 0; n < 21; n++) assert(px[kZones.columnLed(n, false)].r == 200);

    // a fill of 12 of 24 pixels: the lower half lit, the top dark
    memset(d, 0, sizeof(d));
    for (uint8_t i = 0; i < 12; i++) d[i][1] = 240;
    clear(px);
    renderDirectColumn(&d[0][0], px);
    uint32_t sum = 0;
    for (uint8_t n = 0; n < 21; n++) sum += px[kZones.columnLed(n, false)].g;
    assert(sum >= 10 * 240 && sum <= 11 * 240);
    assert(px[0].g == 240 && px[20].g == 0);

    // corners on their LEDs, the LED between two corners their mean
    memset(d, 0, sizeof(d));
    const uint8_t r0 = kDirectColumn;
    d[r0 + 0][0] = 100;  // lower left
    d[r0 + 1][0] = 200;  // upper left
    d[r0 + 2][0] = 0;    // upper right
    d[r0 + 3][0] = 50;   // lower right
    clear(px);
    renderDirectRing(&d[r0][0], px);
    assert(px[21].r == 100 && px[22].r == 150 && px[23].r == 200 && px[24].r == 100);
    assert(px[25].r == 0 && px[26].r == 25 && px[27].r == 50 && px[28].r == 75);
    printf("  direct mode's rev 1 layout shows on the rev 2 LEDs\n");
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
    p.onFrame((const uint8_t*)&m, kInviteLenNoRoom, -40, 1000);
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
    scales();
    direct();
    member();
    fleetFrames();
    printf("ok\n");
    return 0;
}
