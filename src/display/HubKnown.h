#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace display {

// The buzzers this hub had in reach lately, kept over a restart (NVS), so
// Jetzt can say how many of them are awake and show where their Ein-Taste
// sits (docs/hub.md "No buzzer there"). A buzzer that stays away for kMisses
// starts of the hub in which others came is off the list: it was given away
// or is a spare. Plain C++, tested on the host (hub_known_test.cpp).
class HubKnown {
   public:
    static constexpr uint8_t kMax = 64;
    static constexpr uint8_t kMisses = 5;
    // The boards of the known buzzers (boards()).
    static constexpr uint8_t kRev1 = 1u << 0, kRev2 = 1u << 1;

    // As stored: MAC, kRev1, kRev2 or 0, the starts it missed (kLeft: it left
    // the network and stays off the list until the next start, also while it
    // is still heard).
    static constexpr uint8_t kLeft = 0xFF;
    struct Entry {
        uint8_t mac[6];
        uint8_t board;
        uint8_t missed;
    };
    static_assert(sizeof(Entry) == 8, "stored as it is");
    static constexpr size_t kBytes = sizeof(Entry) * kMax;

    // What store() gave, at the start of the hub.
    void load(const void* data, size_t len) {
        _count = (uint8_t)((len > kBytes ? kBytes : len) / sizeof(Entry));
        memcpy(_e, data, _count * sizeof(Entry));
        uint8_t n = 0;
        for (uint8_t i = 0; i < _count; i++)
            if (_e[i].missed != kLeft) _e[n++] = _e[i];
        _count = n;
        _first = true;
    }
    const void* data() const { return _e; }
    size_t bytes() const { return _count * sizeof(Entry); }

    // This buzzer is in reach. true: the list changed, store it.
    bool here(const uint8_t* mac, uint8_t board) {
        const bool first = _first;
        if (first) _start();
        for (uint8_t i = 0; i < _count; i++) {
            Entry& e = _e[i];
            if (memcmp(e.mac, mac, 6) != 0) continue;
            if (e.missed == kLeft) return first;
            const bool news = first || e.missed || (board && board != e.board);
            e.missed = 0;
            if (board) e.board = board;
            return news;
        }
        // Full: the one away longest goes.
        uint8_t at = _count;
        if (at < kMax)
            _count++;
        else
            for (uint8_t i = at = 0; i < kMax; i++)
                if (_e[i].missed > _e[at].missed) at = i;
        memcpy(_e[at].mac, mac, 6);
        _e[at].board = board;
        _e[at].missed = 0;
        return true;
    }
    // Netz verlassen: it follows another hub from now on. true: store it.
    bool leave(const uint8_t* mac) {
        for (uint8_t i = 0; i < _count; i++) {
            if (memcmp(_e[i].mac, mac, 6) != 0) continue;
            _e[i].missed = kLeft;
            return true;
        }
        return false;
    }

    uint8_t count() const {
        uint8_t n = 0;
        for (uint8_t i = 0; i < _count; i++) n += _e[i].missed != kLeft;
        return n;
    }
    uint8_t boards() const {
        uint8_t b = 0;
        for (uint8_t i = 0; i < _count; i++)
            if (_e[i].missed != kLeft) b |= _e[i].board;
        return b;
    }

   private:
    Entry _e[kMax] = {};
    uint8_t _count = 0;
    bool _first = true;  // no buzzer since the hub started

    // The first buzzer of this start: every other one misses it until it
    // comes.
    void _start() {
        _first = false;
        uint8_t n = 0;
        for (uint8_t i = 0; i < _count; i++) {
            if (_e[i].missed + 1 >= kMisses) continue;
            _e[n] = _e[i];
            _e[n++].missed++;
        }
        _count = n;
    }
};

// The words for it on the hub.
namespace hubknown {

// The hub just started: buzzers that are on report within this time
// (fleet::kStatusPeriodMs and the change to the hub's channel).
static constexpr uint32_t kSearchMs = 45000;

inline const char* title(bool searching) {
    return searching ? "Suche Buzzer …" : "Kein Buzzer wach";
}
static constexpr const char* kWake =
    "Halt die Ein-Taste am Buzzer eine Sekunde lang. Am Ladekabel geht er auch an.";
// Under the pictures: where the Ein-Taste sits on Rev 1 and Rev 2.
static constexpr const char* kKeyRev1 = "rechts am Rand";
static constexpr const char* kKeyRev2 = "oben am Rand";

// "12 Geräte in Reichweite", with buzzers of the kit still asleep "4 von 12
// Buzzern wach". near: every device in reach, buzzers: those of them that are
// buzzers.
inline void awake(uint16_t near, uint16_t buzzers, uint8_t known, char* out, size_t len) {
    if (known > buzzers)
        snprintf(out, len, "%u von %u Buzzern wach", buzzers, known);
    else if (near == 1)
        snprintf(out, len, "1 Gerät in Reichweite");
    else
        snprintf(out, len, "%u Geräte in Reichweite", near);
}

}  // namespace hubknown
}  // namespace display
