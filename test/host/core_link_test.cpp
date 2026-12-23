// Host test: one device's side of the core (src/core/CoreLink.h).
// Build and run from the repository root (needs libmbedtls-dev):
//   g++ -std=c++17 -Wall -Wextra -I src test/host/core_link_test.cpp -lmbedcrypto -o /tmp/clt
//   /tmp/clt
#include <stdio.h>
#include <string.h>

#include "core/CoreLink.h"

static int fails = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
            ++fails;                                                     \
        }                                                                \
    } while (0)

using What = core::Received::What;

static const uint8_t kKey[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

struct Device {
    core::Link link;
    uint16_t stored = 0;
    bool storeOk = true;
    int stores = 0;

    Device(uint32_t origin, uint16_t epoch, bool keyed) {
        stored = epoch;
        link.begin(origin, epoch, [this](uint16_t e) {
            stores++;
            if (!storeOk) return false;
            stored = e;
            return true;
        });
        if (keyed) link.setKey(kKey);
    }
};

// A QuizState-like module message: type 38, then some bytes.
static size_t quizMsg(uint8_t* out) {
    out[0] = 38;
    out[1] = 2;
    for (int i = 2; i < 60; i++) out[i] = (uint8_t)i;
    return 60;
}

static void testRoundTrip() {
    Device a(0x11223344, 4, true), b(0x55667788, 0, true);
    CHECK(a.stored == 5 && a.stores == 1);
    uint8_t msg[64], frame[core::kFrameMax];
    size_t n = quizMsg(msg);
    size_t len = a.link.wrap(msg, n, frame);
    CHECK(len == core::kHeaderLen + n + core::kTagLen);
    CHECK(frame[0] == core::kMagic && (frame[1] & core::kSealed));
    CHECK(frame[2] == (uint8_t)core::Module::Quiz && frame[3] == 1 && frame[4] == 38);
    uint8_t copy[core::kFrameMax];
    memcpy(copy, frame, len);
    core::Received r = b.link.unwrap(copy, len, 100);
    CHECK(r.what == What::Message && r.sealed && r.len == n && memcmp(r.body, msg, n) == 0);
    CHECK(r.h.origin == 0x11223344 && r.h.seq == ((5u << 16) | 1));
    // The same frame again: a replay.
    memcpy(copy, frame, len);
    CHECK(b.link.unwrap(copy, len, 200).what == What::Drop);
    CHECK(b.link.stats().replay == 1);
    // The next frame of a counts on.
    len = a.link.wrap(msg, n, frame);
    CHECK(b.link.unwrap(frame, len, 300).what == What::Message);
}

static void testTypes() {
    Device a(1, 0, true), b(2, 0, true);
    uint8_t msg[8] = {50, 1, 0, 0, 0, 0, 0, 0}, frame[core::kFrameMax];
    size_t len = a.link.wrap(msg, sizeof(msg), frame);
    CHECK(frame[2] == (uint8_t)core::Module::Core && frame[4] == 50);
    CHECK(b.link.unwrap(frame, len, 1).what == What::Message);
    msg[0] = 44;  // FleetStatus
    len = a.link.wrap(msg, sizeof(msg), frame);
    CHECK(frame[2] == (uint8_t)core::Module::Fleet);
    msg[0] = 63;  // QuizSound
    len = a.link.wrap(msg, sizeof(msg), frame);
    CHECK(frame[2] == (uint8_t)core::Module::Sound);
    msg[0] = 7;  // light mesh: not a module message
    CHECK(a.link.wrap(msg, sizeof(msg), frame) == 0);
    msg[0] = 0xC1;
    CHECK(a.link.wrap(msg, sizeof(msg), frame) == 0);
    // Too long for a sealed frame.
    uint8_t big[core::kBodyMaxSealed + 1] = {38};
    CHECK(a.link.wrap(big, sizeof(big), frame) == 0);
    CHECK(a.link.wrap(big, core::kBodyMaxSealed, frame) == core::kFrameMax);
    // The new key for every device (#586): a sealed core message that goes on.
    uint8_t rekey[18] = {};
    len = a.link.wrapCore(core::Kind::Rekey, core::kDown, rekey, sizeof(rekey), frame);
    CHECK(len > 0);
    core::Received r = b.link.unwrap(frame, len, 1);
    CHECK(r.what == What::Core && r.sealed && r.h.kind == (uint8_t)core::Kind::Rekey);
    CHECK(core::relayed(r.h));
    // Never unsealed.
    CHECK(a.link.wrapOpen(core::Kind::Rekey, rekey, sizeof(rekey), frame) == 0);
    // The WiFi list (#585): the same, and it fills a frame.
    uint8_t wifi[core::kBodyMaxSealed] = {};
    len = a.link.wrapCore(core::Kind::Wifi, core::kDown, wifi, sizeof(wifi), frame);
    CHECK(len == core::kFrameMax);
    r = b.link.unwrap(frame, len, 1);
    CHECK(r.what == What::Core && r.sealed && r.h.kind == (uint8_t)core::Kind::Wifi);
    CHECK(core::relayed(r.h) && r.len == sizeof(wifi));
    CHECK(a.link.wrapOpen(core::Kind::Wifi, wifi, 16, frame) == 0);
}

static void testKeyless() {
    Device a(1, 0, false), b(2, 0, true), c(3, 0, false);
    uint8_t msg[64], frame[core::kFrameMax];
    size_t n = quizMsg(msg);
    CHECK(a.link.wrap(msg, n, frame) == 0);  // no key: no module messages
    CHECK(a.link.stats().refused == 1);
    const uint8_t info[4] = {1, 0, 0, 9};
    size_t len = a.link.wrapCore(core::Kind::Info, 0, info, sizeof(info), frame);
    CHECK(len == core::kHeaderLen + sizeof(info) && !(frame[1] & core::kSealed));
    CHECK(frame[6] == 0 && frame[7] == 0);
    uint8_t copy[core::kFrameMax];
    memcpy(copy, frame, len);
    core::Received r = b.link.unwrap(copy, len, 10);
    CHECK(r.what == What::Core && !r.sealed && r.h.kind == (uint8_t)core::Kind::Info);
    memcpy(copy, frame, len);
    CHECK(c.link.unwrap(copy, len, 10).what == What::Core);
    // An unsealed copy again within 4 s is a duplicate.
    memcpy(copy, frame, len);
    CHECK(b.link.unwrap(copy, len, 20).what == What::Drop);
    // Unsealed core messages other than info, key offer and pairing: refused.
    CHECK(a.link.wrapCore(core::Kind::InfoRequest, core::kDown, info, 1, frame) == 0);
    // A keyed device sends info sealed, the key offer unsealed.
    len = b.link.wrapCore(core::Kind::Info, 0, info, sizeof(info), frame);
    CHECK(frame[1] & core::kSealed);
    memcpy(copy, frame, len);
    CHECK(c.link.unwrap(copy, len, 30).what == What::Drop);  // c has no key
    CHECK(c.link.stats().otherNet == 1 && c.link.otherNetAt() == 30);
    len = b.link.wrapOpen(core::Kind::KeyOffer, kKey, sizeof(kKey), frame);
    CHECK(len == core::kHeaderLen + 16 && !(frame[1] & core::kSealed) && frame[6] == 0);
    r = c.link.unwrap(frame, len, 40);
    CHECK(r.what == What::Core && r.h.kind == (uint8_t)core::Kind::KeyOffer && r.len == 16);
    CHECK(b.link.wrapOpen(core::Kind::InfoRequest, info, 1, frame) == 0);
    // Taking the key.
    c.link.setKey(r.body);
    CHECK(c.link.keyed());
    len = b.link.wrap(msg, n, frame);
    CHECK(c.link.unwrap(frame, len, 50).what == What::Message);
}

static void testOtherNetAndTamper() {
    Device a(1, 0, true), b(2, 0, true);
    uint8_t other[16];
    memcpy(other, kKey, 16);
    other[0] ^= 1;
    b.link.setKey(other);
    uint8_t msg[64], frame[core::kFrameMax];
    size_t n = quizMsg(msg);
    size_t len = a.link.wrap(msg, n, frame);
    CHECK(b.link.unwrap(frame, len, 5).what == What::Drop);
    CHECK(b.link.stats().otherNet == 1 && b.link.otherNetAt() == 5);
    b.link.setKey(kKey);
    len = a.link.wrap(msg, n, frame);
    frame[core::kHeaderLen + 3] ^= 0x40;
    CHECK(b.link.unwrap(frame, len, 6).what == What::Drop);
    CHECK(b.link.stats().check == 1);
    // A relay may count hops: the tag does not cover them.
    len = a.link.wrap(msg, n, frame);
    frame[5] = 3;
    CHECK(b.link.unwrap(frame, len, 7).what == What::Message);
    // An unsealed module message is not genuine.
    core::Header h{};
    h.module = (uint8_t)core::Module::Quiz;
    h.major = 1;
    h.kind = 38;
    h.origin = 9;
    h.seq = 1;
    core::Net none;
    len = core::build(h, msg, n, none, frame);
    CHECK(b.link.unwrap(frame, len, 8).what == What::Drop);
}

// A frame of a later firmware, sealed under the network key.
static size_t laterFrame(uint32_t origin, uint32_t seq, uint8_t flags, uint8_t module,
                         uint8_t major, uint8_t kind, const uint8_t* body, size_t n,
                         uint8_t* frame) {
    core::Net net;
    CHECK(core::makeNet(kKey, net));
    core::Header h{};
    h.flags = flags;
    h.module = module;
    h.major = major;
    h.kind = kind;
    h.origin = origin;
    h.seq = seq;
    return core::build(h, body, n, net, frame);
}

static void testPass() {
    Device b(2, 0, true), c(3, 0, true);
    uint8_t body[20] = {9, 8, 7}, frame[core::kFrameMax], copy[core::kFrameMax];
    size_t len = laterFrame(1, 0x10001, core::kDown, 9, 1, 3, body, sizeof(body), frame);
    memcpy(copy, frame, len);
    core::Received r = b.link.unwrap(copy, len, 1);
    CHECK(r.what == What::Pass && r.h.module == 9 && r.h.hops == 0 && r.len == sizeof(body));
    // b sends it on: the same bytes but for hops.
    uint8_t fwd[core::kFrameMax];
    size_t fl = b.link.wrapPass(r.h, r.body, r.len, fwd);
    CHECK(fl == len && fwd[5] == 1 && b.link.stats().passed == 1);
    fwd[5] = 0;
    CHECK(memcmp(fwd, frame, len) == 0);
    fwd[5] = 1;
    // c takes the copy from b with the sender's origin, then drops the
    // original as already taken.
    core::Received rc = c.link.unwrap(fwd, fl, 2);
    CHECK(rc.what == What::Pass && rc.h.origin == 1 && rc.h.hops == 1);
    memcpy(copy, frame, len);
    CHECK(c.link.unwrap(copy, len, 3).what == What::Drop && c.link.stats().replay == 1);
    // b hears its own forward again: already taken.
    CHECK(b.link.unwrap(fwd, fl, 4).what == What::Drop);
    // No forward past kMaxHops, none of an unsealed frame.
    core::Header h = r.h;
    h.hops = core::kMaxHops;
    CHECK(b.link.wrapPass(h, r.body, r.len, fwd) == 0);
    h.hops = 0;
    h.flags = core::kDown;
    CHECK(b.link.wrapPass(h, r.body, r.len, fwd) == 0);
    // A device drops its own frames heard back.
    uint8_t msg[64];
    size_t n = quizMsg(msg);
    len = b.link.wrap(msg, n, frame);
    CHECK(b.link.unwrap(frame, len, 5).what == What::Drop && b.link.stats().own == 1);
    // A known module with a major this device does not have.
    len = laterFrame(1, 0x10002, core::kUp, (uint8_t)core::Module::Quiz, 2, 38, msg, n, frame);
    CHECK(c.link.unwrap(frame, len, 6).what == What::Pass);
    // A known module with a kind this device does not know.
    msg[0] = 99;
    len = laterFrame(1, 0x10003, core::kUp, (uint8_t)core::Module::Quiz, 1, 99, msg, n, frame);
    CHECK(c.link.unwrap(frame, len, 7).what == What::Pass);
    // A kind whose body does not start with it.
    msg[0] = 37;
    len = laterFrame(1, 0x10004, 0, (uint8_t)core::Module::Quiz, 1, 38, msg, n, frame);
    CHECK(c.link.unwrap(frame, len, 8).what == What::Pass);
}

static void testEpoch() {
    Device b(2, 7, true);
    CHECK(b.stored == 8);
    uint8_t msg[64], frame[core::kFrameMax];
    size_t n = quizMsg(msg);
    // A failed store at the start: nothing goes out until a store works.
    core::Link l;
    bool ok = false;
    l.begin(6, 10, [&](uint16_t) { return ok; });
    l.setKey(kKey);
    CHECK(l.wrap(msg, n, frame) == 0);
    ok = true;
    size_t len = l.wrap(msg, n, frame);
    CHECK(len > 0);
    core::Received r = b.link.unwrap(frame, len, 1);
    CHECK(r.what == What::Message && r.h.seq >> 16 == 11);
    // Epochs used up.
    core::Link x;
    x.begin(7, 0xFFFE, [](uint16_t) { return true; });
    x.setKey(kKey);
    CHECK(x.epoch() == 0xFFFF && x.wrap(msg, n, frame) == 0);
}

int main() {
    testRoundTrip();
    testTypes();
    testKeyless();
    testOtherNetAndTamper();
    testPass();
    testEpoch();
    if (fails) {
        printf("core_link_test: %d failed\n", fails);
        return 1;
    }
    printf("core_link_test: ok\n");
    return 0;
}
