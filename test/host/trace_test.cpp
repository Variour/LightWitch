// Host test for the event memory (LightWitch #602): the ring over a restart
// (src/fleet/Trace.h), what goes in and what does not in an anonymous round,
// the frames (TraceSend.h), and what the hub makes of them
// (src/display/HubTrace.h, TraceText.h).
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "../../src/display/HubTrace.h"
#include "../../src/display/TraceText.h"
#include "../../src/fleet/TraceSend.h"

using namespace fleet;

namespace {

const uint8_t kMac[6] = {2, 0, 0, 0, 0, 7};
const uint8_t kParent[6] = {2, 0, 0, 0x12, 0x34, 0x56};

std::vector<TraceEntry> all(const TraceRing& r) {
    std::vector<TraceEntry> v;
    for (uint32_t i = r.from(); i != r.to(); i++) v.push_back(r.at(i));
    return v;
}

int countOf(const TraceRing& r, TraceKind k) {
    int n = 0;
    for (const TraceEntry& e : all(r)) n += e.kind() == k;
    return n;
}

std::string text(TraceKind k, uint32_t v, const char* via = nullptr, bool full = true) {
    TraceEntry e{(uint32_t)k, v};
    char b[120];
    display::traceText(e, via, full, b, sizeof(b));
    return b;
}

void ring() {
    TraceMem m;
    memset(&m, 0xA5, sizeof(m));  // after a power-up the memory holds anything
    TraceRing r;
    r.begin(&m, 100);
    assert(r.from() == r.to() && r.now() == 100);
    for (uint32_t i = 0; i < kTraceEntries + 30u; i++) {
        r.tick(100 + i);
        r.add(TraceKind::Lage, i);
    }
    assert(r.to() - r.from() == kTraceEntries);
    assert(r.at(r.from()).v == 30 && r.at(r.to() - 1).v == kTraceEntries + 29u);
    assert(r.to() - r.since(9) == 10);
    // A restart keeps them, and the clock runs on.
    TraceRing again;
    again.begin(&m, 400);
    assert(again.to() - again.from() == kTraceEntries && again.now() == 400);
    // A clock that started over: the time goes on from the last tick.
    TraceRing reset;
    reset.begin(&m, 5);
    assert(reset.now() == 400);
    reset.tick(15);
    assert(reset.now() == 410);
    // A broken head is an empty memory.
    m.kept = kTraceEntries + 1;
    TraceRing bad;
    bad.begin(&m, 7);
    assert(bad.from() == bad.to());
}

TraceRecorder::Now radio(int8_t rssi, uint16_t failed, uint16_t again) {
    TraceRecorder::Now n;
    n.parent = kParent;
    n.rssi = rssi;
    n.channel = 6;
    n.failed = failed;
    n.again = again;
    n.vbatMv = 3900;
    n.battery = 70;
    return n;
}

void recorder() {
    TraceMem m{};
    TraceRecorder t;
    uint32_t now = 0;
    t.begin(&m, 0, now);
    t.start(4, true, 0x42001234);
    assert(countOf(t.ring(), TraceKind::Crash) == 1 && countOf(t.ring(), TraceKind::Start) == 1);
    t.tick(radio(-60, 0, 0), now / 100, now);
    assert(countOf(t.ring(), TraceKind::Parent) == 1);

    // Two presses in the first second, one in the third: one entry.
    t.key(now);
    t.key(now + 500);
    t.key(now + 2100);
    t.settle(now + 2200);
    TraceEntry k = t.ring().at(t.ring().to() - 1);
    assert(k.kind() == TraceKind::Keys && k.v == (0x102u | 3u << 28));

    // A quiet hour: radio and battery at the start and every 10 minutes.
    for (; now < 3600000; now += 200) t.tick(radio(-60, 0, 0), now / 100, now);
    int r = countOf(t.ring(), TraceKind::Radio), b = countOf(t.ring(), TraceKind::Battery);
    assert(r >= 6 && r <= 8 && b >= 6 && b <= 7);
    // Lost sends show in the next minute.
    for (uint32_t end = now + 61000; now < end; now += 200)
        t.tick(radio(-60, 3, 0), now / 100, now);
    TraceEntry e{};
    for (const TraceEntry& x : all(t.ring()))
        if (x.kind() == TraceKind::Radio) e = x;
    assert((e.v & 0xFF) == 3);
    // The parent goes.
    TraceRecorder::Now none;
    none.channel = 6;
    t.tick(none, now / 100, now);
    e = t.ring().at(t.ring().to() - 1);
    assert(e.kind() == TraceKind::Parent && e.v == 0);
}

// In an anonymous round: no keys, no orientation, no rest state, no mark and
// no count of answers sent again; radio, battery and restarts go in.
void secretRound() {
    TraceMem m{};
    TraceRecorder t;
    uint32_t now = 0;
    t.begin(&m, 0, now);
    t.start(3, false, 0);
    t.secret(true, now);
    for (; now < 1300000; now += 200) {
        t.key(now);
        t.tick(radio(-60, (uint16_t)(now / 60000), (uint16_t)(now / 1000)), now / 100, now);
    }
    t.lage(2);
    t.rest(Rest::Held);
    t.mark(9);
    t.settle(now);
    for (const TraceEntry& e : all(t.ring())) {
        assert(traceKindOpen(e.kind()));
        if (e.kind() == TraceKind::Radio) assert((e.v >> 8 & 0xFF) == 0);
    }
    assert(countOf(t.ring(), TraceKind::Radio) > 0);
    // Afterwards everything again.
    t.secret(false, now);
    t.lage(2);
    assert(countOf(t.ring(), TraceKind::Lage) == 1);
}

struct Sent {
    std::vector<std::vector<uint8_t>> frames;
    std::vector<uint32_t> at;
};

Sent send(TraceSender& s, const TraceRing& r, bool secret, uint32_t& now) {
    Sent out;
    for (int i = 0; i < 1000 && s.busy(); i++, now += 10) {
        FleetTraceMsg m;
        size_t n = s.tick(r, secret, now, m);
        if (!n) continue;
        memcpy(m.mac, kMac, 6);
        m.number = 7;
        const uint8_t* b = (const uint8_t*)&m;
        out.frames.push_back(std::vector<uint8_t>(b, b + n));
        out.at.push_back(now);
    }
    return out;
}

void feed(display::HubTrace& h, const std::vector<uint8_t>& f, uint32_t now) {
    assert(fleetFrameLenOk(f.data(), f.size()));
    assert(!fleetFrameLenOk(f.data(), f.size() - 1));
    FleetTraceMsg m;
    assert(decodeFleetFrame(f.data(), f.size(), kMsgFleetTrace, m));
    h.onPart(m.mac, m, now);
}

void wholeMemory() {
    TraceMem m{};
    TraceRing r;
    r.begin(&m, 1000);
    for (uint32_t i = 0; i < kTraceEntries; i++) {
        r.tick(1000 + i * 10);
        r.add(i % 2 ? TraceKind::Keys : TraceKind::Radio, i);
    }
    TraceCrash c;
    c.there = true;
    c.at = 1000;
    c.pc = 0x42001234;
    c.reason = "Load access fault";
    uint32_t bt[30];
    for (uint32_t i = 0; i < 30; i++) bt[i] = i;
    c.bt = bt;
    c.depth = 30;  // more than a frame takes
    TraceSender s;
    uint32_t now = 5000;
    s.start(r, kTraceAll, 0, &c, now);
    Sent out = send(s, r, false, now);
    // The crash part and 120 entries in 5 parts, everything twice, spaced.
    assert(out.frames.size() == 12);
    for (size_t i = 1; i < out.at.size(); i++) assert(out.at[i] - out.at[i - 1] >= kTraceGapMs);

    // Every second frame lost, not the same ones in both passes.
    auto h = std::unique_ptr<display::HubTrace>(new display::HubTrace());
    h->ask(kMac, 4900);
    display::HubTrace::Line line[8];
    assert(h->page(kMac, 0, line, 8, 4950).state == display::HubTrace::State::Asked);
    assert(h->page(kMac, 0, line, 8, 4900 + display::HubTrace::kAskWaitMs).state ==
           display::HubTrace::State::Silent);
    for (size_t i = 0; i < 6; i += 2) feed(*h, out.frames[i], out.at[i]);
    assert(h->page(kMac, 0, line, 8, out.at[4]).state == display::HubTrace::State::Coming);
    assert(h->toLog(out.at[4]) == nullptr);
    assert(h->page(kMac, 0, line, 8, out.at[4] + display::HubTrace::kPartWaitMs).state ==
           display::HubTrace::State::Partly);
    for (size_t i = 7; i < 12; i += 2) feed(*h, out.frames[i], out.at[i]);
    display::HubTrace::Page p = h->page(kMac, 0, line, 8, now);
    assert(p.state == display::HubTrace::State::Here && p.total == kTraceEntries && p.count == 8);
    assert(line[0].e.v == kTraceEntries - 1 && line[7].e.v == kTraceEntries - 8);
    assert(strcmp(p.reason, "Load access fault") == 0 && p.crashAt == 1000);
    // The newest entry is as old as the device says.
    assert(line[0].ageDs < 40 && line[1].ageDs - line[0].ageDs == 10);
    p = h->page(kMac, kTraceEntries - 3, line, 8, now);
    assert(p.count == 3 && line[2].e.v == 0);

    const display::HubTrace::Answer* a = h->toLog(now);
    assert(a && a->depth == kTraceCrashDepth && a->bt[23] == 23 && a->entries() == kTraceEntries);
    assert(a->entry(0)->v == 0 && a->entry(119)->v == 119 && a->entry(120) == nullptr);
    h->logged(a);
    assert(h->toLog(now) == nullptr);

    // Fetched in an anonymous round: only the open kinds.
    s.start(r, kTraceAll, 0, nullptr, now);
    out = send(s, r, true, now);
    assert(out.frames.size() == 10);
    for (const auto& f : out.frames) {
        FleetTraceMsg t;
        assert(decodeFleetFrame(f.data(), f.size(), kMsgFleetTrace, t));
        assert(t.count > 0);
        for (uint8_t i = 0; i < t.count; i++) assert(traceKindOpen(t.e[i].kind()));
    }
}

void helpMark() {
    TraceMem m{};
    TraceRing r;
    r.begin(&m, 0);
    r.add(TraceKind::Lage, 1);
    r.tick(5000);
    r.add(TraceKind::Lage, 2);
    r.tick(5100);
    TraceCrash old;
    old.there = true;
    old.at = 10;
    TraceSender s;
    uint32_t now = 0;
    // Only the last 60 s, without the old panic.
    s.start(r, kTraceHelpDs, 41, &old, now);
    // A second mark while the first answer runs goes out after it.
    s.start(r, kTraceHelpDs, 42, &old, now);
    s.start(r, kTraceAll, 0, &old, now);
    uint8_t next = 7;
    assert(!s.takeQueued(next));
    Sent out = send(s, r, false, now);
    assert(out.frames.size() == 2);
    FleetTraceMsg t;
    assert(decodeFleetFrame(out.frames[0].data(), out.frames[0].size(), kMsgFleetTrace, t));
    assert(t.mark == 41 && t.count == 1 && t.e[0].v == 2 && !(t.flags & kTraceCrash));
    assert(s.takeQueued(next) && next == 42);
    assert(s.takeQueued(next) && next == 0);
    assert(!s.takeQueued(next));
    // Nothing in the last 60 s: nothing goes out for a mark, an empty answer
    // for a fetch.
    r.tick(9000);
    s.start(r, kTraceHelpDs, 43, &old, now);
    assert(!s.busy());
    TraceMem e{};
    TraceRing empty;
    empty.begin(&e, 0);
    s.start(empty, kTraceAll, 0, nullptr, now);
    out = send(s, empty, false, now);
    assert(out.frames.size() == 2 && out.frames[0].size() == kTraceHeadLen);
}

// More devices than the hub keeps: the answers not in the log yet stay.
void slots() {
    auto h = std::unique_ptr<display::HubTrace>(new display::HubTrace());
    FleetTraceMsg m{};
    m.type = kMsgFleetTrace;
    m.proto = kProto;
    m.parts = 1;
    m.id = 1;
    uint8_t mac[6] = {2, 0, 0, 0, 0, 0};
    uint32_t now = 1000;
    for (uint8_t i = 0; i < display::HubTrace::kAnswers; i++, now += 100) {
        mac[5] = i;
        h->onPart(mac, m, now);
    }
    h->logged(h->toLog(now));  // the first device
    mac[5] = 50;
    h->onPart(mac, m, now);
    int left = 0;
    while (const display::HubTrace::Answer* a = h->toLog(now)) {
        assert(a->mac[5] != 0);
        h->logged(a);
        left++;
    }
    assert(left == display::HubTrace::kAnswers);
    // The same id after a restart is a new answer.
    now += display::HubTrace::kSameMs;
    h->onPart(mac, m, now);
    assert(h->toLog(now) != nullptr);
    // Broken part numbers change nothing.
    m.parts = display::HubTrace::kParts + 1;
    h->onPart(mac, m, now);
    m.parts = 0;
    h->onPart(mac, m, now);
}

void texts() {
    assert(text(TraceKind::Start, 1) == "Eingeschaltet");
    assert(text(TraceKind::Start, 3) == "Neu gestartet, Grund: Software");
    assert(text(TraceKind::Crash, 0x42001234) == "Absturz, PC 0x42001234");
    assert(text(TraceKind::Battery, 3912 | 78u << 16 | 1u << 24) == "Akku 78 %, 3912 mV, am Kabel");
    assert(text(TraceKind::Battery, 3912 | 255u << 16) == "Akku 3912 mV");
    assert(text(TraceKind::Parent, 0) == "Kein Weg zum Hub");
    const uint32_t par = 0x123456u | (uint32_t)(uint8_t)-71 << 24;
    assert(text(TraceKind::Parent, par) == "Weg zum Hub über 12:34:56, -71 dBm");
    assert(text(TraceKind::Parent, par, "Nr. 5") == "Weg zum Hub über Nr. 5, -71 dBm");
    assert(text(TraceKind::Parent, par, "") == "Weg direkt zum Hub, -71 dBm");
    assert(text(TraceKind::Radio, 3 | 2u << 8 | (uint32_t)(uint8_t)-71 << 16 | 6u << 24) ==
           "Empfang -71 dBm, Kanal 6, 3 verloren, 2 wiederholt");
    assert(text(TraceKind::Radio, 3 | 2u << 8 | (uint32_t)(uint8_t)-71 << 16 | 6u << 24, nullptr,
                false) == "Empfang -71 dBm, 3 verloren");
    assert(text(TraceKind::Radio, 6u << 24) == "Ohne Weg zum Hub, Kanal 6");
    assert(text(TraceKind::Keys, 0x102u | 3u << 28) == "3 Tastendrücke in 3 s: 2 0 1");
    assert(text(TraceKind::Keys, 0x102u | 3u << 28, nullptr, false) == "3 Tastendrücke in 3 s");
    assert(text(TraceKind::Keys, 1u | 1u << 28) == "1 Tastendruck");
    assert(text(TraceKind::Lage, 3) == "Lage: Quer links");
    assert(text(TraceKind::Rest, 3) == "Gerät in der Hand");
    assert(text(TraceKind::Mark, 12) == "Hilfe-Taste gedrückt (Nr. 12)");
    assert(text((TraceKind)20, 5) == "Eintrag 20: 5");
    // Short room: cut, never past the end.
    for (size_t len = 1; len < 60; len++) {
        char b[64];
        memset(b, 'x', sizeof(b));
        for (uint8_t k = 0; k < 11; k++) {
            TraceEntry e{k, 0xFFFFFFFF};
            display::traceText(e, "Nr. 5", true, b, len);
            assert(strlen(b) < len && b[len] == 'x');
        }
    }
    char a[24];
    display::agoText(599, a, sizeof(a));
    assert(strcmp(a, "vor 59 s") == 0);
    display::agoText(36000, a, sizeof(a));
    assert(strcmp(a, "vor 1 h") == 0);
}

}  // namespace

int main() {
    ring();
    recorder();
    secretRound();
    wholeMemory();
    helpMark();
    slots();
    texts();
    printf("trace_test: ok\n");
    return 0;
}
