// Host test: the hub's battery view (src/display/HubEnergy.h): reports
// counted once, the mean discharge current on battery only, the capacity
// learned from the charge used, the runtime left, the runtime of a full
// charge per charge target, LÄDT or VOLL on the cable, and the minute's
// sums for the technical log;
// the planning on the device list (src/display/HubPlan.h): "!" against the
// need and for a weak cell, the weakest devices to bring for charging.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -Werror -I src test/host/hub_energy_test.cpp -o /tmp/het
//   /tmp/het
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/display/HubEnergy.h"
#include "../../src/display/HubPlan.h"

using display::HubEnergy;
using energy::Report;

namespace {

const uint8_t kA[6] = {0x24, 0x0A, 0xC4, 0, 0, 1};
const uint8_t kB[6] = {0x24, 0x0A, 0xC4, 0, 0, 2};

Report rep(uint8_t seq, int16_t ma, uint16_t span, uint8_t mode, uint16_t used = energy::kNoUsed) {
    Report r{};
    r.seq = seq;
    r.ibatMa = ma;
    r.spanS = span;
    r.usedMah = used;
    r.vbatMv = 3900;
    r.level = 10;
    r.mode = mode;
    return r;
}

void dedupeAndDrain() {
    HubEnergy e;
    assert(e.allocate());
    assert(e.runtimeMin(kA, 80) == 0);  // nothing heard
    // A report without a seq is no report.
    e.feed(kA, rep(0, -150, 30, 0), 80, 1000);
    assert(!e.find(kA));

    e.feed(kA, rep(1, -150, 30, 0), 80, 1000);
    assert(e.drainMa(kA) == 150);
    // The same report again (a relay's copy, FleetStatus and QuizStatus): once.
    e.feed(kA, rep(1, -150, 30, 0), 80, 1100);
    HubEnergy::Minute m = e.takeMinute(kA);
    assert(m.hasCurrent && m.meanMa == -150 && m.spanS == 30 && m.reports == 1);
    // Taken: the next minute starts empty.
    m = e.takeMinute(kA);
    assert(!m.hasCurrent && m.reports == 0);

    // The running mean moves toward new readings, weighted by span.
    e.feed(kA, rep(2, -250, 600, 0), 80, 2000);
    uint16_t d = e.drainMa(kA);
    assert(d > 150 && d < 250);
    assert(d == 200);  // 600 s of 600 s window: halfway

    // On USB or charging: no drain (the charger feeds the device).
    e.feed(kA, rep(3, -400, 30, energy::kModeUsb), 80, 3000);
    e.feed(kA, rep(4, 300, 30, energy::kModeUsb), 80, 3100);
    assert(e.drainMa(kA) == 200);
    assert(e.runtimeMin(kA, 80) == 0);
    // The minute still logs what the device did.
    m = e.takeMinute(kA);
    assert(m.reports == 3 && m.spanS == 660);

    // A device list still holding a report from before the last one (the
    // FleetStatus from before a session, after its QuizStatus reports).
    e.feed(kA, rep(9, -900, 30, 0), 80, 3050);
    assert(e.find(kA)->last.seq == 4 && e.drainMa(kA) == 200);
    e.takeMinute(kA);

    // Unknown current: no sums.
    e.feed(kB, rep(1, energy::kNoCurrent, 30, 0), 50, 4000);
    m = e.takeMinute(kB);
    assert(!m.hasCurrent && m.reports == 0);
    assert(e.drainMa(kB) == 0);
}

void runtime() {
    HubEnergy e;
    assert(e.allocate());
    // 4500 mAh default capacity, 50 %, 150 mA: 2250 mAh / 150 mA = 15 h.
    e.feed(kA, rep(1, -150, 30, energy::kModeSession), 50, 1000);
    assert(e.runtimeMin(kA, 50) == 900);
    // On USB: no runtime.
    e.feed(kA, rep(2, -150, 30, energy::kModeUsb), 50, 2000);
    assert(e.runtimeMin(kA, 50) == 0);
    e.feed(kA, rep(3, -150, 30, 0), 50, 3000);
    assert(e.runtimeMin(kA, 50) == 900);
    // No battery reading.
    assert(e.runtimeMin(kA, 0xFF) == 0);
    // Too little drain to tell (asleep).
    HubEnergy s;
    assert(s.allocate());
    s.feed(kB, rep(1, -2, 30, 0), 50, 1000);
    assert(s.runtimeMin(kB, 50) == 0);
}

void learnCapacity() {
    HubEnergy e;
    assert(e.allocate());
    // Full to the event target (100 %), 1500 mAh used, battery reads 60 %:
    // 1500 / 0.40 = 3750 mAh.
    uint8_t ev = energy::kModeEvent;
    e.feed(kA, rep(1, -200, 30, ev, 1500), 60, 1000);
    assert(e.find(kA)->capMah == 3750);
    // Remaining: learned 3750 - 1500 used = 2250, 60 % of 3750 = 2250.
    assert(HubEnergy::remainingMah(*e.find(kA), 60) == 2250);
    // The count limits a battery reading that reads too high.
    assert(HubEnergy::remainingMah(*e.find(kA), 80) == 2250);
    // Later estimates move the capacity slowly (7/8 old, 1/8 new).
    e.feed(kA, rep(2, -200, 30, ev, 2000), 40, 2000);  // 2000 / 0.6 = 3333
    assert(e.find(kA)->capMah == (3750 * 7 + 3333) / 8);

    // Full to the store target: the count starts at 80 %.
    HubEnergy s;
    assert(s.allocate());
    s.feed(kB, rep(1, -200, 30, 0, 1200), 50, 1000);  // 1200 / 0.30 = 4000
    assert(s.find(kB)->capMah == 4000);
    // 4000 * 80 % - 1200 = 2000 = 50 % of 4000.
    assert(HubEnergy::remainingMah(*s.find(kB), 50) == 2000);

    // Not yet: too little used, too small a drop, on USB, count unknown.
    HubEnergy n;
    assert(n.allocate());
    n.feed(kA, rep(1, -200, 30, ev, 200), 90, 1000);
    n.feed(kA, rep(2, -200, 30, ev, 400), 90, 2000);
    n.feed(kA, rep(3, -200, 30, ev | energy::kModeUsb, 900), 60, 3000);
    n.feed(kA, rep(4, -200, 30, ev), 50, 4000);
    n.feed(kB, rep(1, -200, 30, 0, 800), 70, 5000);  // store: 80 - 70 < 15
    assert(n.find(kA)->capMah == 0 && n.find(kB)->capMah == 0);
    // Absurd estimates are dropped.
    n.feed(kA, rep(5, -200, 30, ev, 300), 1, 6000);  // 303 mAh
    assert(n.find(kA)->capMah == 0);
}

void fullCharge() {
    HubEnergy e;
    assert(e.allocate());
    // Nothing known: 4500 mAh at 170 mA. Event 4500/170 h = 1588 min,
    // store 80 % of it.
    assert(e.fullRuntimeMin(kA, 1, 0) == 4500u * 60u / 170u);
    assert(e.fullRuntimeMin(kA, 0, 0) == 3600u * 60u / 170u);
    // The fleet's session drain stands in for a device without its own.
    assert(e.fullRuntimeMin(kA, 1, 150) == 4500u * 60u / 150u);
    // Its own session drain wins; drain outside a session does not count.
    e.feed(kA, rep(1, -60, 600, 0), 70, 1000);
    assert(e.fleetSessionMa() == 0);
    assert(e.fullRuntimeMin(kA, 1, 150) == 4500u * 60u / 150u);
    e.feed(kA, rep(2, -180, 600, energy::kModeSession), 70, 2000);
    assert(e.fleetSessionMa() == 180);
    assert(e.fullRuntimeMin(kA, 1, 150) == 4500u * 60u / 180u);
    // The fleet mean over the devices that reported one.
    e.feed(kB, rep(1, -140, 600, energy::kModeSession), 70, 3000);
    assert(e.fleetSessionMa() == 160);
}

// LÄDT or VOLL outside a session: the report sent on plugging in still
// averages the time on battery, so the charger's own state says until a
// report covers cable time only (owner, 2026-12-20: not VOLL at 3 %).
void cableCharging() {
    HubEnergy e;
    assert(e.allocate());
    const uint8_t usb = energy::kModeUsb;
    // On battery, then plugged in: the mean still discharges.
    e.feed(kA, rep(1, -150, 30, 0), 3, 1000);
    e.feed(kA, rep(2, -120, 2, usb), 3, 2000);
    const HubEnergy::Entry* a = e.find(kA);
    assert(a && !a->cableSpan);
    assert(HubEnergy::cableCharging(*a, true));
    assert(!HubEnergy::cableCharging(*a, false));
    // The next report on the cable: its mean says.
    e.feed(kA, rep(3, 900, 30, usb), 5, 32000);
    assert(a->cableSpan);
    assert(HubEnergy::cableCharging(*a, false));
    // Full: the charger stopped, the mean is below 20 mA.
    e.feed(kA, rep(4, 5, 30, usb), 100, 62000);
    assert(!HubEnergy::cableCharging(*a, true));
    // A mean without a reading leaves it to the charger.
    e.feed(kA, rep(5, energy::kNoCurrent, 30, usb), 100, 92000);
    assert(!HubEnergy::cableCharging(*a, false));
    assert(HubEnergy::cableCharging(*a, true));
    // Unplugged: the next plug-in starts over.
    e.feed(kA, rep(6, -150, 30, 0), 99, 122000);
    e.feed(kA, rep(7, -150, 1, usb), 99, 123000);
    assert(!a->cableSpan);
    // The first report heard from a device on the cable: the charger says.
    e.feed(kB, rep(9, 3, 30, usb), 100, 5000);
    const HubEnergy::Entry* b = e.find(kB);
    assert(b && !b->cableSpan && !HubEnergy::cableCharging(*b, false));
}

void latency() {
    HubEnergy e;
    assert(e.allocate());
    e.latency(kA, 40);
    e.latency(kA, 60);
    e.latency(kA, 110);
    HubEnergy::Minute m = e.takeMinute(kA);
    assert(m.latCount == 3 && m.latMeanMs == 70 && m.latMaxMs == 110);
    m = e.takeMinute(kA);
    assert(m.latCount == 0 && m.latMaxMs == 0);
}

void fullTable() {
    HubEnergy e;
    assert(e.allocate());
    uint8_t mac[6] = {1, 2, 3, 4, 5, 0};
    for (uint8_t i = 0; i < HubEnergy::kMax; i++) {
        mac[5] = i;
        e.feed(mac, rep(1, -100, 30, 0), 50, 1000u + i);
    }
    // One more: the entry heard from longest ago (i = 0) goes.
    uint8_t extra[6] = {9, 9, 9, 9, 9, 9};
    e.feed(extra, rep(1, -100, 30, 0), 50, 9000);
    mac[5] = 0;
    assert(!e.find(mac) && e.find(extra));
    mac[5] = 1;
    assert(e.find(mac));
}

using display::HubDev;
using display::HubView;

HubDev& dev(HubView& v, uint8_t id, HubDev::State st, uint16_t runtime, uint8_t battery) {
    HubDev& h = v.dev[v.devCount++];
    memset(&h, 0, sizeof(h));
    h.mac[5] = id;
    h.state = st;
    h.runtimeMin = runtime;
    h.battery = battery;
    return h;
}

void planning() {
    HubView v;
    v.devCount = 0;
    dev(v, 0, HubDev::State::Nearby, 300, 80).capMah = 4400;
    dev(v, 1, HubDev::State::Nearby, 90, 30).capMah = 4500;
    dev(v, 2, HubDev::State::Nearby, 200, 70).capMah = 3000;  // weak cell
    dev(v, 3, HubDev::State::Nearby, 60, 20).teacher = true;  // not planned
    dev(v, 4, HubDev::State::Nearby, 0, 10).usb = true;       // charging
    dev(v, 5, HubDev::State::Nearby, 0, 25);                  // no runtime yet
    dev(v, 6, HubDev::State::Gone, 10, 5);
    dev(v, 7, HubDev::State::Nearby, 0, 0xFF).capMah = 4300;  // nothing known

    // No need set: only the weak cell (3000 < 75 % of the median 4400).
    display::markWarnings(v, 0);
    assert(v.shortCount == 0);
    assert(v.dev[2].warn == HubDev::kWarnWeakCell);
    for (uint8_t i : {0, 1, 3, 4, 5, 6, 7}) assert(v.dev[i].warn == 0);

    // Two hours to go: device 1 (90 min) and device 2 (200 min, no) ...
    for (uint8_t i = 0; i < v.devCount; i++) v.dev[i].warn = 0;
    display::markWarnings(v, 120);
    assert(v.shortCount == 1);
    assert(v.dev[1].warn == HubDev::kWarnNeed);
    assert(v.dev[3].warn == 0);  // teacher
    assert(v.dev[6].warn == 0);  // gone
    // ... in a session only its members count.
    for (uint8_t i = 0; i < v.devCount; i++) v.dev[i].warn = 0;
    v.session = true;
    v.dev[0].inSession = true;
    display::markWarnings(v, 120);
    assert(v.shortCount == 0 && v.dev[1].warn == 0);
    v.session = false;

    // Fewer than three capacities: no weak cell.
    HubView w;
    w.devCount = 0;
    dev(w, 0, HubDev::State::Nearby, 300, 80).capMah = 4400;
    dev(w, 1, HubDev::State::Nearby, 300, 80).capMah = 2000;
    display::markWarnings(w, 0);
    assert(w.dev[1].warn == 0);

    // The weakest to bring for charging: device 5 ranks by its battery
    // (25 % of 4500 mAh at 170 mA = 397 min); no teacher, none on USB.
    uint8_t pick[HubView::kMaxDevs];
    uint8_t n = display::weakestDevs(v, 3, pick);
    assert(n == 3);
    assert(pick[0] == 1 && pick[1] == 2 && pick[2] == 0);
    n = display::weakestDevs(v, 5, pick);
    assert(n == 4);
    assert(pick[0] == 1 && pick[1] == 2 && pick[2] == 0 && pick[3] == 5);
    assert(display::weakestDevs(v, 0, pick) == 0);
    n = display::weakestDevs(v, 1, pick);
    assert(n == 1 && pick[0] == 1);

    // Power saving: 120 min at 167 mA; level 1 takes 16 mA, level 2 46 mA.
    assert(display::savedRuntimeMin(120, 167, 0, 1) == 120u * 167u / 151u);
    assert(display::savedRuntimeMin(120, 167, 0, 2) == 120u * 167u / 121u);
    // Already at level 1: level 2 adds the difference, level 1 nothing.
    assert(display::savedRuntimeMin(120, 151, 1, 2) == 120u * 151u / 121u);
    assert(display::savedRuntimeMin(120, 151, 1, 1) == 120);
    // A small drain: at most three times the runtime.
    assert(display::savedRuntimeMin(600, 30, 0, 2) == 1800);
    assert(display::savedRuntimeMin(0, 167, 0, 1) == 0);
    assert(display::savedRuntimeMin(120, 0, 0, 1) == 0);

    // The level the hub offers: gentle when it reaches the need, else strong.
    HubDev s;
    memset(&s, 0, sizeof(s));
    assert(display::saveOffer(s, 120) == 0);  // no "!"
    s.warn = HubDev::kWarnNeed;
    s.saveMin[0] = 130;
    s.saveMin[1] = 160;
    assert(display::saveOffer(s, 120) == 1);
    assert(display::saveOffer(s, 150) == 2);
    assert(display::saveOffer(s, 200) == 2);  // strong is the most there is
    s.warn = HubDev::kWarnWeakCell;
    assert(display::saveOffer(s, 0) == 1);  // weak cell, no need set
    s.save = 1;
    assert(display::saveOffer(s, 0) == 2);
    s.save = 2;
    assert(display::saveOffer(s, 0) == 0);
    s.save = 0;
    s.saveMin[0] = 0;
    assert(display::saveOffer(s, 120) == 1);  // no estimate yet: gentle first
    // markWarnings sets it: device 1 is out of the session, device 2 has a weak cell.
    assert(v.dev[1].saveOffer == 0);
    assert(v.dev[2].saveOffer == 1);
}

}  // namespace

int main() {
    dedupeAndDrain();
    runtime();
    learnCapacity();
    fullCharge();
    cableCharging();
    latency();
    fullTable();
    planning();
    printf("hub_energy_test: ok\n");
    return 0;
}
