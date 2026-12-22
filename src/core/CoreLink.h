#pragma once
// One device's side of the core (docs/protocol.md): packs each of its
// transmissions into a core frame (sealed when it has the network key) and
// checks, opens and sorts every core frame it receives. Plain C++ on top of
// CoreFrame.h, so the host tests in test/host run it.
//
// Threads: unwrap() runs in the ESP-NOW receive callback, everything else in
// the loop task. The network is copied under a lock; the replay window
// belongs to unwrap(), the sequence counter to the senders.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <functional>

#include "CoreFrame.h"

#if defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#endif

namespace core {

static constexpr uint8_t kModuleMajor = 1;  // every module of 1.0

// The module of a module message, by its type byte (docs/compatibility.md).
// False for a type outside the buzzer family.
inline bool moduleOfType(uint8_t type, Module& out) {
    switch (type) {
        case 37:  // QuizInvite
        case 38:  // QuizState
        case 39:  // QuizReport
        case 40:  // QuizStatus
        case 41:  // QuizAdmit
        case 42:  // QuizRelease
        case 43:  // QuizChannel
        case 46:  // QuizKeys
        case 47:  // QuizRules
        case 48:  // QuizTeacher
        case 49:  // QuizLive
        case 62:  // QuizMarks
        case 64:  // QuizLooks
        case 66:  // HubSync
        case 67:  // QuizPalette
        case 68:  // QuizKeyColors
            out = Module::Quiz;
            return true;
        case 44:  // FleetStatus
        case 45:  // FleetCommand
        case 60:  // FleetInfo
        case 69:  // FleetTrace
        case 70:  // FleetAside
            out = Module::Fleet;
            return true;
        case 50:  // MeshBeacon
        case 51:  // MeshTopo
        case 52:  // MeshFleetUp
        case 53:  // MeshTrace
            out = Module::Core;
            return true;
        case 54:  // QuizShow
        case 57:  // QuizDirect
        case 58:  // QuizLeds
        case 59:  // QuizRaw
        case 61:  // QuizLocal
        case 65:  // QuizTilt
            out = Module::Direct;
            return true;
        case 55:  // QuizScene
        case 56:  // QuizEffect
            out = Module::Scene;
            return true;
        case 63:  // QuizSound
            out = Module::Sound;
            return true;
        default:
            return false;
    }
}

// Core messages of 1.0 other than the mesh tree's.
inline bool coreMessage(uint8_t kind) { return kind <= (uint8_t)Kind::Wifi; }

struct Received {
    enum class What : uint8_t {
        NotCore,  // not a core frame: the light mesh
        Drop,     // not genuine, not for this network, or already taken
        Message,  // a module message: body starts with its type byte
        Core,     // a core message (info, key offer, pairing ...)
        Pass,     // a module, major or kind this device does not know
    };
    What what = What::Drop;
    Header h{};
    const uint8_t* body = nullptr;
    size_t len = 0;
    bool sealed = false;
};

class Link {
   public:
    struct Stats {
        uint32_t sent = 0;
        uint32_t taken = 0;
        uint32_t otherNet = 0;  // sealed under another key
        uint32_t check = 0;     // failed check, or unsealed where sealed was due
        uint32_t replay = 0;    // already taken, also a copy over another path
        uint32_t noKey = 0;     // sealed, and this device has no key
        uint32_t refused = 0;   // not sent: no key, epochs used up, too long
        uint32_t passed = 0;    // sent on for another device
        uint32_t own = 0;       // own frames heard back from a relay
    };

    // origin: the last four bytes of the station MAC. storedEpoch: the epoch
    // in NVS; the link counts it up and stores it before the first frame.
    // storeEpoch writes it to NVS, false when that failed.
    void begin(uint32_t origin, uint16_t storedEpoch, std::function<bool(uint16_t)> storeEpoch) {
        _origin = origin;
        _store = storeEpoch;
        uint16_t e = storedEpoch == 0xFFFF ? 0xFFFF : (uint16_t)(storedEpoch + 1);
        _seq.start(e);
        _unstored = e != 0xFFFF && !(_store && _store(e));
    }

    void setKey(const uint8_t key[kKeyLen]) {
        Net n;
        if (!makeNet(key, n)) return;
        _lock();
        _net = n;
        _unlock();
        _replay.clear();
    }

    void clearKey() {
        _lock();
        _net = Net{};
        _unlock();
    }

    bool keyed() const { return _net.keyed; }
    // The network id, 0 0 without a key.
    void netId(uint8_t out[2]) const {
        out[0] = _net.id[0];
        out[1] = _net.id[1];
    }
    uint32_t origin() const { return _origin; }
    uint16_t epoch() const { return _seq.epoch(); }
    const Stats& stats() const { return _stats; }
    // When a frame of another network was last heard (millis, 0 = never).
    uint32_t otherNetAt() const { return _otherNetAt; }

    // A module message (type byte first) as a core frame into out
    // (kFrameMax bytes). flags: kUp or kDown for a message the relays send
    // on whatever its kind. 0 when nothing may
    // go out: no key, epochs used up, not a buzzer-family type, too long.
    size_t wrap(const uint8_t* msg, size_t len, uint8_t* out, uint8_t flags = 0) {
        Module m;
        if (len < 1 || !moduleOfType(msg[0], m)) return _refuse();
        Header h{};
        h.flags = (uint8_t)(flags & (kUp | kDown));
        h.module = (uint8_t)m;
        h.major = kModuleMajor;
        h.kind = msg[0];
        return _build(h, msg, len, out);
    }

    // A core message (Kind 0-10). Sealed with a key; without one only the
    // messages unsealedAllowed() names go out.
    size_t wrapCore(Kind kind, uint8_t flags, const uint8_t* body, size_t len, uint8_t* out) {
        Header h{};
        h.flags = (uint8_t)(flags & (kUp | kDown | kReply));
        h.module = (uint8_t)Module::Core;
        h.major = kModuleMajor;
        h.kind = (uint8_t)kind;
        return _build(h, body, len, out);
    }

    // A core message that always goes out unsealed (key offer, pairing, the
    // hub's beacon for devices without a key):
    // net 0 0 also on a device with a key.
    size_t wrapOpen(Kind kind, const uint8_t* body, size_t len, uint8_t* out) {
        Header h{};
        h.module = (uint8_t)Module::Core;
        h.major = kModuleMajor;
        h.kind = (uint8_t)kind;
        if (!unsealedAllowed(h)) return _refuse();
        Net none;
        return _finish(h, body, len, none, out);
    }

    // A sealed frame with `up` or `down` to send on (docs/protocol.md,
    // "Forwarding"): h and body as unwrap() gave them. Origin and seq stay
    // the sender's and hops counts up, so the frame goes out as it came in
    // but for hops, and a receiver drops the copies with its replay window.
    size_t wrapPass(const Header& h, const uint8_t* body, size_t len, uint8_t* out) {
        Net net = _net;  // written only by this task
        if (!net.keyed || !(h.flags & kSealed) || h.hops >= kMaxHops) return _refuse();
        Header x = h;
        x.hops = (uint8_t)(h.hops + 1);
        size_t n = build(x, body, len, net, out);
        if (n == 0) return _refuse();
        _stats.passed++;
        return n;
    }

    // Checks and sorts a received frame; a sealed body is decrypted in place.
    Received unwrap(uint8_t* frame, size_t len, uint32_t nowMs) {
        Received r;
        if (len < 1 || frame[0] != kMagic) {
            r.what = Received::What::NotCore;
            return r;
        }
        _lock();
        Net net = _net;
        _unlock();
        Frame f;
        Verdict v = open(frame, len, net, f);
        if (v != Verdict::Ok) {
            if (v == Verdict::OtherNet || v == Verdict::NoKey) {
                _otherNetAt = nowMs ? nowMs : 1;
                if (v == Verdict::OtherNet)
                    _stats.otherNet++;
                else
                    _stats.noKey++;
            } else {
                _stats.check++;
            }
            return r;
        }
        if (f.h.origin == _origin) {
            _stats.own++;
            return r;
        }
        if (f.sealed) {
            if (!_replay.take(f.h.origin, f.h.seq)) {
                _stats.replay++;
                return r;
            }
        } else {
            if (!unsealedAllowed(f.h)) {
                _stats.check++;
                return r;
            }
            if (!_recent.fresh(f.h.origin, f.h.seq, nowMs)) {
                _stats.replay++;
                return r;
            }
        }
        _stats.taken++;
        r.h = f.h;
        r.body = f.body;
        r.len = f.len;
        r.sealed = f.sealed;
        Module m;
        if (f.h.major == kModuleMajor && f.h.module == (uint8_t)Module::Core &&
            coreMessage(f.h.kind))
            r.what = Received::What::Core;
        else if (f.h.major == kModuleMajor && f.len >= 1 && f.body[0] == f.h.kind &&
                 moduleOfType(f.h.kind, m) && (uint8_t)m == f.h.module)
            r.what = Received::What::Message;
        else
            r.what = Received::What::Pass;
        return r;
    }

   private:
    uint32_t _origin = 0;
    Net _net;
    Sequence _seq;
    bool _unstored = false;  // the epoch in use is not in NVS yet
    std::function<bool(uint16_t)> _store;
    ReplayGuard _replay;
    RecentFilter _recent;
    Stats _stats;
    volatile uint32_t _otherNetAt = 0;

#if defined(ESP_PLATFORM)
    portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
    void _lock() { portENTER_CRITICAL(&_mux); }
    void _unlock() { portEXIT_CRITICAL(&_mux); }
#else
    void _lock() {}
    void _unlock() {}
#endif

    size_t _refuse() {
        _stats.refused++;
        return 0;
    }

    size_t _build(Header& h, const uint8_t* body, size_t len, uint8_t* out) {
        Net net = _net;  // written only by this task
        if (!net.keyed && !unsealedAllowed(h)) return _refuse();
        return _finish(h, body, len, net, out);
    }

    size_t _finish(Header& h, const uint8_t* body, size_t len, const Net& net, uint8_t* out) {
        if (_unstored) {
            if (!_store || !_store(_seq.epoch())) return _refuse();
            _unstored = false;
        }
        bool needStore = false;
        uint32_t seq = _seq.next(needStore);
        if (needStore && !(_store && _store(_seq.epoch()))) {
            _unstored = true;
            return _refuse();
        }
        if (seq == 0) return _refuse();
        h.origin = _origin;
        h.seq = seq;
        size_t n = build(h, body, len, net, out);
        if (n == 0) return _refuse();
        _stats.sent++;
        return n;
    }
};

}  // namespace core
