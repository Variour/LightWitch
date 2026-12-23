// Host test: the vibration motors (docs/vibration.md). The patterns and how
// cues become patterns, one and two motors, the sequencer with its kick,
// minimum, coils, raw steps, ramps and brakes, the rules, the TMC2300's
// datagrams against a fake chip (with and without the echo of the single
// wire), the voltage scaling, the turns of the sine table against a
// simulated chip, and `test vibration` through a real game::Link.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src test/host/vibration_test.cpp
//   -lmbedcrypto -o /tmp/vt && /tmp/vt
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <map>
#include <string>
#include <vector>

#include "../../src/fleet/VibrationTest.h"
#include "../../src/game/Bridge.h"
#include "../../src/game/Link.h"
#include "../../src/vibration/Patterns.h"
#include "../../src/vibration/Rules.h"
#include "../../src/vibration/Sequencer.h"
#include "../../src/vibration/Tmc2300.h"

using namespace vibration;

namespace {

void patterns() {
    for (uint8_t p = 1; p < kPatternCount; p++) {
        const PatternDef& d = patternDef((Pattern)p);
        assert(d.count > 0 && d.count <= kMaxPulses);
        assert(patternByName(d.name) == p);
        // Starts with a pulse, every pulse within the motor's range, every
        // pause with a length.
        assert(d.pulses[0].strength > 0);
        for (uint8_t i = 0; i < d.count; i++) {
            assert(d.pulses[i].strength <= 100);
            assert(d.pulses[i].strength > 0 || d.pulses[i].ms > 0);
            uint16_t mv = Sequencer::runMv(levelMv(1), d.pulses[i].strength);
            if (d.pulses[i].strength) assert(mv >= kMinRunMv && mv <= kMaxMv);
            for (uint8_t l = 1; l <= kLevelMax; l++) assert(pulseAt(d.pulses[i], l).ms > 0);
        }
        // Short, except locate (one round): at most 1.2 s at Stark.
        if (!d.loops) assert(patternMs((Pattern)p, kLevelMax) <= 1200);
        for (uint8_t q = 1; q < p; q++) assert(strcmp(patternDef((Pattern)q).name, d.name) != 0);
        // Two motors: every pattern starts on B, so its first pulse feels the
        // same with one motor; a change of motor comes after a pause long
        // enough for the turn; no brakes, no pulse on both at once.
        assert(d.pulses[0].coil == Coil::B);
        const Pulse* lastOn = &d.pulses[0];
        uint32_t gap = 0;
        for (uint8_t i = 1; i < d.count; i++) {
            const Pulse& u = d.pulses[i];
            assert(!u.flip && u.coil != Coil::AB);
            if (u.strength == 0) {
                gap += u.ms;
                continue;
            }
            if (u.coil != lastOn->coil) assert(gap >= 150);
            lastOn = &u;
            gap = 0;
        }
    }
    // Which patterns alternate: those of several pulses.
    auto coils = [](Pattern p) {
        std::string r;
        const PatternDef& d = patternDef(p);
        for (uint8_t i = 0; i < d.count; i++)
            if (d.pulses[i].strength) r += coilName(d.pulses[i].coil);
        return r;
    };
    assert(coils(Pattern::Tap) == "B" && coils(Pattern::Tick) == "B");
    assert(coils(Pattern::Wrong) == "B" && coils(Pattern::Double) == "BA");
    assert(coils(Pattern::Right) == "BA" && coils(Pattern::Winner) == "BAB");
    assert(coils(Pattern::Locate) == "BA");
    assert(patternByName("all") == 0 && patternByName("none") == 0 && patternByName(nullptr) == 0);
    assert(!validPattern(0) && validPattern(1) && !validPattern(kPatternCount));
    assert(patternDef((Pattern)99).count == 0);

    // Cues: the own input, turn and result; nothing the room shares.
    assert(fromCue(sound::Cue::Lock) == Pattern::Tap);
    assert(fromCue(sound::Cue::Unlock) == Pattern::Tap);
    assert(fromCue(sound::Cue::Join) == Pattern::Tap);
    assert(fromCue(sound::Cue::Done) == Pattern::Tap);
    assert(fromCue(sound::Cue::Buzz) == Pattern::Double);
    assert(fromCue(sound::Cue::Tick) == Pattern::Tick);
    assert(fromCue(sound::Cue::Right) == Pattern::Right);
    assert(fromCue(sound::Cue::Winner) == Pattern::Winner);
    assert(fromCue(sound::Cue::Wrong) == Pattern::Wrong);
    for (sound::Cue c : {sound::Cue::Start, sound::Cue::End, sound::Cue::Leave, sound::Cue::Hold,
                         sound::Cue::Beat, sound::Cue::Perfect, sound::Cue::Good, sound::Cue::Miss,
                         sound::Cue::Locate, sound::Cue::None})
        assert(fromCue(c) == Pattern::None);

    // Levels: off, then rising in kick and voltage, all within the motor's
    // limits.
    assert(levelMv(kLevelOff) == 0 && levelMv(kLevelMax + 1) == 0);
    assert(kickMs(kLevelOff) == 0 && kickMs(kLevelMax + 1) == 0);
    for (uint8_t l = 1; l <= kLevelMax; l++) {
        assert(levelMv(l) >= kMinRunMv && levelMv(l) <= kMaxMv && kickMs(l) > 0);
        if (l > 1) assert(levelMv(l) > levelMv(l - 1) && kickMs(l) > kickMs(l - 1));
    }
    assert(kLevelDefault >= 1 && kLevelDefault <= kLevelMax);

    // Lengths: a tap lasts the level's kick, a tick 70 % of it; the long
    // pulses keep their length at every level.
    for (uint8_t l = 1; l <= kLevelMax; l++) {
        assert(patternMs(Pattern::Tap, l) == kickMs(l));
        assert(patternMs(Pattern::Tick, l) == kickLen(kickMs(l), 70));
        assert(patternMs(Pattern::Double, l) == 2u * kickMs(l) + 150);
        assert(patternMs(Pattern::Right, l) == kickMs(l) + 150u + 300u);
        assert(patternMs(Pattern::Winner, l) == 2u * kickMs(l) + 300 + 400);
        assert(patternMs(Pattern::Wrong, l) == 300 && patternMs(Pattern::Locate, l) == 2000);
    }
    assert(kickLen(120, 100) == 120 && kickLen(120, 70) == 84 && kickLen(0, 100) == 0);
    assert(pulseAt(Pulse{0, kKick}, 2).ms == kKick);  // a pause is no kick
}

Sequencer::Play play(Pattern p, uint8_t level, uint8_t motors = 1) {
    Sequencer::Play x;
    assert(Sequencer::fromPattern(p, level, motors, x));
    return x;
}

Sequencer::Play steps(std::initializer_list<RawStep> list) {
    Sequencer::Play x;
    std::vector<RawStep> v(list);
    assert(Sequencer::fromSteps(v.data(), (uint8_t)v.size(), x));
    return x;
}

Coil spot(const Sequencer& s, uint32_t now, bool* flip = nullptr, uint32_t* key = nullptr) {
    Sequencer::Spot sp;
    assert(s.spotAt(now, sp));
    if (flip) *flip = sp.flip;
    if (key) *key = sp.key;
    return sp.coil;
}

void sequencer() {
    // Voltages after the kick: soft pulses keep the minimum, all within the
    // limit.
    assert(Sequencer::runMv(2100, 100) == 2100);
    assert(Sequencer::runMv(1500, 70) == kMinRunMv);  // 1050 mV
    assert(Sequencer::runMv(2100, 70) == 1470);
    assert(Sequencer::runMv(5000, 100) == kMaxMv);

    // Tap at Mittel: the whole pulse is the kick, then off.
    Sequencer s;
    uint32_t t = 1000;
    const uint32_t k1 = kickMs(1), k2 = kickMs(2);
    assert(s.start(play(Pattern::Tap, 2), t));
    assert(s.at(t) == kMaxMv);
    assert(s.nextChangeMs(t) == k2);
    assert(s.at(t + k2 - 1) == kMaxMv);
    assert(s.at(t + k2) == 0 && !s.active(t + k2));
    assert(s.nextChangeMs(t + k2) == 0);

    // Double at Leicht: the second pulse starts from rest and kicks again.
    t = 2000;
    assert(s.start(play(Pattern::Double, 1), t));
    assert(s.at(t) == kMaxMv && s.at(t + k1 - 1) == kMaxMv);
    assert(s.at(t + k1) == 0);
    assert(s.nextChangeMs(t + k1) == 150);
    assert(s.at(t + k1 + 150) == kMaxMv);
    assert(s.at(t + 2 * k1 + 149) == kMaxMv);
    assert(s.at(t + 2 * k1 + 150) == 0 && !s.active(t + 2 * k1 + 150));

    // Tick at Leicht: 70 % of the kick.
    t = 2600;
    assert(s.start(play(Pattern::Tick, 1), t));
    assert(s.at(t) == kMaxMv);
    assert(s.nextChangeMs(t) == kickLen(k1, 70));
    assert(s.at(t + kickLen(k1, 70)) == 0);

    // Right at Mittel: a tap, the pause, then a long pulse: its kick, then
    // the level's voltage.
    t = 2800;
    assert(s.start(play(Pattern::Right, 2), t));
    const uint32_t long1 = t + k2 + 150;
    assert(s.at(long1 - 1) == 0 && s.at(long1) == kMaxMv);
    assert(s.nextChangeMs(long1) == k2);
    assert(s.at(long1 + k2) == levelMv(2));
    assert(s.nextChangeMs(long1 + k2) == 300 - k2);
    assert(s.at(long1 + 299) == levelMv(2));
    assert(s.at(long1 + 300) == 0 && !s.active(long1 + 300));

    // Wrong at Leicht: 70 % of the kick, then the minimum.
    t = 3500;
    assert(s.start(play(Pattern::Wrong, 1), t));
    assert(s.at(t) == kMaxMv && s.at(t + kickLen(k1, 70) - 1) == kMaxMv);
    assert(s.at(t + kickLen(k1, 70)) == kMinRunMv);
    assert(s.at(t + 299) == kMinRunMv && s.at(t + 300) == 0);

    // Wrong at Stark: 70 % of its kick, then 70 % of its voltage.
    t = 3850;
    const uint32_t k3w = kickLen(kickMs(3), 70);
    assert(s.start(play(Pattern::Wrong, 3), t));
    assert(s.at(t) == kMaxMv && s.at(t + k3w - 1) == kMaxMv);
    assert(s.at(t + k3w) == Sequencer::runMv(levelMv(3), 70));

    // Rank: a tick does not cut a result, a result cuts an input.
    t = 4000;
    assert(s.start(play(Pattern::Right, 2), t));
    assert(!s.start(play(Pattern::Tick, 2), t + 10));
    assert(!s.start(play(Pattern::Tap, 2), t + 10));
    assert(s.tag() == (uint8_t)Pattern::Right);
    assert(s.start(play(Pattern::Wrong, 2), t + 20));
    assert(s.tag() == (uint8_t)Pattern::Wrong);
    // Once it ended, anything starts.
    assert(s.start(play(Pattern::Tick, 2), t + 1000));

    // Locate loops until its end, stop(tag) ends it, another tag does not.
    t = 5000;
    Sequencer::Play loc = play(Pattern::Locate, 1);
    loc.loopUntil = t + 5000;
    assert(s.start(loc, t));
    assert(s.at(t) == kMaxMv && s.at(t + k1) == levelMv(1));
    assert(s.at(t + 2000) == kMaxMv);  // the second round kicks after the long pause
    assert(s.at(t + 2000 + k1) == levelMv(1));
    assert(s.nextChangeMs(t + 4900) <= 100);
    assert(s.active(t + 4999) && !s.active(t + 5000));
    assert(!s.start(loc, t + 6000));  // its end has passed
    loc.loopUntil = t + 20000;
    assert(s.start(loc, t + 6000));
    s.stop((uint8_t)Pattern::Tap);
    assert(s.active(t + 6100));
    s.stop((uint8_t)Pattern::Locate);
    assert(!s.active(t + 6100) && s.at(t + 6100) == 0);

    // Raw: the voltage as it is, no kick, no minimum.
    Sequencer::Play raw = steps({{1000, 0, 500, Coil::B, false}});
    assert(raw.raw && raw.mv == 1000);
    t = 30000;
    assert(s.start(raw, t));
    assert(s.at(t) == 1000 && s.at(t + 499) == 1000 && s.at(t + 500) == 0);
    assert(s.start(raw, t + 1000));
    assert(s.nextChangeMs(t + 1000) == 500);
    assert(spot(s, t + 1000) == Coil::B);

    // Raw steps: a kick by hand, then slow; a pause on the way.
    t = 32000;
    assert(s.start(steps({{3300, 0, 100, Coil::B, false},
                          {800, 0, 900, Coil::B, false},
                          {0, 0, 300, Coil::B, false},
                          {700, 0, 200, Coil::A, false}}),
                   t));
    assert(s.at(t) == 3300 && s.nextChangeMs(t) == 100);
    assert(s.at(t + 100) == 800 && s.at(t + 999) == 800);
    assert(s.at(t + 1000) == 0 && spot(s, t + 1000) == Coil::A);  // turns in the pause
    assert(s.at(t + 1300) == 700 && s.at(t + 1500) == 0 && !s.active(t + 1500));

    // Ramps: up and down over the step, a new voltage every kRampStepMs.
    t = 34000;
    assert(s.start(steps({{800, 3300, 1000, Coil::B, false}, {3300, 800, 1000, Coil::B, false}}),
                   t));
    assert(s.at(t) == 800 && s.at(t + 500) == 2050 && s.at(t + 999) == 3297);
    assert(s.nextChangeMs(t) == Sequencer::kRampStepMs && s.nextChangeMs(t + 995) == 5);
    assert(s.at(t + 1000) == 3300 && s.at(t + 1500) == 2050 && s.at(t + 1999) == 803);
    assert(s.at(t + 2000) == 0);

    // A brake: the reversed step carries a key of its own, the same over its
    // length, another one for the next play.
    t = 36000;
    Sequencer::Play brake = steps({{2100, 0, 300, Coil::B, false},
                                   {3300, 0, 25, Coil::B, true},
                                   {0, 0, 500, Coil::B, true}});
    assert(!brake.pulses[2].flip);  // a pause does not reverse
    assert(s.start(brake, t));
    bool flip = true;
    uint32_t key1 = 0, key2 = 0, key3 = 0;
    assert(spot(s, t, &flip) == Coil::B && !flip);
    assert(spot(s, t + 300, &flip, &key1) == Coil::B && flip && s.at(t + 300) == 3300);
    assert(spot(s, t + 324, &flip, &key2) == Coil::B && flip && key2 == key1);
    assert(spot(s, t + 325, &flip) == Coil::B && !flip && s.at(t + 325) == 0);
    assert(s.start(brake, t + 1000));
    assert(spot(s, t + 1300, &flip, &key3) == Coil::B && flip && key3 != key1);

    // Raw steps that play nothing.
    Sequencer::Play x;
    RawStep quiet[2] = {{0, 0, 100, Coil::B, false}, {0, 0, 100, Coil::A, false}};
    assert(!Sequencer::fromSteps(quiet, 2, x) && !Sequencer::fromSteps(quiet, 0, x));
    RawStep many[kMaxPulses + 1];
    many[0] = {1000, 0, 100, Coil::B, false};
    assert(!Sequencer::fromSteps(many, kMaxPulses + 1, x));
    assert(Sequencer::fromSteps(many, kMaxPulses, x) && x.mv == 1000);
    RawStep ramp = {900, 2500, 100, Coil::B, false};
    assert(Sequencer::fromSteps(&ramp, 1, x) && x.mv == 2500);

    // Nothing to play.
    Sequencer::Play empty;
    assert(!s.start(empty, t + 2000));
    assert(!Sequencer::fromPattern(Pattern::Tap, kLevelOff, 1, x));
    assert(!Sequencer::fromPattern(Pattern::Tap, kLevelMax + 1, 1, x));
    assert(!Sequencer::fromPattern(Pattern::None, 2, 1, x));
}

void twoMotors() {
    // One motor: every pulse on B, at the same moments as with two.
    for (uint8_t p = 1; p < kPatternCount; p++) {
        Sequencer::Play one = play((Pattern)p, 2, 1);
        Sequencer::Play two = play((Pattern)p, 2, 2);
        assert(one.count == two.count);
        for (uint8_t i = 0; i < one.count; i++) {
            assert(one.pulses[i].coil == Coil::B);
            assert(one.pulses[i].ms == two.pulses[i].ms);
            assert(one.pulses[i].strength == two.pulses[i].strength);
        }
    }

    // Double on two motors at Leicht: B, then the table turns to A in the
    // pause, A kicks from rest.
    Sequencer s;
    uint32_t t = 1000;
    const uint32_t k1 = kickMs(1), k2 = kickMs(2);
    assert(s.start(play(Pattern::Double, 1, 2), t));
    assert(spot(s, t) == Coil::B && s.at(t) == kMaxMv);
    assert(spot(s, t + k1) == Coil::A && s.at(t + k1) == 0);
    assert(spot(s, t + k1 + 149) == Coil::A);
    assert(spot(s, t + k1 + 150) == Coil::A && s.at(t + k1 + 150) == kMaxMv);
    Sequencer::Spot none;
    assert(!s.spotAt(t + 2 * k1 + 150, none));

    // Winner: B, A, B.
    t = 3000;
    assert(s.start(play(Pattern::Winner, 2, 2), t));
    assert(spot(s, t) == Coil::B && spot(s, t + k2 + 10) == Coil::A);
    assert(spot(s, t + 2 * k2 + 150 + 10) == Coil::B);
    assert(s.at(t + 2 * k2 + 300) == kMaxMv);  // the long pulse kicks on B again

    // Locate loops: in its long pause the table already turns to B.
    t = 5000;
    Sequencer::Play loc = play(Pattern::Locate, 2, 2);
    loc.loopUntil = t + 10000;
    assert(s.start(loc, t));
    assert(spot(s, t + 300) == Coil::A && spot(s, t + 500) == Coil::A);
    assert(spot(s, t + 800) == Coil::B && spot(s, t + 1999) == Coil::B);
    assert(spot(s, t + 2000) == Coil::B && s.at(t + 2000) == kMaxMv);

    // A pulse straight after one on the other motor kicks: that motor stood
    // still. On the same motor it does not.
    for (Coil second : {Coil::A, Coil::B}) {
        Sequencer::Play p;
        p.pulses[0] = Pulse{100, 300, Coil::B};
        p.pulses[1] = Pulse{100, 300, second};
        p.count = 2;
        p.mv = levelMv(2);
        p.kickMs = kickMs(2);
        t += 20000;
        assert(s.start(p, t));
        assert(s.at(t) == kMaxMv && s.at(t + k2) == levelMv(2));
        assert(s.at(t + 300) == (second == Coil::A ? kMaxMv : levelMv(2)));
        assert(s.nextChangeMs(t + 300) == (second == Coil::A ? k2 : 300));
    }
}

void rules() {
    Context c;
    assert(!mayVibrate(Source::Game, c) && !mayVibrate(Source::Locate, c));
    c.motor = true;
    c.level = kLevelOff;
    assert(!mayVibrate(Source::Game, c) && !mayVibrate(Source::Locate, c));
    c.level = 2;
    assert(mayVibrate(Source::Game, c) && mayVibrate(Source::Locate, c));
    c.charging = true;
    assert(!mayVibrate(Source::Game, c) && mayVibrate(Source::Locate, c));
    c.charging = false;
    c.bridge = true;
    assert(!mayVibrate(Source::Game, c) && mayVibrate(Source::Locate, c));
    c.bridge = false;
    c.dimmed = true;
    assert(!mayVibrate(Source::Game, c) && mayVibrate(Source::Locate, c));
    c.dimmed = false;
    c.level = kLevelMax + 1;
    assert(!mayVibrate(Source::Game, c));
}

// The CRC as a second formulation: each byte bit-reversed, then the plain
// MSB-first CRC-8 with polynomial 0x07.
uint8_t crcReference(const uint8_t* d, size_t n) {
    uint8_t crc = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = 0;
        for (uint8_t j = 0; j < 8; j++)
            if (d[i] & (1u << j)) b |= (uint8_t)(0x80u >> j);
        crc ^= b;
        for (uint8_t j = 0; j < 8; j++)
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
    }
    return crc;
}

void crc() {
    // Read requests as they appear in Trinamic examples: GCONF and IOIN.
    uint8_t q[4];
    tmc::readRequest(0, tmc::kGconf, q);
    assert(q[0] == 0x05 && q[1] == 0x00 && q[2] == 0x00 && q[3] == 0x48);
    tmc::readRequest(0, tmc::kIoin, q);
    assert(q[3] == 0x6F);
    uint32_t seed = 12345;
    for (int n = 0; n < 2000; n++) {
        uint8_t d[8];
        size_t len = 1 + (size_t)(n % 8);
        for (size_t i = 0; i < len; i++) {
            seed = seed * 1103515245u + 12345u;
            d[i] = (uint8_t)(seed >> 16);
        }
        assert(tmc::crc8(d, len) == crcReference(d, len));
    }
    // A write: register with the write bit, value highest byte first.
    uint8_t f[8];
    tmc::writeFrame(0, tmc::kPwmconf, tmc::pwmconf(0x80), f);
    const uint8_t want[7] = {0x05, 0x00, 0xF0, 0xC4, 0x01, 0x00, 0x80};
    assert(memcmp(f, want, 7) == 0 && f[7] == tmc::crc8(f, 7));
}

// A TMC2300 on the single wire: takes write datagrams, answers reads, and
// the line carries every byte back to the sender when echo is on.
struct FakeChip : tmc::Bus {
    bool echo = true;
    bool present = true;
    std::vector<uint8_t> rx;  // what the master receives
    std::map<uint8_t, uint32_t> regs;
    std::vector<std::pair<uint8_t, uint32_t>> writes;
    uint8_t ifcnt = 0;
    size_t drains = 0;

    FakeChip() {
        regs[tmc::kIoin] = 0x40000043u;
        regs[tmc::kMscnt] = 0;
    }
    void send(const uint8_t* d, size_t n) override {
        if (echo) rx.insert(rx.end(), d, d + n);
        if (!present) return;
        if (n == 8 && d[0] == tmc::kSync && (d[2] & tmc::kWriteBit) && tmc::crc8(d, 7) == d[7]) {
            uint8_t reg = d[2] & 0x7F;
            uint32_t v =
                ((uint32_t)d[3] << 24) | ((uint32_t)d[4] << 16) | ((uint32_t)d[5] << 8) | d[6];
            regs[reg] = v;
            writes.push_back({reg, v});
            ifcnt++;
        } else if (n == 4 && d[0] == tmc::kSync && tmc::crc8(d, 3) == d[3]) {
            uint8_t reg = d[2];
            uint32_t v = reg == tmc::kIfcnt ? ifcnt : regs[reg];
            uint8_t r[8] = {tmc::kSync,         tmc::kReplyAddr,   reg,        (uint8_t)(v >> 24),
                            (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 0};
            r[7] = tmc::crc8(r, 7);
            rx.insert(rx.end(), r, r + 8);
        }
    }
    void drain() override {
        rx.clear();
        drains++;
    }
    size_t receive(uint8_t* d, size_t n, uint32_t) override {
        size_t k = rx.size() < n ? rx.size() : n;
        memcpy(d, rx.data(), k);
        rx.erase(rx.begin(), rx.begin() + (long)k);
        return k;
    }
};

void chip() {
    for (bool echo : {true, false}) {
        FakeChip fake;
        fake.echo = echo;
        tmc::Chip c(fake);
        uint32_t v = 0;
        assert(c.read(tmc::kIoin, v) && (v >> 24) == tmc::kVersion);
        c.write(tmc::kIholdIrun, tmc::kIholdIrunValue);
        c.write(tmc::kChopconf, tmc::kChopconfValue);
        c.write(tmc::kPwmconf, tmc::pwmconf(0));
        assert(fake.writes.size() == 3 && fake.writes[1].second == 0x10008001u);
        // The echo of the writes is still on the line: the read skips it.
        fake.regs[tmc::kMscnt] = 263;
        assert(c.read(tmc::kMscnt, v) && v == 263);
        assert(c.read(tmc::kIfcnt, v) && v == 3);
    }
    // No chip: the echo alone is no reply.
    FakeChip none;
    none.present = false;
    tmc::Chip c(none);
    uint32_t v = 7;
    assert(!c.read(tmc::kIoin, v) && v == 7);
    // A reply with a broken CRC or for another register does not count.
    uint8_t bad[12] = {0x05, 0x00, 0x6A, 0x00, 0x05, 0xFF, 0x6A, 0, 0, 1, 0, 0};
    bad[11] = (uint8_t)(tmc::crc8(bad + 4, 7) ^ 1);
    assert(!tmc::findReply(bad, sizeof(bad), tmc::kMscnt, v));
    bad[11] ^= 1;
    assert(tmc::findReply(bad, sizeof(bad), tmc::kMscnt, v) && v == 256);
    assert(!tmc::findReply(bad, sizeof(bad), tmc::kIfcnt, v));
    assert(!tmc::findReply(bad, 11, tmc::kMscnt, v));
}

// A TMC2300 sine table in time: a clock of hz, counting up (+1) or down
// (-1) for a positive VACTUAL. A move runs ms less the tick's shortfall
// (late) plus the two writes; the driver measures the same span.
struct SimTable {
    double pos = 0;
    double hz = 12e6;
    int sign = 1;
    uint32_t late = 0;  // us the delay falls short of ms
    bool reads = true;
    uint32_t move(int32_t vactual, uint32_t ms) {
        uint32_t us = ms * 1000u - late + 994u;
        pos += sign * (double)vactual * hz / 16777216.0 * us / 1e6;
        return us;
    }
    bool read(uint32_t& v) {
        if (!reads) return false;
        long p = lround(pos) % 1024;
        v = (uint32_t)(p < 0 ? p + 1024 : p);
        return true;
    }
};

// Turns from the reset spot through every change of coil, for clocks of
// 9-15 MHz, both ways of counting and any lateness of the delay: each turn
// ends near the coil's spot. Prints the worst distance.
void turns() {
    int worst = 0;
    const Coil order[] = {Coil::B, Coil::A, Coil::AB, Coil::B, Coil::AB, Coil::A,
                          Coil::B, Coil::A,  Coil::AB, Coil::AB, Coil::B};
    for (double hz : {9e6, 10e6, 11e6, 12e6, 13e6, 14e6, 15e6})
        for (int sign : {1, -1})
            for (uint32_t late : {0u, 250u, 500u, 999u}) {
                SimTable sim;
                sim.hz = hz;
                sim.sign = sign;
                sim.late = late;
                tmc::Table t;
                for (Coil c : order) {
                    bool ok = tmc::turnTo(
                        t, c, [&](int32_t v, uint32_t ms) { return sim.move(v, ms); },
                        [&](uint32_t& v) { return sim.read(v); });
                    assert(ok);
                    uint32_t now = 0;
                    sim.read(now);
                    assert(t.mscnt == now);
                    int d = tmc::turnDistance(t.mscnt, c);
                    if (d < 0) d = -d;
                    if (d > worst) worst = d;
                }
                // It learned the way the table counts and the rate.
                assert(t.dir == sign);
                double ns = 1e9 / (tmc::kTurnVactual * hz / 16777216.0);
                assert(t.stepNs > ns * 0.9 && t.stepNs < ns * 1.15);
                // A reversal: half a turn at the learned rate lands on the
                // same coil.
                uint16_t before = t.mscnt;
                sim.pos += sign * (double)tmc::kFlipVactual * hz / 16777216.0 *
                           tmc::flipUs(t.stepNs) / 1e6;
                uint32_t after = 0;
                sim.read(after);
                int off = (int)tmc::stepsBetween((uint16_t)((before + 512) & 1023), (uint16_t)after);
                assert(off <= 40);
            }
    printf("turns: worst %d microsteps off the spot (tolerance %u)\n", worst,
           tmc::kTurnTolerance);
    assert(worst <= 2 * tmc::kTurnTolerance);
    // Without a reading the nominal end counts.
    SimTable deaf;
    deaf.reads = false;
    tmc::Table t;
    assert(!tmc::turnTo(
        t, Coil::B, [&](int32_t v, uint32_t ms) { return deaf.move(v, ms); },
        [&](uint32_t& v) { return deaf.read(v); }));
    assert(t.mscnt == 768 || t.mscnt == 256);
    assert(tmc::ampPermille(t.mscnt, Coil::B) == 1000);
}

void voltage() {
    // The coils' shares along the sine table: B |sin|, A |cos|, both at
    // once the larger of the two.
    assert(tmc::ampPermille(0, Coil::B) == 0 && tmc::ampPermille(512, Coil::B) == 0);
    assert(tmc::ampPermille(256, Coil::B) == 1000 && tmc::ampPermille(768, Coil::B) == 1000);
    assert(tmc::ampPermille(1024 + 256, Coil::B) == 1000);
    assert(tmc::ampPermille(0, Coil::A) == 1000 && tmc::ampPermille(512, Coil::A) == 1000);
    assert(tmc::ampPermille(256, Coil::A) == 0 && tmc::ampPermille(768, Coil::A) == 0);
    for (uint16_t m : {128, 384, 640, 896}) assert(tmc::ampPermille(m, Coil::AB) == 707);
    assert(tmc::ampPermille(0, Coil::AB) == 1000 && tmc::ampPermille(256, Coil::AB) == 1000);
    // Within the tolerance a coil keeps 99.5 %, the other gets 10 % at most.
    assert(tmc::ampPermille(256 + tmc::kTurnTolerance, Coil::B) >= 995);
    assert(tmc::ampPermille(256 + tmc::kTurnTolerance, Coil::A) <= 100);
    // PWM_OFS and back: never above mv, and within one step below it wherever
    // it is below the limit.
    for (uint16_t vs = 3000; vs <= 4600; vs += 100)
        for (uint16_t mv = 500; mv <= kMaxMv; mv += 10)
            for (uint16_t amp : {1000, 950, 924, 707}) {
                uint8_t ofs = tmc::pwmOfs(mv, vs, amp);
                uint16_t got = tmc::coilMv(ofs, vs, amp);
                assert(got <= mv);
                if (ofs < 255) assert(got + tmc::coilMv(1, vs, amp) + 2 >= mv);
            }
    assert(tmc::pwmOfs(0, 3700, 1000) == 0 && tmc::pwmOfs(3000, 0, 1000) == 0);
    assert(tmc::pwmOfs(3000, 3700, 0) == 0);

    // Distances to a coil's spots, the short way round.
    assert(tmc::turnDistance(0, Coil::B) == -256 && tmc::turnDistance(0, Coil::A) == 0);
    assert(tmc::turnDistance(100, Coil::A) == -100 && tmc::turnDistance(300, Coil::A) == 212);
    assert(tmc::turnDistance(600, Coil::A) == -88 && tmc::turnDistance(1000, Coil::A) == 24);
    assert(tmc::turnDistance(192, Coil::B) == 64 && tmc::turnDistance(832, Coil::B) == -64);
    assert(tmc::turnDistance(256, Coil::AB) == -128 && tmc::turnDistance(140, Coil::AB) == -12);
    assert(tmc::turnDistance(0, Coil::AB) == -128 && tmc::turnDistance(1000, Coil::AB) == -104);
    for (uint16_t m = 0; m < 1024; m++)
        for (Coil c : {Coil::A, Coil::B, Coil::AB}) {
            int d = tmc::turnDistance(m, c);
            uint16_t to = (uint16_t)((m + d) & 1023);
            assert(tmc::turnDistance(to, c) == 0);
            assert(d >= (c == Coil::AB ? -128 : -256) && d < (c == Coil::AB ? 128 : 256));
            assert(tmc::ampPermille(to, c) == (c == Coil::AB ? 707 : 1000));
        }
    assert(tmc::stepsBetween(10, 1000) == 34 && tmc::stepsBetween(1000, 10) == 34);
    assert(tmc::countDir(0, 256, tmc::kTurnVactual) == 1);
    assert(tmc::countDir(0, 768, tmc::kTurnVactual) == -1);
    assert(tmc::countDir(256, 0, -tmc::kTurnVactual) == 1);
    assert(tmc::countDir(256, 256, tmc::kTurnVactual) == 0);
    // A move: the sign for the way the table counts, the time at the rate.
    tmc::Move m = tmc::moveBy(256, 0, tmc::kStepNs);
    assert(m.vactual == tmc::kTurnVactual && m.ms == tmc::kTurnMs);
    m = tmc::moveBy(256, -1, tmc::kStepNs);
    assert(m.vactual == -tmc::kTurnVactual && m.ms == tmc::kTurnMs);
    m = tmc::moveBy(-128, 1, tmc::kStepNs);
    assert(m.vactual == -tmc::kTurnVactual && m.ms == 10);
    assert(tmc::moveBy(3, 1, tmc::kStepNs).ms == 1 && tmc::moveBy(0, 1, tmc::kStepNs).ms == 0);
    assert(tmc::flipUs(tmc::kStepNs) == 5000);

    turns();

    // Low battery: Stark reaches what VSYS allows.
    assert(tmc::pwmOfs(3300, 3000, 1000) == 255);

    // The table in docs/vibration.md ("Ansteuerung"): PWM_OFS per level and
    // VSYS, and the voltage that comes out.
    printf("VSYS  ");
    for (uint8_t l = 1; l <= kLevelMax; l++) printf("  L%u %4u mV  ", l, levelMv(l));
    printf("  kick %u mV\n", kMaxMv);
    for (uint16_t vs : {3000, 3400, 3700, 4000, 4200, 4600}) {
        printf("%4u ", vs);
        for (uint8_t l = 1; l <= kLevelMax; l++) {
            uint8_t ofs = tmc::pwmOfs(levelMv(l), vs, 1000);
            printf("  ofs %3u = %4u", ofs, tmc::coilMv(ofs, vs, 1000));
        }
        uint8_t k = tmc::pwmOfs(kMaxMv, vs, 1000);
        printf("  ofs %3u = %4u\n", k, tmc::coilMv(k, vs, 1000));
    }
}

// `test vibration` through a real link.
struct Port : game::Link::Writer {
    std::string out;
    int availableForWrite() override { return 4096; }
    void write(const char* data, size_t len) override { out.append(data, len); }
};

struct TestExt : game::Link::Extension {
    fleet::VibrationTest* t = nullptr;
    Scope scope(const char* ns) const override {
        return strcmp(ns, "test") == 0 ? Scope::Device : Scope::None;
    }
    const char* names() const override { return "test"; }
    void addSpaces(JsonObject spaces) override { spaces["test"] = 0; }
    void command(game::Link& link, const char*, const char* cmd, JsonObjectConst o,
                 const game::ReqId& id, uint32_t now) override {
        if (!t->command(link, cmd, o, id, now))
            link.error(id, "unknown_cmd", "test", cmd, nullptr, "unknown");
    }
    void onHello() override {}
    void flushTable(game::Link&, uint32_t) override {}
};

struct Harness {
    game::Bridge bridge;
    game::Link link;
    Port port;
    TestExt ext;
    fleet::VibrationTest test;
    caps::Ident ident{};
    uint32_t now = 1000;
    size_t read = 0;
    struct Played {
        uint8_t pattern;
        uint8_t level;
        uint8_t motors;
        std::vector<RawStep> steps;
        uint32_t at;
    };
    std::vector<Played> played;
    int ends = 0;
    uint8_t stored = 2;
    uint8_t storedMotors = 1;

    explicit Harness(bool driver = true) {
        static const uint8_t kMac[6] = {0x10, 0xbd, 0xa3, 0x00, 0x00, 0x02};
        game::Bridge::Io bio;
        bio.send = [](const uint8_t*, size_t) {};
        bio.setChannel = [](uint8_t) {};
        bio.enterQuiet = [] {};
        bio.leaveQuiet = [] {};
        bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        game::Link::Io lio;
        lio.fwBuild = [] { return 1u; };
        lio.ident = [this]() -> const caps::Ident& { return ident; };
        bridge.begin(bio, &link);
        link.begin(&bridge, &port, lio, kMac);
        ext.t = &test;
        link.setExtension(&ext);
        fleet::VibrationTest::Io io;
        if (driver) {
            io.play = [this](uint8_t p, uint8_t l, uint8_t m) {
                played.push_back({p, l, m, {}, now});
                return true;
            };
            io.steps = [this](const RawStep* st, uint8_t n) {
                played.push_back({0, 0, 0, std::vector<RawStep>(st, st + n), now});
                return true;
            };
            io.end = [this]() { ends++; };
            io.status = [](fleet::VibrationTest::Status& s) {
                s.found = true;
                s.version = 0x40;
                s.readsOk = true;
                s.ifcnt = 5;
                s.mscnt = 258;
                s.amp = 1000;
                s.coil = Coil::A;
                s.wakes = 1;
                s.vsysMv = 3712;
            };
            io.level = [this]() { return stored; };
            io.setLevel = [this](uint8_t l) {
                stored = l;
                return true;
            };
            io.motors = [this]() { return storedMotors; };
            io.setMotors = [this](uint8_t m) {
                storedMotors = m;
                return true;
            };
        }
        test.begin(io);
    }

    void send(const char* line) {
        for (const char* c = line; *c; c++) link.feedByte((uint8_t)*c, now);
        link.feedByte('\n', now);
        link.tick(now);
    }
    void step(uint32_t ms) {
        now += ms;
        test.tick(link, now);
        link.tick(now);
    }
    std::vector<std::string> lines() {
        std::vector<std::string> r;
        while (read < port.out.size()) {
            size_t end = port.out.find('\n', read);
            if (end == std::string::npos) break;
            r.push_back(port.out.substr(read, end - read));
            read = end + 1;
        }
        return r;
    }
    std::string last(const char* ev) {
        std::string found;
        std::string want = std::string("\"ev\":\"") + ev + "\"";
        for (const std::string& l : lines())
            if (l.find(want) != std::string::npos) found = l;
        return found;
    }
};

JsonDocument parse(const std::string& line) {
    JsonDocument d;
    assert(!deserializeJson(d, line));
    return d;
}

// Runs a test to its end: its pattern lines and the final line.
std::vector<JsonDocument> runTest(Harness& h, const char* line, JsonDocument& done) {
    h.lines();
    h.send(line);
    std::vector<JsonDocument> items;
    uint32_t lastPing = h.now;
    for (uint32_t t = 0; t < 60000 && h.test.running(); t += 10) {
        if (h.now - lastPing >= 5000) {
            h.send("{\"ns\":\"link\",\"cmd\":\"ping\"}");
            lastPing = h.now;
        }
        h.step(10);
        for (const std::string& l : h.lines()) {
            if (l.find("\"ev\":\"pattern\"") != std::string::npos) items.push_back(parse(l));
            if (l.find("\"ev\":\"vibration\"") != std::string::npos) done = parse(l);
        }
    }
    assert(!h.test.running());
    return items;
}

void testCommand() {
    {
        Harness h;
        h.send("{\"ns\":\"link\",\"cmd\":\"hello\",\"v\":0}");
        // All patterns at the stored level, one after the other.
        JsonDocument done;
        std::vector<JsonDocument> items =
            runTest(h, "{\"ns\":\"test\",\"cmd\":\"vibration\",\"id\":4}", done);
        assert(items.size() == kPatternCount - 1 && h.played.size() == kPatternCount - 1);
        for (uint8_t i = 0; i < items.size(); i++) {
            assert(items[i]["i"] == i && items[i]["n"] == kPatternCount - 1);
            assert(items[i]["pattern"] == patternDef((Pattern)(i + 1)).name);
            assert(items[i]["level"] == 2 && items[i]["ok"] == true);
            assert(items[i]["motors"] == 1);  // the stored number
            assert(h.played[i].pattern == i + 1 && h.played[i].level == 2);
            assert(h.played[i].motors == 0);
            if (i > 0) {
                // The previous pattern, then the gap.
                assert(h.played[i].at - h.played[i - 1].at >=
                       patternMs((Pattern)i, 2) + fleet::VibrationTest::kGapMs);
            }
        }
        assert(done["ok"] == true && done["id"] == 4 && done["n"] == kPatternCount - 1);
        assert(done["found"] == true && done["version"] == 64 && done["ifcnt"] == 5);
        assert(done["mscnt"] == 258 && done["amp"] == 1000 && done["vsys"] == 3712);
        assert(done["coil"] == "A");
        assert(h.ends == 1);

        // One pattern at a level.
        h.played.clear();
        items = runTest(h,
                        "{\"ns\":\"test\",\"cmd\":\"vibration\",\"pattern\":\"winner\","
                        "\"level\":3}",
                        done);
        assert(items.size() == 1 && h.played.size() == 1);
        assert(h.played[0].pattern == (uint8_t)Pattern::Winner && h.played[0].level == 3);

        // A pattern for two motors, whatever the device stores.
        h.played.clear();
        items = runTest(h,
                        "{\"ns\":\"test\",\"cmd\":\"vibration\",\"pattern\":\"double\","
                        "\"motors\":2}",
                        done);
        assert(items.size() == 1 && items[0]["motors"] == 2);
        assert(h.played.size() == 1 && h.played[0].motors == 2 && h.storedMotors == 1);

        // Stored level off: the test still runs, at the default level.
        h.stored = kLevelOff;
        h.played.clear();
        runTest(h, "{\"ns\":\"test\",\"cmd\":\"vibration\",\"pattern\":\"tap\"}", done);
        assert(h.played.size() == 1 && h.played[0].level == kLevelDefault);

        // A raw pulse, on B unless it names a coil.
        h.played.clear();
        items = runTest(h, "{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":2300,\"ms\":400}", done);
        assert(items.size() == 1 && items[0]["mv"] == 2300 && items[0]["ms"] == 400);
        assert(items[0]["coil"] == "B");
        assert(h.played.size() == 1 && h.played[0].pattern == 0);
        assert(h.played[0].steps.size() == 1 && h.played[0].steps[0].mv == 2300);
        assert(h.played[0].steps[0].ms == 400 && h.played[0].steps[0].coil == Coil::B);
        h.played.clear();
        items = runTest(h,
                        "{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":900,\"to\":2600,"
                        "\"ms\":1500,\"coil\":\"AB\"}",
                        done);
        assert(items[0]["coil"] == "AB" && items[0]["ms"] == 1500);
        assert(h.played[0].steps[0].to == 2600 && h.played[0].steps[0].coil == Coil::AB);

        // Steps: a kick, slow running, a brake, a pause, the other motor.
        h.played.clear();
        uint32_t before = h.now;
        items = runTest(h,
                        "{\"ns\":\"test\",\"cmd\":\"vibration\",\"steps\":["
                        "{\"mv\":3300,\"ms\":100},{\"mv\":900,\"ms\":900},"
                        "{\"mv\":3300,\"ms\":25,\"flip\":true},{\"ms\":300},"
                        "{\"mv\":2000,\"ms\":300,\"coil\":\"A\"}]}",
                        done);
        assert(items.size() == 1 && items[0]["steps"] == 5 && items[0]["ms"] == 1625);
        assert(h.played.size() == 1 && h.played[0].steps.size() == 5);
        const std::vector<RawStep>& st = h.played[0].steps;
        assert(st[0].mv == 3300 && st[1].mv == 900 && st[2].flip && !st[1].flip);
        assert(st[3].mv == 0 && st[3].ms == 300 && st[4].coil == Coil::A);
        assert(h.now - before >= 1625 + fleet::VibrationTest::kGapMs);

        // Wrong fields.
        const char* bad[][2] = {
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"pattern\":\"boom\"}", "pattern"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"pattern\":3}", "pattern"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"level\":0}", "level"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"level\":4}", "level"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":3400,\"ms\":100}", "mv"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":400,\"ms\":100}", "mv"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":2000}", "ms"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":2000,\"ms\":5}", "ms"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":2000,\"ms\":100,\"pattern\":\"tap\"}",
             "pattern"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":2000,\"ms\":100,\"level\":2}", "level"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"ms\":100}", "mv"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"motors\":3}", "motors"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":2000,\"ms\":100,\"motors\":2}",
             "motors"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":2000,\"ms\":100,\"coil\":\"C\"}",
             "coil"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":2000,\"ms\":100,\"to\":3400}", "to"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"mv\":2000,\"ms\":100,\"flip\":1}", "flip"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"steps\":[]}", "steps"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"steps\":[{\"ms\":100}]}", "steps"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"steps\":[{\"mv\":900}]}", "steps"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"steps\":[{\"ms\":100,\"coil\":\"A\"},"
             "{\"mv\":900,\"ms\":100}]}",
             "steps"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"steps\":[1]}", "steps"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"steps\":[{\"mv\":900,\"ms\":100}],"
             "\"mv\":900}",
             "steps"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"steps\":[{\"mv\":900,\"ms\":100}],"
             "\"pattern\":\"tap\"}",
             "pattern"},
            {"{\"ns\":\"test\",\"cmd\":\"vibration\",\"steps\":["
             "{\"mv\":900,\"ms\":10},{\"mv\":900,\"ms\":10},{\"mv\":900,\"ms\":10},"
             "{\"mv\":900,\"ms\":10},{\"mv\":900,\"ms\":10},{\"mv\":900,\"ms\":10},"
             "{\"mv\":900,\"ms\":10},{\"mv\":900,\"ms\":10},{\"mv\":900,\"ms\":10}]}",
             "steps"},
        };
        for (auto& b : bad) {
            h.lines();
            h.send(b[0]);
            JsonDocument e = parse(h.last("error"));
            assert(e["code"] == "bad_field" && e["field"] == b[1]);
            assert(!h.test.running());
        }

        // Busy, then stopped early.
        h.played.clear();
        h.send("{\"ns\":\"test\",\"cmd\":\"vibration\"}");
        h.step(10);
        assert(h.test.running());
        h.lines();
        h.send("{\"ns\":\"test\",\"cmd\":\"vibration\"}");
        assert(parse(h.last("error"))["code"] == "busy");
        int ends = h.ends;
        h.send("{\"ns\":\"test\",\"cmd\":\"vibration-end\"}");
        JsonDocument e = parse(h.last("vibration-end"));
        assert(e["ok"] == true && e["stopped"] == true);
        assert(!h.test.running() && h.ends == ends + 1);
        h.send("{\"ns\":\"test\",\"cmd\":\"vibration-end\"}");
        assert(parse(h.last("vibration-end"))["stopped"] == false);
        // The link closing stops a run without a result.
        h.send("{\"ns\":\"test\",\"cmd\":\"vibration\"}");
        h.step(10);
        h.test.abort();
        assert(!h.test.running() && h.ends == ends + 2);
    }
    {
        // No driver.
        Harness none(false);
        none.send("{\"ns\":\"link\",\"cmd\":\"hello\",\"v\":0}");
        none.lines();
        none.send("{\"ns\":\"test\",\"cmd\":\"vibration\"}");
        assert(parse(none.last("error"))["code"] == "no_vibration");
        assert(!none.test.running());
    }
}

}  // namespace

int main() {
    patterns();
    sequencer();
    twoMotors();
    rules();
    crc();
    chip();
    voltage();
    testCommand();
    printf("vibration_test: ok\n");
    return 0;
}
