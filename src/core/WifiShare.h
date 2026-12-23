#pragma once
// The WiFi list a hub hands to every device of its network (LightWitch #585,
// docs/protocol.md, "WiFi list for every device"): the frames of core kind 11
// `wifi`, which of two lists is the newer one, and the tag a device reports
// for the list it stores. No Arduino dependencies: the host tests in
// test/host run it.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "CoreFrame.h"

namespace core {
namespace wifishare {

static constexpr uint8_t kNetsMax = 5;   // as MAX_WIFI_NETWORKS
static constexpr uint8_t kSsidMax = 32;  // bytes, UTF-8
static constexpr uint8_t kPassMax = 63;

struct Net {
    char ssid[kSsidMax + 1];
    char pass[kPassMax + 1];  // empty: an open network
};

struct List {
    uint8_t count = 0;
    Net nets[kNetsMax] = {};
};

// Every frame starts with this head. A list goes out in `parts` frames, each
// with the next piece of it; parts 0 is a device's answer that it holds a
// newer list (rev, tag), without any network.
struct __attribute__((packed)) Head {
    uint32_t rev;  // counts up with every list handed out
    uint8_t tag;   // random, 128-255: names the list in the FleetStatus
    uint8_t part;  // 0 to parts - 1
    uint8_t parts;
    uint8_t flags;  // kAsked
};
static_assert(sizeof(Head) == 8, "wifishare::Head layout");
// Someone tapped "An alle Geräte geben" at the hub: a device with a newer
// list answers, and the hub counts its list up above that one.
static constexpr uint8_t kAsked = 1u << 0;

static constexpr size_t kPieceMax = kBodyMaxSealed - sizeof(Head);
static constexpr size_t kListMax = 1 + kNetsMax * (2 + (size_t)kSsidMax + kPassMax);
static constexpr uint8_t kPartsMax = (uint8_t)((kListMax + kPieceMax - 1) / kPieceMax);
static_assert(kPartsMax <= 8, "the receiver counts parts in one byte");

// Tags. A list from a hub carries a random one with bit 7; a list typed in
// over USB or the web UI has a checksum of its names, never of a password.
static constexpr uint8_t kSharedBit = 0x80;
inline bool shared(uint8_t tag) { return (tag & kSharedBit) != 0; }

inline uint32_t fnv(uint32_t h, const char* s) {
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return (h ^ 0xFFu) * 16777619u;  // the end of a string counts too
}

inline uint8_t nameTag(const List& l) {
    if (l.count == 0) return 0;
    uint32_t h = 2166136261u;
    for (uint8_t i = 0; i < l.count && i < kNetsMax; i++) h = fnv(h, l.nets[i].ssid);
    return (uint8_t)(1 + h % 127);
}

// Whether two lists name the same networks with the same passwords in the
// same order. Stays on the device.
inline uint32_t fingerprint(const List& l) {
    uint32_t h = 2166136261u;
    for (uint8_t i = 0; i < l.count && i < kNetsMax; i++)
        h = fnv(fnv(h, l.nets[i].ssid), l.nets[i].pass);
    return h;
}

// The list with rev and tag replaces the one with ownRev and ownTag. Two
// hubs that handed out lists without hearing each other can have the same
// rev: then the higher tag wins, so every device ends with the same list.
inline bool newer(uint32_t rev, uint8_t tag, uint32_t ownRev, uint8_t ownTag) {
    if (rev != ownRev) return rev > ownRev;
    return tag > ownTag;
}

// What a frame of a hub's list means to a device. rev: of the last list it
// took or handed out; tag: of the list it stores now; hub: the device is one.
enum class Heard : uint8_t {
    Leave,
    Take,
    Answer,  // someone tapped, but this device holds a newer list: say so
};
inline Heard heard(const Head& h, uint32_t rev, uint8_t tag, bool hub) {
    if (h.rev == rev && h.tag == tag) return Heard::Leave;  // stored already
    const bool asked = (h.flags & kAsked) != 0, mine = shared(tag);
    // A list changed by hand: at a device the handed out one comes back, at a
    // hub it waits for a tap.
    if (hub && !mine && tag && !asked) return Heard::Leave;
    if (mine ? !newer(h.rev, h.tag, rev, tag) : h.rev < rev)
        return asked ? Heard::Answer : Heard::Leave;
    return Heard::Take;
}

// count, then per network: length and bytes of the name, length and bytes of
// the password. Returns the length, 0 when a list does not fit the format.
inline size_t encode(const List& l, uint8_t out[kListMax]) {
    if (l.count > kNetsMax) return 0;
    size_t n = 0;
    out[n++] = l.count;
    for (uint8_t i = 0; i < l.count; i++) {
        size_t s = strnlen(l.nets[i].ssid, sizeof(l.nets[i].ssid));
        size_t p = strnlen(l.nets[i].pass, sizeof(l.nets[i].pass));
        if (s == 0 || s > kSsidMax || p > kPassMax) return 0;
        out[n++] = (uint8_t)s;
        memcpy(out + n, l.nets[i].ssid, s);
        n += s;
        out[n++] = (uint8_t)p;
        memcpy(out + n, l.nets[i].pass, p);
        n += p;
    }
    return n;
}

inline bool decode(const uint8_t* d, size_t len, List& out) {
    out = List{};
    if (len < 1 || d[0] == 0 || d[0] > kNetsMax) return false;
    size_t at = 1;
    for (uint8_t i = 0; i < d[0]; i++) {
        if (at >= len) return false;
        size_t s = d[at++];
        if (s == 0 || s > kSsidMax || at + s >= len) return false;
        memcpy(out.nets[i].ssid, d + at, s);
        at += s;
        size_t p = d[at++];
        if (p > kPassMax || at + p > len) return false;
        memcpy(out.nets[i].pass, d + at, p);
        at += p;
    }
    out.count = d[0];
    return true;
}

inline uint8_t partsFor(size_t len) { return (uint8_t)((len + kPieceMax - 1) / kPieceMax); }

// Frame `part` of an encoded list into out (kBodyMaxSealed bytes); returns
// the body's length.
inline size_t buildPart(const uint8_t* list, size_t len, uint32_t rev, uint8_t tag, uint8_t flags,
                        uint8_t part, uint8_t* out) {
    Head h{rev, tag, part, partsFor(len), flags};
    if (part >= h.parts) return 0;
    size_t from = (size_t)part * kPieceMax;
    size_t n = len - from < kPieceMax ? len - from : kPieceMax;
    memcpy(out, &h, sizeof(h));
    memcpy(out + sizeof(h), list + from, n);
    return sizeof(h) + n;
}

// Puts the frames of one list together. A frame of another list (origin, rev
// or tag) starts over; the hub repeats the whole list, so a lost piece comes
// again.
class Assembler {
   public:
    // True when the list is complete: read it with list() and call reset().
    bool add(uint32_t origin, const uint8_t* body, size_t len) {
        if (len < sizeof(Head)) return false;
        Head h;
        memcpy(&h, body, sizeof(h));
        if (h.parts == 0 || h.parts > kPartsMax || h.part >= h.parts) return false;
        size_t n = len - sizeof(h);
        // Every piece but the last is full, so its place is known.
        if (n == 0 || n > kPieceMax || (h.part + 1 < h.parts && n != kPieceMax)) return false;
        if (_have == 0 || origin != _origin || h.rev != _h.rev || h.tag != _h.tag ||
            h.parts != _h.parts) {
            reset();
            _origin = origin;
            _h = h;
        }
        memcpy(_buf + (size_t)h.part * kPieceMax, body + sizeof(h), n);
        if (h.part + 1 == h.parts) _len = (size_t)h.part * kPieceMax + n;
        _have |= (uint8_t)(1u << h.part);
        return _have == (uint8_t)((1u << h.parts) - 1);
    }
    bool list(List& out) const { return decode(_buf, _len, out); }
    void reset() {
        memset(_buf, 0, sizeof(_buf));  // no passwords stay behind
        _have = 0;
        _len = 0;
    }

   private:
    uint8_t _buf[kPartsMax * kPieceMax] = {};
    size_t _len = 0;
    uint32_t _origin = 0;
    Head _h{};
    uint8_t _have = 0;
};

}  // namespace wifishare
}  // namespace core
