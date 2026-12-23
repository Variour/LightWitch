#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "Rest.h"

// A buzzer's event memory (owner, LightWitch #602): the last minutes before a
// restart or a radio drop, for the hub's technical log. A ring of compact
// entries in RTC memory, which survives a software reset and a panic, not a
// power cut. It leaves the device only when the hub fetches it (fleet op
// trace) or with a help mark, in FleetTrace frames (FleetFrames.h).
//
// In a round or for a player who plays anonymously (secret()) only radio,
// battery and restarts go in.
//
// Plain C++: FleetManager feeds it in the loop task and owns the RTC memory,
// the host test runs it on its own.
namespace fleet {

enum class TraceKind : uint8_t {
    None = 0,
    Start = 1,    // v: esp_reset_reason_t
    Crash = 2,    // v: PC of the panic before this start
    Battery = 3,  // v: lowest mV of the minute | percent << 16 | 1 << 24 on USB power
    // v: last three bytes of the parent's MAC | its RSSI (int8) << 24; 0 = no
    // parent.
    Parent = 4,
    // v: sends without an ACK in the minute (0-255) | frames sent again
    // (0-255) << 8 | RSSI of the parent (int8, 0 = none) << 16 | channel << 24
    Radio = 5,
    // v: key presses per second, 4 bits each (15 = 15 or more) for up to
    // seven seconds | the seconds covered << 28; the last one ends at the entry.
    Keys = 6,
    Lage = 7,  // v: game::Lage
    Rest = 8,  // v: fleet::Rest (provisional)
    Mark = 9,  // v: running number of the help mark
};
// The kinds that go in while secret() holds.
inline bool traceKindOpen(TraceKind k) {
    return k == TraceKind::Start || k == TraceKind::Crash || k == TraceKind::Battery ||
           k == TraceKind::Parent || k == TraceKind::Radio;
}

// The end of a MAC as a Parent entry has it (its lower 24 bits).
inline uint32_t traceTail(const uint8_t* mac) {
    return (uint32_t)mac[3] << 16 | (uint32_t)mac[4] << 8 | mac[5];
}

struct __attribute__((packed)) TraceEntry {
    uint32_t tk;  // time in 0.1 s << 5 | TraceKind
    uint32_t v;

    uint32_t at() const { return tk >> 5; }
    TraceKind kind() const { return (TraceKind)(tk & 0x1F); }
};
static_assert(sizeof(TraceEntry) == 8, "TraceEntry layout");

// Entry times count 0.1 s in 27 bits, about 155 days.
static constexpr uint32_t kTraceTimeMask = 0x07FFFFFF;
inline uint32_t traceAge(uint32_t now, uint32_t at) { return (now - at) & kTraceTimeMask; }

static constexpr uint16_t kTraceEntries = 120;
struct TraceMem {
    uint32_t magic;
    uint32_t written;  // entries written so far; entry i lies at i % kTraceEntries
    uint32_t kept;     // entries readable, at most kTraceEntries
    uint32_t last;     // the clock at the last tick
    uint32_t offset;   // added to the clock, so time never runs back
    uint32_t crashAt;  // entry time of the start after the last panic
    TraceEntry e[kTraceEntries];
};
static_assert(sizeof(TraceMem) == 984, "the event memory takes about 1 KB of RTC memory");

// The entries of a TraceMem. The clock is any 0.1 s count that runs on over
// a restart (the RTC timer).
class TraceRing {
   public:
    // After the start: keeps what a restart left in m, else starts empty.
    void begin(TraceMem* m, uint32_t clock) {
        _m = m;
        if (m->magic != kMagic || m->kept > kTraceEntries || m->kept > m->written) {
            memset(m, 0, sizeof(*m));
            m->magic = kMagic;
        }
        if ((int32_t)(clock + m->offset - m->last) < 0) m->offset = m->last - clock;
        m->last = clock + m->offset;
    }

    // The start after a panic, for the crash part (TraceSend.h).
    void noteCrash() { _m->crashAt = now(); }
    uint32_t crashAt() const { return _m->crashAt; }

    void tick(uint32_t clock) { _m->last = clock + _m->offset; }
    // Now in the entries' time.
    uint32_t now() const { return _m->last & kTraceTimeMask; }

    void add(TraceKind k, uint32_t v) {
        TraceEntry& e = _m->e[_m->written % kTraceEntries];
        e.tk = now() << 5 | (uint32_t)k;
        e.v = v;
        _m->written++;
        if (_m->kept < kTraceEntries) _m->kept++;
    }

    // Entries [from(), to()) by running number are there, oldest first.
    uint32_t to() const { return _m->written; }
    uint32_t from() const { return _m->written - _m->kept; }
    const TraceEntry& at(uint32_t i) const { return _m->e[i % kTraceEntries]; }

    // The first entry at most `ds` old.
    uint32_t since(uint32_t ds) const {
        uint32_t i = to();
        while (i > from() && traceAge(now(), at(i - 1).at()) <= ds) i--;
        return i;
    }

   private:
    static constexpr uint32_t kMagic = 0x54524332;  // "TRC2"
    TraceMem* _m = nullptr;
};

// ── What goes in (LightWitch #602) ───────────────────────────────────────────
static constexpr uint32_t kTraceMinuteMs = 60000;
// Battery and radio entries say something new: this far from the last entry,
// or this many minutes later. Keeps the ring for the events between them.
static constexpr uint16_t kTraceBatteryMv = 20;
static constexpr uint8_t kTraceRssiDb = 6;
static constexpr uint8_t kTraceQuietMinutes = 10;
static constexpr uint8_t kTraceKeySeconds = 7;  // seconds one Keys entry covers

class TraceRecorder {
   public:
    void begin(TraceMem* m, uint32_t clock, uint32_t now) {
        _ring.begin(m, clock);
        _minuteAt = now;
    }
    const TraceRing& ring() const { return _ring; }

    // This start: the reset reason, after a panic its PC.
    void start(uint8_t resetReason, bool crashed, uint32_t pc) {
        if (crashed) {
            _ring.add(TraceKind::Crash, pc);
            _ring.noteCrash();
        }
        _ring.add(TraceKind::Start, resetReason);
    }

    // The device is in an anonymous round, or its player plays anonymously.
    void secret(bool on, uint32_t now) {
        if (on && !_secret) _closeKeys(now);
        _secret = on;
    }
    bool secret() const { return _secret; }

    // A key press, no name: counted per second.
    void key(uint32_t now) {
        if (_secret) return;
        if (_keysOpen && now - _keysAt >= kTraceKeySeconds * 1000u) _closeKeys(now);
        if (!_keysOpen) {
            _keysOpen = true;
            _keysAt = now;
            _keys = 0;
        }
        uint8_t shift = (uint8_t)((now - _keysAt) / 1000 * 4);
        if ((_keys >> shift & 0xF) < 15) _keys += 1u << shift;
    }

    void lage(uint8_t l) { _put(TraceKind::Lage, l); }
    void rest(Rest r) { _put(TraceKind::Rest, (uint8_t)r); }
    void mark(uint8_t seq) { _put(TraceKind::Mark, seq); }

    // Every loop pass. The counters are totals since the start; mac null: no
    // parent. Radio and battery entries come out at the end of a minute.
    struct Now {
        const uint8_t* parent = nullptr;
        int8_t rssi = 0;
        uint8_t channel = 0;
        uint16_t failed = 0;  // unicasts without an ACK
        uint16_t again = 0;   // frames sent again until the hub confirmed them
        uint16_t vbatMv = 0;  // 0 = no reading
        uint8_t battery = 0xFF;
        bool usb = false;
    };
    void tick(const Now& n, uint32_t clock, uint32_t now) {
        _ring.tick(clock);
        if (_keysOpen && now - _keysAt >= kTraceKeySeconds * 1000u) _closeKeys(now);
        uint32_t parent = n.parent ? traceTail(n.parent) : 0;
        if (parent != _parent) {
            _parent = parent;
            _ring.add(TraceKind::Parent, parent ? parent | (uint32_t)(uint8_t)n.rssi << 24 : 0);
        }
        if (n.vbatMv && (!_lowMv || n.vbatMv < _lowMv)) _lowMv = n.vbatMv;
        if (now - _minuteAt < kTraceMinuteMs) return;
        _minuteAt = now;
        if (_minutes < 255) _minutes++;
        _radio(n);
        _battery(n);
        _lowMv = 0;
        _failed = n.failed;
        _again = n.again;
    }

    // Before the entries are read: the open Keys entry closes.
    void settle(uint32_t now) { _closeKeys(now); }

   private:
    TraceRing _ring;
    bool _secret = false;
    bool _keysOpen = false;
    uint32_t _keysAt = 0, _keys = 0;
    uint32_t _parent = 0;
    uint32_t _minuteAt = 0;
    uint8_t _minutes = 0;  // since the start, for the first entries
    uint8_t _radioMin = 0, _batteryMin = 0;
    uint16_t _failed = 0, _again = 0;
    uint16_t _lowMv = 0, _shownMv = 0;
    int8_t _rssi = 0;
    uint8_t _channel = 0;

    void _put(TraceKind k, uint32_t v) {
        if (!_secret || traceKindOpen(k)) _ring.add(k, v);
    }

    void _closeKeys(uint32_t now) {
        if (!_keysOpen) return;
        _keysOpen = false;
        uint32_t s = (now - _keysAt) / 1000 + 1;
        if (s > kTraceKeySeconds) s = kTraceKeySeconds;
        _ring.add(TraceKind::Keys, _keys | s << 28);
    }

    static uint32_t _cap(uint16_t before, uint16_t now) {
        uint16_t d = (uint16_t)(now - before);
        return d > 255 ? 255 : d;
    }

    void _radio(const Now& n) {
        uint32_t lost = _cap(_failed, n.failed);
        // How often an answer went out again says that there was one.
        uint32_t again = _secret ? 0 : _cap(_again, n.again);
        int8_t rssi = n.parent ? n.rssi : 0;
        int d = rssi - _rssi;
        if (++_radioMin < kTraceQuietMinutes && _minutes > 1 && !lost && !again &&
            n.channel == _channel && d < kTraceRssiDb && d > -kTraceRssiDb)
            return;
        _radioMin = 0;
        _rssi = rssi;
        _channel = n.channel;
        _ring.add(TraceKind::Radio,
                  lost | again << 8 | (uint32_t)(uint8_t)rssi << 16 | (uint32_t)n.channel << 24);
    }

    void _battery(const Now& n) {
        if (!_lowMv) return;
        int d = (int)_lowMv - _shownMv;
        if (++_batteryMin < kTraceQuietMinutes && _shownMv && d < kTraceBatteryMv &&
            d > -(int)kTraceBatteryMv)
            return;
        _batteryMin = 0;
        _shownMv = _lowMv;
        _ring.add(TraceKind::Battery,
                  (uint32_t)_lowMv | (uint32_t)n.battery << 16 | (n.usb ? 1u << 24 : 0));
    }
};

}  // namespace fleet
