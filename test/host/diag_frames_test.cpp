// Host test for the frames of the event memory and the radio counters
// (LightWitch #601, #602) next to devices on 1.0: the appended DiagReport,
// the lengths receivers take, and how relays pass FleetStatus and FleetTrace
// on (src/mesh/MeshRoute.h).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <vector>

#include "../../src/core/CoreLink.h"
#include "../../src/fleet/FleetLink.h"
#include "../../src/mesh/MeshRoute.h"

using namespace meshnet;

namespace {

const uint8_t kRoot[6] = {2, 0, 0, 0, 0, 1};
const uint8_t kRelay[6] = {2, 0, 0, 0, 0, 2};
const uint8_t kFar[6] = {2, 0, 0, 0, 0, 3};

void lengths() {
    fleet::FleetStatusMsg s{};
    s.type = fleet::kMsgFleetStatus;
    s.proto = fleet::kProto;
    s.battery = 66;
    s.diag.state = fleet::kDiagKnown | (uint8_t)fleet::Rest::Held;
    s.diag.failed = 300;
    s.diag.switches = 4;
    uint8_t raw[sizeof(s) + 5] = {};
    memcpy(raw, &s, sizeof(s));
    fleet::FleetStatusMsg back{};
    assert(fleet::decodeFleetFrame(raw, sizeof(raw), fleet::kMsgFleetStatus, back));
    assert(fleet::diagKnown(back.diag) && fleet::diagRest(back.diag) == 3);
    assert(back.diag.failed == 300 && back.diag.switches == 4);
    // From a device on 1.0: 36 bytes, no report.
    fleet::FleetStatusMsg old{};
    assert(fleet::decodeFleetFrame(raw, fleet::kStatusLen10, fleet::kMsgFleetStatus, old));
    assert(old.battery == 66 && !fleet::diagKnown(old.diag) && fleet::diagRest(old.diag) == 0);

    game::QuizStatusMsg q{};
    q.h.type = game::kMsgQuizStatus;
    q.h.proto = game::kProto;
    q.battery = 44;
    q.diag = s.diag;
    uint8_t qraw[sizeof(q)];
    memcpy(qraw, &q, sizeof(q));
    game::QuizStatusMsg qb{};
    assert(game::decodeFrame(qraw, sizeof(q), game::kMsgQuizStatus, qb));
    assert(qb.diag.failed == 300);
    game::QuizStatusMsg qo{};
    assert(game::kQuizStatusMin == 63);
    assert(game::decodeFrame(qraw, game::kQuizStatusMin, game::kMsgQuizStatus, qo));
    assert(qo.battery == 44 && !fleet::diagKnown(qo.diag));

    assert(fleet::diagDelta(5, 9) == 4);
    assert(fleet::diagDelta(500, 3) == 3);  // restarted
}

struct Sent {
    std::vector<uint8_t> d;
    bool pass;
    bool unicast;
};

struct Box {
    Router r;
    std::vector<Sent> out;
    std::vector<std::vector<uint8_t>> fleet;
};

void begin(Box& b, const uint8_t* mac, bool root) {
    Router::Io io;
    io.broadcast = [&b](const uint8_t* d, size_t n) {
        b.out.push_back({{d, d + n}, false, false});
    };
    io.unicast = [&b](const uint8_t*, const uint8_t* d, size_t n) {
        b.out.push_back({{d, d + n}, false, true});
        return true;
    };
    io.pass = [&b](const core::Header&, const uint8_t* d, size_t n, const uint8_t* to) {
        b.out.push_back({{d, d + n}, true, to != nullptr});
        return true;
    };
    io.deliverFleet = [&b](const uint8_t*, const uint8_t* d, size_t n, int8_t) {
        b.fleet.push_back({d, d + n});
    };
    io.randomRange = [](uint32_t lo, uint32_t) { return lo; };
    b.r.begin(io, mac, 20, 0);
    Router::Self self;
    self.usb = true;
    b.r.setSelf(self);
    b.r.setRoot(root);
}

// The relay between the root and a far device whose parent it is.
void line(Box& root, Box& relay, uint32_t& now) {
    begin(root, kRoot, true);
    begin(relay, kRelay, false);
    for (int i = 0; i < 200; i++, now += 50) {
        root.r.tick(now);
        relay.r.tick(now);
        for (const Sent& s : root.out)
            if (!s.pass) relay.r.push(kRoot, false, s.d.data(), s.d.size(), -50, now);
        for (const Sent& s : relay.out)
            if (!s.pass) {
                root.r.push(kRelay, s.unicast, s.d.data(), s.d.size(), -50, now);
                if (s.unicast) relay.r.pushSent(kRoot, true);
            }
        root.out.clear();
        relay.out.clear();
        if (i % 10 == 0) {
            BeaconMsg b{};
            b.type = kMsgBeacon;
            b.ver = kVersion;
            b.hops = 2;
            b.txDbm = 20;
            b.intervalDs = 5;
            b.seq = (uint16_t)(i / 10 + 1);
            b.cost = 100;
            memcpy(b.parent, kRelay, 6);
            relay.r.push(kFar, false, (const uint8_t*)&b, sizeof(b), -50, now);
        }
    }
    assert(relay.r.parent() && memcmp(relay.r.parent()->mac, kRoot, 6) == 0);
}

void relayed() {
    Box root, relay;
    uint32_t now = 1000;
    line(root, relay, now);

    // The far device's status with the report goes on whole.
    fleet::FleetStatusMsg s{};
    s.type = fleet::kMsgFleetStatus;
    s.proto = fleet::kProto;
    s.battery = 50;
    s.diag.state = fleet::kDiagKnown;
    s.diag.failed = 7;
    relay.r.push(kFar, false, (const uint8_t*)&s, sizeof(s), -60, now);
    relay.r.tick(now);
    std::vector<uint8_t> up;
    for (const Sent& o : relay.out)
        if (o.d[0] == kMsgFleetUp) up = o.d;
    assert(up.size() == sizeof(FleetUpMsg));
    root.r.push(kRelay, true, up.data(), up.size(), -50, now);
    root.r.tick(now);
    assert(root.fleet.size() == 1);
    fleet::FleetStatusMsg got{};
    memcpy(&got, root.fleet[0].data(), sizeof(got));
    assert(got.diag.failed == 7);
    // A copy that came over a relay on 1.0 lost the report: the same status,
    // delivered once.
    assert(meshFrameLenOk(up.data(), kFleetUpMin) && !meshFrameLenOk(up.data(), kFleetUpMin - 1));
    root.r.push(kRelay, true, up.data(), kFleetUpMin, -50, now + 5);
    root.r.tick(now + 5);
    assert(root.fleet.size() == 1);
    // On its own it counts, without a report.
    ((fleet::FleetStatusMsg*)(up.data() + offsetof(FleetUpMsg, status)))->battery = 49;
    root.r.push(kRelay, true, up.data(), kFleetUpMin, -50, now + 10);
    root.r.tick(now + 10);
    assert(root.fleet.size() == 2);
    memcpy(&got, root.fleet[1].data(), sizeof(got));
    assert(got.battery == 49 && !fleet::diagKnown(got.diag));
}

// A core frame with up goes to the parent once and leaves the send results
// of the other frames in order.
void passed() {
    Box root, relay;
    uint32_t now = 1000;
    line(root, relay, now);
    core::Header h{};
    h.flags = core::kUp;
    uint8_t body[fleet::kTraceHeadLen] = {fleet::kMsgFleetTrace};
    relay.r.pushPass(kFar, false, h, body, sizeof(body), -60, now);
    relay.r.tick(now);
    int passes = 0;
    for (const Sent& o : relay.out) {
        if (!o.pass) continue;
        passes++;
        assert(o.unicast && o.d.size() == sizeof(body));
    }
    assert(passes == 1);
    relay.out.clear();
    // Lost on the way to the parent: counted, not sent again as a broadcast
    // of something else.
    uint16_t failed = relay.r.failedCount();
    relay.r.pushSent(kRoot, false);
    relay.r.tick(now + 1);
    assert(relay.r.failedCount() == failed + 1);
    for (const Sent& o : relay.out) assert(o.d.size() > 0 && !o.pass);
    // The root sends nothing on.
    root.out.clear();
    root.r.pushPass(kRelay, true, h, body, sizeof(body), -60, now);
    root.r.tick(now);
    for (const Sent& o : root.out) assert(!o.pass);
}

void module() {
    core::Module m;
    assert(core::moduleOfType(fleet::kMsgFleetTrace, m) && m == core::Module::Fleet);
    assert(core::moduleOfType(fleet::kMsgFleetAside, m) && m == core::Module::Fleet);
    assert(!core::moduleOfType(71, m));
    assert(fleet::isFleetFrameType(fleet::kMsgFleetTrace) &&
           !fleet::isFleetType(fleet::kMsgFleetTrace));
    // Fetching reaches a device in a session and a parked one.
    assert(fleet::opReaches(fleet::Op::Trace, true, false, true));
    assert(fleet::opReaches(fleet::Op::Trace, false, true, true));
}

// The `fleet status` line with and without the report; the longest one fits.
void statusLine() {
    fleet::FleetTable::Entry e{};
    memcpy(e.mac, kFar, 6);
    char line[game::kEventLineMax];
    int n = fleet::FleetLink::formatStatus(e, 1000, line, sizeof(line));
    assert(n > 0 && !strstr(line, "\"rest\""));
    memset(&e.st, 0xFF, sizeof(e.st));
    e.st.diag.state = fleet::kDiagKnown | (uint8_t)fleet::Rest::FaceDown;
    e.rssi = -100;
    n = fleet::FleetLink::formatStatus(e, 0xFFFFFFFF, line, sizeof(line));
    assert(n > 0 && n < (int)sizeof(line));
    assert(strstr(line, ",\"rest\":\"face-down\",\"failed\":65535,\"switches\":255,"));
    e.st.diag.state = fleet::kDiagKnown;
    fleet::FleetLink::formatStatus(e, 1000, line, sizeof(line));
    assert(strstr(line, ",\"rest\":null,"));
}

}  // namespace

int main() {
    lengths();
    relayed();
    passed();
    module();
    statusLine();
    printf("diag_frames_test: ok\n");
    return 0;
}
