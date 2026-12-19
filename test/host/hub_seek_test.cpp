// Host test for finding a hub on any channel (src/mesh/HubSeek.h): single
// steps, and a small radio world where hubs and devices start on scattered
// channels.
#include <assert.h>
#include <stdio.h>

#include <vector>

#include "../../src/mesh/HubSeek.h"

using namespace hubseek;

namespace {

Env env(uint8_t radio, bool keyed = false) {
    Env e;
    e.radio = radio;
    e.free = true;
    e.keyed = keyed;
    return e;
}

Beacon beacon(uint32_t origin, uint8_t channel, bool sealed = false, bool keyed = false,
              bool wifi = false) {
    Beacon b;
    b.origin = origin;
    b.channel = channel;
    b.sealed = sealed;
    b.keyed = keyed;
    b.wifi = wifi;
    return b;
}

// ── Single steps ─────────────────────────────────────────────────────────────

void deviceFollowsCall() {
    Seek s;
    s.begin(false, 100, 11, 7, 0);
    s.heard(beacon(1, 6), env(11), 500);
    Step st = s.tick(env(11), 510);
    assert(st.act == Act::Settle && st.channel == 6);
    assert(s.home() == 6 && s.hasHub(510));
}

void deviceWithHubIgnoresOtherHub() {
    Seek s;
    s.begin(false, 100, 6, 7, 0);
    s.heard(beacon(1, 6), env(6), 100);  // its hub, on its channel
    assert(s.hasHub(100));
    s.heard(beacon(2, 3), env(6), 200);  // another hub calls from ch 3
    assert(s.tick(env(6), 210).act == Act::None);
    assert(s.home() == 6);
    // Its own hub calls from ch 9: it moved there.
    s.heard(beacon(1, 9), env(6), 300);
    Step st = s.tick(env(6), 310);
    assert(st.act == Act::Settle && st.channel == 9);
}

void ownNetworkOnly() {
    // A device with a key follows sealed beacons only.
    Seek k;
    k.begin(false, 100, 1, 7, 0);
    k.heard(beacon(1, 6, false, true), env(1, true), 100);
    assert(k.tick(env(1, true), 110).act == Act::None);
    k.heard(beacon(1, 6, true, true), env(1, true), 200);
    assert(k.tick(env(1, true), 210).act == Act::Settle);
    // A device without a key follows the unsealed copy.
    Seek n;
    n.begin(false, 100, 1, 7, 0);
    n.heard(beacon(1, 6, false, true), env(1), 100);
    Step st = n.tick(env(1), 110);
    assert(st.act == Act::Settle && st.channel == 6);
}

void notFreeWaits() {
    Seek s;
    s.begin(false, 100, 11, 7, 0);
    s.heard(beacon(1, 6), env(11), 100);
    Env busy = env(11);
    busy.free = false;
    assert(s.tick(busy, 110).act == Act::None);
    assert(s.home() == 11);
    // The beacon is used up: the next one is followed.
    assert(s.tick(env(11), 120).act == Act::None);
    s.heard(beacon(1, 6), env(11), 1100);
    assert(s.tick(env(11), 1110).act == Act::Settle);
}

void stayKeepsChannel() {
    Seek s;
    s.begin(false, 100, 11, 7, 0);
    Env e = env(11);
    e.stay = true;
    for (uint32_t t = 0; t < 120000; t += 10) {
        if (t % 1000 == 0) s.heard(beacon(1, 6), e, t);
        assert(s.tick(e, t).act == Act::None);
    }
    assert(s.home() == 11 && !s.searching());
}

void wifiDecidesChannel() {
    Seek s;
    s.begin(false, 100, 1, 7, 0);
    Env e = env(6);
    e.wifi = true;
    e.free = false;  // still connecting, or an update holds it
    assert(s.tick(e, 10).act == Act::None);
    e.free = true;
    Step st = s.tick(e, 20);
    assert(st.act == Act::Settle && st.channel == 6 && s.home() == 6);
    // Without WiFi, a radio moved elsewhere goes back home.
    st = s.tick(env(3), 30);
    assert(st.act == Act::Back && st.channel == 6);
}

void searchAndBackoff() {
    Seek s;
    s.begin(false, 100, 4, 12345, 0);
    uint8_t radio = 4;
    std::vector<uint32_t> starts;
    std::vector<uint8_t> visited;
    bool searching = false;
    for (uint32_t t = 0; t < 900000; t += 10) {
        Step st = s.tick(env(radio), t);
        if (st.act == Act::Tune) {
            if (!searching) {
                starts.push_back(t);
                visited.clear();
            }
            searching = true;
            visited.push_back(st.channel);
            radio = st.channel;
        } else if (st.act == Act::Back) {
            assert(st.channel == 4);
            assert(visited.size() == kOtherChannels);
            searching = false;
            radio = st.channel;
        } else {
            assert(st.act == Act::None);
        }
    }
    // Every other channel once, in order after the home channel.
    assert(visited.front() == 5 && visited.back() == 3);
    assert(starts.size() >= 4);
    assert(starts[0] == kBootListenMs);
    const uint32_t searchMs = kOtherChannels * kDwellMs;
    for (size_t i = 1; i < starts.size(); i++) {
        uint32_t wait = kRetryMs[i - 1 < kRetrySteps ? i - 1 : kRetrySteps - 1];
        uint32_t gap = starts[i] - starts[i - 1] - searchMs;
        assert(gap >= wait && gap <= wait + wait / 4 + 20);
    }
}

void searchFindsHub() {
    Seek s;
    s.begin(false, 100, 1, 7, 0);
    uint8_t radio = 1;
    uint32_t t = 0;
    for (; t < 30000; t += 10) {
        // A hub on ch 9, its beacon once per second.
        if (radio == 9 && t % 1000 == 0) s.heard(beacon(1, 9), env(radio), t);
        Step st = s.tick(env(radio), t);
        if (st.act == Act::Tune || st.act == Act::Back || st.act == Act::Settle) radio = st.channel;
        if (st.act == Act::Settle) break;
    }
    assert(radio == 9 && s.home() == 9 && !s.searching());
    assert(t < kBootListenMs + 9 * kDwellMs);
}

void busyEndsSearch() {
    Seek s;
    s.begin(false, 100, 1, 7, 0);
    Step st = s.tick(env(1), kBootListenMs);
    assert(st.act == Act::Tune && s.searching());
    Env busy = env(st.channel);
    busy.free = false;
    st = s.tick(busy, kBootListenMs + 100);
    assert(st.act == Act::Back && st.channel == 1 && !s.searching());
    assert(s.tick(env(1), kBootListenMs + 200).act == Act::None);
    st = s.tick(env(1), kBootListenMs + 100 + kBootListenMs);
    assert(st.act == Act::Tune);
}

void manualSearch() {
    Seek s;
    s.begin(false, 100, 6, 7, 0);
    s.heard(beacon(1, 6), env(6), 100);
    s.searchNow(200);
    assert(s.tick(env(6), 210).act == Act::None);  // it has a hub
    Seek lone;
    lone.begin(false, 100, 6, 7, 0);
    lone.searchNow(200);
    assert(lone.tick(env(6), 210).act == Act::Tune);
}

void hubBeaconsAndCalls() {
    Seek h;
    h.begin(true, 50, 6, 7, 0);
    int beacons = 0, calls = 0;
    uint8_t radio = 6;
    uint8_t last = 6;
    for (uint32_t t = 0; t < 24000; t += 10) {
        Step st = h.tick(env(radio), t);
        if (st.act == Act::Beacon) {
            assert(radio == 6);
            beacons++;
        } else if (st.act == Act::Call) {
            assert(st.channel != 6 && st.channel == nextChannel(last == 5 ? 6 : last));
            last = st.channel;
            radio = st.channel;
            calls++;
        } else if (st.act == Act::Back) {
            assert(st.channel == 6 && radio != 6);
            radio = 6;
        }
    }
    // One beacon and one call per second: every other channel in 24 s.
    assert(beacons == 24 && calls == 24);
    // With WiFi: beacons only.
    Seek w;
    w.begin(true, 50, 6, 7, 0);
    Env e = env(6);
    e.wifi = true;
    for (uint32_t t = 0; t < 24000; t += 10) {
        Step st = w.tick(e, t);
        assert(st.act == Act::None || st.act == Act::Beacon);
    }
    // Hubs never search.
    Seek q;
    q.begin(true, 50, 6, 7, 0);
    q.searchNow(0);
    assert(!q.searching());
}

void hubRanking() {
    // A key first, then WiFi, then the lower origin.
    Seek h;
    h.begin(true, 50, 1, 7, 0);
    h.heard(beacon(60, 6), env(1), 10);  // worse: higher origin
    Step st = h.tick(env(1), 20);
    assert(st.act == Act::Beacon);       // the answer
    h.heard(beacon(40, 6), env(1), 30);  // better: lower origin
    st = h.tick(env(1), 40);
    assert(st.act == Act::Settle && st.channel == 6);

    Seek k;  // with a key
    k.begin(true, 50, 1, 7, 0);
    k.heard(beacon(40, 6, false, false, true), env(1, true), 10);  // keyless, WiFi
    assert(k.tick(env(1, true), 20).act == Act::Beacon);           // answered, not followed
    k.heard(beacon(70, 6, true, true, true), env(1, true), 30);    // keyed, WiFi
    st = k.tick(env(1, true), 40);
    assert(st.act == Act::Settle && st.channel == 6);

    // A hub of another network: neither followed nor answered.
    Seek o;
    o.begin(true, 50, 1, 7, 0);
    Env e = env(1, true);
    e.wifi = true;
    o.heard(beacon(40, 6, false, true, true), e, 10);
    assert(o.tick(e, 20).act == Act::None);  // call slot, no call with WiFi
    assert(o.tick(e, 30).act == Act::None);
    assert(o.home() == 1);
}

// ── A radio world ────────────────────────────────────────────────────────────

struct Node {
    const char* name;
    bool hub;
    uint32_t origin;
    uint8_t net;   // network: 0 = no key
    uint8_t wifi;  // WiFi channel, 0 = none
    uint8_t radio;
    Seek seek;
    int moves = 0;
    int calls = 0;
};

struct World {
    std::vector<Node> nodes;
    uint32_t now = 0;

    void add(const char* name, bool hub, uint32_t origin, uint8_t net, uint8_t wifi,
             uint8_t stored) {
        Node n{name, hub, origin, net, wifi, wifi ? wifi : stored, Seek()};
        n.seek.begin(hub, origin, stored, origin * 2654435761u, now);
        nodes.push_back(n);
    }

    Env envOf(const Node& n) const {
        Env e;
        e.radio = n.radio;
        e.free = true;
        e.wifi = n.wifi != 0;
        e.keyed = n.net != 0;
        return e;
    }

    void send(const Node& from) {
        uint8_t flags = 0;
        (void)flags;
        for (Node& to : nodes) {
            if (&to == &from || to.radio != from.radio) continue;
            // Sealed copy for its own network, unsealed copy for everyone.
            if (from.net && to.net == from.net)
                to.seek.heard(beacon(from.origin, from.seek.home(), true, true, from.wifi),
                              envOf(to), now);
            to.seek.heard(beacon(from.origin, from.seek.home(), false, from.net, from.wifi),
                          envOf(to), now);
        }
    }

    void step() {
        for (Node& n : nodes) {
            Step st = n.seek.tick(envOf(n), now);
            switch (st.act) {
                case Act::None:
                    break;
                case Act::Beacon:
                    send(n);
                    break;
                case Act::Call:
                    n.calls++;
                    n.radio = st.channel;
                    send(n);
                    break;
                case Act::Tune:
                case Act::Back:
                    n.radio = st.channel;
                    break;
                case Act::Settle:
                    n.moves++;
                    n.radio = st.channel;
                    if (n.wifi && st.channel != n.wifi) n.wifi = 0;  // parked
                    break;
            }
        }
        now += 10;
    }

    void run(uint32_t ms) {
        uint32_t end = now + ms;
        while (now < end) step();
    }

    // Runs until every node of each network is on its channel; the time.
    uint32_t settle(uint8_t ch, uint8_t net, uint32_t limit) {
        uint32_t start = now;
        while (!allOn(ch, net) && now - start < limit) step();
        if (!allOn(ch, net)) {
            print();
            assert(false);
        }
        return now - start;
    }

    bool allOn(uint8_t ch, uint8_t net) const {
        for (const Node& n : nodes)
            if (n.net == net && n.seek.home() != ch) return false;
        return true;
    }

    void print() const {
        for (const Node& n : nodes)
            printf("  %-8s home %2u radio %2u moves %d calls %d\n", n.name, n.seek.home(), n.radio,
                   n.moves, n.calls);
    }
};

// Today's case: two WiFi hubs on ch 6, a hub without WiFi still on ch 1,
// buzzers on 1, 6 and 11 (charging, no WiFi).
void worldScattered() {
    World w;
    w.add("Hubert", true, 0xf3c364, 1, 6, 6);
    w.add("Hubi", true, 0xf3c568, 1, 6, 6);
    w.add("S3", true, 0x112233, 1, 0, 1);
    const uint8_t stored[] = {1, 1, 6, 6, 6, 11, 3, 13, 6};
    for (uint8_t i = 0; i < 9; i++) {
        static const char* names[] = {"b1", "b2", "b3", "b4", "b5", "b6", "b7", "b8", "b9"};
        w.add(names[i], false, 0x500000 + i * 77, 1, 0, stored[i]);
    }
    printf("scattered: all on ch 6 after %lu ms\n", (unsigned long)w.settle(6, 1, 60000));
    // Calm afterwards: nobody moves or searches for 10 minutes.
    int moves = 0;
    for (const Node& n : w.nodes) moves += n.moves;
    w.run(600000);
    int after = 0;
    for (const Node& n : w.nodes) {
        after += n.moves;
        assert(n.radio == 6 || n.hub);
        assert(!n.seek.searching());
    }
    assert(after == moves);
    // The WiFi hubs never called.
    assert(w.nodes[0].calls == 0 && w.nodes[1].calls == 0);
}

// No WiFi anywhere: the hubs meet on the best hub's channel (lowest origin).
void worldHubsWithoutWifi() {
    World w;
    w.add("A", true, 300, 1, 0, 2);
    w.add("B", true, 100, 1, 0, 9);
    w.add("C", true, 200, 1, 0, 13);
    w.add("d1", false, 400, 1, 0, 2);
    w.add("d2", false, 401, 1, 0, 13);
    w.add("d3", false, 402, 1, 0, 5);
    printf("no WiFi: all on ch 9 after %lu ms\n", (unsigned long)w.settle(9, 1, 120000));
    w.run(300000);
    assert(w.allOn(9, 1));
}

// Two networks side by side: each keeps to its own hub.
void worldTwoNetworks() {
    World w;
    w.add("netA", true, 100, 1, 0, 6);
    w.add("netB", true, 200, 2, 0, 11);
    w.add("a1", false, 300, 1, 0, 11);
    w.add("a2", false, 301, 1, 0, 1);
    w.add("b1", false, 400, 2, 0, 6);
    w.add("b2", false, 401, 2, 0, 3);
    uint32_t a = w.settle(6, 1, 90000);
    uint32_t b = w.settle(11, 2, 90000);
    printf("two networks: on ch 6 and 11 after %lu ms\n", (unsigned long)(a + b));
    w.run(300000);
    assert(w.allOn(6, 1) && w.allOn(11, 2));
}

// A hub without a key and devices without a key join the keyed hub: they
// follow its unsealed beacon.
void worldKeylessJoins() {
    World w;
    w.add("keyed", true, 500, 1, 6, 6);
    w.add("fresh", true, 100, 0, 0, 1);
    w.add("new1", false, 600, 0, 0, 1);
    w.add("new2", false, 601, 0, 0, 12);
    uint32_t t = w.settle(6, 0, 90000);
    printf("without key: on ch 6 after %lu ms\n", (unsigned long)t);
    w.run(300000);
    assert(w.allOn(6, 0) && w.allOn(6, 1));
}

}  // namespace

int main() {
    deviceFollowsCall();
    deviceWithHubIgnoresOtherHub();
    ownNetworkOnly();
    notFreeWaits();
    stayKeepsChannel();
    wifiDecidesChannel();
    searchAndBackoff();
    searchFindsHub();
    busyEndsSearch();
    manualSearch();
    hubBeaconsAndCalls();
    hubRanking();
    worldScattered();
    worldHubsWithoutWifi();
    worldTwoNetworks();
    worldKeylessJoins();
    printf("hub_seek_test: ok\n");
    return 0;
}
