// Host test: the answer keys' colours of a design (owner, 2026-12-18). The
// hub takes them from its card (stil.json "tasten" "led") and its bridge
// sends them with the companions of each QuizState (QuizKeyColors, type 68);
// every member draws its answer keys in them (directionRgb()) until it joins
// another session. A bridge without key colours sends no such frame.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/key_colors_test.cpp -lmbedcrypto -o /tmp/kct
//   && /tmp/kct
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <deque>
#include <vector>

#include "../../src/core/CoreLink.h"
#include "../../src/game/Bridge.h"
#include "../../src/game/GameRender.h"

using namespace game;

namespace {

const uint16_t kSession = 9;
const uint8_t kChannel = 6;
const int kDevices = 2;

// A design's LED colours: up, right, down, left, enter.
const uint8_t kOwn[kKeyColorCount][3] = {
    {128, 64, 255}, {0, 200, 200}, {255, 128, 0}, {255, 255, 255}, {10, 20, 30}};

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

struct Air {
    Bridge bridge;
    Heard listener;
    Participant dev[kDevices];
    uint8_t mac[kDevices][6];
    std::deque<Frame> q;
    uint32_t now = 1000;
    int keyFrames = 0;

    void begin(const uint8_t (*keys)[3]) {
        Bridge::Io bio;
        bio.send = [this](const uint8_t* d, size_t len) {
            if (d[0] == kMsgQuizKeyColors) {
                assert(len == sizeof(QuizKeyColorsMsg));
                assert(quizFrameLenOk(d, len));
                keyFrames++;
            }
            q.push_back({std::vector<uint8_t>(d, d + len), true});
        };
        bio.setChannel = [](uint8_t) {};
        bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };
        bridge.begin(bio, &listener);
        bridge.setKeyColors(keys);
        assert(bridge.session(kSession, kChannel, 0, /*login=*/false, now) == Bridge::Err::None);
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
        }
        run(kStatusPeriodMs + kStatusJitterMs + 100);
    }

    void run(uint32_t ms) {
        uint32_t end = now + ms;
        while ((int32_t)(now - end) < 0) {
            now += 5;
            bridge.tick(now);
            for (Participant& p : dev) p.tick(now);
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
};

bool same(Rgb a, Rgb b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
Rgb own(int slot) { return {kOwn[slot][0], kOwn[slot][1], kOwn[slot][2]}; }

const Key kOrder[kKeyColorCount] = {Key::Up, Key::Right, Key::Down, Key::Left, Key::Enter};

void frame() {
    static_assert(sizeof(QuizKeyColorsMsg) == 29, "head 12, session 2, 5 x rgb");
    assert(isQuizType(kMsgQuizKeyColors));
    QuizKeyColorsMsg m{};
    m.h.type = kMsgQuizKeyColors;
    assert(quizFrameNeed((const uint8_t*)&m, sizeof(m)) == sizeof(m));
    assert(!quizFrameLenOk((const uint8_t*)&m, sizeof(m) - 1));
    // A later version may add fields at the end.
    uint8_t longer[sizeof(m) + 4] = {};
    memcpy(longer, &m, sizeof(m));
    assert(quizFrameLenOk(longer, sizeof(longer)));
    // On air it travels as a message of the quiz module (core::Link::wrap),
    // as the scale's palette does.
    core::Module mod;
    assert(core::moduleOfType(kMsgQuizKeyColors, mod) && mod == core::Module::Quiz);
    assert(core::moduleOfType(kMsgQuizPalette, mod) && mod == core::Module::Quiz);
}

void builtIn() {
    Air a;
    a.begin(nullptr);
    a.run(3000);
    assert(a.keyFrames == 0);
    Rgb px[kZones.count];
    renderParticipantState(a.dev[0], a.now, px);
    assert(!a.dev[0].keyColors().set);
    for (Key k : kOrder) assert(same(directionRgb(k), builtInDirectionRgb(k)));
}

void design() {
    Air a;
    a.begin(kOwn);
    assert(a.bridge.keyColorsSet());
    assert(a.keyFrames > 0);
    for (Participant& p : a.dev) {
        assert(p.keyColors().set);
        for (int i = 0; i < kKeyColorCount; i++) assert(same(p.keyColors().rgb[i], own(i)));
    }
    Rgb px[kZones.count];
    renderParticipantState(a.dev[1], a.now, px);
    for (int i = 0; i < kKeyColorCount; i++) assert(same(directionRgb(kOrder[i]), own(i)));
    assert(same(directionRgb(Key::Buzz), builtInDirectionRgb(Key::Buzz)));
    assert(same(freeAnswerRgb(Key::Up), scaleRgb(own(0), kLevelFree)));

    // The companions carry them again every kCompanionRefreshMs.
    int before = a.keyFrames;
    a.run(kCompanionRefreshMs + 500);
    assert(a.keyFrames > before);

    // A device outside the session draws the built-in colours.
    Participant fresh;
    Participant::Io io;
    io.send = [](const uint8_t*, size_t) {};
    io.setChannel = [](uint8_t) {};
    io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
    io.restart = [] {};
    fresh.begin(io, a.mac[0], 1, 0, 0, Participant::Naming::None, a.now);
    renderParticipantState(fresh, a.now, px);
    for (Key k : kOrder) assert(same(directionRgb(k), builtInDirectionRgb(k)));

    // Taken away at the hub: no more frames.
    a.bridge.setKeyColors(nullptr);
    before = a.keyFrames;
    a.run(kCompanionRefreshMs + 500);
    assert(a.keyFrames == before);
}

}  // namespace

int main() {
    frame();
    builtIn();
    design();
    printf("key_colors_test: ok\n");
    return 0;
}
