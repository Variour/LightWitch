// Host test: a buzzer whose hub is gone comes to another hub
// (src/core/CoreMove.h).
// Build and run from the repository root (needs libmbedtls-dev):
//   g++ -std=c++17 -Wall -Wextra -I src test/host/core_move_test.cpp -lmbedcrypto -o /tmp/cmt
//   /tmp/cmt
#include <stdio.h>
#include <string.h>

#include <vector>

#include "core/CoreLink.h"
#include "core/CoreMove.h"

static int fails = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
            ++fails;                                                     \
        }                                                                \
    } while (0)

using namespace core;
using move::Device;
using move::Hub;
using Phase = Device::Phase;

static uint32_t rngState = 0x12345678;
static int rng(void*, unsigned char* out, size_t len) {
    for (size_t i = 0; i < len; i++) {
        rngState ^= rngState << 13;
        rngState ^= rngState >> 17;
        rngState ^= rngState << 5;
        out[i] = (unsigned char)rngState;
    }
    return 0;
}

static constexpr uint32_t kDev = 0xDEADBEEF;
static constexpr uint32_t kHubA = 0x0A0A0A0A, kHubB = 0x0B0B0B0B;
static const uint8_t kKeyA[16] = {0xA0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static const uint8_t kKeyB[16] = {0xB0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
static const uint8_t kMac[6] = {2, 0, 0xEF, 0xBE, 0xAD, 0xDE};

// A buzzer with its clock and radio.
struct Sim {
    Device d;
    Device::Env e;
    uint32_t now;
    uint8_t radio = 6;
    uint32_t asks = 0, seeks = 0;
    bool heard[14] = {};  // asked on this channel
    explicit Sim(uint32_t at = 1000) : now(at) {
        e.ready = e.free = e.keyed = true;
        e.home = 6;
    }
    void step() {
        now += 10;
        const Device::Step s = d.tick(e, now, rng, nullptr);
        if (s.tune) radio = s.tune;
        if (s.ask) {
            asks++;
            heard[radio] = true;
        }
        if (s.seek) seeks++;
    }
    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 10) step();
    }
    // Until the phase, at most ms. The time it took.
    uint32_t until(Phase p, uint32_t ms) {
        const uint32_t from = now;
        while (d.phase() != p && now - from < ms) step();
        return now - from;
    }
};

static move::TakeBody takeFrom(Hub& hub, Sim& s, const uint8_t key[16], uint32_t now) {
    move::SeekBody b;
    s.d.seek(2, "buzzer-12-koi", b);
    hub.onSeek(kDev, kMac, b, -40, now);
    hub.take(nullptr, now);
    const move::TakeBody* t = hub.tick(key, now, rng, nullptr);
    CHECK(t);
    return t ? *t : move::TakeBody{};
}

// No hub answers: every channel is asked, then the buzzer is open.
static void testCheck() {
    Sim s;
    s.d.start(s.now);
    CHECK(s.d.phase() == Phase::Check && s.d.holdsRadio());
    const uint32_t took = s.until(Phase::Open, 60000);
    CHECK(s.d.phase() == Phase::Open);
    const uint32_t want = move::kHomeMs + 12 * move::kDwellMs + move::kAgainMs;
    CHECK(took >= want && took <= want + 200);
    for (uint8_t ch = 1; ch <= 13; ch++) CHECK(s.heard[ch]);
    // Nobody learns before that that it looks for a hub.
    CHECK(s.seeks == 0);
    s.step();
    CHECK(s.seeks == 1);
}

// Its own hub answers: at once, late in the search, or only in the open
// time. Nothing changes, the lights say no, then it is as before.
static void testOwnHub() {
    for (uint32_t at : {50u, 9000u, 23900u, 100000u}) {
        Sim s;
        s.d.start(s.now);
        s.run(at);
        CHECK(s.d.phase() == (at > 30000 ? Phase::Open : Phase::Check));
        s.d.ownHub();
        s.step();
        CHECK(s.d.phase() == Phase::No && !s.d.holdsRadio());
        s.run(move::kNoMs + 20);
        CHECK(s.d.phase() == Phase::Idle);
    }
    // Heard while nothing runs: no trace of it in the next check.
    Sim s;
    s.d.ownHub();
    s.d.start(s.now);
    s.step();
    CHECK(s.d.phase() == Phase::Check);
}

// The old hub comes back while the new one sends the key: the old one wins,
// also in the same loop pass.
static void testOwnHubBeforeTake() {
    Sim s;
    s.d.start(s.now);
    s.until(Phase::Open, 60000);
    Hub hub;
    move::TakeBody t = takeFrom(hub, s, kKeyA, s.now);
    s.d.ownHub();
    uint8_t k[16];
    CHECK(!s.d.take(t, kDev, s.now, rng, nullptr, k));
    s.step();
    CHECK(s.d.phase() == Phase::No);
    CHECK(!s.d.take(t, kDev, s.now, rng, nullptr, k));
}

// Time over: closed, and the key of the open time is worth nothing any more.
static void testTimeout() {
    Sim s;
    s.d.start(s.now);
    s.until(Phase::Open, 60000);
    Hub hub;
    move::TakeBody t = takeFrom(hub, s, kKeyA, s.now);
    CHECK(s.d.leftMs(s.now) > move::kOpenMs - 1000);
    // The keys again: the time starts anew.
    s.run(200000);
    s.d.start(s.now);
    CHECK(s.d.phase() == Phase::Open && s.d.leftMs(s.now) == move::kOpenMs);
    const uint32_t took = s.until(Phase::Idle, 400000);
    CHECK(took >= move::kOpenMs - 20 && took <= move::kOpenMs + 20);
    uint8_t k[16];
    CHECK(!s.d.take(t, kDev, s.now, rng, nullptr, k));
    // Open once more: another session, the old `take` does not open.
    s.d.start(s.now);
    s.until(Phase::Open, 60000);
    CHECK(!s.d.take(t, kDev, s.now, rng, nullptr, k));
}

// A session, a test, a laptop's gateway: it ends at once. A busy radio: the
// check waits and starts again, and never opens without having asked.
static void testBusy() {
    Sim s;
    s.d.start(s.now);
    s.run(3000);
    s.e.ready = false;
    s.step();
    CHECK(s.d.phase() == Phase::Idle);

    Sim b;
    b.d.start(b.now);
    b.run(10000);
    b.e.free = false;
    b.run(5000);
    CHECK(b.d.phase() == Phase::Check);
    b.e.free = true;
    b.step();
    CHECK(b.radio == 6);
    CHECK(b.until(Phase::Open, 60000) >= move::kHomeMs + 12 * move::kDwellMs);

    Sim n;
    n.e.free = false;
    n.d.start(n.now);
    n.until(Phase::No, 120000);
    CHECK(n.d.phase() == Phase::No && n.asks == 0);
}

// Without a key it belongs to nobody: open at once, no `ask`.
static void testKeyless() {
    Sim s;
    s.e.keyed = false;
    s.d.start(s.now);
    CHECK(s.until(Phase::Open, 1000) <= 20);
    s.run(30000);
    CHECK(s.asks == 0 && s.seeks > 10);
}

// Open: through the channels until a hub takes devices, then with that one,
// on its channel; away again when it is gone.
static void testRoam() {
    Sim s;
    s.d.start(s.now);
    s.until(Phase::Open, 60000);
    bool seen[14] = {};
    for (uint32_t t = 0; t < 13 * move::kDwellMs + 100; t += 10) {
        s.step();
        seen[s.radio] = true;
    }
    for (uint8_t ch = 1; ch <= 13; ch++) CHECK(seen[ch]);
    // A hub that does not take devices does not hold it.
    s.d.hub(kHubB, s.radio, false, s.now);
    const uint8_t was = s.radio;
    s.run(2 * move::kDwellMs);
    CHECK(s.radio != was);
    // One that does, calling from channel 11.
    s.d.hub(kHubA, 11, true, s.now);
    s.step();
    CHECK(s.radio == 11);
    for (int i = 0; i < 20; i++) {
        s.d.hub(kHubA, 11, true, s.now);
        s.d.hub(kHubB, 3, true, s.now);  // a second one does not pull it away
        s.run(1000);
        CHECK(s.radio == 11);
    }
    s.run(move::kStayMs + 2 * move::kDwellMs);
    CHECK(s.radio != 11);
    s.d.hub(kHubB, 3, true, s.now);
    s.step();
    CHECK(s.radio == 3);
}

// A hub that takes devices, heard during the check: straight to it.
static void testHeardInCheck() {
    Sim s;
    s.d.start(s.now);
    s.run(15000);
    s.d.hub(kHubA, 9, true, s.now);
    s.until(Phase::Open, 60000);
    CHECK(s.radio == 9);
    s.d.hub(kHubA, 9, true, s.now);
    s.run(3000);
    CHECK(s.radio == 9);
    // A channel that does not exist is no place to go.
    Sim x;
    x.d.start(x.now);
    x.d.hub(kHubA, 0, true, x.now);
    x.d.hub(kHubA, 14, true, x.now);
    x.until(Phase::Open, 60000);
    CHECK(x.radio == 6);
}

// A hub before this, or a gateway: it pairs with the four directions, and
// the buzzer waits first whether it takes by tap after all.
static void testHello() {
    Sim s;
    CHECK(!s.d.hello(kHubA, s.now));
    s.d.start(s.now);
    CHECK(!s.d.hello(kHubA, s.now));
    s.until(Phase::Open, 60000);
    const uint8_t ch = s.radio;
    CHECK(!s.d.hello(kHubA, s.now));
    s.run(1000);
    CHECK(!s.d.hello(kHubA, s.now) && s.radio == ch);
    CHECK(!s.d.hello(kHubB, s.now));  // one at a time
    s.run(1600);
    CHECK(s.d.hello(kHubA, s.now) && s.radio == ch);
    // The beacon says that it takes by tap: no more answers.
    s.d.hub(kHubA, ch, true, s.now);
    CHECK(!s.d.hello(kHubA, s.now));
}

// The key's way: only for this buzzer, only from its open time, only whole.
static void testTake() {
    Sim s;
    s.d.start(s.now);
    s.until(Phase::Open, 60000);
    Hub a, b;
    move::TakeBody ta = takeFrom(a, s, kKeyA, s.now), tb = takeFrom(b, s, kKeyB, s.now);
    CHECK(memcmp(ta.key, kKeyA, 16) != 0);  // never as it is
    uint8_t k[16] = {};
    move::TakeBody bad = ta;
    bad.key[3] ^= 1;
    CHECK(!s.d.take(bad, kDev, s.now, rng, nullptr, k));
    // The next one is looked at a moment later.
    CHECK(!s.d.take(ta, kDev, s.now + 10, rng, nullptr, k));
    CHECK(!s.d.take(ta, kDev + 1, s.now + 300, rng, nullptr, k));
    bad = ta;
    bad.pub[0] ^= 1;
    CHECK(!s.d.take(bad, kDev, s.now + 300, rng, nullptr, k));
    CHECK(s.d.phase() == Phase::Open);
    // Two hubs send theirs: the first that opens counts, then neither.
    CHECK(s.d.take(tb, kDev, s.now + 600, rng, nullptr, k) && memcmp(k, kKeyB, 16) == 0);
    s.d.done();
    CHECK(s.d.phase() == Phase::Done && s.d.holdsRadio());
    CHECK(!s.d.take(ta, kDev, s.now + 900, rng, nullptr, k));
    s.d.ownHub();  // the old hub comes too late
    s.run(1000);
    CHECK(s.d.phase() == Phase::Done);
}

// A `take` and a pairing of the same secret do not share a key.
static void testLabel() {
    uint8_t shared[32] = {1}, hp[32] = {2}, dp[32] = {3};
    pair::Derived x, y;
    CHECK(pair::derive(shared, hp, dp, 5, x) && pair::derive(shared, hp, dp, 5, y, move::kLabel));
    CHECK(memcmp(x.key, y.key, 16) != 0);
}

// ── The hub ──────────────────────────────────────────────────────────────────

static void seekOf(uint8_t i, move::SeekBody& b, uint8_t mac[6], uint32_t session = 7) {
    memset(&b, 0, sizeof(b));
    b.msg = (uint8_t)move::Msg::Seek;
    b.session = session;
    pair::Ephemeral e;
    e.make(rng, nullptr);
    memcpy(b.pub, e.pub(), 32);
    snprintf(b.name, sizeof(b.name), "buzzer-%u", i);
    const uint8_t m[6] = {2, 0, 0, 0, 0, i};
    memcpy(mac, m, 6);
}

// A whole kit asks, one tap takes them all; nothing goes out before it.
static void testHubAll() {
    Hub hub;
    CHECK(!hub.listening());
    hub.listen(true);
    uint32_t now = 5000;
    for (uint8_t i = 1; i <= 8; i++) {
        move::SeekBody b;
        uint8_t mac[6];
        seekOf(i, b, mac);
        hub.onSeek(100u + i, mac, b, -50, now);
        hub.onSeek(100u + i, mac, b, -51, now);  // again: still one
    }
    CHECK(hub.count() == 8);
    for (int i = 0; i < 100; i++) CHECK(!hub.tick(kKeyA, now += 10, rng, nullptr));
    hub.take(nullptr, now);
    uint8_t sent[9] = {};
    for (int i = 0; i < 100; i++)
        if (const move::TakeBody* t = hub.tick(kKeyA, now += 10, rng, nullptr))
            sent[t->target - 100]++;
    for (uint8_t i = 1; i <= 8; i++) CHECK(sent[i] >= 2 && sent[i] <= 3);
    // Seven arrive, one does not answer: a tap tries it again.
    for (uint8_t i = 1; i <= 7; i++) hub.arrived(100u + i);
    for (int i = 0; i < 1250; i++) {
        hub.tick(kKeyA, now += 10, rng, nullptr);
        if (i % 200 == 0) {
            move::SeekBody b;
            uint8_t mac[6];
            seekOf(8, b, mac);
            hub.onSeek(108, mac, b, -50, now);
        }
    }
    uint8_t done = 0, failed = 0;
    for (uint8_t i = 0; i < move::kMax; i++) {
        done += hub.at(i).state == Hub::State::Done;
        failed += hub.at(i).state == Hub::State::Failed;
    }
    CHECK(done == 7 && failed == 1);
    hub.take(nullptr, now);
    CHECK(hub.tick(kKeyA, now += 10, rng, nullptr) != nullptr);
    // The sheet closes: what runs goes on. It opens again: a new list.
    hub.listen(false);
    hub.arrived(108);
    CHECK(hub.count() == 8);
    hub.listen(true);
    CHECK(hub.count() == 0);
}

// One tap for one buzzer; one that stopped asking goes from the list.
static void testHubOne() {
    Hub hub;
    uint32_t now = 1000;
    move::SeekBody b;
    uint8_t m1[6], m2[6];
    seekOf(1, b, m1);
    hub.onSeek(101, m1, b, -50, now);
    seekOf(2, b, m2);
    hub.onSeek(102, m2, b, -50, now);
    hub.take(m2, now);
    for (int i = 0; i < 100; i++)
        if (const move::TakeBody* t = hub.tick(kKeyA, now += 10, rng, nullptr))
            CHECK(t->target == 102);
    hub.arrived(102);
    hub.arrived(101);  // nobody took it: it still asks
    CHECK(hub.count() == 2);
    now += move::kFreshMs;
    hub.tick(kKeyA, now, rng, nullptr);
    CHECK(hub.count() == 1);
    // One that was here and asks again starts from the front.
    seekOf(2, b, m2, 8);
    hub.onSeek(102, m2, b, -50, now);
    for (uint8_t i = 0; i < move::kMax; i++)
        if (hub.at(i).origin == 102) CHECK(hub.at(i).state == Hub::State::Asks);
}

// More buzzers than places, and names without an end.
static void testHubFull() {
    Hub hub;
    move::SeekBody b;
    uint8_t mac[6];
    for (uint8_t i = 1; i <= move::kMax + 5; i++) {
        seekOf(i, b, mac);
        memset(b.name, 'x', sizeof(b.name));
        hub.onSeek(100u + i, mac, b, -50, 0);
    }
    CHECK(hub.count() == move::kMax && strlen(hub.at(0).name) == 16);
}

// A hub that changes its network key seals the new one.
static void testHubRekeyed() {
    Sim s;
    s.d.start(s.now);
    s.until(Phase::Open, 60000);
    Hub hub;
    takeFrom(hub, s, kKeyA, s.now);
    hub.rekeyed();
    const move::TakeBody* t = hub.tick(kKeyB, s.now + 500, rng, nullptr);
    uint8_t k[16];
    CHECK(t && s.d.take(*t, kDev, s.now + 500, rng, nullptr, k) && memcmp(k, kKeyB, 16) == 0);
}

// The millis counter wraps in every phase.
static void testWrap() {
    for (uint32_t before : {100u, 5000u, 20000u, 26000u, 100000u}) {
        Sim s(0u - before);
        s.d.start(s.now);
        const uint32_t took = s.until(Phase::Open, 60000);
        CHECK(took >= 24000 && took <= 24300);
        const uint32_t open = s.until(Phase::Idle, 400000);
        CHECK(open >= move::kOpenMs - 20 && open <= move::kOpenMs + 20);
    }
}

// ── The power goes while the new key is stored ───────────────────────────────

// The flash of a buzzer: writes that still work, then the power is off.
struct Flash {
    uint8_t key[16];
    uint16_t mark = 0;
    bool old = true;  // what belonged to the old network is there
    int left = 100;
    bool on() { return left > 0 && left--; }
    bool mark_(uint16_t v) { return on() && (mark = v, true); }
};
struct Store {
    Flash& f;
    bool mark(uint16_t v) { return f.mark_(v); }
    bool key(const uint8_t* k) { return f.on() && (memcpy(f.key, k, 16), true); }
    void forget() {
        if (f.on()) f.old = false;
    }
    bool unmark() { return f.mark_(0); }
};

static void testPower() {
    for (int left = 0; left <= 4; left++) {
        Flash f;
        memcpy(f.key, kKeyA, 16);
        f.left = left;
        Store s{f};
        move::commit(s, kKeyB);
        // Switched on again.
        f.left = 100;
        Net own;
        CHECK(makeNet(f.key, own));
        const uint16_t mark = f.mark;
        const bool again = move::resume(s, mark, own);
        const bool moved = memcmp(f.key, kKeyB, 16) == 0;
        CHECK(moved == (left >= 2));
        CHECK(f.old == !moved);  // all of it or nothing
        CHECK(f.mark == 0);
        CHECK(again == (moved && left < 4));
    }
    // The key does not go in: the old one stays, without a trace.
    struct Refuses : Store {
        bool key(const uint8_t*) { return false; }
    };
    Flash f;
    memcpy(f.key, kKeyA, 16);
    Refuses r{{f}};
    CHECK(!move::commit(r, kKeyB) && f.mark == 0 && f.old);
}

// ── The frames ───────────────────────────────────────────────────────────────

static std::vector<uint8_t> frameOf(Link& from, bool open, const void* body, size_t len) {
    std::vector<uint8_t> f(kFrameMax);
    f.resize(open ? from.wrapOpen(Kind::Move, (const uint8_t*)body, len, f.data())
                  : from.wrapCore(Kind::Move, kUp, (const uint8_t*)body, len, f.data()));
    return f;
}

// `ask` reaches the hub of its network and no other; `seek` and `take` pass
// between two networks.
static void testFrames() {
    auto store = [](uint16_t) { return true; };
    Link buzzer, own, other;
    buzzer.begin(kDev, 1, store);
    own.begin(kHubA, 1, store);
    other.begin(kHubB, 1, store);
    buzzer.setKey(kKeyA);
    own.setKey(kKeyA);
    other.setKey(kKeyB);
    const uint8_t ask = (uint8_t)move::Msg::Ask;
    std::vector<uint8_t> f = frameOf(buzzer, false, &ask, 1);
    std::vector<uint8_t> g = f;
    Received r = own.unwrap(f.data(), f.size(), 10);
    CHECK(r.what == Received::What::Core && r.sealed && r.len == 1 && (r.h.flags & kUp));
    CHECK(other.unwrap(g.data(), g.size(), 10).what == Received::What::Drop);
    move::SeekBody b = {};
    b.msg = (uint8_t)move::Msg::Seek;
    f = frameOf(buzzer, true, &b, sizeof(b));
    r = other.unwrap(f.data(), f.size(), 20);
    CHECK(r.what == Received::What::Core && !r.sealed && r.len == sizeof(b));
    move::TakeBody t = {};
    f = frameOf(other, true, &t, sizeof(t));
    r = buzzer.unwrap(f.data(), f.size(), 30);
    CHECK(r.what == Received::What::Core && !r.sealed && r.len == sizeof(t));
}

int main() {
    testCheck();
    testOwnHub();
    testOwnHubBeforeTake();
    testTimeout();
    testBusy();
    testKeyless();
    testRoam();
    testHeardInCheck();
    testHello();
    testTake();
    testLabel();
    testHubAll();
    testHubOne();
    testHubFull();
    testHubRekeyed();
    testWrap();
    testPower();
    testFrames();
    if (fails) printf("%d failed\n", fails);
    return fails ? 1 : 0;
}
