// Host test for the hub's SD card with two parts (src/storage/CardLayout.h):
// the partition table, the sectors a computer gets over USB, and which part a
// file belongs to.
#include <assert.h>
#include <stdio.h>

#include "../../src/storage/CardLayout.h"
#include "fake_card.h"

using namespace cardlayout;

namespace {

constexpr uint32_t kCard = 30000000;  // sectors, about 15 GB

struct Mbr {
    uint8_t b[512] = {};
    Mbr() {
        b[510] = 0x55;
        b[511] = 0xAA;
        b[440] = 0x12;  // disk signature
    }
    Mbr& part(uint8_t i, uint8_t type, uint32_t start, uint32_t count) {
        uint8_t* e = b + 446 + i * 16;
        e[4] = type;
        for (uint8_t k = 0; k < 4; k++) {
            e[8 + k] = (uint8_t)(start >> (8 * k));
            e[12 + k] = (uint8_t)(count >> (8 * k));
        }
        return *this;
    }
};

void tables() {
    Mbr two;
    two.part(0, 0x0C, 8192, 20000000).part(1, 0x1C, 20008192, 9000000);
    Layout l = parse(two.b, kCard);
    assert(l.split && l.pub.start == 8192 && l.pub.end() == 20008192);
    assert(l.priv.start == 20008192 && l.priv.entry == 1);

    // Everything else is a card with one part.
    assert(!parse(Mbr().part(0, 0x0C, 8192, 20000000).b, kCard).split);
    // Two visible FAT partitions: another computer's card, not the hub's.
    assert(!parse(Mbr().part(0, 0x0C, 8192, 1000).part(1, 0x0C, 10000, 1000).b, kCard).split);
    // The private one first: FatFs would mount it as the card.
    assert(!parse(Mbr().part(0, 0x1C, 8192, 1000).part(1, 0x0C, 10000, 1000).b, kCard).split);
    // Past the end of the card, also where start + count wraps.
    assert(!parse(Mbr().part(0, 0x0C, 8192, 1000).part(1, 0x1C, 10000, kCard).b, kCard).split);
    assert(!parse(Mbr().part(0, 0x0C, 8192, 1000).part(1, 0x1C, 10000, 0xFFFFFFFF).b, kCard).split);
    // Overlapping.
    assert(!parse(Mbr().part(0, 0x0C, 8192, 5000).part(1, 0x1C, 10000, 1000).b, kCard).split);
    // A third partition, a card without a table, no signature.
    Mbr three = two;
    assert(!parse(three.part(2, 0x83, 29100000, 1000).b, kCard).split);
    assert(!parse(Mbr().b, kCard).split);
    Mbr none = two;
    none.b[510] = 0;
    assert(!parse(none.b, kCard).split);
}

void drive() {
    // One part: the computer sees the whole card as it is.
    Layout one = parse(Mbr().part(0, 0x0C, 8192, 20000000).b, kCard);
    assert(driveSectors(one) == kCard);
    assert(driveSector(one, 0) == DriveSector::Card);
    assert(driveSector(one, kCard - 1) == DriveSector::Card);
    assert(driveSector(one, kCard) == DriveSector::Empty);

    Mbr m;
    m.part(0, 0x0C, 8192, 20000000).part(1, 0x1C, 20008192, 9000000);
    Layout two = parse(m.b, kCard);
    assert(driveSectors(two) == 20008192);
    assert(driveSector(two, 0) == DriveSector::Table);
    assert(driveSector(two, 1) == DriveSector::Empty);
    assert(driveSector(two, 8191) == DriveSector::Empty);
    assert(driveSector(two, 8192) == DriveSector::Card);
    assert(driveSector(two, 20008191) == DriveSector::Card);
    // Nothing of the private part, also not when asked past the end.
    assert(driveSector(two, 20008192) == DriveSector::Empty);
    assert(driveSector(two, 29008191) == DriveSector::Empty);
    assert(driveSector(two, 0xFFFFFFFF) == DriveSector::Empty);

    // The private part before the public one on the card.
    Layout low = parse(Mbr().part(0, 0x0C, 10000, 5000).part(1, 0x1C, 2048, 4000).b, kCard);
    assert(low.split && driveSectors(low) == 15000);
    assert(driveSector(low, 2048) == DriveSector::Empty);
    assert(driveSector(low, 6047) == DriveSector::Empty);
    assert(driveSector(low, 10000) == DriveSector::Card);

    publicTable(two, m.b);
    assert(m.b[446 + 4] == 0x0C && m.b[446 + 8] == 0x00 && m.b[446 + 9] == 0x20);
    for (uint16_t i = 446 + 16; i < 510; i++) assert(m.b[i] == 0);
    assert(m.b[440] == 0x12 && m.b[510] == 0x55 && m.b[511] == 0xAA);
    assert(!parse(m.b, 20008192).split);  // the computer sees one partition
}

void paths() {
    const char* priv[] = {"/sitzungen",
                          "/sitzungen/2026-12-06 1432 Direkt/protokoll.csv",
                          "/gruppen/Schule/5A/sitzungen/x/gespielt.txt",
                          "/gruppen/Schule/Sitzungen",
                          "/technik",
                          "/technik/2026-12-06.csv",
                          "/gespielt.txt",
                          "/vonvorn.txt",
                          "/gruppen/Schule/gespielt.txt",
                          "/gruppen/Schule/vonvorn.txt"};
    for (const char* p : priv) assert(isPrivate(p));
    const char* pub[] = {"/",
                         "",
                         "/fragen",
                         "/fragen/technik.json",
                         "/gruppen",
                         "/gruppen/Technik",
                         "/gruppen/technik/fragen/a.json",
                         "/gruppen/sitzungen2",
                         "/ergebnisse/2026-12-06 1432 Direkt/protokoll.csv",
                         "/technik.txt",
                         "/firmware.bin",
                         "/design/stil.json"};
    for (const char* p : pub) assert(!isPrivate(p));
}

void files() {
    FakeFs pub, priv;
    Split<FakeFs> card{pub, priv};
    pub.put("/gruppen/5A/fragen/a.json", "q");
    // The log's folder: the group is missing on the private part.
    assert(!card.exists("/gruppen/5A/sitzungen"));
    assert(card.mkdir("/gruppen/5A/sitzungen"));
    assert(priv.exists("/gruppen/5A/sitzungen") && !pub.exists("/gruppen/5A/sitzungen"));
    assert(card.mkdir("/gruppen/5A/sitzungen/eins"));
    // Into a group without logs so far: its folders are made on the way.
    assert(card.rename("/gruppen/5A/sitzungen/eins", "/gruppen/5B/sitzungen/eins"));
    assert(card.rename("/gruppen/5B/sitzungen/eins", "/gruppen/5A/sitzungen/eins"));
    card.ready("/gruppen/5A/gespielt.txt");
    card.at("/gruppen/5A/gespielt.txt").open("/gruppen/5A/gespielt.txt", "a");
    assert(priv.exists("/gruppen/5A/gespielt.txt"));

    // A renamed group takes its logs along; a session moves to another group.
    assert(card.rename("/gruppen/5A", "/gruppen/6A"));
    assert(pub.exists("/gruppen/6A/fragen/a.json"));
    assert(priv.exists("/gruppen/6A/sitzungen/eins") && !priv.exists("/gruppen/5A"));
    assert(card.mkdir("/sitzungen"));
    assert(card.rename("/gruppen/6A/sitzungen/eins", "/sitzungen/eins"));
    // Never from one part to the other.
    assert(!card.rename("/sitzungen/eins", "/ergebnisse/eins"));

    // Logs that cannot move keep the group where it was.
    priv.put("/gruppen/7A/alt.txt", "x");
    assert(!card.rename("/gruppen/6A", "/gruppen/7A"));
    assert(pub.exists("/gruppen/6A/fragen") && !pub.exists("/gruppen/7A"));

    // A group's folder goes only when both parts are empty.
    assert(card.remove("/gruppen/6A/fragen/a.json") && card.rmdir("/gruppen/6A/fragen"));
    assert(!card.rmdir("/gruppen/6A") && pub.exists("/gruppen/6A"));
    assert(card.rmdir("/gruppen/6A/sitzungen") && card.remove("/gruppen/6A/gespielt.txt"));
    assert(card.rmdir("/gruppen/6A"));
    assert(!pub.exists("/gruppen/6A") && !priv.exists("/gruppen/6A"));
}

}  // namespace

int main() {
    tables();
    drive();
    paths();
    files();
    printf("ok\n");
    return 0;
}
