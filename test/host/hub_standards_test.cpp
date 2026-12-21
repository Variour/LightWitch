// Host test of the standards of Alle Geräte (src/display/HubStandards.h):
// a standard counts as got by the devices in reach, latecomers get it once,
// a value for one device holds until the next standard, Ladeziel nach
// Einsatzzeit picks 80 % or voll per device, Vibration goes only to devices
// with the motor's driver, a restart keeps all, and what a hub stored
// before Vibration is taken over.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "display/HubStandards.h"

using display::HubStandards;

namespace {

HubStandards::Rec gRecs[HubStandards::kMaxDevs];
uint32_t gRun[HubStandards::kMaxDevs * HubStandards::kRun];

struct Mac {
    uint8_t b[6];
};
Mac mac(uint8_t i) { return Mac{{0x14, 0xc1, 0x9f, 0, 0, i}}; }

HubStandards::Dev dev(const Mac& m) {
    HubStandards::Dev d{};
    d.mac = m.b;
    d.reach = true;
    d.reported = true;
    d.piezo = true;
    d.volume = 6;
    d.bright = 10;
    d.battery = true;
    d.chargeTarget = 1;
    d.fullStoreMin = 400;
    return d;
}

uint8_t due(HubStandards& s, const HubStandards::Dev* d, uint8_t n, uint32_t now,
            HubStandards::Send* out) {
    return s.due(d, n, now, out, 4);
}

void latecomerGetsItOnce() {
    HubStandards s;
    s.begin(gRecs, gRun);
    Mac a = mac(1), b = mac(2);
    HubStandards::Dev d[2] = {dev(a), dev(b)};
    d[1].reach = false;  // b is out of reach
    assert(s.setAll(HubStandards::kVolume, 2, d, 2));
    d[0].volume = 2;  // a took the broadcast
    HubStandards::Send out[4];
    assert(due(s, d, 2, 1000, out) == 0);
    // b comes: it gets the standard, aimed at it.
    d[1].reach = true;
    assert(due(s, d, 2, 2000, out) == 1);
    assert(out[0].kind == HubStandards::kVolume && out[0].arg == 2 && out[0].count == 1);
    assert(memcmp(out[0].macs[0], b.b, 6) == 0);
    // Not again at once; it reports the value: got, nothing more.
    assert(due(s, d, 2, 3000, out) == 0);
    d[1].volume = 2;
    assert(due(s, d, 2, 20000, out) == 0);
    // Turned up at the device afterwards: the hub leaves it.
    d[1].volume = 7;
    assert(due(s, d, 2, 60000, out) == 0);
}

void retriesThenGivesUp() {
    HubStandards s;
    s.begin(gRecs, gRun);
    Mac a = mac(3);
    HubStandards::Dev d = dev(a);
    d.reach = false;
    s.setAll(HubStandards::kBright, 4, &d, 1);
    d.reach = true;
    HubStandards::Send out[4];
    uint8_t sent = 0;
    for (uint32_t t = 1000; t < 200000; t += 1000)
        if (due(s, &d, 1, t, out)) {
            assert(out[0].kind == HubStandards::kBright && out[0].arg == 38);
            sent++;
        }
    assert(sent == HubStandards::kTries);
}

void oldFirmwareOnce() {
    HubStandards s;
    s.begin(gRecs, gRun);
    Mac a = mac(4);
    HubStandards::Dev d = dev(a);
    d.reported = false;
    d.piezo = false;
    d.reach = false;
    s.setAll(HubStandards::kVolume, 3, &d, 1);
    d.reach = true;
    HubStandards::Send out[4];
    assert(due(s, &d, 1, 1000, out) == 1);
    assert(due(s, &d, 1, 100000, out) == 0);
}

void noPiezoNoVolume() {
    HubStandards s;
    s.begin(gRecs, gRun);
    Mac a = mac(5);
    HubStandards::Dev d = dev(a);
    d.piezo = false;
    d.reach = false;
    s.setAll(HubStandards::kVolume, 3, &d, 1);
    d.reach = true;
    HubStandards::Send out[4];
    assert(due(s, &d, 1, 1000, out) == 0);
}

void ownValueUntilNextStandard() {
    HubStandards s;
    s.begin(gRecs, gRun);
    Mac a = mac(6), b = mac(7);
    HubStandards::Dev d[2] = {dev(a), dev(b)};
    d[1].reach = false;
    s.setAll(HubStandards::kVolume, 2, d, 2);
    // b gets its own value before the hub serves it: kept.
    assert(s.setOne(b.b, HubStandards::kVolume, 10));
    assert(s.own(b.b, HubStandards::kVolume));
    d[1].reach = true;
    d[1].volume = 10;
    HubStandards::Send out[4];
    assert(due(s, d, 2, 1000, out) == 0);
    // A new standard overwrites it; out of reach it gets it later.
    d[1].reach = false;
    s.setAll(HubStandards::kVolume, 4, d, 2);
    assert(!s.own(b.b, HubStandards::kVolume));
    d[1].reach = true;
    assert(due(s, d, 2, 2000, out) == 1 && out[0].arg == 4 && out[0].count == 1);
}

void reachRules() {
    HubStandards s;
    s.begin(gRecs, gRun);
    Mac a = mac(8);
    HubStandards::Dev d = dev(a);
    d.reach = false;
    s.setAll(HubStandards::kBright, 3, &d, 1);
    s.setAll(HubStandards::kCharge, 0, &d, 1);
    d.reach = true;
    d.parked = true;
    d.session = true;
    HubStandards::Send out[4];
    assert(due(s, &d, 1, 1000, out) == 0);  // parked: neither
    d.parked = false;
    // In a session: brightness yes, the charge target after it.
    assert(due(s, &d, 1, 2000, out) == 1 && out[0].kind == HubStandards::kBright);
    d.bright = 20;  // took it
    d.session = false;
    assert(due(s, &d, 1, 3000, out) == 1 && out[0].kind == HubStandards::kCharge &&
           out[0].arg == 0);
}

void chargeByEventTime() {
    assert(HubStandards::autoTarget(0, 400) == HubStandards::kChargeFull);
    assert(HubStandards::autoTarget(300, 0) == HubStandards::kChargeFull);
    assert(HubStandards::autoTarget(300, 360) == HubStandards::kChargeStore);  // 20 % reserve
    assert(HubStandards::autoTarget(300, 359) == HubStandards::kChargeFull);

    HubStandards s;
    s.begin(gRecs, gRun);
    Mac a = mac(9), b = mac(10), c = mac(11);
    HubStandards::Dev d[3] = {dev(a), dev(b), dev(c)};
    d[0].fullStoreMin = 600;  // big cells: 80 % will do
    d[1].fullStoreMin = 200;  // small ones: full
    d[1].chargeTarget = 0;
    d[2].fullStoreMin = 600;
    s.setNeed(300);
    s.setOne(c.b, HubStandards::kCharge, 1);  // c keeps voll
    assert(s.setAll(HubStandards::kCharge, HubStandards::kChargeAuto, d, 3));
    // A standard clears the own value; c gets its target too.
    HubStandards::Send out[4];
    uint8_t n = due(s, d, 3, 1000, out);
    assert(n == 2);
    for (uint8_t i = 0; i < n; i++) {
        if (out[i].arg == 0) {
            assert(out[i].count == 2);
        } else {
            assert(out[i].arg == 1 && out[i].count == 1 && memcmp(out[i].macs[0], b.b, 6) == 0);
        }
    }
    // Not again within the gap; then the targets hold.
    assert(due(s, d, 3, 2000, out) == 0);
    d[0].chargeTarget = 0;
    d[1].chargeTarget = 1;
    d[2].chargeTarget = 0;
    assert(due(s, d, 3, 100000, out) == 0);
    // One device set by hand keeps it.
    s.setOne(a.b, HubStandards::kCharge, 1);
    d[0].chargeTarget = 1;
    assert(due(s, d, 3, 200000, out) == 0);
    // In a session nothing changes.
    d[1].session = true;
    d[1].chargeTarget = 0;
    assert(due(s, d, 3, 300000, out) == 0);
}

void vibrationToDevicesWithDriver() {
    HubStandards s;
    s.begin(gRecs, gRun);
    // From the factory: Mittel, not set.
    assert(s.value(HubStandards::kVibe) == 2 && !s.isSet(HubStandards::kVibe));
    assert(!HubStandards::valid(HubStandards::kVibe, 4));
    Mac a = mac(20), b = mac(21), c = mac(22), e = mac(23);
    HubStandards::Dev d[4] = {dev(a), dev(b), dev(c), dev(e)};
    d[0].vibe = true;  // a: with the driver, Mittel
    d[0].vibeLevel = 2;
    d[1].vibe = true;  // b: with the driver, out of reach
    d[1].vibeLevel = 2;
    d[1].reach = false;
    d[2].reported = false;  // c: older firmware, knows no vibration
    d[2].piezo = false;
    // e: reports, without the driver (rev 1)
    assert(!s.setAll(HubStandards::kVibe, 4, d, 4));
    assert(s.setAll(HubStandards::kVibe, 3, d, 4));
    assert(s.value(HubStandards::kVibe) == 3 && s.isSet(HubStandards::kVibe));
    d[0].vibeLevel = 3;  // a took the broadcast
    HubStandards::Send out[4];
    assert(due(s, d, 4, 1000, out) == 0);
    // b comes: it gets Stark, aimed at it, with the level as argument.
    d[1].reach = true;
    assert(due(s, d, 4, 2000, out) == 1);
    assert(out[0].kind == HubStandards::kVibe && out[0].arg == 3 && out[0].count == 1);
    assert(memcmp(out[0].macs[0], b.b, 6) == 0);
    d[1].vibeLevel = 3;
    assert(due(s, d, 4, 30000, out) == 0);
    // In a session and parked it still reaches the devices (like volume).
    assert(HubStandards::reaches(HubStandards::kVibe, d[0]));
    d[0].session = true;
    d[0].parked = true;
    assert(HubStandards::reaches(HubStandards::kVibe, d[0]));
    assert(!HubStandards::reaches(HubStandards::kVibe, d[2]));
    assert(!HubStandards::reaches(HubStandards::kVibe, d[3]));
    // One device Aus: kept until the next standard.
    assert(s.setOne(a.b, HubStandards::kVibe, 0) && s.own(a.b, HubStandards::kVibe));
    d[0].vibeLevel = 0;
    assert(due(s, d, 4, 60000, out) == 0);
    assert(s.setAll(HubStandards::kVibe, 1, d, 4));
    assert(!s.own(a.b, HubStandards::kVibe));
}

void restartKeepsAll() {
    HubStandards s;
    s.begin(gRecs, gRun);
    Mac a = mac(12);
    HubStandards::Dev d = dev(a);
    s.setAll(HubStandards::kVolume, 5, &d, 1);
    s.setAll(HubStandards::kVibe, 1, &d, 1);
    s.setNeed(240);
    assert(s.takeStdDirty() && s.takeRecsDirty());
    HubStandards::Saved saved = s.saved();
    static HubStandards::Rec recs[HubStandards::kMaxDevs];
    uint8_t n = s.recCount();
    memcpy(recs, s.recs(), sizeof(HubStandards::Rec) * n);

    static HubStandards::Rec recs2[HubStandards::kMaxDevs];
    static uint32_t run2[HubStandards::kMaxDevs * HubStandards::kRun];
    HubStandards t;
    t.begin(recs2, run2);
    t.load(&saved, recs, n);
    assert(t.value(HubStandards::kVolume) == 5 && t.isSet(HubStandards::kVolume));
    assert(t.value(HubStandards::kVibe) == 1 && t.isSet(HubStandards::kVibe));
    assert(!t.isSet(HubStandards::kBright) && t.needMin() == 240);
    d.volume = 9;  // changed at the device: the hub served it before
    HubStandards::Send out[4];
    assert(t.due(&d, 1, 1000, out, 4) == 0);
}

// What a hub stored before Vibration (three kinds): values, generations,
// Einsatzzeit and the records come over, Vibration starts unset with
// Mittel, and both are marked to be stored in the new layout.
void takeOverBeforeVibration() {
    HubStandards::SavedV1 o{};
    o.magic = HubStandards::kMagicV1;
    o.value[HubStandards::kVolume] = 4;
    o.value[HubStandards::kBright] = 3;
    o.value[HubStandards::kCharge] = HubStandards::kChargeFull;
    o.gen[HubStandards::kVolume] = 5;
    o.gen[HubStandards::kCharge] = 2;
    o.needMin = 120;
    Mac a = mac(40), b = mac(41);
    HubStandards::RecV1 r[2] = {};
    memcpy(r[0].mac, a.b, 6);
    r[0].got[HubStandards::kVolume] = 5;
    r[0].got[HubStandards::kCharge] = 2;
    memcpy(r[1].mac, b.b, 6);
    r[1].got[HubStandards::kVolume] = 5;
    r[1].own = 1u << HubStandards::kVolume;

    HubStandards s;
    s.begin(gRecs, gRun);
    s.loadV1(&o, sizeof(o), r, sizeof(r));
    assert(s.value(HubStandards::kVolume) == 4 && s.isSet(HubStandards::kVolume));
    assert(s.value(HubStandards::kBright) == 3 && !s.isSet(HubStandards::kBright));
    assert(s.value(HubStandards::kCharge) == HubStandards::kChargeFull);
    assert(s.isSet(HubStandards::kCharge) && s.needMin() == 120);
    assert(s.value(HubStandards::kVibe) == 2 && !s.isSet(HubStandards::kVibe));
    assert(s.recCount() == 2);
    assert(!s.own(a.b, HubStandards::kVolume) && s.own(b.b, HubStandards::kVolume));
    assert(s.takeStdDirty() && s.takeRecsDirty());
    // The records hold: a got the volume before, so changed at the device
    // it stays as it is.
    HubStandards::Dev d = dev(a);
    d.volume = 9;
    HubStandards::Send out[4];
    assert(due(s, &d, 1, 1000, out) == 0);
    // A new standard serves both again.
    HubStandards::Dev two[2] = {dev(a), dev(b)};
    two[0].reach = two[1].reach = false;
    assert(s.setAll(HubStandards::kVolume, 7, two, 2));
    two[0].reach = two[1].reach = true;
    assert(due(s, two, 2, 2000, out) == 1 && out[0].count == 2 && out[0].arg == 7);

    // Another magic or length: nothing taken, nothing to store.
    HubStandards t;
    t.begin(gRecs, gRun);
    o.magic = 0x50;
    t.loadV1(&o, sizeof(o), nullptr, 0);
    assert(!t.isSet(HubStandards::kVolume) &&
           t.value(HubStandards::kVolume) == sound::kVolumeDefault);
    assert(!t.takeStdDirty() && !t.takeRecsDirty());
    o.magic = HubStandards::kMagicV1;
    t.loadV1(&o, sizeof(o) - 1, r, sizeof(r) - 1);
    assert(!t.isSet(HubStandards::kVolume) && t.recCount() == 0);
    assert(!t.takeStdDirty() && !t.takeRecsDirty());
}

void manyDevices() {
    HubStandards s;
    s.begin(gRecs, gRun);
    static HubStandards::Dev d[70];
    static Mac m[70];
    for (uint8_t i = 0; i < 70; i++) {
        m[i] = mac((uint8_t)(100 + i));
        d[i] = dev(m[i]);
        d[i].reach = false;
    }
    s.setAll(HubStandards::kVolume, 1, d, 70);
    for (uint8_t i = 0; i < 70; i++) d[i].reach = true;
    HubStandards::Send out[4];
    // 64 records: the first batch holds kMaxTargets, the rest follow.
    uint8_t n = s.due(d, 70, 1000, out, 4);
    uint16_t total = 0;
    for (uint8_t i = 0; i < n; i++) total += out[i].count;
    assert(total == 70);
    assert(s.recCount() == HubStandards::kMaxDevs);
}

}  // namespace

int main() {
    latecomerGetsItOnce();
    retriesThenGivesUp();
    oldFirmwareOnce();
    noPiezoNoVolume();
    ownValueUntilNextStandard();
    reachRules();
    chargeByEventTime();
    vibrationToDevicesWithDriver();
    restartKeepsAll();
    takeOverBeforeVibration();
    manyDevices();
    printf("hub_standards_test: ok\n");
    return 0;
}
