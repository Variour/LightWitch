// Host test: the vibration motor in a session (docs/vibration.md). GameSounds
// hands every cue to Out::feel, whatever the session's Töne. An anonymous
// player feels the own input go in (lock), never a result (right, wrong).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/vibration_cues_test.cpp -lmbedcrypto -o /tmp/vct
//   && /tmp/vct
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <deque>
#include <vector>

#include "../../src/game/Bridge.h"
#include "../../src/game/GameSounds.h"
#include "../../src/vibration/Patterns.h"

using namespace game;

namespace {

const uint16_t kSession = 9;
const uint8_t kChannel = 6;
const int kDevices = 2;

struct Frame {
    std::vector<uint8_t> d;
    bool fromBridge;
};

struct Heard : Bridge::Listener {
    void onJoin(const Bridge::JoinInfo&) override {}
    void onAdmitted(const ReqId&, const uint8_t*, uint16_t) override {}
    void onAdmitTimeout(const ReqId&, const uint8_t*, uint16_t) override {}
    void onSessionEnded(const ReqId&) override {}
    void onTeacher(uint16_t, const uint8_t*, uint8_t, bool) override {}
};

// A bridge and kDevices members (numbers 1-2), each with its game sounds.
struct Air {
    Bridge bridge;
    Heard listener;
    Participant dev[kDevices];
    GameSounds sounds[kDevices];
    std::vector<sound::Cue> played[kDevices];
    std::vector<sound::Cue> felt[kDevices];
    uint8_t mac[kDevices][6];
    std::deque<Frame> q;
    uint32_t now = 1000;
    uint16_t round = 0;

    void begin(Tones t) {
        Bridge::Io bio;
        bio.send = [this](const uint8_t* d, size_t len) {
            q.push_back({std::vector<uint8_t>(d, d + len), true});
        };
        bio.setChannel = [](uint8_t) {};
        bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        bridge.begin(bio, &listener);
        assert(bridge.session(kSession, kChannel, 0, /*login=*/false, now) == Bridge::Err::None);
        assert(bridge.tones() == Tones::All);
        bridge.setTones(t, now);
        for (int i = 0; i < kDevices; i++) {
            uint8_t m[6] = {0x10, 0x20, 0x30, 0x40, 0x50, (uint8_t)(0x60 + i)};
            memcpy(mac[i], m, 6);
            Participant::Io io;
            io.send = [this](const uint8_t* d, size_t len) {
                q.push_back({std::vector<uint8_t>(d, d + len), false});
            };
            io.setChannel = [](uint8_t) {};
            io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
            io.restart = [] {};
            dev[i].begin(io, mac[i], (uint16_t)(i + 1), kSession, kChannel,
                         Participant::Naming::Named, now);
            GameSounds::Out out;
            out.play = [this, i](sound::Cue c, uint32_t) { played[i].push_back(c); };
            out.stop = [](sound::Cue) {};
            out.feel = [this, i](sound::Cue c) { felt[i].push_back(c); };
            sounds[i].begin(out);
            sounds[i].tick(dev[i], now);
            QuizInviteMsg inv{};
            inv.h.type = kMsgQuizInvite;
            inv.h.proto = kProto;
            inv.session = kSession;
            inv.channel = kChannel;
            dev[i].onFrame((const uint8_t*)&inv, sizeof(inv), -40, now);
            QuizAdmitMsg a{};
            a.h.type = kMsgQuizAdmit;
            a.h.proto = kProto;
            a.session = kSession;
            memcpy(a.mac, mac[i], 6);
            a.number = (uint16_t)(i + 1);
            dev[i].onFrame((const uint8_t*)&a, sizeof(a), -40, now);
            assert(dev[i].state() == Participant::State::Member);
            dev[i].onRawLage(Lage::Hochkant, now);
        }
        run(kLageSettleMs + 100);
        run(kStatusPeriodMs + kStatusJitterMs + 100);
        for (int i = 0; i < kDevices; i++) assert(bridge.device((uint16_t)(i + 1))->macKnown);
    }

    void run(uint32_t ms) {
        uint32_t end = now + ms;
        while ((int32_t)(now - end) < 0) {
            now += 5;
            bridge.tick(now);
            for (int i = 0; i < kDevices; i++) {
                dev[i].tick(now);
                sounds[i].tick(dev[i], now);
            }
            while (!q.empty()) {
                Frame f = q.front();
                q.pop_front();
                if (f.fromBridge) {
                    for (Participant& p : dev) p.onFrame(f.d.data(), f.d.size(), -40, now);
                } else {
                    bridge.onFrame(f.d.data(), f.d.size(), -40, now);
                }
            }
        }
    }

    // A choice round with Up and Down: dev 0 answers Up (right), dev 1 Down;
    // the round closes with Up right.
    void choiceRound(bool anonymous = false) {
        Bridge::RoundCmd c;
        c.round = ++round;
        c.anonymous = anonymous;
        c.type = RoundType::Choice;
        c.phase = Phase::Open;
        c.keyMask = (1u << (uint8_t)Key::Up) | (1u << (uint8_t)Key::Down);
        setKeyColor(c.keyColor, (uint8_t)Key::Up, (uint8_t)Color::Green);
        setKeyColor(c.keyColor, (uint8_t)Key::Down, (uint8_t)Color::Red);
        bool changed = false;
        assert(bridge.round(c, now, changed) == Bridge::Err::None);
        run(300);
        press(0, Key::Up);
        press(1, Key::Down);
        c.phase = Phase::Closed;
        c.correct = (uint8_t)Key::Up;  // the key value of Up
        assert(bridge.round(c, now, changed) == Bridge::Err::None);
        run(500);
    }

    void press(int i, Key k) {
        dev[i].onKey(k, true, now, now);
        run(60);
        dev[i].onKey(k, false, now, now);
        run(300);
    }

    static bool has(const std::vector<sound::Cue>& v, sound::Cue c) {
        for (sound::Cue x : v)
            if (x == c) return true;
        return false;
    }
    bool heard(int i, sound::Cue c) const { return has(played[i], c); }
    bool feels(int i, sound::Cue c) const { return has(felt[i], c); }
    void clear() {
        for (auto& p : played) p.clear();
        for (auto& f : felt) f.clear();
    }
};

// Töne Aus: nothing sounds, the motor still gets the own input and result.
void tonesOff() {
    Air a;
    a.begin(Tones::Off);
    for (int i = 0; i < kDevices; i++) {
        assert(a.played[i].empty());
        assert(a.feels(i, sound::Cue::Join));
    }
    a.clear();
    a.choiceRound();
    for (int i = 0; i < kDevices; i++) {
        assert(a.played[i].empty());
        assert(a.feels(i, sound::Cue::Lock));
    }
    assert(a.feels(0, sound::Cue::Right) && !a.feels(0, sound::Cue::Wrong));
    assert(a.feels(1, sound::Cue::Wrong) && !a.feels(1, sound::Cue::Right));
}

// Nur Sieger: the motor gets the same cues as with Alle.
void tonesWinners() {
    Air a;
    a.begin(Tones::Winners);
    a.clear();
    a.choiceRound();
    assert(a.played[0].size() == 1 && a.played[0][0] == sound::Cue::Right);
    assert(a.played[1].empty());
    assert(a.feels(0, sound::Cue::Lock) && a.feels(0, sound::Cue::Right));
    assert(a.feels(1, sound::Cue::Lock) && a.feels(1, sound::Cue::Wrong));
}

// An anonymous round: the own lock is felt and not heard, no result either way.
void anonymous() {
    Air a;
    a.begin(Tones::All);
    a.clear();
    a.choiceRound(/*anonymous=*/true);
    for (int i = 0; i < kDevices; i++) {
        assert(a.dev[i].round().anonymous);
        assert(a.feels(i, sound::Cue::Lock));
        assert(!a.heard(i, sound::Cue::Lock));
        assert(!a.feels(i, sound::Cue::Right) && !a.feels(i, sound::Cue::Wrong));
        assert(!a.heard(i, sound::Cue::Right) && !a.heard(i, sound::Cue::Wrong));
    }
    // The next round with names: heard and felt again.
    a.clear();
    a.choiceRound();
    assert(a.heard(0, sound::Cue::Lock) && a.feels(0, sound::Cue::Lock));
    assert(a.heard(0, sound::Cue::Right) && a.feels(0, sound::Cue::Right));
}

// What each cue becomes on the motor.
void mapping() {
    using vibration::fromCue;
    using vibration::Pattern;
    assert(fromCue(sound::Cue::Lock) == Pattern::Tap);
    assert(fromCue(sound::Cue::Unlock) == Pattern::Tap);
    assert(fromCue(sound::Cue::Join) == Pattern::Tap);
    assert(fromCue(sound::Cue::Done) == Pattern::Tap);
    assert(fromCue(sound::Cue::Buzz) == Pattern::Double);
    assert(fromCue(sound::Cue::Tick) == Pattern::Tick);
    assert(fromCue(sound::Cue::Right) == Pattern::Right);
    assert(fromCue(sound::Cue::Winner) == Pattern::Winner);
    assert(fromCue(sound::Cue::Wrong) == Pattern::Wrong);
    assert(fromCue(sound::Cue::Start) == Pattern::None);
    assert(fromCue(sound::Cue::End) == Pattern::None);
    assert(fromCue(sound::Cue::Hold) == Pattern::None);
    assert(fromCue(sound::Cue::Leave) == Pattern::None);
    assert(fromCue(sound::Cue::Beat) == Pattern::None);
}

}  // namespace

int main() {
    tonesOff();
    tonesWinners();
    anonymous();
    mapping();
    printf("vibration_cues_test: ok\n");
    return 0;
}
