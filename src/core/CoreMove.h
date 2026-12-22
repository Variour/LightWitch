#pragma once
// A buzzer whose hub is gone comes into another hub's network (#586,
// docs/protocol.md "Moving to another hub"). Großer Knopf and Mitte held at
// the buzzer start it; the presenter's tap at the new hub ends it. Plain C++
// on mbedTLS, so the host tests in test/host run it; the radio, the timers,
// the flash and the lights come from the caller.
//
// - Check: the buzzer asks for a hub of its own network, on its channel and
//   on every other one. One that answers, also over a relay, keeps it where
//   it is (No).
// - Open, for kOpenMs: it goes through the channels, says that it looks for a
//   new hub (`seek`) and stays where a hub takes devices. Its old key stays
//   in use until a hub's `take` opens under the key both derived.
// - Its old hub heard at any moment, a session, the time over: nothing has
//   changed.
//
// Other buzzers of its network are no hub, so a whole kit can move.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "CoreFrame.h"
#include "CorePair.h"

namespace core {
namespace move {

// The device.
static constexpr uint32_t kHomeMs = 4000;       // asks on its own channel first
static constexpr uint32_t kDwellMs = 1500;      // per other channel; a hub's beacon comes every 1 s
static constexpr uint32_t kAgainMs = 2000;      // and on its own once more
static constexpr uint32_t kAskMs = 500;         // between two asks
static constexpr uint32_t kCheckMaxMs = 90000;  // the radio was never free this long: No
static constexpr uint32_t kOpenMs = 300000;     // open for a new hub
static constexpr uint32_t kAskOpenMs = 5000;    // between two asks while it stays with a hub
static constexpr uint32_t kSeekMs = 2000;       // between two `seek`
static constexpr uint32_t kSeekJitterMs = 400;  // and up to this much more
static constexpr uint32_t kStayMs = 8000;       // with a hub it does not hear any more
static constexpr uint32_t kHelloWaitMs = 2500;  // a hub that pairs may still say it takes by tap
static constexpr uint32_t kHeardMs = 30000;     // a hub heard during the check
static constexpr uint32_t kTakeGapMs = 200;     // at most one `take` checked in this time
static constexpr uint32_t kNoMs = 1600;         // "no" on the lights
// The hub.
static constexpr uint8_t kMax = 32;            // buzzers listed
static constexpr uint32_t kFreshMs = 30000;    // one that asks is listed this long
static constexpr uint32_t kTakeMs = 400;       // between two `take` to one buzzer
static constexpr uint32_t kTakeForMs = 12000;  // no answer this long: failed
static constexpr uint32_t kAnswerGapMs = 200;  // answers to `ask` at most this often

static constexpr uint8_t kFirstChannel = 1, kLastChannel = 13;  // as hubseek
static constexpr uint8_t kOtherChannels = kLastChannel - kFirstChannel;
inline bool validChannel(uint8_t ch) { return ch >= kFirstChannel && ch <= kLastChannel; }
inline uint8_t nextChannel(uint8_t ch) { return ch >= kLastChannel ? kFirstChannel : ch + 1; }

static constexpr char kLabel[pair::kLabelLen + 1] = "buzzer move 1";

// Kind 12 `move`: the first byte says which one.
enum class Msg : uint8_t {
    Ask = 0,   // device, sealed, `up`: is a hub of my network there?
    Seek = 1,  // device, unsealed: I look for a new hub
    Take = 2,  // hub, unsealed: the network key for one device
};
struct __attribute__((packed)) SeekBody {
    uint8_t msg;
    uint8_t board;
    uint32_t session;
    uint8_t pub[pair::kPubLen];
    char name[16];  // zero-padded
};
struct __attribute__((packed)) TakeBody {
    uint8_t msg;
    uint32_t session;
    uint32_t target;  // the device's origin
    uint8_t pub[pair::kPubLen];
    uint8_t key[kKeyLen];  // the network key, sealed
    uint8_t tag[kTagLen];
};
static_assert(sizeof(SeekBody) == 54 && sizeof(TakeBody) == 65, "move message layout");

// ── The buzzer ───────────────────────────────────────────────────────────────
class Device {
   public:
    enum class Phase : uint8_t { Idle, Check, Open, No, Done };

    // The device's situation, from the caller at every tick.
    struct Env {
        bool ready = false;  // outside a session, no test, not a laptop's gateway
        bool free = false;   // the radio may leave its channel
        uint8_t home = 0;    // its own channel
        bool keyed = false;  // it has a network key
    };
    // What the caller does now.
    struct Step {
        uint8_t tune = 0;  // 0 = stay
        bool ask = false;
        bool seek = false;
    };

    Phase phase() const { return _phase; }
    bool active() const { return _phase != Phase::Idle; }
    // Check, Open and Done take the radio from the hub search (HubSeek.h).
    bool holdsRadio() const { return active() && _phase != Phase::No; }
    // Ms since "no" began.
    uint32_t noMs(uint32_t now) const { return _phase == Phase::No ? now - _since : 0; }
    // Ms the buzzer stays open.
    uint32_t leftMs(uint32_t now) const {
        if (_phase != Phase::Open) return 0;
        const int32_t left = (int32_t)(_until - now);
        return left > 0 ? (uint32_t)left : 0;
    }

    // The keys were held long enough. While it is open the time starts again.
    void start(uint32_t now) {
        if (_phase == Phase::Open) _until = now + kOpenMs;
        if (_phase != Phase::Idle && _phase != Phase::No) return;
        reset();
        _phase = Phase::Check;
        _since = now;
    }

    void reset() {
        _eph.clear();
        _phase = Phase::Idle;
        _session = 0;
        _own = _placed = _stay = _stayTakes = _lost = false;
        _takeCh = _goTo = _visit = 0;
        _stayHub = 0;
        _triedAt = 0;
    }

    // A hub of its own network is there: a sealed beacon, a session's frame.
    void ownHub() {
        if (_phase == Phase::Check || _phase == Phase::Open) _own = true;
    }

    // Another hub's beacon, unsealed. takes: its presenter takes devices now.
    void hub(uint32_t origin, uint8_t channel, bool takes, uint32_t now) {
        if (!takes || !validChannel(channel)) return;
        if (_phase == Phase::Check) {
            _takeCh = channel;
            _heardAt = now;
        }
        if (_phase != Phase::Open) return;
        if (_staying(now) && _stayTakes && _stayHub && origin != _stayHub) return;
        _stay = _stayTakes = true;
        _stayHub = origin;
        _stayEnd = now + kStayMs;
        if (channel != _ch) _goTo = channel;
    }

    // A hub or gateway that pairs with the four directions. true: answer it,
    // it is not one that takes this buzzer by a tap.
    bool hello(uint32_t origin, uint32_t now) {
        if (_phase != Phase::Open) return false;
        if (_staying(now) && (_stayTakes || origin != _stayHub)) return false;
        if (!_stay || origin != _stayHub) _helloAt = now;
        _stay = true;
        _stayTakes = false;
        _stayHub = origin;
        _stayEnd = now + kStayMs;
        return now - _helloAt >= kHelloWaitMs;
    }

    Step tick(const Env& e, uint32_t now, pair::Rng rng, void* rngCtx) {
        if (_phase == Phase::No && now - _since >= kNoMs) reset();
        if (_phase != Phase::Check && _phase != Phase::Open) return {};
        if (!e.ready) {
            reset();
            return {};
        }
        if (_own) {
            _refuse(now);
            return {};
        }
        return _phase == Phase::Check ? _check(e, now, rng, rngCtx) : _roam(e, now, rng, rngCtx);
    }

    // The body of `seek`, while open.
    void seek(uint8_t board, const char* name, SeekBody& out) const {
        memset(&out, 0, sizeof(out));
        out.msg = (uint8_t)Msg::Seek;
        out.board = board;
        out.session = _session;
        memcpy(out.pub, _eph.pub(), pair::kPubLen);
        for (size_t i = 0; i < sizeof(out.name) && name && name[i]; i++) out.name[i] = name[i];
    }

    // A hub's `take`: true when it is for this buzzer (origin) and opens.
    // The first one counts, whichever hub it comes from.
    bool take(const TakeBody& t, uint32_t origin, uint32_t now, pair::Rng rng, void* rngCtx,
              uint8_t netKey[kKeyLen]) {
        if (_phase != Phase::Open || _own || t.session != _session || t.target != origin)
            return false;
        if (_triedAt && now - _triedAt < kTakeGapMs) return false;
        _triedAt = now ? now : 1;
        uint8_t shared[32];
        pair::Derived d;
        pair::KeyMsg m;
        m.session = t.session;
        m.target = t.target;
        memcpy(m.key, t.key, kKeyLen);
        memcpy(m.tag, t.tag, kTagLen);
        const bool ok = _eph.shared(t.pub, shared, rng, rngCtx) &&
                        pair::derive(shared, t.pub, _eph.pub(), _session, d, kLabel) &&
                        pair::openKey(d, origin, m, netKey);
        memset(shared, 0, sizeof(shared));
        memset(&d, 0, sizeof(d));
        return ok;
    }

    // The new key is stored: the lights say so until the restart.
    void done() {
        reset();
        _phase = Phase::Done;
    }

   private:
    Phase _phase = Phase::Idle;
    uint32_t _since = 0;  // the check, or "no", since then
    uint32_t _until = 0;  // open until then
    bool _own = false;    // its own hub was heard
    pair::Ephemeral _eph;
    uint32_t _session = 0;

    uint8_t _ch = 0;       // the channel it listens on
    bool _placed = false;  // the check has begun on the own channel
    uint8_t _visit = 0;    // 0 home, 1-12 the other channels, then home again
    uint32_t _dwellEnd = 0;
    uint32_t _askAt = 0;
    uint32_t _seekAt = 0;
    bool _lost = false;  // something else had the radio: tune again

    // A hub that takes devices, heard during the check.
    uint8_t _takeCh = 0;
    uint32_t _heardAt = 0;
    // The hub it stays with while open.
    bool _stay = false;
    bool _stayTakes = false;  // it takes by a tap
    uint32_t _stayHub = 0;
    uint32_t _stayEnd = 0;
    uint32_t _helloAt = 0;
    uint8_t _goTo = 0;  // to this hub's channel at the next tick
    uint32_t _triedAt = 0;

    static bool _due(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }
    bool _staying(uint32_t now) const { return _stay && !_due(now, _stayEnd); }

    void _refuse(uint32_t now) {
        reset();
        _phase = Phase::No;
        _since = now;
    }

    Step _tune(uint8_t ch, uint32_t dwellMs, uint32_t now) {
        _ch = ch;
        _dwellEnd = now + dwellMs;
        _askAt = _seekAt = now;
        Step s;
        s.tune = ch;
        return s;
    }

    Step _check(const Env& e, uint32_t now, pair::Rng rng, void* rngCtx) {
        // Without a key it belongs to no hub: open at once.
        if (!e.keyed) return _open(e, now, rng, rngCtx);
        if (now - _since >= kCheckMaxMs) {
            _refuse(now);
            return {};
        }
        if (!e.free) {
            // Something else needs the radio: wait, then from the start.
            _placed = false;
            return {};
        }
        Step s;
        if (!_placed) {
            _placed = true;
            _visit = 0;
            s = _tune(e.home, kHomeMs, now);
        } else if (_due(now, _dwellEnd)) {
            if (++_visit > kOtherChannels + 1) return _open(e, now, rng, rngCtx);
            if (_visit > kOtherChannels) {
                s = _tune(e.home, kAgainMs, now);
            } else {
                s = _tune(nextChannel(_ch), kDwellMs, now);
            }
        }
        if (_due(now, _askAt)) {
            s.ask = true;
            _askAt = now + kAskMs;
        }
        return s;
    }

    Step _open(const Env& e, uint32_t now, pair::Rng rng, void* rngCtx) {
        uint32_t id = 0;
        if (!_eph.make(rng, rngCtx) || rng(rngCtx, (unsigned char*)&id, sizeof(id)) != 0) {
            _refuse(now);
            return {};
        }
        _session = id ? id : 1;
        _phase = Phase::Open;
        _until = now + kOpenMs;
        _lost = false;
        if (_takeCh && now - _heardAt < kHeardMs) {
            _stay = _stayTakes = true;
            _stayHub = 0;  // the first that takes devices there
            _stayEnd = now + kStayMs;
            return _tune(_takeCh, kDwellMs, now);
        }
        return _tune(e.home, kDwellMs, now);
    }

    Step _roam(const Env& e, uint32_t now, pair::Rng rng, void* rngCtx) {
        Step s;
        if (_due(now, _until)) {
            reset();
            return s;
        }
        if (!e.free) {
            _lost = true;
            return s;
        }
        if (_stay && !_staying(now)) {
            _stay = _stayTakes = false;
            _dwellEnd = now;
        }
        if (_goTo || _lost) {
            s = _tune(_goTo ? _goTo : _ch, kDwellMs, now);
            _goTo = 0;
            _lost = false;
        } else if (!_stay && _due(now, _dwellEnd)) {
            s = _tune(nextChannel(_ch), kDwellMs, now);
        }
        if (e.keyed && _due(now, _askAt)) {
            s.ask = true;
            _askAt = now + kAskOpenMs;
        }
        if (_due(now, _seekAt)) {
            s.seek = true;
            uint32_t r = 0;
            rng(rngCtx, (unsigned char*)&r, sizeof(r));
            _seekAt = now + kSeekMs + r % kSeekJitterMs;
        }
        return s;
    }
};

// ── The new key goes in ──────────────────────────────────────────────────────
// In this order, so that the power may go at any moment: first a mark with
// the new network's id, then the key, then what belonged to the old network
// goes, then the mark. S: bool mark(uint16_t), bool key(const uint8_t*),
// void forget(), bool unmark().
inline uint16_t markOf(const Net& n) { return (uint16_t)(n.id[0] | n.id[1] << 8); }

template <typename S>
bool commit(S& s, const uint8_t key[kKeyLen]) {
    Net n;
    if (!makeNet(key, n) || !s.mark(markOf(n))) return false;
    if (!s.key(key)) {
        s.unmark();
        return false;
    }
    s.forget();
    s.unmark();
    return true;
}

// At the start: mark as stored (0 = none), own: the network of the stored
// key. true: the power went after the new key was in; the rest is done now.
template <typename S>
bool resume(S& s, uint16_t mark, const Net& own) {
    if (!mark) return false;
    const bool moved = own.keyed && markOf(own) == mark;
    if (moved) s.forget();
    return s.unmark() && moved;
}

// ── The hub ──────────────────────────────────────────────────────────────────
class Hub {
   public:
    // Failed: it did not answer, a tap tries again.
    enum class State : uint8_t { Free, Asks, Taking, Done, Failed };
    struct Entry {
        State state = State::Free;
        uint8_t board = 0;
        int8_t rssi = 0;
        uint8_t mac[6] = {};
        uint32_t origin = 0;
        uint32_t heardMs = 0;
        uint32_t sinceMs = 0;  // Taking since then
        uint32_t sentMs = 0;
        bool sealed = false;  // take holds this session's key
        char name[17] = {};
        uint32_t session = 0;
        uint8_t pub[pair::kPubLen] = {};
        TakeBody take = {};
    };

    // The presenter has the sheet open: the beacon says so. The list starts
    // again when it opens.
    void listen(bool on) {
        if (on && !_listen)
            for (Entry& e : _e)
                if (e.state == State::Done || e.state == State::Failed) _free(e);
        _listen = on;
    }
    bool listening() const { return _listen; }

    const Entry& at(uint8_t i) const { return _e[i]; }
    uint8_t count() const {
        uint8_t n = 0;
        for (const Entry& e : _e)
            if (e.state != State::Free) n++;
        return n;
    }

    void onSeek(uint32_t origin, const uint8_t mac[6], const SeekBody& s, int8_t rssi,
                uint32_t now) {
        Entry* e = _find(origin);
        if (!e) {
            for (Entry& f : _e)
                if (!e && f.state == State::Free) e = &f;
            if (!e) return;
            e->state = State::Asks;
        }
        if (s.session != e->session) {
            // It starts again: also one taken in before, which asks anew.
            e->sealed = false;
            if (e->state != State::Taking) e->state = State::Asks;
        }
        e->origin = origin;
        memcpy(e->mac, mac, 6);
        e->board = s.board;
        e->rssi = rssi;
        e->heardMs = now;
        e->session = s.session;
        memcpy(e->pub, s.pub, pair::kPubLen);
        memcpy(e->name, s.name, sizeof(s.name));
        e->name[sizeof(s.name)] = 0;
    }

    // The presenter takes one buzzer, or every one that asks (mac null).
    void take(const uint8_t* mac, uint32_t now) {
        for (Entry& e : _e) {
            if (e.state != State::Asks && e.state != State::Failed) continue;
            if (mac && memcmp(e.mac, mac, 6) != 0) continue;
            e.state = State::Taking;
            e.sinceMs = now;
            e.sentMs = now - kTakeMs;
        }
    }

    // The hub's network key changed: what is sealed holds the one before.
    void rekeyed() {
        for (Entry& e : _e) e.sealed = false;
    }

    // A sealed frame of this device came: it has the key.
    void arrived(uint32_t origin) {
        Entry* e = _find(origin);
        if (e && (e->state == State::Taking || e->state == State::Failed)) {
            e->state = State::Done;
            memset(&e->take, 0, sizeof(e->take));
            e->sealed = false;
        }
    }

    // The `take` to send now, or null: at most one per call, and at most one
    // key derived.
    const TakeBody* tick(const uint8_t netKey[kKeyLen], uint32_t now, pair::Rng rng, void* rngCtx) {
        bool taking = false;
        const TakeBody* out = nullptr;
        const uint8_t from = _next;
        for (uint8_t n = 0; n < kMax; n++) {
            Entry& e = _e[(from + n) % kMax];
            if (e.state == State::Asks || e.state == State::Failed) {
                if (now - e.heardMs >= kFreshMs) _free(e);
                continue;
            }
            if (e.state != State::Taking) continue;
            if (now - e.sinceMs >= kTakeForMs) {
                e.state = State::Failed;
                continue;
            }
            taking = true;
            if (out || now - e.sentMs < kTakeMs) continue;
            if (!e.sealed && !_seal(e, netKey, rng, rngCtx)) {
                e.state = State::Failed;
                continue;
            }
            e.sentMs = now;
            _next = (uint8_t)((from + n + 1) % kMax);
            out = &e.take;
        }
        // A key pair per wave of buzzers.
        if (!taking) _eph.clear();
        return out;
    }

   private:
    Entry _e[kMax];
    pair::Ephemeral _eph;
    bool _listen = false;
    uint8_t _next = 0;

    static void _free(Entry& e) { e = Entry{}; }
    Entry* _find(uint32_t origin) {
        for (Entry& e : _e)
            if (e.state != State::Free && e.origin == origin) return &e;
        return nullptr;
    }

    bool _seal(Entry& e, const uint8_t netKey[kKeyLen], pair::Rng rng, void* rngCtx) {
        if (!_eph.live() && !_eph.make(rng, rngCtx)) return false;
        uint8_t shared[32];
        pair::Derived d;
        pair::KeyMsg m;
        const bool ok = _eph.shared(e.pub, shared, rng, rngCtx) &&
                        pair::derive(shared, _eph.pub(), e.pub, e.session, d, kLabel) &&
                        pair::sealKey(d, e.session, e.origin, netKey, m);
        memset(shared, 0, sizeof(shared));
        memset(&d, 0, sizeof(d));
        if (!ok) return false;
        e.take.msg = (uint8_t)Msg::Take;
        e.take.session = e.session;
        e.take.target = e.origin;
        memcpy(e.take.pub, _eph.pub(), pair::kPubLen);
        memcpy(e.take.key, m.key, kKeyLen);
        memcpy(e.take.tag, m.tag, kTagLen);
        e.sealed = true;
        return true;
    }
};

}  // namespace move
}  // namespace core
