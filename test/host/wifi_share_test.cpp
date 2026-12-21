// Host test of the WiFi list a hub hands out (LightWitch #585,
// src/core/WifiShare.h): lists of every length survive the frames, a lost or
// strange frame does no harm, the newer list wins in both directions, and
// the reported tag says nothing about a password. Also the two bytes a
// FleetStatus gained for it.
#include <assert.h>
#include <stdio.h>

#include "core/WifiShare.h"
#include "fleet/FleetFrames.h"
#include "fleet/FleetRadio.h"

using namespace core::wifishare;

namespace {

List list(uint8_t count, size_t ssidLen, size_t passLen) {
    List l;
    l.count = count;
    for (uint8_t i = 0; i < count; i++) {
        memset(l.nets[i].ssid, 'a' + i, ssidLen);
        memset(l.nets[i].pass, 'A' + i, passLen);
    }
    return l;
}

bool same(const List& a, const List& b) {
    return a.count == b.count && memcmp(a.nets, b.nets, sizeof(a.nets)) == 0;
}

// Hands a list over in frames; skip: part left out on the first round.
bool handOver(const List& l, List& out, int skip, uint8_t* frames = nullptr) {
    uint8_t enc[kListMax];
    size_t n = encode(l, enc);
    assert(n > 0 && n <= kListMax);
    uint8_t parts = partsFor(n);
    if (frames) *frames = parts;
    Assembler a;
    for (int round = 0; round < 2; round++) {
        for (uint8_t p = 0; p < parts; p++) {
            if (round == 0 && p == skip) continue;
            uint8_t body[core::kBodyMaxSealed];
            size_t len = buildPart(enc, n, 7, 0x91, kAsked, p, body);
            assert(len > sizeof(Head) && len <= sizeof(body));
            if (a.add(1, body, len)) return a.list(out);
        }
    }
    return false;
}

void roundTrips() {
    List out;
    uint8_t frames = 0;
    // One home network fits one frame, five of the longest need three.
    assert(handOver(list(1, 12, 20), out, -1, &frames) && frames == 1);
    assert(same(out, list(1, 12, 20)));
    List most = list(kNetsMax, kSsidMax, kPassMax);
    assert(handOver(most, out, -1, &frames) && frames == kPartsMax && kPartsMax == 3);
    assert(same(out, most));
    for (int skip = 0; skip < 3; skip++) {
        assert(handOver(most, out, skip));
        assert(same(out, most));
    }
    // An open network; an empty list would leave the devices without one.
    assert(handOver(list(2, 5, 0), out, -1) && same(out, list(2, 5, 0)));
    assert(!handOver(list(0, 0, 0), out, -1));
    // Umlauts are two bytes; 32 bytes is the limit.
    List u;
    u.count = 1;
    strcpy(u.nets[0].ssid, "Gästehaus Süd");
    strcpy(u.nets[0].pass, "\"*/:<>?\\`{|}");
    assert(handOver(u, out, -1) && same(out, u));
}

void strangeFrames() {
    Assembler a;
    List l = list(5, 32, 63), out;
    uint8_t enc[kListMax], b[core::kBodyMaxSealed];
    size_t n = encode(l, enc);
    size_t len = buildPart(enc, n, 7, 0x91, 0, 0, b);
    assert(!a.add(1, b, len));
    // The same head from another hub starts over: its parts never mix.
    size_t len1 = buildPart(enc, n, 7, 0x91, 0, 1, b);
    assert(!a.add(2, b, len1));
    size_t len2 = buildPart(enc, n, 7, 0x91, 0, 2, b);
    assert(!a.add(2, b, len2));
    // Cut short, no parts, a part past the end, more parts than there can be.
    len = buildPart(enc, n, 7, 0x91, 0, 0, b);
    assert(!a.add(2, b, len - 1));
    assert(!a.add(2, b, sizeof(Head) - 1));
    Head h;
    memcpy(&h, b, sizeof(h));
    Head bad = h;
    bad.parts = 0;
    memcpy(b, &bad, sizeof(bad));
    assert(!a.add(2, b, len));
    bad = h;
    bad.part = 3;
    memcpy(b, &bad, sizeof(bad));
    assert(!a.add(2, b, len));
    bad.parts = 200;
    memcpy(b, &bad, sizeof(bad));
    assert(!a.add(2, b, len));
    // The true part completes the list.
    len = buildPart(enc, n, 7, 0x91, 0, 0, b);
    assert(a.add(2, b, len) && a.list(out) && same(out, l));
    // Lengths that point past the end are no list.
    const uint8_t past[] = {1, 40, 'a'};
    const uint8_t cut[] = {1, 1, 'a', 9, 'x'};
    const uint8_t many[] = {6};
    const uint8_t noName[] = {1, 0, 0};
    assert(!decode(past, sizeof(past), out) && !decode(cut, sizeof(cut), out));
    assert(!decode(many, sizeof(many), out) && !decode(noName, sizeof(noName), out));
    assert(!decode(nullptr, 0, out));
}

void whichIsNewer() {
    assert(newer(2, 0x80, 1, 0xFF) && !newer(1, 0xFF, 2, 0x80));
    // Same rev from two hubs: every device ends with the same one.
    assert(newer(2, 0x90, 2, 0x81) && !newer(2, 0x81, 2, 0x90) && !newer(2, 0x90, 2, 0x90));
}

void takeLeaveAnswer() {
    auto head = [](uint32_t rev, uint8_t tag, bool asked) {
        Head h{};
        h.rev = rev, h.tag = tag, h.parts = 1, h.flags = asked ? kAsked : 0;
        return h;
    };
    // A new device, one with a list typed in, one with an older list: take.
    for (bool asked : {false, true}) {
        assert(heard(head(1, 0x91, asked), 0, 0, false) == Heard::Take);
        assert(heard(head(1, 0x91, asked), 0, 0x20, false) == Heard::Take);
        assert(heard(head(5, 0x91, asked), 4, 0xF0, false) == Heard::Take);
        // The same list once more: nothing to do.
        assert(heard(head(5, 0x91, asked), 5, 0x91, false) == Heard::Leave);
        // Changed at the device by hand since: the hub's comes back.
        assert(heard(head(5, 0x91, asked), 5, 0x20, false) == Heard::Take);
    }
    // An older list than the device holds: silent, unless someone tapped.
    assert(heard(head(3, 0x91, false), 5, 0x92, false) == Heard::Leave);
    assert(heard(head(3, 0x91, true), 5, 0x92, false) == Heard::Answer);
    assert(heard(head(3, 0x91, true), 5, 0x20, false) == Heard::Answer);
    // Another hub: takes it too, but keeps its own typed list until a tap.
    assert(heard(head(5, 0x91, false), 4, 0x92, true) == Heard::Take);
    assert(heard(head(5, 0x91, false), 0, 0, true) == Heard::Take);
    assert(heard(head(5, 0x91, false), 4, 0x20, true) == Heard::Leave);
    assert(heard(head(5, 0x91, true), 4, 0x20, true) == Heard::Take);
}

void tagsTellNoPassword() {
    List a = list(2, 8, 10), b = a;
    strcpy(b.nets[1].pass, "another-password");
    assert(nameTag(a) == nameTag(b) && fingerprint(a) != fingerprint(b));
    assert(nameTag(a) >= 1 && nameTag(a) <= 127 && !shared(nameTag(a)));
    assert(nameTag(List{}) == 0);
    // "ab"+"c" and "a"+"bc" differ.
    List c, d;
    c.count = d.count = 1;
    strcpy(c.nets[0].ssid, "ab");
    strcpy(c.nets[0].pass, "c");
    strcpy(d.nets[0].ssid, "a");
    strcpy(d.nets[0].pass, "bc");
    assert(fingerprint(c) != fingerprint(d));
}

void statusOldAndNew() {
    // A FleetStatus of firmware 1.0 ends before the WiFi fields.
    fleet::FleetStatusMsg st{};
    st.type = fleet::kMsgFleetStatus;
    st.proto = fleet::kProto;
    st.fw = 5;
    st.battery = 70;
    st.wifiTag = 0x91;
    st.wifiState = (uint8_t)fleet::WifiState::Connected;
    uint8_t raw[sizeof(st)];
    memcpy(raw, &st, sizeof(st));
    fleet::FleetStatusMsg back;
    assert(fleet::decodeFleetFrame(raw, fleet::kStatusLen10, fleet::kMsgFleetStatus, back));
    assert(back.battery == 70 && back.wifiTag == 0 && back.wifiState == 0);
    assert(!fleet::decodeFleetFrame(raw, fleet::kStatusLen10 - 1, fleet::kMsgFleetStatus, back));

    // The table keeps the fields when a relay with 1.0 passes a status on
    // without them, and forgets them with another firmware.
    fleet::FleetTable t;
    assert(t.allocate());
    const uint8_t mac[6] = {1, 2, 3, 4, 5, 6};
    t.onStatus(mac, st, -40, 1000);
    assert(t.find(mac)->st.wifiTag == 0x91);
    fleet::decodeFleetFrame(raw, fleet::kStatusLen10, fleet::kMsgFleetStatus, back);
    back.battery = 60;
    t.onStatus(mac, back, -40, 2000, fleet::kStatusLen10);
    assert(t.find(mac)->st.wifiTag == 0x91 && t.find(mac)->st.battery == 60);
    assert(t.find(mac)->st.wifiState == (uint8_t)fleet::WifiState::Connected);
    assert(t.find(mac)->wifiReported());
    back.fw = 6;
    t.onStatus(mac, back, -40, 3000, fleet::kStatusLen10);
    assert(t.find(mac)->st.wifiTag == 0 && !t.find(mac)->wifiReported());

    // A new list and a try that ended go out at once.
    fleet::StatusBeacon::Snapshot a, b;
    assert(a.sameKey(b));
    b.wifiTag = 0x91;
    assert(!a.sameKey(b));
    a.wifiTag = 0x91;
    b.wifiState = 3;
    assert(!a.sameKey(b));
}

}  // namespace

int main() {
    roundTrips();
    strangeFrames();
    whichIsNewer();
    takeLeaveAnswer();
    tagsTellNoPassword();
    statusOldAndNew();
    printf("wifi_share_test: ok\n");
    return 0;
}
