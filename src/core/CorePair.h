#pragma once
// Pairing a device without a key at the hub (docs/protocol.md, "Pairing"):
// X25519 with a commitment, four directions from the shared secret that the
// person presses on the device, then the network key sealed under the
// pairing key. Plain C++ on mbedTLS, so the host tests in test/host run it;
// the radio, the timers and the keys come from the caller.
#include <mbedtls/ecdh.h>
#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "CoreFrame.h"

namespace core {
namespace pair {

static constexpr size_t kPubLen = 32;
static constexpr size_t kCommitLen = 16;
static constexpr uint8_t kDirections = 4;     // the sequence: 2 bits each, up right down left
static constexpr uint32_t kHelloMs = 1000;    // hub: hello and open repeat
static constexpr uint32_t kSearchMs = 60000;  // hub: no device answered
static constexpr uint32_t kEnterMs = 90000;   // the person presses the directions
static constexpr uint32_t kDoneMs = 30000;    // hub: answers late confirmations

struct __attribute__((packed)) Hello {
    uint32_t session;
    uint8_t commit[kCommitLen];  // first 16 bytes of SHA-256 over the hub's public key
};
struct __attribute__((packed)) Reply {
    uint32_t session;
    uint8_t pub[kPubLen];
};
struct __attribute__((packed)) Open {
    uint32_t session;
    uint32_t target;  // the device's origin
    uint8_t pub[kPubLen];
};
struct __attribute__((packed)) Confirm {
    uint32_t session;
    uint8_t tag[kTagLen];
};
struct __attribute__((packed)) KeyMsg {
    uint32_t session;
    uint32_t target;
    uint8_t key[kKeyLen];
    uint8_t tag[kTagLen];
};
static_assert(sizeof(Hello) == 20 && sizeof(Reply) == 36 && sizeof(Open) == 40 &&
                  sizeof(Confirm) == 12 && sizeof(KeyMsg) == 32,
              "pairing message layout");

using Rng = int (*)(void*, unsigned char*, size_t);

// An X25519 key pair for one pairing.
class Ephemeral {
   public:
    ~Ephemeral() { clear(); }
    bool make(Rng rng, void* rngCtx) {
        clear();
        mbedtls_ecdh_init(&_ctx);
        _live = true;
        uint8_t out[kPubLen + 1];
        size_t olen = 0;
        if (mbedtls_ecdh_setup(&_ctx, MBEDTLS_ECP_DP_CURVE25519) != 0 ||
            mbedtls_ecdh_make_public(&_ctx, &olen, out, sizeof(out), rng, rngCtx) != 0 ||
            olen != sizeof(out) || out[0] != kPubLen) {
            clear();
            return false;
        }
        memcpy(_pub, out + 1, kPubLen);
        return true;
    }
    // The shared secret with the other side's public key.
    bool shared(const uint8_t theirs[kPubLen], uint8_t out[32], Rng rng, void* rngCtx) {
        if (!_live) return false;
        uint8_t in[kPubLen + 1];
        in[0] = kPubLen;
        memcpy(in + 1, theirs, kPubLen);
        size_t olen = 0;
        return mbedtls_ecdh_read_public(&_ctx, in, sizeof(in)) == 0 &&
               mbedtls_ecdh_calc_secret(&_ctx, &olen, out, 32, rng, rngCtx) == 0 && olen == 32;
    }
    const uint8_t* pub() const { return _pub; }
    bool live() const { return _live; }
    void clear() {
        if (_live) mbedtls_ecdh_free(&_ctx);
        _live = false;
        memset(_pub, 0, sizeof(_pub));
    }

   private:
    mbedtls_ecdh_context _ctx;
    bool _live = false;
    uint8_t _pub[kPubLen] = {};
};

inline void commitOf(const uint8_t pub[kPubLen], uint8_t out[kCommitLen]) {
    uint8_t d[32];
    _sha256(pub, kPubLen, d);
    memcpy(out, d, kCommitLen);
}

// Pairing key and directions from the shared secret, both public keys and
// the session. label keeps the keys of the two ways in apart (CoreMove.h).
struct Derived {
    uint8_t key[kKeyLen];
    uint8_t dirs[kDirections];  // 0 up, 1 right, 2 down, 3 left
};

static constexpr size_t kLabelLen = 13;
static constexpr char kPairLabel[kLabelLen + 1] = "buzzer pair 1";

inline bool derive(const uint8_t shared[32], const uint8_t hubPub[kPubLen],
                   const uint8_t devPub[kPubLen], uint32_t session, Derived& out,
                   const char (&label)[kLabelLen + 1] = kPairLabel) {
    uint8_t in[kLabelLen + 32 + 2 * kPubLen + 4];
    size_t n = 0;
    memcpy(in + n, label, kLabelLen);
    n += kLabelLen;
    memcpy(in + n, shared, 32);
    n += 32;
    memcpy(in + n, hubPub, kPubLen);
    n += kPubLen;
    memcpy(in + n, devPub, kPubLen);
    n += kPubLen;
    memcpy(in + n, &session, 4);
    n += 4;
    uint8_t d[32];
    bool ok = _sha256(in, n, d);
    memset(in, 0, sizeof(in));
    if (!ok) return false;
    memcpy(out.key, d, kKeyLen);
    for (uint8_t i = 0; i < kDirections; i++) out.dirs[i] = (uint8_t)((d[16] >> (2 * i)) & 3);
    memset(d, 0, sizeof(d));
    return true;
}

// The directions as 2-bit fields from bit 0 (the fleet's pair op format).
inline uint16_t dirBits(const Derived& d) {
    uint16_t b = 0;
    for (uint8_t i = 0; i < kDirections; i++) b |= (uint16_t)(d.dirs[i] << (2 * i));
    return b;
}

inline void _pairNonce(uint32_t session, uint32_t target, const char tagChars[4],
                       uint8_t nonce[12]) {
    memcpy(nonce, &session, 4);
    memcpy(nonce + 4, &target, 4);
    memcpy(nonce + 8, tagChars, 4);
}

inline bool _seal(bool encrypt, const uint8_t key[kKeyLen], const uint8_t nonce[12],
                  const uint8_t* in, size_t len, uint8_t* out, uint8_t* tag) {
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    bool ok = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, kKeyLen * 8) == 0;
    if (ok && encrypt)
        ok = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, len, nonce, 12, nullptr, 0, in,
                                       out, kTagLen, tag) == 0;
    else if (ok)
        ok = mbedtls_gcm_auth_decrypt(&gcm, len, nonce, 12, nullptr, 0, tag, kTagLen, in, out) == 0;
    mbedtls_gcm_free(&gcm);
    return ok;
}

// The device's proof that the person entered the directions: a tag under
// the pairing key over nothing.
inline bool confirmTag(const Derived& d, uint32_t session, uint32_t device, uint8_t tag[kTagLen]) {
    uint8_t nonce[12], none[1] = {0}, out[1];
    _pairNonce(session, device, "CONF", nonce);
    return _seal(true, d.key, nonce, none, 0, out, tag);
}

inline bool checkConfirm(const Derived& d, uint32_t session, uint32_t device,
                         const uint8_t tag[kTagLen]) {
    uint8_t want[kTagLen];
    if (!confirmTag(d, session, device, want)) return false;
    uint8_t diff = 0;
    for (size_t i = 0; i < kTagLen; i++) diff |= (uint8_t)(want[i] ^ tag[i]);
    return diff == 0;
}

inline bool sealKey(const Derived& d, uint32_t session, uint32_t device,
                    const uint8_t netKey[kKeyLen], KeyMsg& out) {
    out.session = session;
    out.target = device;
    uint8_t nonce[12];
    _pairNonce(session, device, "KEYS", nonce);
    return _seal(true, d.key, nonce, netKey, kKeyLen, out.key, out.tag);
}

inline bool openKey(const Derived& d, uint32_t device, const KeyMsg& m, uint8_t netKey[kKeyLen]) {
    if (m.target != device) return false;
    uint8_t nonce[12];
    _pairNonce(m.session, device, "KEYS", nonce);
    uint8_t tag[kTagLen];
    memcpy(tag, m.tag, kTagLen);
    return _seal(false, d.key, nonce, m.key, kKeyLen, netKey, tag);
}

// The device's side. It answers a hello only while it has no key.
class Device {
   public:
    enum class Phase : uint8_t { Idle, Replied, Entering, Confirmed };

    explicit Device(uint32_t origin = 0) : _origin(origin) {}
    void setOrigin(uint32_t origin) { _origin = origin; }
    Phase phase() const { return _phase; }
    const Derived& derived() const { return _d; }

    // A hello: the reply to send, false when this device answers none now.
    bool onHello(const Hello& h, uint32_t now, Rng rng, void* rngCtx, Reply& out) {
        if (_phase != Phase::Idle && h.session != _session) return false;
        if (_phase == Phase::Idle) {
            if (!_eph.make(rng, rngCtx)) return false;
            _session = h.session;
            memcpy(_commit, h.commit, kCommitLen);
            _phase = Phase::Replied;
            _until = now + kEnterMs;
        }
        if (_phase != Phase::Replied) return false;
        out.session = _session;
        memcpy(out.pub, _eph.pub(), kPubLen);
        return true;
    }

    // An open: true when it is for this device and the hub kept its
    // commitment; then the person enters derived().dirs.
    bool onOpen(const Open& o, uint32_t now, Rng rng, void* rngCtx) {
        if (_phase != Phase::Replied || o.session != _session || o.target != _origin) return false;
        uint8_t c[kCommitLen];
        commitOf(o.pub, c);
        uint8_t shared[32];
        bool ok = memcmp(c, _commit, kCommitLen) == 0 && _eph.shared(o.pub, shared, rng, rngCtx) &&
                  derive(shared, o.pub, _eph.pub(), _session, _d);
        memset(shared, 0, sizeof(shared));
        _eph.clear();
        if (!ok) {
            reset();
            return false;
        }
        _phase = Phase::Entering;
        _until = now + kEnterMs;
        return true;
    }

    // The person entered the directions: the confirmation to send (again
    // on every call until the key arrives).
    bool confirm(Confirm& out) {
        if (_phase != Phase::Entering && _phase != Phase::Confirmed) return false;
        _phase = Phase::Confirmed;
        out.session = _session;
        return confirmTag(_d, _session, _origin, out.tag);
    }

    // The network key: true when it opened.
    bool onKey(const KeyMsg& m, uint8_t netKey[kKeyLen]) {
        if (_phase != Phase::Confirmed || m.session != _session) return false;
        if (!openKey(_d, _origin, m, netKey)) return false;
        reset();
        return true;
    }

    // Gives up after its time.
    bool expired(uint32_t now) {
        if (_phase == Phase::Idle || (int32_t)(now - _until) < 0) return false;
        reset();
        return true;
    }

    void reset() {
        _eph.clear();
        memset(&_d, 0, sizeof(_d));
        _phase = Phase::Idle;
        _session = 0;
    }

   private:
    uint32_t _origin;
    Phase _phase = Phase::Idle;
    uint32_t _session = 0;
    uint32_t _until = 0;
    uint8_t _commit[kCommitLen] = {};
    Ephemeral _eph;
    Derived _d{};
};

// The hub's side: one device per pairing, the first that answers.
class Hub {
   public:
    enum class Phase : uint8_t { Idle, Searching, Showing, Done, Failed };

    Phase phase() const { return _phase; }
    uint32_t target() const { return _target; }
    const Derived& derived() const { return _d; }
    uint32_t session() const { return _session; }

    // Starts a pairing: send hello() now and every kHelloMs.
    bool start(uint32_t session, uint32_t now, Rng rng, void* rngCtx) {
        reset();
        if (!_eph.make(rng, rngCtx)) {
            _phase = Phase::Failed;
            return false;
        }
        _session = session ? session : 1;
        _phase = Phase::Searching;
        _until = now + kSearchMs;
        return true;
    }

    void hello(Hello& out) const {
        out.session = _session;
        commitOf(_eph.pub(), out.commit);
    }

    // A reply: true when it is the device of this pairing; then send open()
    // every kHelloMs and show derived().dirs.
    bool onReply(uint32_t device, const Reply& r, uint32_t now, Rng rng, void* rngCtx) {
        if (_phase != Phase::Searching || r.session != _session) return false;
        uint8_t shared[32];
        memcpy(_hubPub, _eph.pub(), kPubLen);
        bool ok =
            _eph.shared(r.pub, shared, rng, rngCtx) && derive(shared, _hubPub, r.pub, _session, _d);
        memset(shared, 0, sizeof(shared));
        _eph.clear();
        if (!ok) {
            _phase = Phase::Failed;
            return false;
        }
        _target = device;
        _phase = Phase::Showing;
        _until = now + kEnterMs;
        return true;
    }

    void open(Open& out) const {
        out.session = _session;
        out.target = _target;
        memcpy(out.pub, _hubPub, kPubLen);
    }

    // A confirmation: true when the device proved the directions; then send
    // the key with sealKey(). Also answers repeats after Done.
    bool onConfirm(uint32_t device, const Confirm& c, uint32_t now) {
        if ((_phase != Phase::Showing && _phase != Phase::Done) || c.session != _session ||
            device != _target)
            return false;
        if (!checkConfirm(_d, _session, device, c.tag)) return false;
        if (_phase == Phase::Showing) _until = now + kDoneMs;
        _phase = Phase::Done;
        return true;
    }

    bool keyFor(const uint8_t netKey[kKeyLen], KeyMsg& out) const {
        return _phase == Phase::Done && sealKey(_d, _session, _target, netKey, out);
    }

    // Searching or showing ran out (Failed), or Done is over (Idle).
    bool expired(uint32_t now) {
        if ((_phase != Phase::Searching && _phase != Phase::Showing && _phase != Phase::Done) ||
            (int32_t)(now - _until) < 0)
            return false;
        bool done = _phase == Phase::Done;
        reset();
        if (!done) _phase = Phase::Failed;
        return true;
    }

    void reset() {
        _eph.clear();
        memset(&_d, 0, sizeof(_d));
        memset(_hubPub, 0, sizeof(_hubPub));
        _phase = Phase::Idle;
        _target = 0;
    }

   private:
    Phase _phase = Phase::Idle;
    uint32_t _session = 0;
    uint32_t _target = 0;
    uint32_t _until = 0;
    uint8_t _hubPub[kPubLen] = {};
    Ephemeral _eph;
    Derived _d{};
};

}  // namespace pair
}  // namespace core
