// Host test: the column of a scale (owner, 2026-11-14, "LED-Leiste") on
// Buzzerboard rev 2. The link's `game round` takes colors, mark and gaps; the
// gateway sends them in QuizState and QuizPalette; the device draws the dark
// scale in the colour of each value, the own value marked or filled, gaps,
// the 0 of a scale from 0, up to 41 values on 21 LEDs, and the console's
// countdown on the ring, in a scale and in a race; on the hub's own scales
// the own number counts as blocks from a marked middle.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/scale_column_test.cpp -o /tmp/sct
//   /tmp/sct
#define BUZZERBOARD_REV 2

#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "../../src/game/Bridge.h"
#include "../../src/game/GameRender.h"
#include "../../src/game/Link.h"
#include "../../src/game/Participant.h"
#include "../../src/led/Brightness.h"

using namespace game;

namespace {

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
bool dark(Rgb a) { return same(a, Rgb{}); }

struct Port : Link::Writer {
    std::string out;
    int availableForWrite() override { return 4096; }
    void write(const char* data, size_t len) override { out.append(data, len); }
};

const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
const uint16_t kSession = 100;

// The gateway (link and bridge) and one member, number 4, that hears every
// QuizState and QuizPalette the bridge sends.
struct Rig {
    Bridge bridge;
    Link link;
    Port port;
    Participant p;
    std::vector<std::vector<uint8_t>> air;
    uint32_t now = 1000;

    Rig() {
        Bridge::Io bio;
        bio.send = [this](const uint8_t* d, size_t len) { air.emplace_back(d, d + len); };
        bio.setChannel = [](uint8_t) {};
        bio.enterQuiet = [] {};
        bio.leaveQuiet = [] {};
        bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        Link::Io lio;
        lio.fwBuild = [] { return 1u; };
        static caps::Ident ident{};
        lio.ident = []() -> const caps::Ident& { return ident; };
        bridge.begin(bio, &link);
        link.begin(&bridge, &port, lio, kMac);

        Participant::Io io;
        io.send = [](const uint8_t*, size_t) {};
        io.setChannel = [](uint8_t) {};
        io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        io.restart = [] {};
        p.begin(io, kMac, 0, 0, 0, Participant::Naming::None, now);
        p.setCanJoin(true);
        QuizInviteMsg m{};
        m.h.type = kMsgQuizInvite;
        m.h.proto = kProto;
        m.session = kSession;
        m.channel = 6;
        m.color = room::kNone;
        p.onFrame((const uint8_t*)&m, sizeof(m), -40, now);
        p.onKey(Key::Buzz, true, now + 100, now + 100);
        p.onKey(Key::Buzz, false, now + 150, now + 150);
        QuizAdmitMsg a{};
        a.h.type = kMsgQuizAdmit;
        a.h.proto = kProto;
        a.session = kSession;
        memcpy(a.mac, kMac, 6);
        a.number = 4;
        p.onFrame((const uint8_t*)&a, sizeof(a), -40, now + 200);
        assert(p.state() == Participant::State::Member);
        now += kAdmittedShowMs + 500;
        cmd("{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0,\"id\":\"h\"}");
        cmd("{\"ns\":\"game\",\"cmd\":\"session\",\"session\":100,\"channel\":6,\"login\":false}");
    }

    void cmd(const std::string& line) {
        port.out.clear();
        for (char c : line + "\n") link.feedByte((uint8_t)c, now);
        link.tick(now);
    }

    // The gateway sends; the member takes its state and palette.
    void air2device() {
        air.clear();
        bridge.tick(now);
        for (const auto& f : air)
            if (f[0] == kMsgQuizState || f[0] == kMsgQuizPalette)
                p.onFrame(f.data(), f.size(), -40, now);
        p.tick(now);
    }

    bool sent(uint8_t type) const {
        for (const auto& f : air)
            if (f[0] == type) return true;
        return false;
    }

    // A scale round with the given extra link fields, open; the member steps
    // to its value with Up.
    void round(uint16_t id, int min, int max, const std::string& extra) {
        char head[160];
        snprintf(head, sizeof(head),
                 "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":1,\"round\":%u,\"type\":\"scale\","
                 "\"phase\":\"open\",\"keys\":{\"up\":\"white\",\"down\":\"white\"},\"min\":%d,"
                 "\"max\":%d",
                 (unsigned)id, min, max);
        cmd(std::string(head) + extra + "}");
        assert(port.out.find("\"error\"") == std::string::npos);
        now += 50;
        air2device();
    }

    void press(Key k, int times) {
        for (int i = 0; i < times; i++) {
            now += 200;
            p.onKey(k, true, now, now);
            now += 20;
            p.onKey(k, false, now, now);
        }
        now += 20;
        p.tick(now);
    }

    void draw(Rgb* px) {
        for (uint16_t i = 0; i < kLedCount; i++) px[i] = Rgb{};
        renderParticipant(p, now, px);
    }

    // The member's column LED n (0 = the bottom, in reading direction).
    static Rgb col(const Rgb* px, uint8_t n) { return px[kZones.columnLed(n, false)]; }
};

// The default colours: red to blue, the 0 of a scale from 0 lilac; every
// colour at full strength.
void colours() {
    assert(same(kRainbow[0], (Rgb{255, 0, 0})));
    assert(same(kRainbow[kRainbowSteps - 1], hueRgb(23000)));
    assert(kRainbow[kRainbowSteps - 1].b == 255 && kRainbow[kRainbowSteps - 1].r == 0);
    for (uint8_t k = 0; k < kRainbowSteps; k++) assert(same(kRainbow[k], rainbowRgb(k, 21)));
    assert(same(scaleDefaultRgb(true, 11, 0), kZeroRgb));
    assert(same(scaleDefaultRgb(true, 11, 1), (Rgb{255, 0, 0})));
    assert(same(scaleDefaultRgb(true, 11, 10), hueRgb(23000)));
    assert(same(scaleDefaultRgb(false, 21, 5), kRainbow[5]));
    assert(same(fullRgb({128, 128, 0}), (Rgb{255, 255, 0})));
    assert(same(fullRgb({0, 0, 0}), (Rgb{})));
    assert(same(fullRgb({10, 5, 0}), (Rgb{255, 128, 0})));
    printf("  default colours red to blue, the 0 lilac, all at full strength\n");
}

// More values than LEDs (owner, 2026-11-14): 0-30 on 21 LEDs moves the
// bright LED 0, 1, 1, 2, 3, 3, 4 with the neighbour on the value's side.
void between() {
    const uint8_t at[] = {0, 1, 1, 2, 3, 3, 4};
    const uint8_t near[] = {kNoLed, 0, 2, kNoLed, 2, 4, kNoLed};
    for (uint8_t v = 0; v < 7; v++) {
        ScaleSpot s = scaleSpot(31, true, v);
        assert(s.at.first == at[v] && s.at.end == at[v] + 1);
        assert(s.near == near[v]);
    }
    assert(scaleSpot(31, true, 30).at.first == 20 && scaleSpot(31, true, 30).near == kNoLed);
    assert(scaleSpot(41, false, 40).at.first == 20);
    assert(scaleValueAt(31, true, 0) == 0 && scaleValueAt(31, true, 20) == 30);
    assert(scaleValueAt(31, true, 1) == 2);  // 1.5 rounds up
    // Up to 21 values the groups stay.
    assert(scaleSpot(21, false, 7).at.first == 7 && scaleSpot(21, false, 7).near == kNoLed);
    printf("  0-30 on 21 LEDs: 0, 1, 1, 2, 3, 3, 4 with the neighbour at half\n");
}

// A round from 0 with its own colours, filled, with gaps: the palette goes
// out with the state; the 0 alone on LED 1, the values 1-10 two LEDs each.
void ownColours() {
    Rig g;
    g.round(5, 0, 10,
            ",\"colors\":[{\"from\":0,\"to\":10,\"color\":[\"#ff0000\",\"#00ff00\"]}],"
            "\"gaps\":true");
    assert(g.sent(kMsgQuizPalette));
    const Participant::Round& r = g.p.round();
    assert(r.min == 0 && r.max == 10);
    assert((r.look & kScaleOwnColors) && (r.look & kScaleGaps) && !(r.look & kScaleMark));
    assert(same(g.p.scaleColor(0), (Rgb{255, 0, 0})));
    assert(same(g.p.scaleColor(5), (Rgb{255, 255, 0})));  // raised to full strength
    assert(same(g.p.scaleColor(10), (Rgb{0, 255, 0})));

    Rgb px[kLedCount];
    g.draw(px);
    // No value yet: the dark scale, the first LED of each pair dark.
    assert(same(Rig::col(px, 0), scaleRgb(g.p.scaleColor(0), kLevelScale)));
    for (uint8_t v = 1; v <= 10; v++) {
        assert(dark(Rig::col(px, (uint8_t)(2 * v - 1))));
        assert(same(Rig::col(px, (uint8_t)(2 * v)), scaleRgb(g.p.scaleColor(v), kLevelScale)));
    }

    g.press(Key::Up, 1);
    uint8_t v = g.p.value();
    assert(v != kNoValue && v >= 2);
    g.draw(px);
    uint8_t lvl = scaleSelectLevel(g.p, g.now);
    // Filled: every value up to v in its colour, the 0 stays dark-scale.
    assert(same(Rig::col(px, 0), scaleRgb(g.p.scaleColor(0), kLevelScale)));
    for (uint8_t u = 1; u <= v; u++) {
        assert(dark(Rig::col(px, (uint8_t)(2 * u - 1))));
        assert(same(Rig::col(px, (uint8_t)(2 * u)), scaleRgb(g.p.scaleColor(u), lvl)));
    }
    for (uint8_t u = (uint8_t)(v + 1); u <= 10; u++)
        assert(same(Rig::col(px, (uint8_t)(2 * u)), scaleRgb(g.p.scaleColor(u), kLevelScale)));

    // Down to 0: the 0 lights at the select level.
    g.press(Key::Down, v);
    assert(g.p.value() == 0);
    g.draw(px);
    assert(same(Rig::col(px, 0), scaleRgb(g.p.scaleColor(0), scaleSelectLevel(g.p, g.now))));
    assert(same(Rig::col(px, 2), scaleRgb(g.p.scaleColor(1), kLevelScale)));
    printf("  own colours with gaps, filled; the 0 lights only as the value\n");
}

// Without colors: lilac and the rainbow; from 1 the own value is marked.
void defaults() {
    Rig g;
    g.round(6, 1, 7, "");
    assert(!g.sent(kMsgQuizPalette));
    assert(g.p.round().look == kScaleMark);
    for (uint8_t i = 0; i < 7; i++) assert(same(g.p.scaleColor(i), rainbowRgb(i, 7)));
    g.press(Key::Up, 1);
    uint8_t idx = (uint8_t)(g.p.value() - 1);
    Rgb px[kLedCount];
    g.draw(px);
    uint8_t lvl = scaleSelectLevel(g.p, g.now);
    for (uint8_t n = 0; n < kZones.columnCount; n++) {
        uint8_t u = columnValueAt(21, 7, false, n);
        Rgb want = scaleRgb(g.p.scaleColor(u), u == idx ? lvl : kLevelScale);
        assert(same(Rig::col(px, n), want));
    }

    Rig z;
    z.round(7, 0, 5, ",\"mark\":true");
    assert(same(z.p.scaleColor(0), kZeroRgb));
    assert(z.p.round().look == kScaleMark);
    printf("  without colors lilac and rainbow, scales from 1 marked\n");
}

// 0-30 marked on 21 LEDs: the nearest LED at the select level, the
// neighbour on the value's side at kLevelBetween.
void manyValues() {
    Rig g;
    g.round(8, 0, 30, ",\"mark\":true,\"start\":1");
    Rgb px[kLedCount];
    g.draw(px);
    Rgb c = g.p.scaleColor(1);
    assert(same(Rig::col(px, 1), scaleRgb(c, kLevelSelect)));
    assert(same(Rig::col(px, 0), scaleRgb(c, kLevelBetween)));
    assert(same(Rig::col(px, 2), scaleRgb(g.p.scaleColor(scaleValueAt(31, true, 2)), kLevelScale)));
    printf("  31 values on 21 LEDs mark the nearest LED and its neighbour\n");
}

// The hub's own scales (owner, 2026-12-21, HubGame kScaleLook): the values
// stand apart, the middle one glows brighter, the 0 is its own LED, and the
// value set is the only one at the select level. 0 set is not "no answer".
void ownNumber() {
    const uint8_t look = kScaleMark | kScaleGaps | kScaleMiddle;
    struct Case {
        uint8_t min, max, middle;
    };
    for (Case c : {Case{0, 9, 5}, Case{0, 10, 5}, Case{1, 10, 5}, Case{1, 5, 3}}) {
        Rig g;
        Bridge::RoundCmd r;
        r.round = (uint16_t)(40 + c.min + c.max);
        r.type = RoundType::Scale;
        r.phase = Phase::Open;
        r.keyMask = (uint16_t)(1u << (uint8_t)Key::Up | 1u << (uint8_t)Key::Down);
        r.min = c.min;
        r.max = c.max;
        r.look = look;
        bool changed = false;
        assert(g.bridge.round(r, g.now, changed) == Bridge::Err::None);
        g.now += 50;
        g.air2device();
        const uint8_t steps = (uint8_t)(c.max - c.min + 1);
        // Counts the lit blocks up from the bottom with their brightness.
        struct Block {
            uint8_t level, leds;
        };
        auto blocks = [&]() {
            Rgb px[kLedCount];
            g.draw(px);
            std::vector<Block> b;
            bool on = false;
            for (uint8_t n = 0; n < kZones.columnCount; n++) {
                const Rgb p = Rig::col(px, n);
                const uint8_t level = std::max(p.r, std::max(p.g, p.b));
                if (level && (!on || !b.back().leds || b.back().level != level))
                    b.push_back({level, 0});
                if (level) b.back().leds++;
                on = level != 0;
            }
            return b;
        };
        std::vector<Block> b = blocks();
        // No answer yet: one block per value (a 0 of one LED beside the dark
        // first LED of the 1), the middle alone brighter, the ring dark.
        assert(b.size() == steps);
        for (uint8_t v = 0; v < steps; v++)
            assert(b[v].level == (v + c.min == c.middle ? kLevelBetween : kLevelScale));
        // The device steps through every value: exactly its block is bright.
        g.press(Key::Down, 1);
        while (g.p.value() > c.min) g.press(Key::Down, 1);
        for (uint8_t v = c.min; v <= c.max; v++) {
            assert(g.p.value() == v);
            b = blocks();
            assert(b.size() == steps);
            const uint8_t own = scaleSelectLevel(g.p, g.now);
            for (uint8_t k = 0; k < steps; k++)
                assert(b[k].level == (k + c.min == v          ? own
                                      : k + c.min == c.middle ? kLevelBetween
                                                              : kLevelScale));
            g.press(Key::Up, 1);
        }
    }
    // Few values, or more than LEDs: no middle. Without the bit neither.
    assert(scaleMiddle(1, 4) == kNoValue && scaleMiddle(0, 30) == kNoValue);
    assert(scaleMiddle(0, 9) == 5 && scaleMiddle(1, 10) == 4 && scaleMiddle(1, 7) == 3);
    printf("  0-9, 0-10, 1-10 and 1-5 count as blocks from a marked middle\n");
}

// The link refuses what does not fit.
void refused() {
    Rig g;
    auto bad = [&](const std::string& extra, const char* field) {
        g.cmd(
            "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":2,\"round\":9,\"type\":\"scale\","
            "\"phase\":\"open\",\"keys\":{\"up\":\"white\",\"down\":\"white\"}," +
            extra + "}");
        assert(g.port.out.find("\"error\"") != std::string::npos);
        assert(g.port.out.find(std::string("\"field\":\"") + field + "\"") != std::string::npos);
    };
    bad("\"min\":0,\"max\":41", "max");
    bad("\"min\":0,\"max\":10,\"colors\":[{\"from\":0,\"to\":5,\"color\":\"#ff0000\"},"
        "{\"from\":5,\"to\":10,\"color\":\"#00ff00\"}]",
        "colors");
    bad("\"min\":0,\"max\":10,\"colors\":[{\"from\":0,\"to\":11,\"color\":\"#ff0000\"}]", "colors");
    bad("\"min\":0,\"max\":10,\"colors\":[{\"from\":0,\"to\":3,\"color\":\"red\"}]", "colors");
    bad("\"min\":0,\"max\":10,\"mark\":1", "mark");
    bad("\"min\":1,\"max\":21,\"display\":\"rainbow\",\"colors\":[{\"from\":1,\"to\":3,"
        "\"color\":\"#ff0000\"}]",
        "colors");
    g.cmd(
        "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":3,\"round\":10,\"type\":\"scale\","
        "\"phase\":\"open\",\"keys\":{\"up\":\"white\",\"down\":\"white\"},\"min\":0,\"max\":40}");
    assert(g.port.out.find("\"error\"") == std::string::npos);
    printf("  the link refuses overlapping zones, 42 values and colours without #\n");
}

}  // namespace

// Owner, 2026-12-19 (brightness stages, led/Brightness.h): the scale draws
// every value at Grund and the own value above it; at the output Grund goes
// down to half an LED step and keeps its hue.
void stagedValues() {
    Rig g;
    g.round(8, 1, 10,
            ",\"colors\":[{\"from\":1,\"to\":3,\"color\":\"#ff0000\"},{\"from\":4,\"to\":7,"
            "\"color\":\"#ffaa00\"},{\"from\":8,\"to\":10,\"color\":\"#00ff00\"}]");
    g.press(Key::Up, 1);
    uint8_t idx = (uint8_t)(g.p.value() - 1);
    Rgb px[kLedCount];
    for (auto& c : px) c = Rgb{};
    renderParticipant(g.p, g.now, px, nullptr);
    uint8_t dim = 0, lit = 0;
    for (uint8_t n = 0; n < kZones.columnCount; n++) {
        const Rgb& c = px[kZones.columnLed(n, false)];
        uint8_t m = c.r > c.g ? c.r : c.g;
        if (c.b > m) m = c.b;
        bool own = columnValueAt(21, 10, false, n) == idx;
        assert(own ? m > kLevelScale : m == kLevelScale);
        own ? lit++ : dim++;
    }
    assert(lit >= 2 && dim >= 18);

    // At 4 % (level 10) yellow keeps its hue at half a step; at level 3 red
    // goes up to half a step; at 50 % Grund follows the square root.
    uint16_t q[3];
    Rgb y = scaleRgb(Rgb{255, 170, 0}, kLevelScale);
    brightness::Ladder l = brightness::ladder(10, 255);
    brightness::fine(y.r, y.g, y.b, l, q);
    assert(q[0] == 130 && q[2] == 0);
    assert(q[1] < q[0] && q[1] == (uint16_t)(130u * y.g / y.r));
    brightness::fine(kLevelScale, 0, 0, brightness::ladder(3, 255), q);
    assert(q[0] == 128 && q[1] == 0 && q[2] == 0);
    brightness::fine(kLevelScale, kLevelScale / 2, 0, brightness::ladder(3, 255), q);
    assert(q[0] == 128 && q[1] > 0 && q[1] < 128);
    brightness::fine(kLevelScale, 0, 0, brightness::ladder(128, 255), q);
    assert(q[0] == (uint16_t)(kLevelScale * 35u * 256 / 255));
    printf("  values at Grund down to half a step with their hue, the own value above\n");
}

// Owner (2026-12-17): Grund follows the brightness up to 4 % and its square
// root above, so 4 % -> 100 % brightens it 5 times, not 25.
void baseLevel() {
    using brightness::baseLevel;
    for (uint16_t l = 0; l <= brightness::kBaseKnee; l++) assert(baseLevel((uint8_t)l) == l);
    assert(baseLevel(38) == 19);   // 15 %
    assert(baseLevel(128) == 35);  // 50 %
    assert(baseLevel(255) == 50);  // 100 %
    uint8_t last = 0;
    for (uint16_t l = 0; l <= 255; l++) {
        uint8_t b = baseLevel((uint8_t)l);
        assert(b >= last && b <= l);
        last = b;
    }
    // Own value against a value at Grund, in LED steps: 1:20 at 4 %, 1:100
    // at 100 %.
    brightness::Ladder l = brightness::ladder(10, 255);
    assert(l.highlight / l.base == 19);
    l = brightness::ladder(255, 255);
    assert(l.highlight / l.base == 100);
    printf("  Grund grows with the square root of the brightness above 4 %%\n");
}

// The console's countdown (link `game countdown`): the ring is the clock on
// a device without a value, as in a choice; with a value the ring is free.
void countdownRing() {
    Rig r;
    r.round(20, 1, 10, "");
    r.cmd("{\"ns\":\"game\",\"cmd\":\"countdown\",\"id\":2,\"ms\":8000}");
    assert(r.port.out.find("\"error\"") == std::string::npos);
    r.now += 50;
    r.air2device();
    assert(r.p.countdownMe());
    Rgb px[kLedCount];
    r.draw(px);
    uint8_t lit = 0;
    for (uint8_t k = 0; k < kRingPlaces; k++)
        if (same(px[kZones.ringPlaceLed(k)], freeKeyRgb())) lit++;
    assert(lit == kRingPlaces);
    // Half the time left: half the places, from the top clockwise.
    r.now += 4000;
    r.p.tick(r.now);
    r.draw(px);
    for (uint8_t k = 0; k < kRingPlaces; k++)
        assert(same(px[kZones.ringPlaceLed(k)], k < kRingPlaces / 2 ? freeKeyRgb() : Rgb{}));
    // A value: the column shows it, the ring stays free.
    r.press(Key::Up, 1);
    assert(!r.p.countdownMe());
    r.draw(px);
    for (uint8_t k = 0; k < kRingPlaces; k++) assert(dark(px[kZones.ringPlaceLed(k)]));
    printf("  a countdown runs on the ring until the device has a value\n");
}

// A race with a countdown (owner, 2026-12-17): the ring is the clock until
// the device presses; Melden takes no countdown.
void raceClock() {
    Rig r;
    r.cmd(
        "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":1,\"round\":30,\"type\":\"race\","
        "\"phase\":\"open\",\"keys\":{\"buzz\":\"white\"}}");
    assert(r.port.out.find("\"error\"") == std::string::npos);
    r.cmd("{\"ns\":\"game\",\"cmd\":\"countdown\",\"id\":2,\"ms\":8000}");
    assert(r.port.out.find("\"error\"") == std::string::npos);
    r.now += 50;
    r.air2device();
    assert(r.p.countdownMe());
    Rgb px[kLedCount];
    r.now += 4000;
    r.p.tick(r.now);
    r.draw(px);
    for (uint8_t k = 0; k < kRingPlaces; k++)
        assert(same(px[kZones.ringPlaceLed(k)], k < kRingPlaces / 2 ? freeKeyRgb() : Rgb{}));
    // Pressed: the whole ring shows the press.
    r.press(Key::Buzz, 1);
    assert(!r.p.countdownMe());
    r.draw(px);
    for (uint8_t k = 0; k < kRingPlaces; k++) assert(!dark(px[kZones.ringPlaceLed(k)]));
    // Melden: no countdown.
    r.cmd(
        "{\"ns\":\"game\",\"cmd\":\"round\",\"id\":3,\"round\":31,\"type\":\"race\","
        "\"phase\":\"open\",\"keys\":{\"buzz\":\"white\"},\"raise\":true}");
    assert(r.port.out.find("\"error\"") == std::string::npos);
    r.cmd("{\"ns\":\"game\",\"cmd\":\"countdown\",\"id\":4,\"ms\":8000}");
    assert(r.port.out.find("bad_phase") != std::string::npos);
    printf("  a race shows the countdown on the ring until the device presses\n");
}

int main() {
    printf("scale_column_test\n");
    colours();
    between();
    ownColours();
    defaults();
    manyValues();
    ownNumber();
    refused();
    stagedValues();
    baseLevel();
    countdownRing();
    raceClock();
    printf("scale_column_test: ok\n");
    return 0;
}
