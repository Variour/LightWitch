// Host test of the hub's sheet WLAN (LightWitch #585, src/display/HubWlan.h):
// the scan's list, what the answer of the update server says about the
// internet, the passwords the devices take, when a device that was off gets
// the list, and words that fit their buffers.
#include <assert.h>
#include <stdio.h>

#include "display/HubWlan.h"
#include "display/HubWlanDevs.h"

using namespace display;
using Lock = WlanSeen::Lock;
using Net = HubWlanView::Net;

namespace {

void oncePerNameStrongestFirst() {
    HubWlanView v;
    wlanAdd(v, "B", -70, Lock::Locked);
    wlanAdd(v, "A", -50, Lock::Locked);
    wlanAdd(v, "B", -40, Lock::Open);  // its stronger access point
    wlanAdd(v, "B", -90, Lock::Old);   // a weaker one changes nothing
    wlanAdd(v, "", -20, Lock::Open);   // hidden
    assert(v.seenCount == 2);
    assert(!strcmp(v.seen[0].ssid, "B") && v.seen[0].rssi == -40);
    assert(v.seen[0].lock == Lock::Open);
    assert(!strcmp(v.seen[1].ssid, "A"));
    // Full: the weakest leaves for a stronger one, a weaker one stays out.
    HubWlanView f;
    char n[8];
    for (int i = 0; i < 40; i++) {
        snprintf(n, sizeof(n), "n%d", i);
        wlanAdd(f, n, (int8_t)(-90 + i), Lock::Locked);
    }
    assert(f.seenCount == HubWlanView::kSeen);
    assert(!strcmp(f.seen[0].ssid, "n39") && f.seen[HubWlanView::kSeen - 1].rssi == -74);
    wlanAdd(f, "weak", -95, Lock::Locked);
    assert(f.seen[HubWlanView::kSeen - 1].rssi == -74);
    // 32 bytes is the longest name.
    HubWlanView l;
    wlanAdd(l, "12345678901234567890123456789012", -50, Lock::Locked);
    wlanAdd(l, "123456789012345678901234567890123", -40, Lock::Locked);
    assert(l.seenCount == 1);
}

void internetOrLoginPage() {
    char loc[96];
    int s = wlanHttpHead(
        "HTTP/1.1 301 Moved Permanently\r\nContent-Length: 0\r\nLocation: "
        "https://api.github.com/\r\n\r\n",
        loc, sizeof(loc));
    assert(s == 301 && !strcmp(loc, "https://api.github.com/"));
    assert(wlanNet(s, loc, false) == Net::Yes);
    // A login page: its own address, a page in place of GitHub's, or 511.
    s = wlanHttpHead("HTTP/1.0 302 Found\r\nlocation: http://10.0.0.1/login?u=x\r\n\r\n", loc,
                     sizeof(loc));
    assert(s == 302 && wlanNet(s, loc, true) == Net::Portal);
    s = wlanHttpHead("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\nLocation: x", loc,
                     sizeof(loc));
    assert(s == 200 && wlanNet(s, loc, false) == Net::Portal);
    assert(wlanNet(511, "", false) == Net::Portal);
    assert(wlanNet(302, "https://api.github.com.evil.example/", false) == Net::Portal);
    // No answer: none, unless https gets through.
    assert(wlanHttpHead("", loc, sizeof(loc)) == 0 && wlanHttpHead("junk", loc, sizeof(loc)) == 0);
    assert(wlanNet(0, "", false) == Net::None && wlanNet(0, "", true) == Net::Yes);
    // A long address is cut, not written past the end.
    char tiny[8];
    wlanHttpHead("HTTP/1.1 302 x\r\nLocation: https://a-very-long-name/\r\n", tiny, sizeof(tiny));
    assert(strlen(tiny) == 7);
}

void passwords() {
    char p[80];
    for (int n = 0; n < 70; n++) {
        memset(p, 'x', sizeof(p));
        p[n] = 0;
        assert(wlanPassOk(p) == (n == 0 || (n >= 8 && n <= 63)));
    }
}

void latecomers() {
    static WlanAgain a;
    const uint8_t m[6] = {1, 2, 3, 4, 5, 6};
    // Heard with another list: at once.
    assert(a.due(m, 100, 100));
    a.sent(m, 100);
    // Not again before it was heard again, then after 15 s, 30 s, 60 s ...
    assert(!a.due(m, 100, 60000));
    assert(!a.due(m, 10000, 10000));
    assert(a.due(m, 15100, 15100));
    a.sent(m, 15100);
    assert(!a.due(m, 30200, 30200) && a.due(m, 45100, 45100));
    uint32_t now = 45100;
    for (int i = 0; i < 10; i++) {
        a.sent(m, now);
        now += 600000;
        assert(!a.due(m, now - 599000, now - 599000));
        assert(a.due(m, now, now));
    }
    // A new list starts over, also across the wrap of millis().
    a.reset();
    assert(a.due(m, 0xFFFFFF00u, 0xFFFFFF00u));
    a.sent(m, 0xFFFFFF00u);
    assert(!a.due(m, 5000, 5000) && a.due(m, 15000, 15000));
    // More devices than places: the longest waiting one makes room.
    for (uint8_t i = 0; i < 60; i++) {
        const uint8_t k[6] = {9, 9, 9, 9, 9, i};
        a.sent(k, 20000u + i);
    }
    const uint8_t last[6] = {9, 9, 9, 9, 9, 59}, first[6] = {9, 9, 9, 9, 9, 0};
    assert(!a.due(last, 20060, 20060) && a.due(first, 20060, 20060));
}

void wordsFit() {
    // Every state with the longest name: nothing is cut within a text, and
    // the network's name is all a line loses.
    HubWlanView w;
    WlanWords out;
    const char kLong[] = "ÄÖÜÄÖÜÄÖÜÄÖÜÄÖÜÄ";  // 32 bytes
    assert(strlen(kLong) == 32);
    strcpy(w.now, kLong);
    strcpy(w.trialName, kLong);
    strcpy(w.names[0], kLong);
    for (int link = 0; link < 3; link++)
        for (int net = 0; net < 5; net++)
            for (int trial = 0; trial < 7; trial++)
                for (int last = 0; last < 5; last++)
                    for (int s = 0; s < 8; s++) {
                        w.link = (HubWlanView::Link)link;
                        w.net = (Net)net;
                        w.trial = (HubWlanView::Trial)trial;
                        w.last = (uint8_t)last;
                        w.stored = s & 1;
                        w.follows = s & 2;
                        w.session = s & 4;
                        w.channel = 13;
                        wlanWords(w, out);
                        assert(out.head[0] && strlen(out.head) + 1 < sizeof(out.head));
                        assert(strlen(out.text) + 1 < sizeof(out.text));
                        char row[72];
                        wlanRow(w, row, sizeof(row));
                        assert(row[0] && strlen(row) + 1 < sizeof(row));
                    }
}

HubDev dev(uint8_t tag, bool reported, bool stored, bool outdated) {
    HubDev d;
    memset((void*)&d, 0, sizeof(d));
    d.state = HubDev::State::Nearby;
    d.wlanHeard = true;
    d.wlanReported = reported;
    d.wlanStored = stored;
    d.wlanTag = tag;
    d.outdated = outdated;
    return d;
}

void whoHasTheList() {
    static HubView v;
    HubWlanView w;
    w.stored = 1;
    w.tag = 0x91;
    v.devCount = 6;
    v.hubCount = 1;
    v.dev[0] = dev(0x91, true, true, true);   // has it
    v.dev[1] = dev(0x92, true, true, true);   // another list
    v.dev[2] = dev(0, true, false, true);     // none
    v.dev[3] = dev(0, false, true, true);     // .589 with some WiFi
    v.dev[4] = dev(0, false, false, true);    // .589 without
    v.dev[5] = dev(0x91, true, true, false);  // has it, up to date
    v.dev[5].wlanState = (uint8_t)fleet::WifiState::Refused;
    v.hubs[0] = dev(0x92, true, true, false);  // another hub, up to date
    assert(devWlan(v.dev[0], w) == DevWlan::Has && devWlan(v.dev[1], w) == DevWlan::Other);
    assert(devWlan(v.dev[2], w) == DevWlan::None && devWlan(v.dev[3], w) == DevWlan::Old);
    assert(devWlan(v.dev[4], w) == DevWlan::OldNone);
    WlanCount c = wlanCount(v, w);
    assert(c.all == 7 && c.has == 2 && c.old == 2 && c.failed == 1);
    // The question before "Alle aktualisieren" names the outdated ones only.
    WlanWarn q = wlanWarn(v, w);
    assert(q.any() && q.none == 2 && q.other == 1);
    // One that is off updates nothing now; the list stays on it.
    v.dev[2].state = HubDev::State::Gone;
    assert(wlanWarn(v, w).none == 1 && wlanCount(v, w).all == 7);
    // A device without a FleetStatus so far counts nowhere.
    v.dev[1].wlanHeard = false;
    assert(wlanCount(v, w).all == 6 && wlanWarn(v, w).other == 0);
    // A hub without a list of its own calls no other one wrong.
    v.dev[1].wlanHeard = true;
    w.tag = 0;
    assert(wlanWarn(v, w).other == 0 && wlanWarn(v, w).none == 1);
}

}  // namespace

int main() {
    oncePerNameStrongestFirst();
    internetOrLoginPage();
    passwords();
    latecomers();
    wordsFit();
    whoHasTheList();
    printf("hub_wlan_test: ok\n");
    return 0;
}
