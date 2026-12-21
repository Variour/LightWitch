// Host test for several sessions of one network in reach (owner,
// 2026-12-10; src/mesh/MeshRoute.h): a device takes a parent of its own
// session's route, downstream frames are counted per bridge, and a node
// relays only its route's session.
#include <assert.h>
#include <stdio.h>

#include <vector>

#include "../../src/mesh/MeshRoute.h"

using namespace meshnet;

namespace {

// A line of nodes; two nodes hear each other within kRange metres, and the
// signal drops by one dB per metre.
constexpr int kRange = 30;

struct Air {
    int from;
    int to;  // -1: broadcast
    std::vector<uint8_t> data;
};

struct Node {
    Router r;
    uint8_t mac[6];
    int x;
    uint16_t session;
    bool root;
    std::vector<std::vector<uint8_t>> got;    // quiz frames delivered to the game
    std::vector<std::vector<uint8_t>> fleet;  // statuses passed on to this root
};

struct World {
    std::vector<Node*> nodes;
    std::vector<Air> air;
    uint32_t now = 0;
    uint32_t seed = 1;

    ~World() {
        for (Node* n : nodes) delete n;
    }

    uint32_t rnd(uint32_t lo, uint32_t hi) {
        seed = seed * 1103515245u + 12345u;
        return lo + (seed >> 8) % (hi - lo + 1);
    }

    int add(int x, uint16_t session, bool root) {
        int i = (int)nodes.size();
        Node* n = new Node();
        uint8_t mac[6] = {0x02, 0, 0, 0, 0, (uint8_t)(i + 1)};
        memcpy(n->mac, mac, 6);
        n->x = x;
        n->session = session;
        n->root = root;
        Router::Io io;
        io.broadcast = [this, i](const uint8_t* d, size_t len) {
            air.push_back({i, -1, std::vector<uint8_t>(d, d + len)});
        };
        io.unicast = [this, i](const uint8_t* mac, const uint8_t* d, size_t len) {
            int to = find(mac);
            air.push_back({i, to, std::vector<uint8_t>(d, d + len)});
            return true;
        };
        io.deliverQuiz = [n](const uint8_t* d, size_t len, int8_t) {
            n->got.push_back(std::vector<uint8_t>(d, d + len));
        };
        io.deliverFleet = [n](const uint8_t*, const uint8_t* d, size_t len, int8_t) {
            n->fleet.push_back(std::vector<uint8_t>(d, d + len));
        };
        io.randomRange = [this](uint32_t lo, uint32_t hi) { return rnd(lo, hi); };
        n->r.begin(io, n->mac, 20, now);
        Router::Self self;
        self.number = (uint16_t)(i + 1);
        self.usb = true;
        self.session = session;
        n->r.setSelf(self);
        n->r.setRoot(root);
        nodes.push_back(n);
        return i;
    }

    int find(const uint8_t* mac) const {
        for (size_t i = 0; i < nodes.size(); i++)
            if (memcmp(nodes[i]->mac, mac, 6) == 0) return (int)i;
        return -1;
    }

    bool hears(int a, int b) const {
        int d = nodes[a]->x - nodes[b]->x;
        return (d < 0 ? -d : d) <= kRange;
    }

    int8_t rssi(int a, int b) const {
        int d = nodes[a]->x - nodes[b]->x;
        return (int8_t)(20 - 45 - (d < 0 ? -d : d));
    }

    void deliver() {
        std::vector<Air> now_ = air;
        air.clear();
        for (const Air& a : now_) {
            for (int j = 0; j < (int)nodes.size(); j++) {
                if (j == a.from || !hears(a.from, j)) continue;
                if (a.to >= 0 && a.to != j) continue;
                nodes[j]->r.push(nodes[a.from]->mac, a.to == j, a.data.data(), a.data.size(),
                                 rssi(a.from, j), now);
            }
            if (a.to >= 0) nodes[a.from]->r.pushSent(nodes[a.to]->mac, hears(a.from, a.to));
        }
    }

    void run(uint32_t ms) {
        for (uint32_t t = 0; t < ms; t += 10) {
            now += 10;
            for (Node* n : nodes) n->r.tick(now);
            deliver();
        }
    }

    int parentOf(int i) const {
        const Router::Neighbor* p = nodes[i]->r.parent();
        return p ? find(p->mac) : -1;
    }
};

// A frame of a bridge: a QuizState of its session with the bridge's msgId.
std::vector<uint8_t> stateFrame(uint16_t session, uint16_t msgId) {
    game::QuizStateMsg m{};
    m.h.type = game::kMsgQuizState;
    m.h.proto = game::kProto;
    m.h.origin = 0;
    m.h.msgId = msgId;
    m.session = session;
    m.roundId = msgId;
    const uint8_t* b = (const uint8_t*)&m;
    return std::vector<uint8_t>(b, b + game::kQuizStateHeadLen);
}

size_t countSession(const Node& n, uint16_t session) {
    size_t c = 0;
    for (const auto& f : n.got) {
        uint16_t s;
        memcpy(&s, f.data() + sizeof(game::QuizHeader), 2);
        if (f[0] == game::kMsgQuizState && s == session) c++;
    }
    return c;
}

// ── Tests ────────────────────────────────────────────────────────────────────

// Session A's root at 0 with a member at 25 and one at 50; session B's root
// stands at 55, right beside A's far member. The direct link to B's root is
// cheaper, yet A's far member goes through A's own member.
void memberTakesItsOwnRoute() {
    World w;
    int a = w.add(0, 100, true);
    int a1 = w.add(25, 100, false);
    int a2 = w.add(50, 100, false);
    int b = w.add(55, 200, true);
    w.run(20000);
    assert(w.parentOf(a1) == a);
    assert(w.parentOf(a2) == a1);
    assert(w.nodes[a2]->r.routeSession() == 100);
    assert(w.parentOf(b) == -1);
    printf("  a member takes its own session's route\n");
}

// A device outside any session still takes the cheapest route.
void freeDeviceTakesCheapest() {
    World w;
    w.add(0, 100, true);
    w.add(25, 100, false);
    int b = w.add(55, 200, true);
    int free = w.add(50, 0, false);
    w.run(20000);
    assert(w.parentOf(free) == b);
    assert(w.nodes[free]->r.routeSession() == 200);
    printf("  a device outside a session takes the cheapest route\n");
}

// Two bridges with close msgIds: a device between them gets the frames of
// both (one counter per session), and a copy of each only once.
void framesOfTwoBridges() {
    World w;
    int a = w.add(0, 100, true);
    int b = w.add(20, 200, true);
    int m = w.add(10, 100, false);
    w.run(3000);
    for (uint16_t i = 0; i < 10; i++) {
        auto fa = stateFrame(100, (uint16_t)(500 + i));
        auto fb = stateFrame(200, (uint16_t)(495 + i));
        w.nodes[a]->r.sendQuiz(fa.data(), fa.size(), w.now);
        w.nodes[b]->r.sendQuiz(fb.data(), fb.size(), w.now);
        w.run(50);
        // A late copy of a frame already delivered.
        w.nodes[m]->r.push(w.nodes[a]->mac, false, fa.data(), fa.size(), -50, w.now);
        w.run(20);
    }
    assert(countSession(*w.nodes[m], 100) == 10);
    assert(countSession(*w.nodes[m], 200) == 10);
    printf("  frames of two bridges both arrive, copies once\n");
}

// A node of session A's route with a child relays A's frames and not B's.
void relayOnlyOwnSession() {
    World w;
    int a = w.add(0, 100, true);
    int a1 = w.add(25, 100, false);
    int a2 = w.add(50, 100, false);
    int b = w.add(30, 200, true);
    int far = w.add(80, 0, false);  // hears only a2
    w.run(20000);
    assert(w.parentOf(a2) == a1);
    assert(w.parentOf(far) == a2);
    for (uint16_t i = 0; i < 5; i++) {
        auto fa = stateFrame(100, (uint16_t)(10 + i));
        auto fb = stateFrame(200, (uint16_t)(20 + i));
        w.nodes[a]->r.sendQuiz(fa.data(), fa.size(), w.now);
        w.nodes[b]->r.sendQuiz(fb.data(), fb.size(), w.now);
        w.run(100);
    }
    assert(countSession(*w.nodes[far], 100) == 5);
    assert(countSession(*w.nodes[far], 200) == 0);
    printf("  a node relays its route's session only\n");
}

// A beacon carries the session; one cut before it is broken.
void beaconNeedsSession() {
    BeaconMsg b{};
    b.type = kMsgBeacon;
    b.ver = kVersion;
    assert(meshFrameLenOk((const uint8_t*)&b, sizeof(b)));
    assert(!meshFrameLenOk((const uint8_t*)&b, sizeof(b) - 1));
    printf("  a beacon needs its session\n");
}

// A status of firmware 1.0 (36 bytes) and a longer one both reach the root
// over a relay, each as long as the device sent it. The copy a relay with
// 1.0 cut to its own length counts as the same status.
void statusOfEitherLength() {
    World w;
    int root = w.add(0, 100, true);
    int mid = w.add(25, 100, false);
    int far = w.add(50, 100, false);
    w.run(20000);
    assert(w.parentOf(far) == mid);
    fleet::FleetStatusMsg st{};
    st.type = fleet::kMsgFleetStatus;
    st.proto = fleet::kProto;
    st.battery = 50;
    st.wifiTag = 0x91;
    auto send = [&](size_t len) {
        const uint8_t* b = (const uint8_t*)&st;
        w.air.push_back({far, -1, std::vector<uint8_t>(b, b + len)});
        w.run(500);
    };
    send(sizeof(st));
    assert(w.nodes[root]->fleet.size() == 1 && w.nodes[root]->fleet[0].size() == sizeof(st));
    assert(w.nodes[root]->fleet[0].back() == st.wifiState &&
           w.nodes[root]->fleet[0][fleet::kStatusLen10] == 0x91);
    send(fleet::kStatusLen10);
    assert(w.nodes[root]->fleet.size() == 1);
    // Only an added field changed: news, also right after the last status.
    st.wifiTag = 0x92;
    send(sizeof(st));
    send(sizeof(st));
    assert(w.nodes[root]->fleet.size() == 2 &&
           w.nodes[root]->fleet[1][fleet::kStatusLen10] == 0x92);
    st.battery = 49;
    send(fleet::kStatusLen10);
    assert(w.nodes[root]->fleet.size() == 3 &&
           w.nodes[root]->fleet[2].size() == fleet::kStatusLen10);
    printf("  a status of either length goes up as it is\n");
}

}  // namespace

int main() {
    printf("mesh_session_test\n");
    beaconNeedsSession();
    memberTakesItsOwnRoute();
    freeDeviceTakesCheapest();
    framesOfTwoBridges();
    relayOnlyOwnSession();
    statusOfEitherLength();
    printf("ok\n");
    return 0;
}
