// Host test: pairing a device at the hub (src/core/CorePair.h).
// Build and run from the repository root (needs libmbedtls-dev):
//   g++ -std=c++17 -Wall -Wextra -I src test/host/core_pair_test.cpp -lmbedcrypto -o /tmp/cpt
//   /tmp/cpt
#include <stdio.h>
#include <string.h>

#include "core/CorePair.h"

static int fails = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
            ++fails;                                                     \
        }                                                                \
    } while (0)

using namespace core::pair;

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

static const uint8_t kNetKey[16] = {0xA0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};

static void testPairing() {
    Hub hub;
    Device dev(0xDEADBEEF);
    CHECK(hub.start(77, 0, rng, nullptr) && hub.phase() == Hub::Phase::Searching);
    Hello h;
    hub.hello(h);
    Reply r;
    CHECK(dev.onHello(h, 10, rng, nullptr, r) && dev.phase() == Device::Phase::Replied);
    // A second hello of the same session gets the same reply.
    Reply r2;
    CHECK(dev.onHello(h, 20, rng, nullptr, r2) && memcmp(&r, &r2, sizeof(r)) == 0);
    // Another hub's hello is ignored while this pairing runs.
    Hello other = h;
    other.session = 78;
    CHECK(!dev.onHello(other, 30, rng, nullptr, r2));
    CHECK(hub.onReply(0xDEADBEEF, r, 40, rng, nullptr) && hub.phase() == Hub::Phase::Showing);
    CHECK(hub.target() == 0xDEADBEEF);
    Open o;
    hub.open(o);
    // An open for another device does nothing.
    Open wrong = o;
    wrong.target = 1;
    CHECK(!dev.onOpen(wrong, 50, rng, nullptr));
    CHECK(dev.onOpen(o, 50, rng, nullptr) && dev.phase() == Device::Phase::Entering);
    CHECK(memcmp(dev.derived().dirs, hub.derived().dirs, kDirections) == 0);
    CHECK(memcmp(dev.derived().key, hub.derived().key, 16) == 0);
    CHECK(dirBits(dev.derived()) < 256);
    Confirm c;
    CHECK(dev.confirm(c));
    // A confirmation from another device or with a bad tag does nothing.
    CHECK(!hub.onConfirm(1, c, 60));
    Confirm bad = c;
    bad.tag[0] ^= 1;
    CHECK(!hub.onConfirm(0xDEADBEEF, bad, 60));
    CHECK(hub.onConfirm(0xDEADBEEF, c, 60) && hub.phase() == Hub::Phase::Done);
    KeyMsg k;
    CHECK(hub.keyFor(kNetKey, k));
    KeyMsg tampered = k;
    tampered.key[3] ^= 1;
    uint8_t got[16] = {};
    CHECK(!dev.onKey(tampered, got));
    CHECK(dev.onKey(k, got) && memcmp(got, kNetKey, 16) == 0);
    CHECK(dev.phase() == Device::Phase::Idle);
    // The hub answers a late repeat, then stops.
    CHECK(hub.onConfirm(0xDEADBEEF, c, 70));
    CHECK(!hub.expired(1000) && hub.expired(70 + kDoneMs));
    CHECK(hub.phase() == Hub::Phase::Idle);
}

// A hub that does not keep its commitment (a key chosen after the device's
// reply) is refused.
static void testCommitment() {
    Hub hub, liar;
    Device dev(5);
    CHECK(hub.start(9, 0, rng, nullptr) && liar.start(9, 0, rng, nullptr));
    Hello h;
    hub.hello(h);
    Reply r;
    CHECK(dev.onHello(h, 1, rng, nullptr, r));
    CHECK(liar.onReply(5, r, 2, rng, nullptr));
    Open o;
    liar.open(o);
    CHECK(!dev.onOpen(o, 3, rng, nullptr) && dev.phase() == Device::Phase::Idle);
}

// A man in the middle ends up with different directions on both sides.
static void testMiddle() {
    Hub hub, mHub;
    Device dev(5), mDev(5);
    CHECK(hub.start(3, 0, rng, nullptr));
    Hello h;
    hub.hello(h);
    // The attacker answers the hub as a device ...
    Reply toHub;
    CHECK(mDev.onHello(h, 1, rng, nullptr, toHub));
    CHECK(hub.onReply(5, toHub, 2, rng, nullptr));
    // ... and plays the hub for the device, with its own commitment.
    CHECK(mHub.start(3, 0, rng, nullptr));
    Hello h2;
    mHub.hello(h2);
    Reply r;
    CHECK(dev.onHello(h2, 3, rng, nullptr, r));
    CHECK(mHub.onReply(5, r, 4, rng, nullptr));
    Open o;
    mHub.open(o);
    CHECK(dev.onOpen(o, 5, rng, nullptr));
    CHECK(memcmp(dev.derived().key, hub.derived().key, 16) != 0);
}

static void testTimeouts() {
    Hub hub;
    CHECK(hub.start(1, 0, rng, nullptr));
    CHECK(!hub.expired(kSearchMs - 1) && hub.expired(kSearchMs));
    CHECK(hub.phase() == Hub::Phase::Failed);
    Device dev(1);
    Hub h2;
    CHECK(h2.start(2, 0, rng, nullptr));
    Hello h;
    h2.hello(h);
    Reply r;
    CHECK(dev.onHello(h, 0, rng, nullptr, r));
    CHECK(!dev.expired(kEnterMs - 1) && dev.expired(kEnterMs));
    CHECK(dev.phase() == Device::Phase::Idle);
}

int main() {
    testPairing();
    testCommitment();
    testMiddle();
    testTimeouts();
    if (fails) {
        printf("core_pair_test: %d failed\n", fails);
        return 1;
    }
    printf("core_pair_test: ok\n");
    return 0;
}
