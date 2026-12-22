// Host test: buzzers without a session (docs/room-games.md): the buzzer's own
// logic (src/fleet/AsideBuzzer.h), its light (AsideRender.h), the deal of
// groups and colours and the matching of bumps (src/display/HubAsideDeal.h),
// and the hub with its buzzers over a radio that loses frames
// (src/display/HubAside.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/aside_test.cpp -o /tmp/ast && /tmp/ast
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <random>
#include <vector>

#include "../../src/display/HubAside.h"
#include "../../src/display/HubAsideWords.h"
#include "../../src/fleet/AsideBuzzer.h"
#include "../../src/fleet/AsideRender.h"

using namespace display;
using namespace fleet;
using game::Key;
using Kind = HubCmd::Kind;
using Fb = HubAsideView::Fb;
using Game = HubAsideView::Game;
using What = AsideLook::What;

namespace {

std::mt19937 gen(7);
uint32_t rnd(uint32_t lo, uint32_t hi) { return lo + gen() % (hi - lo + 1); }

// ── A room: one hub and its buzzers ─────────────────────────────────────────
struct Buzzer {
    AsideBuzzer a;
    uint8_t mac[6];
    AsideStore flash, rtc;
    uint8_t writes = 0;
    bool free = true;
    bool reach = true;     // of the hub
    bool relayed = false;  // a relay sends its frames on
    float x = 0;           // where it is, in arm lengths
};

struct Room {
    std::unique_ptr<HubAside> hub{new HubAside};
    std::vector<std::unique_ptr<Buzzer>> b;
    HubView v;
    HubAside::Store stored;
    uint32_t now = 1000;
    uint32_t epoch = 1798000000;  // UTC at now = 0
    bool clock = true;
    bool session = false;
    bool main = true;
    uint8_t loss = 0;  // percent of the frames
    bool card = true;
    int saves = 0;
    uint16_t saved[3] = {};
    uint8_t savedColors = 0;
    uint32_t upFrames = 0, downFrames = 0;

    HubAside::Io io() {
        HubAside::Io o;
        o.send = [this](const uint8_t* d, size_t n) {
            FleetAsideMsg m;
            assert(decodeFleetFrame(d, n, kMsgFleetAside, m));
            downFrames++;
            for (auto& z : b) {
                // A Feedback-Buzzer's radio listens half of every second.
                if (z->a.feedback() && (now + z->mac[5] * 370) % 1000 >= 500) continue;
                if (z->reach && rnd(1, 100) > loss) z->a.onHub(m, z->free, now);
            }
        };
        o.save = [this](uint32_t, const uint16_t* c, uint8_t colors) {
            if (!card) return false;
            saves++;
            memcpy(saved, c, sizeof(saved));
            savedColors = colors;
            return true;
        };
        o.store = [this](const HubAside::Store& s) { stored = s; };
        o.clock = [this]() { return clock ? epoch + now / 1000 : 0; };
        o.rnd = rnd;
        return o;
    }
    explicit Room(uint8_t n) {
        for (uint8_t i = 0; i < n; i++) add();
        hub->begin(io(), nullptr, now);
        view();
    }
    Buzzer& add() {
        b.emplace_back(new Buzzer);
        Buzzer& z = *b.back();
        const uint8_t mac[6] = {2, 0, 0, 0, 0, (uint8_t)(b.size())};
        memcpy(z.mac, mac, 6);
        z.a.begin(mac, rnd);
        z.x = 10.0f * b.size();
        return z;
    }
    void view() {
        v.devCount = (uint8_t)b.size();
        for (uint8_t i = 0; i < v.devCount; i++) {
            v.dev[i] = HubDev{};
            memcpy(v.dev[i].mac, b[i]->mac, 6);
            v.dev[i].state = b[i]->reach ? HubDev::State::Nearby : HubDev::State::Gone;
        }
        hub->fill(v, now);
    }
    void step() {
        now += 5;
        for (auto& z : b) {
            z->a.tick(now);
            AsideStore s;
            if (z->a.takeSave(s, now)) z->flash = s, z->writes++;
            z->a.store(z->rtc);
            FleetAsideUpMsg m;
            while (z->a.next(m, now)) {
                assert(fleetFrameLenOk((const uint8_t*)&m, sizeof(m)));
                upFrames++;
                for (auto& o : b) {
                    if (o == z || rnd(1, 100) <= loss) continue;
                    const float d = o->x > z->x ? o->x - z->x : z->x - o->x;
                    const int8_t rssi = d < 0.2f ? -25 : d < 1 ? -35 : d < 5 ? -55 : -70;
                    o->a.onBuzzer(m, rssi, true, now);
                    // The relay beside it sends the frame on, much louder.
                    if (z->relayed) o->a.onBuzzer(m, -20, false, now);
                }
                if (z->reach && rnd(1, 100) > loss) hub->onFrame(m, now);
            }
        }
        hub->tick(session, main, now);
        view();
    }
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 5) step();
    }
    void cmd(Kind k, uint8_t a = 0) {
        HubCmd c;
        c.kind = k;
        c.a = a;
        hub->handle(c, session, now);
        view();
    }
    void press(uint8_t i, Key k = Key::Buzz) {
        b[i]->a.onKey(k, true, now);
        step();
        b[i]->a.onKey(k, false, now);
    }
    // Feedback with `n` buzzers, the first ones of the room.
    void feedback(uint8_t n) {
        cmd(Kind::AsidePick, n);
        for (uint8_t i = 0; i < n; i++) {
            run(1500);
            press(i);
            run(1200);
        }
        assert(v.aside.count == n);
        cmd(Kind::AsideStart);
        run(4000);
        assert(v.aside.fb == Fb::Run);
        for (uint8_t i = 0; i < n; i++) assert(b[i]->a.feedback());
    }
    // A new hub in place of this one, with what it stored or with nothing.
    void newHub(bool same) {
        hub.reset(new HubAside);
        const HubAside::Store s = stored;
        hub->begin(io(), same ? &s : nullptr, now);
        view();
    }
};

// ── Feedback ─────────────────────────────────────────────────────────────────
void testFeedback() {
    Room r(5);
    r.feedback(3);
    assert(r.b[0]->a.value() == (uint8_t)AsideFb::Red);
    assert(r.b[1]->a.value() == (uint8_t)AsideFb::Yellow);
    assert(r.b[2]->a.value() == (uint8_t)AsideFb::Green);
    assert(!r.b[3]->a.on(r.now));  // the others are normal again
    assert(r.v.dev[1].feedback() && r.v.dev[1].asideNo() == 1 && !r.v.dev[3].feedback());
    // Any key counts, a second press within the lock does not.
    r.press(2);
    r.press(2, Key::Left);
    r.run(kAsideLockMs);
    r.press(2, Key::Enter);
    r.run(kAsideLockMs);
    r.press(1, Key::R1);
    r.run(3000);
    assert(r.v.aside.counts[0] == 0 && r.v.aside.counts[1] == 1 && r.v.aside.counts[2] == 2);
    // A session elsewhere in the room changes nothing, the counts still come.
    r.session = true;
    r.run(1000);
    r.press(2);
    r.run(3000);
    assert(r.v.aside.fb == Fb::Run && r.v.aside.counts[2] == 3);
    r.session = false;
    // End: saved once, the buzzers are normal and keep nothing.
    r.cmd(Kind::AsideEnd, 1);
    r.run(5000);
    assert(r.v.aside.fb == Fb::Done && r.v.aside.saved == HubAsideView::Saved::Yes);
    assert(r.saves == 1 && r.saved[0] == 0 && r.saved[1] == 1 && r.saved[2] == 3);
    assert(r.savedColors == 7);
    for (auto& z : r.b) assert(!z->a.on(r.now) && !z->flash.valid());
    r.cmd(Kind::AsideSeen);
    assert(r.v.aside.fb == Fb::None && !r.hub->feedbackRuns());
}

// The hub is away: the buzzers count on, also over an empty battery.
void testFeedbackAlone() {
    Room r(3);
    r.feedback(3);
    for (auto& z : r.b) z->reach = false;
    for (uint8_t i = 0; i < 12; i++) {
        r.press(2);
        r.run(1600);
    }
    // Written in batches.
    assert(r.b[2]->a.count(AsideFb::Green) == 12);
    assert(r.b[2]->writes <= 4);
    // A restart with RTC memory keeps every press, one without the batch.
    AsideBuzzer again;
    again.begin(r.b[2]->mac, rnd);
    again.restore(r.b[2]->flash, r.b[2]->rtc, r.now);
    assert(again.feedback() && again.count(AsideFb::Green) == 12);
    AsideBuzzer empty;
    empty.begin(r.b[2]->mac, rnd);
    empty.restore(r.b[2]->flash, AsideStore{}, r.now);
    assert(empty.feedback() && empty.count(AsideFb::Green) >= 8);
    // RTC memory alone, or of another run, starts nothing and adds nothing.
    AsideBuzzer none;
    none.begin(r.b[2]->mac, rnd);
    none.restore(AsideStore{}, r.b[2]->rtc, r.now);
    assert(!none.feedback());
    // The last presses go to flash a minute after the first of them.
    r.run(kAsideSaveMs + 100);
    assert(r.b[2]->flash.counts[2] == 12 && !r.b[2]->a.unsaved());
    // Nobody near: the glow goes down, a press brings it back.
    assert(r.b[2]->a.look(r.now).what == What::Glow && r.b[2]->a.look(r.now).calm);
    r.press(2);
    assert(r.b[2]->a.look(r.now).what == What::Thanks);
    r.run(kAsideLockMs);
    assert(!r.b[2]->a.look(r.now).calm);
    // The hub comes back and reads them.
    for (auto& z : r.b) z->reach = true;
    r.cmd(Kind::AsideAsk);
    r.run(1000);
    assert(r.v.aside.counts[2] == 13);
}

// The hub restarts, or another one takes its place.
void testFeedbackHubs() {
    Room r(3);
    r.feedback(3);
    r.press(0);
    r.run(3000);
    r.newHub(true);
    assert(r.v.aside.fb == Fb::Run && r.v.aside.count == 3);
    r.run(6000);
    assert(r.v.aside.counts[0] == 1);
    // A hub that never knew them: it asks, takes them over, colours in order.
    r.newHub(false);
    assert(r.v.aside.fb == Fb::None);
    r.run(7000);
    assert(r.v.aside.fb == Fb::Run && r.v.aside.count == 3 && r.v.aside.counts[0] == 1);
    for (uint8_t i = 0; i < 3; i++) assert(r.v.aside.one[i].value == i && r.v.aside.one[i].read);
    assert(r.v.aside.start != 0);
    // One buzzer out of reach at the end: its last count is saved, and it
    // gets the end when it is heard again.
    r.press(1);
    r.run(3000);
    r.b[1]->reach = false;
    r.cmd(Kind::AsideEnd, 1);
    r.run(6000);
    assert(r.saved[0] == 1 && r.saved[1] == 1);
    r.cmd(Kind::AsideSeen);
    assert(r.b[1]->a.feedback());
    r.b[1]->reach = true;
    r.run(1000);
    r.press(1);
    r.run(4000);
    assert(!r.b[1]->a.feedback() && r.v.aside.fb == Fb::None);
    // A Tutor-Hub takes none over.
    Room t(3);
    t.feedback(3);
    t.main = false;
    t.newHub(false);
    t.run(7000);
    t.press(0);
    t.run(4000);
    assert(t.v.aside.fb == Fb::None);
}

void testFeedbackSmall() {
    // Two buzzers: red and green.
    Room two(3);
    two.feedback(2);
    assert(two.b[0]->a.value() == (uint8_t)AsideFb::Red);
    assert(two.b[1]->a.value() == (uint8_t)AsideFb::Green);
    // One buzzer: its keys in the three colours, the others count nothing.
    Room one(1);
    one.feedback(1);
    const Key keys[4] = {Key::Up, Key::Left, Key::Down, Key::Buzz};
    for (Key k : keys) {
        one.press(0, k);
        one.run(kAsideLockMs + 50);
    }
    one.press(0, Key::Up);
    one.run(3000);
    assert(one.v.aside.counts[0] == 1 && one.v.aside.counts[1] == 1 && one.v.aside.counts[2] == 2);
    // No card: the counts stay until they are saved or dropped.
    one.card = false;
    one.cmd(Kind::AsideEnd, 1);
    one.run(5000);
    assert(one.v.aside.fb == Fb::Done && one.v.aside.saved == HubAsideView::Saved::Failed);
    one.card = true;
    one.cmd(Kind::AsideEnd, 1);
    assert(one.v.aside.saved == HubAsideView::Saved::Yes && one.saved[2] == 2);
}

// Setting up: one press takes one colour, whatever gets lost on the way.
void testPick() {
    Room r(6);
    r.loss = 30;
    r.cmd(Kind::AsidePick, 3);
    r.run(3000);
    assert(r.b[4]->a.look(r.now).what == What::Pick);
    // Two at once for red: one gets it, the other one is asked for yellow.
    r.b[0]->a.onKey(Key::Buzz, true, r.now);
    r.b[1]->a.onKey(Key::Buzz, true, r.now);
    r.run(2500);
    assert(r.v.aside.count == 1);
    const uint8_t first = r.v.aside.one[0].mac[5];
    const uint8_t other = first == 1 ? 1 : 0;
    r.b[other]->a.onKey(Key::Buzz, false, r.now);
    for (uint8_t i = 0; i < 4 && r.v.aside.count < 2; i++) {
        r.press(other);
        r.run(1500);
    }
    assert(r.v.aside.count == 2 && r.v.aside.one[1].value == (uint8_t)AsideFb::Yellow);
    // The other keys keep what they do.
    assert(!r.b[4]->a.onKey(Key::Up, true, r.now));
    // Closed: every buzzer is normal again.
    r.cmd(Kind::AsidePick, 0);
    r.run(kAsidePickMs + 500);
    for (auto& z : r.b) assert(!z->a.on(r.now));
    // A buzzer in a session or parked takes no colour.
    r.loss = 0;
    r.b[2]->free = false;
    r.cmd(Kind::AsidePick, 1);
    r.run(1500);
    assert(r.b[2]->a.look(r.now).what == What::None);
}

// By hand, without a hub: Großer Knopf and Mitte held.
void testLeave() {
    Room r(1);
    r.feedback(1);
    AsideBuzzer& a = r.b[0]->a;
    uint32_t ms = 0;
    a.onKey(Key::Buzz, true, r.now);
    r.run(kAsideLeaveMs + 100);
    assert(a.feedback() && !a.held(r.now, ms));  // one key alone does nothing
    a.onKey(Key::Enter, true, r.now);
    r.run(kAsideLeaveMs - 200);
    assert(a.feedback() && a.held(r.now, ms) && ms >= kAsideLeaveMs - 300);
    r.run(400);
    assert(!a.feedback() && !r.b[0]->flash.valid());
}

// ── The deals ────────────────────────────────────────────────────────────────
void testGroups() {
    uint8_t g[40];
    for (uint8_t n = 2; n <= 40; n++)
        for (uint8_t k = 2; k <= 6; k++) {
            const uint8_t got = dealGroups(n, k, rnd, g);
            assert(got == (k <= n / 2 ? k : n / 2));
            uint8_t size[7] = {};
            for (uint8_t i = 0; i < n; i++) {
                assert(g[i] >= 1 && g[i] <= got);
                size[g[i]]++;
            }
            for (uint8_t i = 1; i <= got; i++) assert(size[i] >= n / got && size[i] <= n / got + 1);
        }
}

void testDeal() {
    for (uint8_t n = 2; n <= 40; n++) {
        CrashDeal d;
        d.deal(n, rnd);
        for (uint16_t round = 0; round < 400; round++) {
            // Somebody bumps: two of one colour, there are always some.
            uint8_t a = (uint8_t)rnd(0, n - 1), b = a;
            for (uint8_t i = 1; i < n && b == a; i++)
                if (d.color((uint8_t)((a + i) % n)) == d.color(a)) b = (uint8_t)((a + i) % n);
            assert(b != a);
            const uint8_t was = d.color(a);
            uint8_t before[40], changed[CrashDeal::kMax];
            for (uint8_t i = 0; i < n; i++) before[i] = d.color(i);
            const uint8_t m = d.scored(a, b, rnd, changed);
            assert(m >= 2 && (changed[0] == a || changed[1] == a) && changed[0] != changed[1]);
            uint8_t used = 0, count[CrashDeal::kColors] = {};
            for (uint8_t i = 0; i < n; i++) count[d.color(i)]++;
            for (uint8_t c = 0; c < CrashDeal::kColors; c++) {
                assert(count[c] != 1 && count[c] == d.holders(c));
                used += count[c] ? 1 : 0;
            }
            assert(used == CrashDeal::colorsFor(n));
            // Everyone with another colour is told.
            for (uint8_t i = 0; i < n; i++) {
                bool told = false;
                for (uint8_t k = 0; k < m; k++) told |= changed[k] == i;
                assert(told || before[i] == d.color(i));
            }
            if (n < 4) {
                assert(d.color(a) != was);
            } else {
                // The same two cannot score again at once, and at least one
                // of them has a new colour.
                assert(d.color(a) != d.color(b));
                assert(d.color(a) != was || d.color(b) != was);
            }
        }
    }
}

// ── The bumps ────────────────────────────────────────────────────────────────
void testMatcher() {
    uint8_t a = 9, b = 9;
    BumpMatcher m;
    // Two shocks 40 ms apart, both heard each other.
    m.add(0, 1, 2, 1000, 1, -30);
    m.add(1, 1, 2, 1040, 0, -32);
    assert(!m.next(1100, a, b));  // the repeats may still come
    assert(m.next(1040 + kBumpSettleMs, a, b) && a == 0 && b == 1);
    assert(!m.next(1300, a, b));  // it counts once
    // One direction lost: enough.
    m.clear();
    m.add(0, 1, 2, 1000, -1, 0);
    m.add(1, 1, 2, 1010, 0, -31);
    assert(m.next(1300, a, b));
    // Nobody heard the other: no proof.
    m.clear();
    m.add(0, 1, 2, 1000, -1, 0);
    m.add(1, 1, 2, 1010, -1, 0);
    assert(!m.next(1300, a, b));
    // Too weak, too far apart, another colour.
    m.clear();
    m.add(0, 1, 2, 1000, 1, kBumpNearDbm - 1);
    m.add(1, 1, 2, 1010, 0, kBumpNearDbm - 5);
    assert(!m.next(1300, a, b));
    m.clear();
    m.add(0, 1, 2, 1000, 1, -30);
    m.add(1, 1, 2, 1001 + kBumpWindowMs, 0, -30);
    assert(!m.next(1500, a, b));
    m.clear();
    m.add(0, 1, 2, 1000, 1, -30);
    m.add(1, 1, 3, 1010, 0, -30);
    assert(!m.next(1300, a, b));
    // Three at once: the two with the strongest signal, the third stays out.
    m.clear();
    m.add(0, 1, 2, 1000, 1, -30);
    m.add(2, 1, 2, 1005, 0, -36);
    m.add(1, 1, 2, 1010, 0, -30);
    assert(m.next(1400, a, b) && a + b == 1);
    assert(!m.next(1400, a, b));
    // Two pairs at once.
    m.clear();
    m.add(0, 1, 2, 1000, 1, -30);
    m.add(1, 1, 2, 1000, 0, -30);
    m.add(2, 1, 2, 1000, 3, -28);
    m.add(3, 1, 2, 1000, 2, -29);
    assert(m.next(1400, a, b) && a + b == 5);
    assert(m.next(1400, a, b) && a + b == 1);
    // A later frame of the same shock brings the signal; the clock turns over.
    m.clear();
    m.add(0, 5, 2, 0xFFFFFFF0u, -1, 0);
    m.add(1, 9, 2, 0x00000010u, -1, 0);
    m.add(0, 5, 2, 0xFFFFFFF2u, 1, -33);
    assert(m.next(0x10u + kBumpSettleMs, a, b));
    // Old shocks go.
    m.clear();
    m.add(0, 1, 2, 1000, 1, -30);
    assert(!m.next(1000 + kBumpForgetMs, a, b));
    m.add(1, 1, 2, 1100, 0, -30);
    assert(!m.next(2400, a, b));
}

// ── The games in the room ────────────────────────────────────────────────────
void testGroupsRoom() {
    Room r(9);
    r.b[8]->free = false;  // in another room's session
    r.cmd(Kind::AsideGroups, 3);
    r.run(1000);
    assert(r.b[0]->a.look(r.now).what == What::Call && r.v.aside.game == Game::Call);
    r.run(3000);
    assert(r.v.aside.game == Game::Groups && r.v.aside.players == 8 && r.v.aside.groups == 3);
    uint8_t size[4] = {};
    for (uint8_t i = 0; i < 8; i++) {
        const AsideLook l = r.b[i]->a.look(r.now);
        assert(l.what == What::Group && r.v.dev[i].asideNo() == l.value);
        size[l.value]++;
    }
    assert(size[1] + size[2] + size[3] == 8 && size[1] >= 2 && size[2] >= 2 && size[3] >= 2);
    // Mixed anew with one more buzzer, and one that misses it goes out.
    r.add();
    r.cmd(Kind::AsideGroups, 4);
    r.run(4000);
    assert(r.v.aside.players == 9 && r.b[9]->a.look(r.now).what == What::Group);
    // Little radio while they stand.
    const uint32_t before = r.downFrames + r.upFrames;
    r.run(60000);
    assert(r.downFrames + r.upFrames - before <= 13);
    // A session starts: the buzzers are free for it.
    r.session = true;
    r.run(1000);
    for (auto& z : r.b) assert(!z->a.on(r.now));
    r.session = false;
    r.cmd(Kind::AsideGroups, 2);
    r.run(4000);
    r.cmd(Kind::AsideStop);
    r.run(500);
    for (auto& z : r.b) assert(!z->a.on(r.now));
    // The hub is gone: they go out by themselves.
    r.cmd(Kind::AsideGroups, 2);
    r.run(4000);
    for (auto& z : r.b) z->reach = false;
    r.run(kAsideGroupsMs + 6000);
    for (auto& z : r.b) assert(!z->a.on(r.now));
    // Nobody there.
    Room none(1);
    none.cmd(Kind::AsideGroups, 2);
    none.run(4000);
    assert(none.v.aside.game == Game::Few);
}

// Two holders of one colour that are not beside each other yet.
bool pair(Room& r, uint8_t& a, uint8_t& b) {
    const uint8_t n = (uint8_t)r.b.size();
    for (uint16_t t = 0; t < 400; t++) {
        a = (uint8_t)rnd(0, n - 1);
        b = (uint8_t)rnd(0, n - 1);
        if (a != b && r.b[a]->a.look(r.now).what == What::Crash &&
            r.b[b]->a.look(r.now).what == What::Crash && r.b[a]->a.value() == r.b[b]->a.value())
            return true;
    }
    return false;
}
void bump(Room& r, uint8_t a, uint8_t b, uint32_t apart) {
    const float back = r.b[b]->x;
    r.b[b]->x = r.b[a]->x + 0.1f;
    r.b[a]->a.shock(r.now);
    r.run(apart);
    r.b[b]->a.shock(r.now);
    r.run(400);
    r.b[b]->x = back;
    r.run(600);
}

void testCrashRoom(uint8_t n, uint8_t loss, uint8_t relayed) {
    Room r(n);
    r.loss = loss;
    for (uint8_t i = 0; i < relayed; i++) r.b[i]->relayed = true;
    r.cmd(Kind::AsideCrash, 1);
    r.run(3000);
    assert(r.v.aside.game == Game::Crash && r.v.aside.players == n);
    assert(r.v.aside.leftS > 55 && r.v.aside.leftS <= 60);
    uint16_t done = 0;
    uint8_t a, b;
    for (uint8_t i = 0; i < 20 && pair(r, a, b); i++) {
        const uint16_t was = r.v.aside.total;
        bump(r, a, b, (i * 13) % 100 / 5 * 5);
        if (r.v.aside.total == was + 1) done++;
        assert(r.v.aside.total <= was + 1);
        r.run(1000);
    }
    if (!loss) assert(done == 20);
    if (loss) assert(done >= 14);
    printf("crash n=%u loss=%u%%: %u of 20 bumps counted\n", n, loss, done);
    // Two of different colours bump: nothing.
    if (n >= 4 && !loss) {
        const uint16_t was = r.v.aside.total;
        for (uint8_t i = 1; i < n; i++)
            if (r.b[i]->a.value() != r.b[0]->a.value()) {
                bump(r, 0, i, 10);
                break;
            }
        assert(r.v.aside.total == was);
        // Two of one colour far apart, both shaken.
        if (pair(r, a, b)) {
            r.b[a]->a.shock(r.now);
            r.b[b]->a.shock(r.now);
            r.run(1000);
        }
        assert(r.v.aside.total == was);
    }
    r.run(61000);
    assert(r.v.aside.game == Game::Over && r.v.aside.total == done);
    r.run(kAsideOverMs + kAsideCrashLostMs);
    for (auto& z : r.b) assert(!z->a.on(r.now));
    r.cmd(Kind::AsideSeen);
    assert(r.v.aside.game == Game::None);
}

void testCelebrates() {
    Room r(4);
    r.cmd(Kind::AsideCrash, 2);
    r.run(3000);
    uint8_t a, b;
    assert(pair(r, a, b));
    r.b[b]->x = r.b[a]->x + 0.1f;
    r.b[a]->a.shock(r.now);
    r.b[b]->a.shock(r.now);
    r.run(600);
    assert(r.b[a]->a.look(r.now).what == What::Hit && r.b[b]->a.look(r.now).what == What::Hit);
    r.run(kAsideHitMs);
    for (auto& z : r.b) assert(z->a.look(r.now).what == What::Crash);
    // Nothing goes out without a shock but the table.
    const uint32_t up = r.upFrames;
    r.run(10000);
    assert(r.upFrames == up);
}

// ── The light ────────────────────────────────────────────────────────────────
uint32_t sum(const RgbFine* px) {
    uint32_t s = 0;
    for (uint16_t i = 0; i < game::kLedCount; i++) s += px[i].r + px[i].g + px[i].b;
    return s;
}
void testLight() {
    RgbFine px[game::kLedCount];
    // The groups differ by the blocks in the Säule, not only by colour.
    uint8_t lit[7] = {};
    for (uint8_t g = 1; g <= 6; g++) {
        renderAside({What::Group, g, 0, false, false}, 1000, 77, px);
        bool on = false;
        for (uint8_t i = 0; i < game::kScoreCount; i++) {
            const RgbFine& p = px[columnLedFromLed1(i)];
            const bool now = p.r || p.g || p.b;
            if (now && !on) lit[g]++;
            on = now;
        }
        assert(lit[g] == g);
    }
    // Feedback: calm is darker, thanks brighter than the glow.
    renderAside({What::Glow, 2, 0, false, false}, 0, 77, px);
    const uint32_t glow = sum(px);
    renderAside({What::Glow, 2, 0, true, false}, 0, 77, px);
    assert(sum(px) < glow / 2 && sum(px) > 0);
    renderAside({What::Thanks, 2, 340, false, false}, 0, 77, px);
    assert(sum(px) > 2 * glow);
    for (uint8_t w = 0; w <= (uint8_t)What::Over; w++)
        for (uint32_t t = 0; t < 1500; t += 50)
            renderAside({(What)w, 1, t, false, true}, t, 255, px);
}

}  // namespace

// The words of the hub's screen.
void testWords() {
    HubAsideView a;
    char b[64];
    const char* label;
    asideKey(a, b, sizeof(b));
    assert(!strcmp(b, "Ohne Sitzung"));
    a.fb = Fb::Run;
    a.colors = 7;
    asideTile(a, label, b, sizeof(b));
    assert(!strcmp(label, "FEEDBACK LÄUFT") && !strcmp(b, "noch nichts"));
    a.counts[0] = 2, a.counts[2] = 11;
    asideTile(a, label, b, sizeof(b));
    assert(!strcmp(b, "11 grün, 0 gelb, 2 rot"));
    a.colors = 5;
    assert(asideCounts(a, b, sizeof(b)) == 13 && !strcmp(b, "11 grün, 2 rot"));
    asideKey(a, b, sizeof(b));
    assert(!strcmp(b, "Feedback 13"));
    // A game beside it comes first.
    a.game = Game::Crash;
    a.leftS = 63;
    asideKey(a, b, sizeof(b));
    assert(!strcmp(b, "Crash noch 1:03"));
    HubAsideView::One o = {};
    auto read = [&](bool near, bool was, uint16_t ago) {
        o.near = near, o.read = was, o.agoMin = ago;
        asideRead(o, b, sizeof(b));
        return (const char*)b;
    };
    assert(!strcmp(read(true, false, 0), "noch nicht gelesen"));
    assert(!strcmp(read(true, true, 1), "aktuell"));
    assert(!strcmp(read(true, true, 12), "vor 12 min gelesen"));
    assert(!strcmp(read(false, true, 0), "nicht erreichbar"));
    assert(!strcmp(read(false, true, 200), "nicht erreichbar, vor 3 h"));
    assert(!strcmp(read(false, true, 3000), "nicht erreichbar, vor 2 Tagen"));
    assert(!strcmp(read(false, true, HubAsideView::kAgoUnknown), "nicht erreichbar"));
    puts("words ok");
}

int main() {
    testWords();
    testFeedback();
    testFeedbackAlone();
    testFeedbackHubs();
    testFeedbackSmall();
    testPick();
    testLeave();
    testGroups();
    testDeal();
    testMatcher();
    testGroupsRoom();
    testCrashRoom(2, 0, 0);
    testCrashRoom(3, 0, 0);
    testCrashRoom(12, 0, 0);
    testCrashRoom(12, 0, 6);
    testCrashRoom(30, 15, 0);
    testCelebrates();
    testLight();
    printf("aside_test ok\n");
    return 0;
}
