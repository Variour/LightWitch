// Host test: Töne of the session (owner, 2026-12-16). The bridge carries a
// game::Tones in QuizState flags2 bits 1-2 (kState2Tones) with every state;
// each member's GameSounds plays
// - Alle: every cue (0, also from bridges before then),
// - Nur Sieger:innen: only `right` and `winner`,
// - Aus: none.
// The join cue waits for the session's first state, so it follows the Töne.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/session_tones_test.cpp -lmbedcrypto -o /tmp/stt
//   && /tmp/stt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <deque>
#include <vector>

#include "../../src/game/Bridge.h"
#include "../../src/game/GameSounds.h"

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
    void choiceRound() {
        Bridge::RoundCmd c;
        c.round = ++round;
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

    bool heard(int i, sound::Cue c) const {
        for (sound::Cue x : played[i])
            if (x == c) return true;
        return false;
    }
    void clear() {
        for (auto& p : played) p.clear();
    }
};

void encoding() {
    assert(tonesOf(0) == Tones::All);
    assert(tonesOf(kState2Raise) == Tones::All);
    for (uint8_t t = 0; t < kTonesCount; t++) {
        assert(tonesOf(tonesBits((Tones)t)) == (Tones)t);
        assert(tonesOf((uint8_t)(tonesBits((Tones)t) | kState2Raise)) == (Tones)t);
        assert((tonesBits((Tones)t) & kState2Raise) == 0);
    }
    // The value 3 is none of them: all, as before.
    assert(tonesOf((uint8_t)(3 << kState2TonesShift)) == Tones::All);
    for (uint8_t c = 1; c < sound::kCueCount; c++) {
        sound::Cue cue = (sound::Cue)c;
        assert(GameSounds::allowed(Tones::All, cue));
        assert(!GameSounds::allowed(Tones::Off, cue));
        assert(GameSounds::allowed(Tones::Winners, cue) ==
               (cue == sound::Cue::Right || cue == sound::Cue::Winner));
    }
}

void all() {
    Air a;
    a.begin(Tones::All);
    for (int i = 0; i < kDevices; i++) {
        assert(a.dev[i].round().tones == Tones::All);
        assert(a.heard(i, sound::Cue::Join));
    }
    a.clear();
    a.choiceRound();
    assert(a.heard(0, sound::Cue::Start) && a.heard(0, sound::Cue::Lock));
    assert(a.heard(0, sound::Cue::Right) && !a.heard(0, sound::Cue::Wrong));
    assert(a.heard(1, sound::Cue::Wrong) && !a.heard(1, sound::Cue::Right));
}

void winners() {
    Air a;
    a.begin(Tones::Winners);
    for (int i = 0; i < kDevices; i++) {
        assert(a.dev[i].round().tones == Tones::Winners);
        assert(a.played[i].empty());  // no join cue
    }
    a.choiceRound();
    // Only the right answer sounds.
    assert(a.played[0].size() == 1 && a.played[0][0] == sound::Cue::Right);
    assert(a.played[1].empty());
}

void off() {
    Air a;
    a.begin(Tones::Off);
    a.choiceRound();
    for (int i = 0; i < kDevices; i++) assert(a.played[i].empty());
}

// Changed during the session: the next state carries it at once.
void changed() {
    Air a;
    a.begin(Tones::All);
    a.bridge.setTones(Tones::Off, a.now);
    a.run(300);
    for (int i = 0; i < kDevices; i++) assert(a.dev[i].round().tones == Tones::Off);
    a.clear();
    a.choiceRound();
    for (int i = 0; i < kDevices; i++) assert(a.played[i].empty());
    a.bridge.setTones(Tones::All, a.now);
    a.run(300);
    a.choiceRound();
    assert(a.heard(0, sound::Cue::Start) && a.heard(0, sound::Cue::Right));
}

// A new session starts with all.
void newSession() {
    Air a;
    a.begin(Tones::Off);
    assert(a.bridge.tones() == Tones::Off);
    assert(a.bridge.end(ReqId{}, a.now) == Bridge::Err::None);
    a.run(kEndReleaseMs + 500);
    assert(!a.bridge.active());
    assert(a.bridge.session(kSession + 1, kChannel, 0, false, a.now) == Bridge::Err::None);
    assert(a.bridge.tones() == Tones::All);
}

}  // namespace

int main() {
    encoding();
    all();
    winners();
    off();
    changed();
    newSession();
    printf("session_tones_test: ok\n");
    return 0;
}
