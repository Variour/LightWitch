// Host test: login may stay open for the whole session (owner, 2026-12-10).
// The bridge leaves its channel for invites only seldom while a round runs
// (kInviteHopBusyPeriodMs), and a member says goodbye when switched off or
// when it leaves with the combination (kByeOff, kByeLeave).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/open_login_test.cpp -o /tmp/olt
//   /tmp/olt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <vector>

#include "../../src/game/Bridge.h"
#include "../../src/game/Participant.h"

using namespace game;
using S = Participant::State;

static const uint8_t kMac[6] = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60};
static const uint8_t kChannel = 6;
static const uint16_t kSession = 7;

// ── Participant ─────────────────────────────────────────────────────────────

template <typename M>
static M frame(uint8_t type, uint16_t session) {
    M m{};
    m.h.type = type;
    m.h.proto = kProto;
    m.h.origin = 0;
    m.session = session;
    return m;
}

struct Sent {
    std::vector<QuizStatusMsg> status;
};

// A member of the session: booted with it stored, heard it, admitted as 3.
static void member(Participant& p, Sent& sent, uint32_t now) {
    Participant::Io io;
    io.send = [&sent](const uint8_t* d, size_t len) {
        if (d[0] != kMsgQuizStatus || len < sizeof(QuizStatusMsg)) return;
        QuizStatusMsg m;
        memcpy(&m, d, sizeof(m));
        sent.status.push_back(m);
    };
    io.setChannel = [](uint8_t) {};
    io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
    io.restart = [] {};
    p.begin(io, kMac, 3, kSession, kChannel, Participant::Naming::Named, now);
    QuizInviteMsg inv = frame<QuizInviteMsg>(kMsgQuizInvite, kSession);
    inv.channel = kChannel;
    p.onFrame((const uint8_t*)&inv, sizeof(inv), -40, now);
    QuizAdmitMsg a = frame<QuizAdmitMsg>(kMsgQuizAdmit, kSession);
    memcpy(a.mac, kMac, 6);
    a.number = 3;
    p.onFrame((const uint8_t*)&a, sizeof(a), -40, now);
    assert(p.state() == S::Member);
}

static size_t byes(const Sent& s, uint8_t flag) {
    size_t c = 0;
    for (const QuizStatusMsg& m : s.status)
        if (m.h.flags == flag && m.h.origin == 3 && memcmp(m.mac, kMac, 6) == 0) c++;
    return c;
}

// Switched off: kByeRepeats statuses with kByeOff, and nothing else changes.
static void byeOff() {
    Participant p;
    Sent sent;
    member(p, sent, 1000);
    assert(byes(sent, kByeOff) == 0);
    p.sayBye(/*off=*/true);
    assert(byes(sent, kByeOff) == kByeRepeats);
    assert(byes(sent, kByeLeave) == 0);
    assert(p.state() == S::Member);
}

// The leave combination held kLeaveComboMs: kByeLeave, then the restart.
static void byeLeave() {
    Participant p;
    Sent sent;
    member(p, sent, 1000);
    p.onKey(Key::Buzz, true, 2000, 2000);
    p.onKey(Key::Enter, true, 2000, 2000);
    p.tick(2000 + kLeaveComboMs - 1);
    assert(p.state() == S::Member);
    assert(byes(sent, kByeLeave) == 0);
    p.tick(2000 + kLeaveComboMs);
    assert(p.state() == S::Leaving);
    assert(byes(sent, kByeLeave) == kByeRepeats);
}

// Not a member: no goodbye.
static void byeOutside() {
    Participant p;
    Sent sent;
    Participant::Io io;
    io.send = [&sent](const uint8_t* d, size_t) {
        if (d[0] == kMsgQuizStatus) sent.status.push_back(QuizStatusMsg{});
    };
    p.begin(io, kMac, 3, 0, 0, Participant::Naming::None, 1000);
    p.sayBye(true);
    assert(sent.status.empty());
}

// ── Bridge ──────────────────────────────────────────────────────────────────

struct Heard : Bridge::Listener {
    int byeOff = 0, byeLeave = 0;
    void onJoin(const Bridge::JoinInfo&) override {}
    void onAdmitted(const ReqId&, const uint8_t*, uint16_t) override {}
    void onAdmitTimeout(const ReqId&, const uint8_t*, uint16_t) override {}
    void onSessionEnded(const ReqId&) override {}
    void onTeacher(uint16_t, const uint8_t*, uint8_t, bool) override {}
    void onBye(uint16_t n, const uint8_t* mac, bool off) override {
        assert(n == 3 && memcmp(mac, kMac, 6) == 0);
        (off ? byeOff : byeLeave)++;
    }
};

struct Radio {
    std::vector<uint32_t> hops;  // when the bridge tuned to a foreign channel
    uint32_t now = 0;
};

static void bridge(Bridge& b, Radio& r, Heard& heard) {
    Bridge::Io io;
    io.send = [](const uint8_t*, size_t) {};
    io.setChannel = [&r](uint8_t ch) {
        if (ch != kChannel) r.hops.push_back(r.now);
    };
    io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
    b.begin(io, &heard);
    assert(b.session(kSession, kChannel, 0, /*login=*/true, 0) == Bridge::Err::None);
}

static void run(Bridge& b, Radio& r, uint32_t until) {
    for (; r.now < until; r.now += 5) b.tick(r.now);
}

// Idle: a foreign channel every kInviteHopPeriodMs. A round open: one every
// kInviteHopBusyPeriodMs at most. Closed again: back to the short period.
static void hops() {
    Bridge b;
    Radio r;
    Heard heard;
    bridge(b, r, heard);
    run(b, r, 6000);
    size_t idle = r.hops.size();
    assert(idle >= 6000 / kInviteHopPeriodMs - 1);

    Bridge::RoundCmd c;
    c.round = 1;
    c.type = RoundType::Choice;
    c.phase = Phase::Open;
    c.keyMask = 0x1E;
    bool changed = false;
    assert(b.round(c, r.now, changed) == Bridge::Err::None);
    size_t from = r.hops.size();
    run(b, r, 18000);
    size_t busy = r.hops.size() - from;
    assert(busy >= 3 && busy <= 12000 / kInviteHopBusyPeriodMs + 1);
    for (size_t i = from + 1; i < r.hops.size(); i++)
        assert(r.hops[i] - r.hops[i - 1] >= kInviteHopBusyPeriodMs);

    c.phase = Phase::Closed;
    assert(b.round(c, r.now, changed) == Bridge::Err::None);
    from = r.hops.size();
    run(b, r, 24000);
    assert(r.hops.size() - from >= 6000 / kInviteHopPeriodMs - 2);
}

static QuizStatusMsg status(uint8_t bye) {
    QuizStatusMsg m{};
    m.h.type = kMsgQuizStatus;
    m.h.proto = kProto;
    m.h.origin = 3;
    m.h.dist = 1;
    m.h.flags = bye;
    m.session = kSession;
    memcpy(m.mac, kMac, 6);
    m.battery = 80;
    return m;
}

static void hear(Bridge& b, const QuizStatusMsg& m, uint32_t now) {
    b.onFrame((const uint8_t*)&m, sizeof(m), -40, now);
}

// Switched off: away at once, once for the three copies; heard again, back.
// Left at the device: its number is free.
static void bye() {
    Bridge b;
    Radio r;
    Heard heard;
    bridge(b, r, heard);
    hear(b, status(0), 100);
    assert(b.device(3) && b.device(3)->macKnown && !b.device(3)->off);

    for (int i = 0; i < kByeRepeats; i++) hear(b, status(kByeOff), 200);
    assert(heard.byeOff == 1 && heard.byeLeave == 0);
    assert(b.device(3)->macKnown && b.device(3)->off);

    hear(b, status(0), 300);
    assert(!b.device(3)->off);

    // Another device's goodbye under number 3 changes nothing.
    QuizStatusMsg other = status(kByeLeave);
    other.mac[5] ^= 1;
    hear(b, other, 350);
    assert(heard.byeLeave == 0 && b.device(3)->macKnown);

    for (int i = 0; i < kByeRepeats; i++) hear(b, status(kByeLeave), 400);
    assert(heard.byeLeave == 1);
    assert(!b.device(3)->macKnown);
}

int main() {
    byeOff();
    byeLeave();
    byeOutside();
    hops();
    bye();
    printf("open_login_test: ok\n");
    return 0;
}
