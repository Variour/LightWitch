#pragma once
#include <stdint.h>
#include <string.h>

#include <functional>
#include <new>

#include "FleetConfig.h"
#include "FleetFrames.h"
#include "FleetTypes.h"

// Radio side of the fleet package: when a device sends its FleetStatus,
// which FleetCommands it acts on, how a bridge repeats a command and sends
// it on the other channels, and the bridge's table of the latest status per
// device. Plain C++.
namespace fleet {

// When to send FleetStatus: every kStatusPeriodMs +- kStatusJitterMs, at once
// (at most every kStatusMinGapMs) when a reported field other than the
// battery changes, and every kStatusProgressMs while the update percentage
// moves.
class StatusBeacon {
   public:
    using RandomFn = std::function<uint32_t(uint32_t lo, uint32_t hi)>;

    struct Snapshot {
        State state = State::Active;
        Charge charge = Charge::None;
        Target target = Target::Store;
        bool usb = false;
        Update update = Update::Idle;
        uint8_t updatePct = 0;
        uint16_t errors = 0;
        uint16_t number = 0;
        uint8_t help = 0;  // HelpKey::report(): a new help mark goes out at once
        // Volume and brightness: a change at the device goes out at once.
        SettingsReport settings{};
        // The WiFi list and how the last try ended: the hub counts the
        // devices that stored its list.
        uint8_t wifiTag = 0;
        uint8_t wifiState = 0;

        bool sameKey(const Snapshot& o) const {
            return state == o.state && charge == o.charge && target == o.target && usb == o.usb &&
                   update == o.update && errors == o.errors && number == o.number &&
                   help == o.help && settings.flags == o.settings.flags &&
                   settings.volume == o.settings.volume && settings.bright == o.settings.bright &&
                   wifiTag == o.wifiTag && wifiState == o.wifiState;
        }
    };

    void begin(RandomFn rnd, uint32_t now) {
        _rnd = rnd;
        _next = now + _draw(0, kStatusFirstMaxMs);
        _sentOnce = false;
    }

    // True if a FleetStatus goes out now; records it as sent.
    bool tick(const Snapshot& s, uint32_t now) {
        bool due = (int32_t)(now - _next) >= 0;
        bool gapOk = !_sentOnce || now - _lastSent >= kStatusMinGapMs;
        bool changed = _sentOnce && !s.sameKey(_last);
        bool progress = _sentOnce && s.update == Update::Downloading &&
                        s.updatePct != _last.updatePct && now - _lastSent >= kStatusProgressMs;
        if (!(due || (changed && gapOk) || progress)) return false;
        _last = s;
        _lastSent = now;
        _sentOnce = true;
        _next = now + kStatusPeriodMs - kStatusJitterMs + _draw(0, 2 * kStatusJitterMs);
        return true;
    }

   private:
    RandomFn _rnd;
    Snapshot _last;
    uint32_t _next = 0;
    uint32_t _lastSent = 0;
    bool _sentOnce = false;

    uint32_t _draw(uint32_t lo, uint32_t hi) { return _rnd ? _rnd(lo, hi) : lo; }
};

// Device side: acts on each command once (nonce) and, when the command
// lists MACs, only if its own MAC is among them.
class CommandFilter {
   public:
    void begin(const uint8_t* ownMac) { memcpy(_mac, ownMac, 6); }

    bool accept(const FleetCommandMsg& m, uint32_t now) {
        if (m.targetCount > 0) {
            bool mine = false;
            for (uint8_t i = 0; i < m.targetCount && !mine; i++)
                mine = memcmp(m.targets[i], _mac, 6) == 0;
            if (!mine) return false;
        }
        for (const Seen& s : _seen)
            if (s.used && s.nonce == m.nonce && now - s.at < kNonceHoldMs) return false;
        own(m.nonce, now);
        return true;
    }

    // A command this device sent as the bridge: the mesh relays its copies
    // back to it (src/mesh/MeshRoute.h).
    void own(uint32_t nonce, uint32_t now) {
        Seen& slot = _seen[_next];
        _next = (uint8_t)((_next + 1) % kNonceMemory);
        slot.used = true;
        slot.nonce = nonce;
        slot.at = now;
    }

   private:
    struct Seen {
        bool used = false;
        uint32_t nonce = 0;
        uint32_t at = 0;
    };
    uint8_t _mac[6] = {};
    Seen _seen[kNonceMemory];
    uint8_t _next = 0;
};

// Bridge side: sends each queued command kCommandRepeats times, the first
// copy on the next tick and the others kCommandGapMinMs-kCommandGapMaxMs apart.
class CommandSender {
   public:
    using SendFn = std::function<void(const uint8_t*, size_t)>;
    using RandomFn = std::function<uint32_t(uint32_t lo, uint32_t hi)>;

    void begin(SendFn send, RandomFn rnd) {
        _send = send;
        _rnd = rnd;
    }

    // False when kCommandSlots commands are still being repeated.
    bool queue(const FleetCommandMsg& m, uint32_t now) {
        for (Slot& s : _slots) {
            if (s.left > 0) continue;
            s.msg = m;
            s.left = kCommandRepeats;
            s.due = now;
            return true;
        }
        return false;
    }

    void tick(uint32_t now) {
        for (Slot& s : _slots) {
            if (s.left == 0 || (int32_t)(now - s.due) < 0) continue;
            if (_send) _send((const uint8_t*)&s.msg, commandFrameLen(s.msg));
            s.left--;
            s.due = now + (_rnd ? _rnd(kCommandGapMinMs, kCommandGapMaxMs) : kCommandGapMinMs);
        }
    }

    bool idle() const {
        for (const Slot& s : _slots)
            if (s.left > 0) return false;
        return true;
    }

   private:
    struct Slot {
        FleetCommandMsg msg;
        uint8_t left = 0;
        uint32_t due = 0;
    };
    Slot _slots[kCommandSlots];
    SendFn _send;
    RandomFn _rnd;
};

// Bridge side: a command for every device (no MAC list) also goes out on
// every other WiFi channel, 1 to kSweepLastChannel, kSweepCopies copies per
// channel kSweepGapMs apart, for devices that stay on another channel than
// the bridge. The sweep ends back on the home channel. setChannel returns
// false for a channel the radio does not take; the sweep skips it.
class ChannelSweep {
   public:
    using SendFn = std::function<void(const uint8_t*, size_t)>;
    using ChannelFn = std::function<bool(uint8_t ch)>;

    void begin(SendFn send, ChannelFn setChannel) {
        _send = send;
        _setChannel = setChannel;
    }

    // Keeps m for start(); false for a command with a MAC list.
    bool hold(const FleetCommandMsg& m) {
        if (m.targetCount != 0) return false;
        memcpy(_frame, &m, kCommandHeadLen);
        _held = true;
        return true;
    }
    bool held() const { return _held; }
    void drop() { _held = false; }

    void start(uint8_t home, uint32_t now) {
        if (!_held) return;
        _held = false;
        _home = home;
        _ch = 0;
        _left = 0;
        _due = now;
        _active = true;
    }

    // True on the call that ends the sweep.
    bool tick(uint32_t now) {
        if (!_active || (int32_t)(now - _due) < 0) return false;
        if (_left == 0) {
            do {
                _ch++;
            } while (_ch == _home);
            if (_ch > kSweepLastChannel) {
                if (_setChannel) _setChannel(_home);
                _active = false;
                return true;
            }
            if (_setChannel && !_setChannel(_ch)) return false;
            _left = kSweepCopies;
        }
        if (_send) _send(_frame, kCommandHeadLen);
        _left--;
        _due = now + kSweepGapMs;
        return false;
    }

    bool active() const { return _active; }

   private:
    uint8_t _frame[kCommandHeadLen] = {};
    bool _held = false;
    bool _active = false;
    uint8_t _home = 0;
    uint8_t _ch = 0;
    uint8_t _left = 0;
    uint32_t _due = 0;
    SendFn _send;
    ChannelFn _setChannel;
};

// Bridge side: the latest FleetStatus per device MAC, for the USB link's
// `fleet status` events (latest value per device, like `game value`).
class FleetTable {
   public:
    struct Entry {
        bool used;
        bool dirty;
        uint8_t mac[6];
        int8_t rssi;
        uint32_t heardMs;
        FleetStatusMsg st;
        uint8_t len;  // how much of st the device reports, from kStatusLen10 on
        // Its firmware knows the WiFi list from the hub.
        bool wifiReported() const { return len > offsetof(FleetStatusMsg, wifiState); }
    };

    ~FleetTable() { delete[] _entries; }

    bool allocate() {
        if (_entries) return true;
        _entries = new (std::nothrow) Entry[kMaxFleetDevices];
        if (!_entries) return false;
        memset(_entries, 0, sizeof(Entry) * kMaxFleetDevices);
        return true;
    }
    bool allocated() const { return _entries != nullptr; }

    // len: the frame's length. A status passed on by a device with an older
    // firmware ends after the fields of 1.0; what it lacks stays as last
    // reported.
    void onStatus(const uint8_t* mac, const FleetStatusMsg& st, int8_t rssi, uint32_t now,
                  size_t len = sizeof(FleetStatusMsg)) {
        if (!_entries) return;
        Entry* e = _find(mac);
        if (!e) e = _free();
        if (!e) e = _oldest();
        if (!e->used || memcmp(e->mac, mac, 6) != 0) {
            memset(e, 0, sizeof(Entry));
            memcpy(e->mac, mac, 6);
            e->used = true;
            if (_count < kMaxFleetDevices) _count++;
        }
        if (len > sizeof(FleetStatusMsg)) len = sizeof(FleetStatusMsg);
        const FleetStatusMsg last = e->st;
        const uint8_t had = e->len;
        e->st = st;
        e->len = (uint8_t)len;
        if (len < had && last.fw == st.fw) {
            memcpy((uint8_t*)&e->st + len, (const uint8_t*)&last + len, had - len);
            e->len = had;
        }
        e->rssi = rssi;
        e->heardMs = now;
        if (!e->dirty) _dirty++;
        e->dirty = true;
    }

    void markAllDirty() {
        if (!_entries) return;
        _dirty = 0;
        for (uint16_t i = 0; i < kMaxFleetDevices; i++) {
            _entries[i].dirty = _entries[i].used;
            if (_entries[i].dirty) _dirty++;
        }
    }

    uint16_t dirtyCount() const { return _dirty; }
    uint16_t count() const { return _count; }

    // Next dirty entry after the last one returned (round robin), or nullptr.
    Entry* nextDirty() {
        if (!_entries || _dirty == 0) return nullptr;
        for (uint16_t k = 0; k < kMaxFleetDevices; k++) {
            _cursor = (uint16_t)((_cursor + 1) % kMaxFleetDevices);
            if (_entries[_cursor].dirty) return &_entries[_cursor];
        }
        return nullptr;
    }

    void clearDirty(Entry* e) {
        if (!e->dirty) return;
        e->dirty = false;
        _dirty--;
    }

    // Entry i (0 to kMaxFleetDevices - 1), nullptr when unused.
    const Entry* at(uint16_t i) const {
        return _entries && i < kMaxFleetDevices && _entries[i].used ? &_entries[i] : nullptr;
    }

    const Entry* find(const uint8_t* mac) const {
        if (!_entries) return nullptr;
        for (uint16_t i = 0; i < kMaxFleetDevices; i++)
            if (_entries[i].used && memcmp(_entries[i].mac, mac, 6) == 0) return &_entries[i];
        return nullptr;
    }

   private:
    Entry* _entries = nullptr;
    uint16_t _dirty = 0;
    uint16_t _count = 0;
    uint16_t _cursor = kMaxFleetDevices - 1;

    Entry* _find(const uint8_t* mac) { return const_cast<Entry*>(find(mac)); }

    Entry* _free() {
        for (uint16_t i = 0; i < kMaxFleetDevices; i++)
            if (!_entries[i].used) return &_entries[i];
        return nullptr;
    }

    Entry* _oldest() {
        Entry* o = &_entries[0];
        for (uint16_t i = 1; i < kMaxFleetDevices; i++)
            if ((int32_t)(_entries[i].heardMs - o->heardMs) < 0) o = &_entries[i];
        if (o->dirty) {
            o->dirty = false;
            _dirty--;
        }
        return o;
    }
};

}  // namespace fleet
