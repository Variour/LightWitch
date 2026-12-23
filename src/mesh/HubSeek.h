#pragma once
// Finding a hub on any channel (docs/mesh-routing.md, "Finding a hub"): the
// radio channel of a buzzer or hub outside a game session. Plain C++, so the
// host tests in test/host run it.
//
// - A hub sends its beacon (core message `hub`) on its own channel once per
//   second. Without a WiFi connection it also calls on the other channels in
//   turn, one per second: it tunes to the channel for kCallDwellMs and sends
//   the beacon there, naming its own channel.
// - A device that hears a beacon naming its own channel has a hub. A device
//   without a hub follows a beacon that names another channel at once, and
//   one that heard no hub for kLostMs listens on each other channel for
//   kDwellMs until it hears one. It follows its own hub when that moves.
// - Hubs rank by network key, then WiFi connection, then origin (lower
//   first). A hub follows a better hub like a device follows a hub, and
//   answers a worse hub's call at once with its beacon, so the caller hears
//   it before it leaves. Hubs never search.
// - A device with a network key follows only sealed beacons, which come only
//   from hubs of its own network. A device without a key follows unsealed
//   beacons of any hub. A hub with a key also answers the calls of hubs
//   without one.
#include <stdint.h>

namespace hubseek {

static constexpr uint8_t kFirstChannel = 1;
static constexpr uint8_t kLastChannel = 13;  // country DE (main.cpp)
static constexpr uint8_t kOtherChannels = kLastChannel - kFirstChannel;

static constexpr uint32_t kSlotMs = 500;         // hub: beacon and call take turns
static constexpr uint32_t kCallDwellMs = 60;     // hub: time on the other channel
static constexpr uint32_t kAnswerGapMs = 200;    // hub: answers at most this often
static constexpr uint32_t kLostMs = 20000;       // device: no hub this long, search
static constexpr uint32_t kBootListenMs = 3000;  // device: first search after start
static constexpr uint32_t kDwellMs = 1500;       // device: listening time per channel
// Device: the next search after one without a hub, plus up to a quarter more.
static constexpr uint32_t kRetryMs[] = {60000, 120000, 240000};
static constexpr uint8_t kRetrySteps = sizeof(kRetryMs) / sizeof(kRetryMs[0]);

// Beacon flags.
static constexpr uint8_t kFlagWifi = 1u << 0;   // the hub's channel is its WiFi channel
static constexpr uint8_t kFlagKeyed = 1u << 1;  // the hub has a network key
// Its presenter has "Gerät aufnehmen" open: buzzers that look for a new hub
// stay on its channel (src/core/CoreMove.h).
static constexpr uint8_t kFlagTakes = 1u << 2;

inline bool validChannel(uint8_t ch) { return ch >= kFirstChannel && ch <= kLastChannel; }

inline uint8_t nextChannel(uint8_t ch) { return ch >= kLastChannel ? kFirstChannel : ch + 1; }

// A hub's beacon as heard.
struct Beacon {
    uint32_t origin = 0;  // the hub's origin (core header)
    uint8_t channel = 0;  // the hub's own channel
    bool wifi = false;    // its channel is its WiFi channel
    bool keyed = false;   // the hub has a network key
    bool sealed = false;  // the frame was sealed (own network)
};

// The device's situation, from the caller at every call.
struct Env {
    uint8_t radio = 0;   // the channel the radio is on now, 0 = unknown
    bool free = false;   // the radio may leave its channel (no WiFi attempt,
                         // update, AP client, mesh test)
    bool wifi = false;   // connected to WiFi
    bool keyed = false;  // the device has a network key
    bool stay = false;   // device: keep the channel (console link open)
};

enum class Act : uint8_t {
    None,
    Beacon,  // hub: send the beacon on the radio's channel (home)
    Call,    // hub: tune to `channel`, send the beacon naming home
    Tune,    // search: tune to `channel` and listen
    Back,    // tune to home: a call or a search ended, or the radio was moved
    Settle,  // `channel` is home now: tune to it and store it
};

struct Step {
    Act act = Act::None;
    uint8_t channel = 0;
};

class Seek {
   public:
    // home: the stored channel (0 = none). seed: for the retry jitter.
    void begin(bool hub, uint32_t origin, uint8_t home, uint32_t seed, uint32_t now) {
        _hub = hub;
        _origin = origin;
        _home = validChannel(home) ? home : kFirstChannel;
        _callCh = _home;
        _rnd = seed ? seed : 1;
        _searchAt = now + kBootListenMs;
        _nextSlot = now;
    }

    bool hub() const { return _hub; }
    uint8_t home() const { return _home; }
    bool searching() const { return _searching; }
    bool calling() const { return _calling; }
    // A hub (for a hub: a better hub) heard on the home channel lately.
    bool hasHub(uint32_t now) const { return _hubKnown && now - _hubAt < kLostMs; }

    // A hub's beacon.
    void heard(const Beacon& b, const Env& e, uint32_t now) {
        if (!validChannel(b.channel) || b.origin == _origin) return;
        // The beacons this device follows: its own network's, or any without a key.
        bool own = e.keyed ? b.sealed : !b.sealed;
        if (_hub) {
            bool better = own && _better(b, e);
            if (!better) {
                // A worse hub calls from another channel: answer, so it hears this hub.
                bool keyless = !b.sealed && !b.keyed;
                if ((own || keyless) && b.channel != _home) _answer = true;
                return;
            }
        } else if (!own) {
            return;
        }
        if (_searching) return _follow(b);
        if (b.channel == _home) {
            _hubKnown = true;
            _hubAt = now;
            _hubOrigin = b.origin;
            _fails = 0;
            return;
        }
        // A call, or the device's own hub moved.
        if (!hasHub(now) || b.origin == _hubOrigin) _follow(b);
    }

    // A search now (the web UI's "Search devices", the mesh-wide search),
    // unless a hub is with this device.
    void searchNow(uint32_t now) {
        if (_hub || hasHub(now)) return;
        _searchAt = now;
    }

    // One step per call; the caller carries it out.
    Step tick(const Env& e, uint32_t now) {
        if (_followTo) {
            uint8_t ch = _followTo;
            _followTo = 0;
            if (e.free && (_hub || !e.stay)) {
                _searching = false;
                _calling = false;
                _home = ch;
                _hubKnown = true;
                _hubAt = now;
                _hubOrigin = _followOrigin;
                _fails = 0;
                return {Act::Settle, ch};
            }
        }
        if (_calling) {
            if ((int32_t)(now - _callBackAt) < 0) return {};
            _calling = false;
            return {Act::Back, _home};
        }
        if (_searching) return _searchTick(e, now);
        if (e.radio && e.radio != _home) {
            if (!e.free) return {};
            // WiFi decides the channel while it is connected.
            if (e.wifi) {
                _home = e.radio;
                return {Act::Settle, _home};
            }
            return {Act::Back, _home};
        }
        if (_hub) return _hubTick(e, now);
        if (!e.free || e.stay || hasHub(now) || (int32_t)(now - _searchAt) < 0) return {};
        _searching = true;
        _visited = 0;
        _searchCh = _home;
        return _searchNext(now);
    }

   private:
    bool _hub = false;
    uint32_t _origin = 0;
    uint8_t _home = kFirstChannel;
    uint32_t _rnd = 1;

    // The hub this device is with.
    bool _hubKnown = false;
    uint32_t _hubAt = 0;
    uint32_t _hubOrigin = 0;
    // A hub to follow, at the next tick.
    uint8_t _followTo = 0;
    uint32_t _followOrigin = 0;

    // Device: the search.
    bool _searching = false;
    uint8_t _searchCh = 0;
    uint8_t _visited = 0;
    uint32_t _dwellEnd = 0;
    uint32_t _searchAt = 0;
    uint8_t _fails = 0;

    // Hub: beacon, calls and answers.
    uint32_t _nextSlot = 0;
    bool _callSlot = false;
    uint8_t _callCh = kFirstChannel;
    bool _calling = false;
    uint32_t _callBackAt = 0;
    bool _answer = false;
    bool _answered = false;
    uint32_t _answeredAt = 0;

    // Network key first, then the WiFi connection, then the lower origin.
    bool _better(const Beacon& b, const Env& e) const {
        if (b.keyed != e.keyed) return b.keyed;
        if (b.wifi != e.wifi) return b.wifi;
        return b.origin < _origin;
    }

    void _follow(const Beacon& b) {
        _followTo = b.channel;
        _followOrigin = b.origin;
    }

    Step _searchTick(const Env& e, uint32_t now) {
        if (!e.free) {
            // Something else needs the radio: home, and search again soon.
            _searching = false;
            _searchAt = now + kBootListenMs;
            return {Act::Back, _home};
        }
        if ((int32_t)(now - _dwellEnd) < 0) return {};
        if (_visited >= kOtherChannels) {
            _searching = false;
            if (_fails < kRetrySteps) _fails++;
            uint32_t wait = kRetryMs[_fails - 1];
            _searchAt = now + wait + _random(wait / 4 + 1);
            return {Act::Back, _home};
        }
        return _searchNext(now);
    }

    Step _searchNext(uint32_t now) {
        _searchCh = nextChannel(_searchCh);
        if (_searchCh == _home) _searchCh = nextChannel(_searchCh);
        _visited++;
        _dwellEnd = now + kDwellMs;
        return {Act::Tune, _searchCh};
    }

    Step _hubTick(const Env& e, uint32_t now) {
        if (_answer && (!_answered || now - _answeredAt >= kAnswerGapMs)) {
            _answer = false;
            _answered = true;
            _answeredAt = now;
            return {Act::Beacon, _home};
        }
        if ((int32_t)(now - _nextSlot) < 0) return {};
        _nextSlot = now + kSlotMs;
        _callSlot = !_callSlot;
        if (!_callSlot) return {Act::Beacon, _home};
        // Calls leave the channel: not with WiFi, nor while the radio is busy.
        if (!e.free || e.wifi) return {};
        _callCh = nextChannel(_callCh);
        if (_callCh == _home) _callCh = nextChannel(_callCh);
        _calling = true;
        _callBackAt = now + kCallDwellMs;
        return {Act::Call, _callCh};
    }

    uint32_t _random(uint32_t n) {
        _rnd ^= _rnd << 13;
        _rnd ^= _rnd >> 17;
        _rnd ^= _rnd << 5;
        return n ? _rnd % n : 0;
    }
};

}  // namespace hubseek
