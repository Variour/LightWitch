// Host test: the battery meter on a device (src/power/PowerReport.h) and
// the power report at the end of FleetStatus and QuizStatus: the mean
// current between two reports, the charge used since the last full charge,
// the count over a deep sleep, and frames from firmware without the report.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -Werror -I src test/host/power_meter_test.cpp -o /tmp/pmt
//   /tmp/pmt
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/fleet/FleetFrames.h"
#include "../../src/fleet/PowerState.h"
#include "../../src/game/GameFrames.h"
#include "../../src/power/PowerReport.h"

using energy::Meter;
using energy::Report;

namespace {

// Feeds `ma` every 2 s (the ADC interval) from `from` for `ms`.
uint32_t run(Meter& m, uint32_t from, uint32_t ms, int16_t ma, bool full = false) {
    uint32_t t = from;
    for (; t < from + ms; t += 2000) m.sample(t, ma, true, full);
    return t;
}

void meanAndSpan() {
    Meter m;
    Report first = m.take(1000, 3900, 10, 0);
    assert(first.seq == 1);
    assert(first.ibatMa == energy::kNoCurrent);  // no sample yet
    assert(first.usedMah == energy::kNoUsed);    // never full since the start
    assert(first.spanS == 0);
    assert(first.vbatMv == 3900 && first.level == 10 && first.mode == 0);

    // 30 s at -150 mA, then the next report.
    uint32_t t = run(m, 1000, 30000, -150);
    Report r = m.take(t, 3880, 10, energy::kModeSession);
    assert(r.seq == 2);
    assert(r.ibatMa == -150);
    assert(r.spanS == 30);
    assert(r.mode == energy::kModeSession);
    assert(r.usedMah == energy::kNoUsed);

    // Mixed samples: the mean over the samples.
    m.sample(t + 2000, -100, true, false);
    m.sample(t + 4000, -200, true, false);
    m.sample(t + 6000, -300, true, false);
    Report r2 = m.take(t + 6000, 3870, 10, 0, 2);
    assert(r2.ibatMa == -200);
    assert(r2.spanS == 6);
    assert(r2.save == 2);

    // seq runs 1-255 and skips 0 (0 = no report).
    for (int i = 0; i < 252; i++) m.take(t + 7000, 0, 0, 0);
    assert(m.take(t + 8000, 0, 0, 0).seq == 1);
}

void usedSinceFull() {
    Meter m;
    assert(!m.known());
    // Full on USB: the count starts at 0.
    m.sample(1000, 0, true, true);
    assert(m.known() && m.usedUah() == 0);
    // One hour at -180 mA on battery: 180 mAh.
    uint32_t t = run(m, 3000, 3600000, -180);
    Report r = m.take(t, 3800, 10, 0);
    assert(r.usedMah >= 179 && r.usedMah <= 181);
    // Charging counts back, not below 0.
    t = run(m, t, 1800000, 500);
    assert(m.usedUah() == 0);
    // A gap over kMaxGapMs counts as kMaxGapMs (missed ADC readings).
    Meter g;
    g.sample(1000, -100, true, true);
    g.sample(2000, -100, true, false);    // 1 s: 27.7 µAh
    g.sample(602000, -100, true, false);  // 10 min gap, counts 10 s: 277 µAh
    assert(g.usedUah() >= 300 && g.usedUah() <= 310);
    // An aborted conversion breaks the chain: no charge for the time between.
    Meter a;
    a.sample(1000, -100, true, true);
    a.sample(3000, 0, false, false);
    a.sample(5000, -100, true, false);
    assert(a.usedUah() == 0);
    a.sample(7000, -100, true, false);
    assert(a.usedUah() >= 55 && a.usedUah() <= 56);
}

void keepOverSleep() {
    Meter m;
    m.sample(1000, 0, true, true);
    run(m, 3000, 600000, -200);
    m.take(700000, 3900, 10, 0);
    Meter::Saved s;
    m.save(s);
    Meter back;
    assert(back.restore(s));
    assert(back.known() && back.usedUah() == m.usedUah());
    assert(back.take(1000, 0, 0, 0).seq == 2);

    // Memory that holds no count (cold start: RTC memory is random).
    Meter::Saved junk;
    memset(&junk, 0xA5, sizeof(junk));
    Meter c;
    assert(!c.restore(junk));
    assert(!c.known() && c.usedUah() == 0);
    Meter::Saved bent = s;
    bent.usedUah += 1;
    assert(!c.restore(bent));
}

void framesWithAndWithout() {
    // FleetStatus: older firmware sends 20 bytes, read with a zero report.
    fleet::FleetStatusMsg st{};
    st.type = fleet::kMsgFleetStatus;
    st.proto = fleet::kProto;
    st.battery = 77;
    st.power.seq = 9;
    st.power.ibatMa = -160;
    st.power.usedMah = 420;
    st.power.mode = energy::kModeSession;
    st.power.save = 1;
    uint8_t raw[sizeof(st) + 3] = {};
    memcpy(raw, &st, sizeof(st));

    fleet::FleetStatusMsg back{};
    assert(fleet::decodeFleetFrame(raw, fleet::kStatusLenNoPower, fleet::kMsgFleetStatus, back));
    assert(back.battery == 77 && back.power.seq == 0 && back.power.ibatMa == 0);
    assert(!fleet::fleetFrameLenOk(raw, fleet::kStatusLenNoPower - 1));
    assert(fleet::decodeFleetFrame(raw, sizeof(st), fleet::kMsgFleetStatus, back));
    assert(back.power.seq == 9 && back.power.ibatMa == -160 && back.power.usedMah == 420);
    assert(back.power.mode == energy::kModeSession && back.power.save == 1);
    // Longer frames of later versions: the known part.
    assert(fleet::decodeFleetFrame(raw, sizeof(raw), fleet::kMsgFleetStatus, back));
    assert(back.power.seq == 9);

    // QuizStatus: the same without the report (47 bytes).
    game::QuizStatusMsg qs{};
    qs.h.type = game::kMsgQuizStatus;
    qs.h.proto = game::kProto;
    qs.battery = 55;
    qs.power.seq = 3;
    qs.power.ibatMa = -170;
    qs.power.level = 10;
    uint8_t q[sizeof(qs) + 4] = {};
    memcpy(q, &qs, sizeof(qs));
    game::QuizStatusMsg qb{};
    assert(game::quizFrameLenOk(q, game::kStatusLenNoPower));
    assert(!game::quizFrameLenOk(q, game::kStatusLenNoPower - 1));
    assert(game::decodeFrame(q, game::kStatusLenNoPower, game::kMsgQuizStatus, qb));
    assert(qb.battery == 55 && qb.power.seq == 0 && qb.power.level == 0);
    assert(game::decodeFrame(q, sizeof(qs), game::kMsgQuizStatus, qb));
    assert(qb.power.seq == 3 && qb.power.ibatMa == -170 && qb.power.level == 10);
    assert(game::decodeFrame(q, sizeof(q), game::kMsgQuizStatus, qb));
    assert(qb.power.seq == 3);
    // A cut report (part of it): what arrived, the rest zero.
    assert(game::decodeFrame(q, game::kStatusLenNoPower + 3, game::kMsgQuizStatus, qb));
    assert(qb.power.seq == 3 && qb.power.ibatMa == -170 && qb.power.level == 0);
}

// Power saving dims after kSaveDimMs instead of kDimMs.
void dimSooner() {
    fleet::Dimmer d;
    d.begin(1000);
    assert(!d.tick(false, 1000 + fleet::kSaveDimMs - 1, fleet::kSaveDimMs));
    assert(d.tick(false, 1000 + fleet::kSaveDimMs, fleet::kSaveDimMs) && d.dimmed());
    // Back to the normal time: not dimmed until kDimMs.
    assert(d.tick(false, 1000 + fleet::kSaveDimMs, fleet::kDimMs) && !d.dimmed());
    // An open round holds the light.
    assert(!d.tick(true, 1000 + 10 * fleet::kSaveDimMs, fleet::kSaveDimMs) && !d.dimmed());
    static_assert(fleet::kSaveDimMs < fleet::kDimMs, "saving dims sooner");
    static_assert(fleet::kSaveLevel > fleet::kDimLevel, "saving stays above the dimmed level");
}

// On USB without a host: charging mode, but an invite or a session makes
// the device active, so it can join and play while it charges.
void chargingTakesInvites() {
    fleet::PowerState ps;
    ps.begin(1000);
    fleet::PowerState::Inputs in;
    in.managed = true;
    in.usb = true;
    in.battery = 60;
    ps.tick(in, 1000);
    assert(ps.state() == fleet::State::Charging);
    in.invite = true;
    ps.tick(in, 2000);
    assert(ps.state() == fleet::State::Active);
    in.invite = false;
    in.session = true;
    ps.tick(in, 3000);
    assert(ps.state() == fleet::State::Active);
    in.session = false;
    ps.tick(in, 4000);
    assert(ps.state() == fleet::State::Charging);
}

}  // namespace

int main() {
    meanAndSpan();
    usedSinceFull();
    keepOverSleep();
    framesWithAndWithout();
    dimSooner();
    chargingTakesInvites();
    printf("power_meter_test: ok\n");
    return 0;
}
