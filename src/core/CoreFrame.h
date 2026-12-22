#pragma once
// Core frames of protocol 1.0 (docs/protocol.md, "Core frame", "Security"):
// the 16-byte header, sealing with AES-128-GCM under the network key, the
// replay window, the duplicate filter for forwarding and the sequence
// counter. No Arduino dependencies: the host tests in test/host build it with
// the system's mbedTLS.
#include <mbedtls/gcm.h>
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace core {

static constexpr uint8_t kMagic = 0xC1;
static constexpr size_t kHeaderLen = 16;
static constexpr size_t kTagLen = 8;
static constexpr size_t kKeyLen = 16;
static constexpr size_t kFrameMax = 250;  // ESP-NOW v1
static constexpr size_t kBodyMaxSealed = kFrameMax - kHeaderLen - kTagLen;
static constexpr size_t kBodyMaxOpen = kFrameMax - kHeaderLen;
static constexpr uint8_t kMaxHops = 6;  // a frame with more hops is not sent on

// flags
static constexpr uint8_t kUp = 1u << 0;
static constexpr uint8_t kDown = 1u << 1;
static constexpr uint8_t kSealed = 1u << 2;
static constexpr uint8_t kReply = 1u << 3;

// Modules (docs/compatibility.md, "Core 1 modules").
enum class Module : uint8_t { Core = 0, Fleet = 1, Quiz = 2, Direct = 3, Scene = 4, Sound = 5 };

// Messages of the core module. 50-53 are the mesh tree's messages, with the
// numbers and layouts of their type bytes (src/mesh/MeshRoute.h).
enum class Kind : uint8_t {
    Info = 0,
    InfoRequest = 1,
    Unsupported = 2,
    KeyOffer = 3,
    PairHello = 4,
    PairReply = 5,
    PairOpen = 6,
    PairConfirm = 7,
    PairKey = 8,
    Hub = 9,
    Rekey = 10,  // a new network key for every device, sealed under the current one
    Wifi = 11,   // the WiFi list for every device (WifiShare.h), only sealed
    Move = 12,   // a buzzer whose hub is gone comes to another hub (CoreMove.h)
    Beacon = 50,
    Topo = 51,
    FleetUp = 52,
    Trace = 53,
};

struct __attribute__((packed)) Header {
    uint8_t magic;
    uint8_t flags;
    uint8_t module;
    uint8_t major;
    uint8_t kind;
    uint8_t hops;
    uint8_t net[2];   // first two bytes of SHA-256 over the network key, 0 0 = no key
    uint32_t origin;  // last four bytes of the sender's station MAC
    uint32_t seq;     // epoch << 16 | counter
};
static_assert(sizeof(Header) == kHeaderLen, "core::Header layout");

// The network: its key and the id derived from it.
struct Net {
    bool keyed = false;
    uint8_t key[kKeyLen] = {};
    uint8_t id[2] = {0, 0};
};

inline bool _sha256(const uint8_t* in, size_t len, uint8_t out[32]) {
#if MBEDTLS_VERSION_MAJOR >= 3
    return mbedtls_sha256(in, len, out, 0) == 0;
#else
    return mbedtls_sha256_ret(in, len, out, 0) == 0;
#endif
}

// A network with this key. The id is never 0 0: that stands for "no key".
inline bool makeNet(const uint8_t key[kKeyLen], Net& out) {
    uint8_t d[32];
    if (!_sha256(key, kKeyLen, d)) return false;
    out.keyed = true;
    memcpy(out.key, key, kKeyLen);
    out.id[0] = d[0];
    out.id[1] = d[1];
    if (out.id[0] == 0 && out.id[1] == 0) out.id[1] = 1;
    return true;
}

// Nonce: origin, seq and header bytes 0, 2, 3, 4 (magic, module, major, kind).
inline void _nonce(const uint8_t* hdr, uint8_t nonce[12]) {
    memcpy(nonce, hdr + 8, 8);
    nonce[8] = hdr[0];
    nonce[9] = hdr[2];
    nonce[10] = hdr[3];
    nonce[11] = hdr[4];
}

// Additional authenticated data: the header with hops 0, so a relay can count
// hops without breaking the tag.
inline void _aad(const uint8_t* hdr, uint8_t aad[kHeaderLen]) {
    memcpy(aad, hdr, kHeaderLen);
    aad[5] = 0;
}

inline bool _gcm(bool encrypt, const uint8_t key[kKeyLen], const uint8_t* hdr, const uint8_t* in,
                 size_t len, uint8_t* out, uint8_t* tag) {
    uint8_t nonce[12], aad[kHeaderLen];
    _nonce(hdr, nonce);
    _aad(hdr, aad);
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    bool ok = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, kKeyLen * 8) == 0;
    if (ok && encrypt)
        ok = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, len, nonce, sizeof(nonce), aad,
                                       sizeof(aad), in, out, kTagLen, tag) == 0;
    else if (ok)
        ok = mbedtls_gcm_auth_decrypt(&gcm, len, nonce, sizeof(nonce), aad, sizeof(aad), tag,
                                      kTagLen, in, out) == 0;
    mbedtls_gcm_free(&gcm);
    return ok;
}

// Writes a frame into out (kFrameMax bytes): sealed under net's key when net
// has one, else unsealed with net 0 0. Sets magic, net and the sealed flag;
// takes flags (up, down, reply), module, major, kind, hops, origin and seq
// from h. Returns the frame length, 0 when the body is too long or sealing
// fails.
inline size_t build(const Header& h, const uint8_t* body, size_t len, const Net& net,
                    uint8_t* out) {
    if (len > (net.keyed ? kBodyMaxSealed : kBodyMaxOpen)) return 0;
    Header w = h;
    w.magic = kMagic;
    w.flags = (uint8_t)((h.flags & (kUp | kDown | kReply)) | (net.keyed ? kSealed : 0));
    w.net[0] = net.keyed ? net.id[0] : 0;
    w.net[1] = net.keyed ? net.id[1] : 0;
    memcpy(out, &w, kHeaderLen);
    if (!net.keyed) {
        if (len) memcpy(out + kHeaderLen, body, len);
        return kHeaderLen + len;
    }
    if (!_gcm(true, net.key, out, body, len, out + kHeaderLen, out + kHeaderLen + len)) return 0;
    return kHeaderLen + len + kTagLen;
}

enum class Verdict : uint8_t {
    Ok = 0,
    NotCore,   // magic is not 0xC1 (the light mesh)
    Short,     // shorter than the header (and the tag when sealed)
    Long,      // longer than an ESP-NOW frame
    OtherNet,  // net is neither ours nor 0 0
    NoKey,     // sealed, and this device has no key
    Check,     // the tag does not match
};

// A received frame. body points into the buffer given to open().
struct Frame {
    Header h;
    const uint8_t* body = nullptr;
    size_t len = 0;
    bool sealed = false;
};

// Checks a frame and, when sealed, decrypts its body in place. frame stays
// as received otherwise, so a relay sends on the original bytes: keep a copy
// when the frame is to be sent on after open(). A frame that passes is not
// yet new: run ReplayGuard (sealed) or RecentFilter (unsealed) on it.
inline Verdict open(uint8_t* frame, size_t len, const Net& net, Frame& out) {
    if (len < 1 || frame[0] != kMagic) return Verdict::NotCore;
    if (len < kHeaderLen) return Verdict::Short;
    if (len > kFrameMax) return Verdict::Long;
    memcpy(&out.h, frame, kHeaderLen);
    bool netZero = out.h.net[0] == 0 && out.h.net[1] == 0;
    bool netOurs = net.keyed && out.h.net[0] == net.id[0] && out.h.net[1] == net.id[1];
    if (!netZero && !netOurs) return Verdict::OtherNet;
    out.sealed = (out.h.flags & kSealed) != 0;
    if (!out.sealed && !netZero) return Verdict::Check;  // unsealed frames carry net 0 0
    if (!out.sealed) {
        out.body = frame + kHeaderLen;
        out.len = len - kHeaderLen;
        return Verdict::Ok;
    }
    if (len < kHeaderLen + kTagLen) return Verdict::Short;
    if (!net.keyed) return Verdict::NoKey;
    if (!netOurs) return Verdict::OtherNet;
    size_t n = len - kHeaderLen - kTagLen;
    uint8_t* body = frame + kHeaderLen;
    if (!_gcm(false, net.key, frame, body, n, body, body + n)) return Verdict::Check;
    out.body = body;
    out.len = n;
    return Verdict::Ok;
}

// Unsealed frames a device takes (docs/protocol.md, "Security"): the core
// info, the key offer, pairing, the hub's beacon and a buzzer that looks for
// a new hub. A device without a key takes only these; a device with a key
// also takes them, from devices without one.
inline bool unsealedAllowed(const Header& h) {
    if (h.module != (uint8_t)Module::Core) return false;
    switch ((Kind)h.kind) {
        case Kind::Info:
        case Kind::KeyOffer:
        case Kind::PairHello:
        case Kind::PairReply:
        case Kind::PairOpen:
        case Kind::PairConfirm:
        case Kind::PairKey:
        case Kind::Hub:
        case Kind::Move:
            return true;
        default:
            return false;
    }
}

// Whether a device sends the frame on (docs/protocol.md, "Forwarding"):
// up or down set and fewer than kMaxHops forwards so far. Whether it is new
// decides the caller (ReplayGuard, RecentFilter).
inline bool relayed(const Header& h) { return (h.flags & (kUp | kDown)) != 0 && h.hops < kMaxHops; }

// Replay protection for sealed frames: for each of the last kOrigins
// origins the highest seq taken and a 64-bit window below it. Feed it only
// frames whose tag checked out, so a forged frame cannot move a window.
class ReplayGuard {
   public:
    static constexpr size_t kOrigins = 64;

    // True when (origin, seq) is new; it then counts as taken.
    bool take(uint32_t origin, uint32_t seq) {
        Entry* e = _find(origin);
        if (!e) {
            e = _oldest();
            e->origin = origin;
            e->used = true;
            e->top = seq;
            e->window = 1;
            e->touched = ++_clock;
            return true;
        }
        e->touched = ++_clock;
        if (seq > e->top) {
            uint32_t shift = seq - e->top;
            e->window = shift >= 64 ? 1 : (e->window << shift) | 1;
            e->top = seq;
            return true;
        }
        uint32_t back = e->top - seq;
        if (back >= 64) return false;
        uint64_t bit = 1ull << back;
        if (e->window & bit) return false;
        e->window |= bit;
        return true;
    }

    void clear() {
        memset(_e, 0, sizeof(_e));
        _clock = 0;
    }

   private:
    struct Entry {
        uint32_t origin;
        uint32_t top;
        uint64_t window;  // bit i: top - i taken
        uint32_t touched;
        bool used;
    };
    Entry* _find(uint32_t origin) {
        for (auto& e : _e)
            if (e.used && e.origin == origin) return &e;
        return nullptr;
    }
    Entry* _oldest() {
        Entry* o = &_e[0];
        for (auto& e : _e) {
            if (!e.used) return &e;
            if (e.touched < o->touched) o = &e;
        }
        return o;
    }
    Entry _e[kOrigins] = {};
    uint32_t _clock = 0;
};

// "New" for forwarding and for unsealed frames: (origin, seq) not seen in the
// last kHoldMs.
class RecentFilter {
   public:
    static constexpr size_t kSlots = 48;
    static constexpr uint32_t kHoldMs = 4000;

    // True when (origin, seq) was not seen within kHoldMs; records it.
    bool fresh(uint32_t origin, uint32_t seq, uint32_t nowMs) {
        Slot* free = nullptr;
        Slot* oldest = &_s[0];
        for (auto& s : _s) {
            bool live = s.used && nowMs - s.at < kHoldMs;
            if (live && s.origin == origin && s.seq == seq) return false;
            if (!live && !free) free = &s;
            if (s.at - oldest->at > 0x80000000u) oldest = &s;  // s.at older
        }
        Slot* s = free ? free : oldest;
        *s = Slot{origin, seq, nowMs, true};
        return true;
    }

   private:
    struct Slot {
        uint32_t origin;
        uint32_t seq;
        uint32_t at;
        bool used;
    };
    Slot _s[kSlots] = {};
};

// The sender's sequence numbers: epoch << 16 | counter. The epoch comes from
// NVS and counts up at every start and when the counter wraps; the caller
// stores it (storeEpoch) before the first frame of the new epoch goes out.
class Sequence {
   public:
    // epoch: the value stored in NVS at the start, already counted up.
    void start(uint16_t epoch) {
        _epoch = epoch;
        _counter = 0;
    }

    // The next seq, or 0 when the epochs are used up (0xFFFF): then no sealed
    // frame goes out until the network key is renewed. needStore is set
    // when the epoch moved on and has to be stored first.
    uint32_t next(bool& needStore) {
        needStore = false;
        if (_epoch == 0xFFFF) return 0;
        if (_counter == 0xFFFF) {
            ++_epoch;
            _counter = 0;
            needStore = true;
            if (_epoch == 0xFFFF) return 0;
        }
        ++_counter;
        return ((uint32_t)_epoch << 16) | _counter;
    }

    uint16_t epoch() const { return _epoch; }

   private:
    uint16_t _epoch = 0;
    uint16_t _counter = 0;
};

}  // namespace core
