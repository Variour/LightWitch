// Host test: core frames of protocol 1.0 (src/core/CoreFrame.h).
// Build and run from the repository root (needs libmbedtls-dev):
//   g++ -std=c++17 -Wall -Wextra -I src test/host/core_frame_test.cpp -lmbedcrypto -o /tmp/cft
//   /tmp/cft
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <initializer_list>

#include "core/CoreFrame.h"

static int fails = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
            ++fails;                                                     \
        }                                                                \
    } while (0)

static size_t unhex(const char* s, uint8_t* out) {
    size_t n = 0;
    for (; s[0] && s[1]; s += 2) {
        unsigned v;
        sscanf(s, "%2x", &v);
        out[n++] = (uint8_t)v;
    }
    return n;
}

static core::Net testNet() {
    uint8_t key[core::kKeyLen];
    for (int i = 0; i < 16; ++i) key[i] = (uint8_t)(i + 1);
    core::Net n;
    bool ok = core::makeNet(key, n);
    assert(ok);
    return n;
}

static core::Header testHeader() {
    core::Header h{};
    h.flags = core::kUp;
    h.module = (uint8_t)core::Module::Quiz;
    h.major = 1;
    h.kind = 3;
    h.origin = 0x11223344;
    h.seq = 0x00020001;
    return h;
}

// Known answer, computed independently with Python's cryptography AESGCM
// (full tag cut to 8 bytes): key 01..10, up + sealed, quiz 1 kind 3, origin
// 0x11223344, seq 0x00020001, body "buzzer 1.0".
static void testKnownAnswer() {
    core::Net net = testNet();
    CHECK(net.id[0] == 0x5d && net.id[1] == 0xfb);
    uint8_t want[64];
    size_t wantLen =
        unhex("c105020103005dfb44332211010002005a0cb18d72b42c6ed3dc6ac5bfb403ea1ddc", want);
    uint8_t out[core::kFrameMax];
    const char* body = "buzzer 1.0";
    size_t n = core::build(testHeader(), (const uint8_t*)body, strlen(body), net, out);
    CHECK(n == wantLen);
    CHECK(memcmp(out, want, wantLen) == 0);

    core::Frame f;
    CHECK(core::open(want, wantLen, net, f) == core::Verdict::Ok);
    CHECK(f.sealed);
    CHECK(f.len == strlen(body) && memcmp(f.body, body, f.len) == 0);
    CHECK(f.h.origin == 0x11223344 && f.h.seq == 0x00020001 && f.h.kind == 3);
}

static void testSealedChecks() {
    core::Net net = testNet();
    uint8_t body[core::kBodyMaxSealed];
    for (size_t i = 0; i < sizeof(body); ++i) body[i] = (uint8_t)i;
    uint8_t frame[core::kFrameMax], copy[core::kFrameMax];
    size_t n = core::build(testHeader(), body, sizeof(body), net, frame);
    CHECK(n == core::kFrameMax);
    CHECK(core::build(testHeader(), body, sizeof(body) + 1, net, frame) == 0);
    n = core::build(testHeader(), body, 40, net, frame);
    core::Frame f;

    // A relay counts hops: the tag still holds.
    memcpy(copy, frame, n);
    copy[5] = 3;
    CHECK(core::open(copy, n, net, f) == core::Verdict::Ok && f.h.hops == 3);

    // Any other header byte or a body byte changed: the check fails.
    for (size_t i : {1u, 2u, 3u, 4u, 8u, 12u, 16u, 30u}) {
        memcpy(copy, frame, n);
        copy[i] ^= 0x01;
        core::Verdict v = core::open(copy, n, net, f);
        CHECK(v == core::Verdict::Check || (i == 1 && v != core::Verdict::Ok));
    }
    // Last tag byte.
    memcpy(copy, frame, n);
    copy[n - 1] ^= 0x80;
    CHECK(core::open(copy, n, net, f) == core::Verdict::Check);

    // Another network, no key, too short.
    core::Net other;
    uint8_t otherKey[core::kKeyLen] = {9};
    core::makeNet(otherKey, other);
    memcpy(copy, frame, n);
    CHECK(core::open(copy, n, other, f) == core::Verdict::OtherNet);
    core::Net none;
    memcpy(copy, frame, n);
    CHECK(core::open(copy, n, none, f) == core::Verdict::OtherNet);
    memcpy(copy, frame, n);
    CHECK(core::open(copy, 20, net, f) == core::Verdict::Short);
    CHECK(core::open(copy, 0, net, f) == core::Verdict::NotCore);
    uint8_t pre[4] = {40, 2, 0, 0};  // a bare module message starts with its type
    CHECK(core::open(pre, sizeof(pre), net, f) == core::Verdict::NotCore);
}

static void testUnsealed() {
    core::Net none;
    core::Net net = testNet();
    core::Header h = testHeader();
    h.module = (uint8_t)core::Module::Core;
    h.kind = (uint8_t)core::Kind::Info;
    uint8_t frame[core::kFrameMax];
    const uint8_t body[3] = {1, 0, 0};
    size_t n = core::build(h, body, sizeof(body), none, frame);
    CHECK(n == core::kHeaderLen + 3);
    CHECK(frame[1] == core::kUp && frame[6] == 0 && frame[7] == 0);
    core::Frame f;
    CHECK(core::open(frame, n, none, f) == core::Verdict::Ok && !f.sealed && f.len == 3);
    CHECK(core::open(frame, n, net, f) == core::Verdict::Ok && core::unsealedAllowed(f.h));

    // An unsealed frame that names a network is not genuine.
    frame[6] = net.id[0];
    frame[7] = net.id[1];
    CHECK(core::open(frame, n, net, f) == core::Verdict::Check);

    // A sealed frame on a device without a key.
    uint8_t sealed[core::kFrameMax];
    size_t m = core::build(testHeader(), body, sizeof(body), net, sealed);
    sealed[6] = sealed[7] = 0;
    CHECK(core::open(sealed, m, none, f) == core::Verdict::NoKey);

    core::Header q = testHeader();
    CHECK(!core::unsealedAllowed(q));
    q.module = 0;
    q.kind = (uint8_t)core::Kind::KeyOffer;
    CHECK(core::unsealedAllowed(q));
    q.kind = (uint8_t)core::Kind::Hub;
    CHECK(core::unsealedAllowed(q));
    q.kind = (uint8_t)core::Kind::Beacon;
    CHECK(!core::unsealedAllowed(q));
}

static void testRelayed() {
    core::Header h{};
    CHECK(!core::relayed(h));
    h.flags = core::kDown;
    CHECK(core::relayed(h));
    h.hops = core::kMaxHops;
    CHECK(!core::relayed(h));
    h.hops = core::kMaxHops - 1;
    h.flags = core::kUp | core::kSealed;
    CHECK(core::relayed(h));
}

static void testReplayGuard() {
    static core::ReplayGuard g;
    CHECK(g.take(7, 100));
    CHECK(!g.take(7, 100));
    CHECK(g.take(7, 98));
    CHECK(!g.take(7, 98));
    CHECK(g.take(7, 37));    // 63 below the top: inside the window
    CHECK(!g.take(7, 36));   // 64 below: too old
    CHECK(g.take(7, 300));   // jump: the window starts again
    CHECK(!g.take(7, 100));  // far below the new top
    CHECK(g.take(7, 299));
    CHECK(g.take(8, 100));  // another origin has its own window

    // A new start: the epoch moved on, seq is far higher.
    CHECK(g.take(7, (3u << 16) | 1));
    CHECK(!g.take(7, 299));

    // 64 origins are kept; the least recently used one goes first.
    g.clear();
    for (uint32_t o = 1; o <= core::ReplayGuard::kOrigins; ++o) CHECK(g.take(o, 10));
    CHECK(!g.take(1, 10));    // touches origin 1
    CHECK(g.take(1000, 10));  // evicts origin 2, the oldest now
    CHECK(!g.take(1, 10));    // origin 1 stayed
    CHECK(g.take(2, 10));     // origin 2 was forgotten
}

static void testRecentFilter() {
    static core::RecentFilter r;
    CHECK(r.fresh(1, 5, 1000));
    CHECK(!r.fresh(1, 5, 1000 + core::RecentFilter::kHoldMs - 1));
    CHECK(r.fresh(1, 5, 1000 + core::RecentFilter::kHoldMs));
    CHECK(r.fresh(1, 6, 6000));
    // More frames than slots within the hold time: the oldest goes first.
    static core::RecentFilter q;
    for (uint32_t s = 0; s < core::RecentFilter::kSlots; ++s) CHECK(q.fresh(2, s, 7000 + s));
    CHECK(q.fresh(2, 999, 7100));  // takes the slot of (2, 0)
    CHECK(!q.fresh(2, core::RecentFilter::kSlots - 1, 7100));
    CHECK(q.fresh(2, 0, 7100));
    // Wrapping millis.
    static core::RecentFilter w;
    CHECK(w.fresh(3, 1, 0xFFFFFF00u));
    CHECK(!w.fresh(3, 1, 0x00000100u));
    CHECK(w.fresh(3, 1, 0x00000100u + core::RecentFilter::kHoldMs));
}

static void testSequence() {
    core::Sequence s;
    bool store = false;
    s.start(2);
    CHECK(s.next(store) == ((2u << 16) | 1) && !store);
    CHECK(s.next(store) == ((2u << 16) | 2) && !store);
    for (int i = 0; i < 0xFFFD; ++i) s.next(store);
    CHECK(s.next(store) == ((3u << 16) | 1) && store && s.epoch() == 3);
    s.start(0xFFFE);
    for (int i = 0; i < 0xFFFF; ++i) CHECK(s.next(store) != 0);
    CHECK(s.next(store) == 0 && store);
    CHECK(s.next(store) == 0);
}

int main() {
    testKnownAnswer();
    testSealedChecks();
    testUnsealed();
    testRelayed();
    testReplayGuard();
    testRecentFilter();
    testSequence();
    if (fails) {
        printf("core_frame_test: %d failed\n", fails);
        return 1;
    }
    printf("core_frame_test: ok\n");
    return 0;
}
