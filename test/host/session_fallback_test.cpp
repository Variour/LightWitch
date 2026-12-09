// Host test: a device whose session goes silent falls back to normal by
// itself (game/Participant.h, kAutoReleaseMs and kForeignSessionMs).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/session_fallback_test.cpp -o /tmp/sft
//   /tmp/sft
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/game/Participant.h"

using namespace game;
using S = Participant::State;

static const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
static const uint8_t kChannel = 6;

template <typename M>
static M frame(uint8_t type, uint16_t session) {
    M m{};
    m.h.type = type;
    m.h.proto = kProto;
    m.h.origin = 0;
    m.session = session;
    return m;
}

static void invite(Participant& p, uint16_t session, uint32_t now) {
    QuizInviteMsg m = frame<QuizInviteMsg>(kMsgQuizInvite, session);
    m.channel = kChannel;
    p.onFrame((const uint8_t*)&m, sizeof(m), -40, now);
}

// A member of session 7: booted with it stored, heard it again, admitted.
static void member(Participant& p, bool& restarted, uint32_t now) {
    Participant::Io io;
    io.send = [](const uint8_t*, size_t) {};
    io.setChannel = [](uint8_t) {};
    io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
    io.restart = [&restarted] { restarted = true; };
    p.begin(io, kMac, 3, 7, kChannel, Participant::Naming::Named, now);
    assert(p.state() == S::RejoinListen);
    invite(p, 7, now);
    assert(p.state() == S::Joining);
    QuizAdmitMsg a = frame<QuizAdmitMsg>(kMsgQuizAdmit, 7);
    memcpy(a.mac, kMac, 6);
    a.number = 3;
    p.onFrame((const uint8_t*)&a, sizeof(a), -40, now);
    assert(p.state() == S::Member);
}

// Its session silent for kAutoReleaseMs: the device leaves and restarts.
static void silent() {
    Participant p;
    bool restarted = false;
    member(p, restarted, 1000);
    p.tick(1000 + kAutoReleaseMs - 1);
    assert(p.state() == S::Member);
    p.tick(1000 + kAutoReleaseMs);
    assert(p.state() == S::Leaving);
    p.tick(1000 + kAutoReleaseMs + kLeaveRestartDelayMs);
    assert(restarted);
}

// Another session's invite: ignored while its own session is heard, taken
// as the end of it after kForeignSessionMs of silence.
static void foreign() {
    Participant p;
    bool restarted = false;
    member(p, restarted, 1000);
    invite(p, 8, 1000 + kForeignSessionMs - 1);
    assert(p.state() == S::Member);
    invite(p, 7, 1000 + kForeignSessionMs);  // its own session again
    invite(p, 8, 1000 + 2 * kForeignSessionMs - 1);
    assert(p.state() == S::Member);
    invite(p, 8, 1000 + 2 * kForeignSessionMs);
    assert(p.state() == S::Leaving);
}

int main() {
    silent();
    foreign();
    printf("session_fallback_test: ok\n");
    return 0;
}
