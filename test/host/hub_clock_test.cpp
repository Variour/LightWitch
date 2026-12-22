// Host test of the hub's clock without WiFi (src/timesync/ClockChip.h,
// src/display/HubDate.h): the calendar, the clock chip's registers, which
// source of the time counts, and the date picked by hand.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <initializer_list>

#include "display/HubDate.h"
#include "timesync/ClockChip.h"

using namespace timesync;
namespace chip = timesync::pcf85063;
namespace date = display::hubdate;

namespace {

uint32_t at(uint16_t y, uint8_t mo, uint8_t d, uint8_t h = 0, uint8_t mi = 0, uint8_t s = 0) {
    return utcEpoch(Civil{y, mo, d, h, mi, s});
}

void calendar() {
    assert(leapYear(2000) && leapYear(2024) && leapYear(2096) && !leapYear(2026) &&
           !leapYear(2100));
    assert(monthDays(2028, 2) == 29 && monthDays(2027, 2) == 28 && monthDays(2027, 12) == 31);
    // Every day from 2000 to 2099 against the C library.
    for (uint32_t t = at(2000, 1, 1, 13, 5, 59); t < kLatest; t += 86400u) {
        const time_t tt = t;
        struct tm tm;
        gmtime_r(&tt, &tm);
        const Civil c = utcCivil(t);
        assert(c.year == tm.tm_year + 1900 && c.month == tm.tm_mon + 1 && c.day == tm.tm_mday);
        assert(c.hour == 13 && c.minute == 5 && c.second == 59);
        assert(utcEpoch(c) == t && weekday(t / 86400u) == tm.tm_wday);
    }
    assert(!valid(Civil{2026, 2, 29, 0, 0, 0}) && valid(Civil{2028, 2, 29, 0, 0, 0}));
    assert(!valid(Civil{2026, 13, 1, 0, 0, 0}) && !valid(Civil{2026, 1, 1, 24, 0, 0}));
}

void registers() {
    uint8_t v;
    assert(chip::toBcd(0) == 0x00 && chip::toBcd(9) == 0x09 && chip::toBcd(59) == 0x59);
    assert(chip::fromBcd(0x59, v) && v == 59);
    assert(!chip::fromBcd(0x5A, v) && !chip::fromBcd(0xA0, v));

    uint8_t reg[chip::kTimeRegs];
    chip::encode(at(2026, 12, 22, 14, 5, 38), reg);
    const uint8_t want[chip::kTimeRegs] = {0x38, 0x05, 0x14, 0x22, 2, 0x12, 0x26};
    assert(memcmp(reg, want, sizeof(reg)) == 0);
    uint32_t t = 0;
    for (uint32_t e : {at(2026, 12, 22, 14, 5, 38), at(2028, 2, 29, 23, 59, 59),
                       at(2099, 12, 31, 23, 59, 59), at(2024, 1, 1)}) {
        chip::encode(e, reg);
        assert(chip::decode(reg, t) && t == e);
    }
    // The bits beside the digits do not count.
    chip::encode(at(2026, 12, 22, 14, 5, 38), reg);
    reg[1] |= 0x80, reg[2] |= 0xC0, reg[3] |= 0xC0, reg[5] |= 0xE0;
    assert(chip::decode(reg, t) && t == at(2026, 12, 22, 14, 5, 38));
    // The oscillator stopped: the time is unknown, whatever it says.
    reg[0] |= chip::kLost;
    t = 7;
    assert(!chip::decode(reg, t) && t == 7);
    // No digits, no such day, a chip that never was set (2000-01-01).
    chip::encode(at(2026, 12, 22), reg);
    reg[1] = 0x6B;
    assert(!chip::decode(reg, t));
    chip::encode(at(2026, 12, 22), reg);
    reg[5] = 0x02, reg[3] = 0x30;
    assert(!chip::decode(reg, t));
    const uint8_t fresh[chip::kTimeRegs] = {0, 0, 0, 1, 6, 1, 0};
    assert(!chip::decode(fresh, t));
}

void sources() {
    // The better source counts, the same one sets it anew.
    assert(takes(Source::None, Source::Chip) && !takes(Source::Laptop, Source::Chip));
    assert(takes(Source::Chip, Source::Laptop) && takes(Source::Laptop, Source::Laptop));
    assert(!takes(Source::Hand, Source::Laptop) && takes(Source::Laptop, Source::Hand));
    assert(takes(Source::Hand, Source::Peer) && takes(Source::Peer, Source::Ntp));
    assert(!takes(Source::Ntp, Source::Hand) && !takes(Source::None, Source::None));
    assert(!plausible(0) && !plausible(kEarliest) && plausible(at(2026, 12, 22)) &&
           !plausible(0xFFFFFFFFu));
}

void byHand() {
    // A round trip through local time, winter and summer; the hour that the
    // clocks skip lands beside it.
    for (uint32_t e : {at(2026, 12, 22, 13, 5), at(2026, 7, 1, 12, 0), at(2026, 3, 29, 1, 0),
                       at(2026, 10, 25, 1, 30)})
        assert(date::epoch(date::local(e)) == e || e == at(2026, 10, 25, 1, 30));
    assert(date::local(at(2026, 12, 22, 13, 5)).hour == 14);  // CET
    assert(date::local(at(2026, 7, 1, 12, 0)).hour == 14);    // CEST
    const uint32_t gap = date::epoch(Civil{2026, 3, 29, 2, 30, 0});
    assert(gap >= at(2026, 3, 29, 0, 30) && gap <= at(2026, 3, 29, 1, 30));

    using F = date::Field;
    Civil c{2026, 12, 31, 23, 59, 0};
    date::step(c, F::Day, 1);
    assert(c.day == 1 && c.month == 12);  // each field goes round on its own
    date::step(c, F::Day, -1);
    assert(c.day == 31);
    date::step(c, F::Month, 1);
    assert(c.month == 1 && c.day == 31);
    date::step(c, F::Month, 1);
    assert(c.month == 2 && c.day == 28);  // the day follows the month
    date::step(c, F::Month, -1), date::step(c, F::Month, -1);
    assert(c.month == 12 && c.day == 28);
    date::step(c, F::Hour, 1), date::step(c, F::Minute, 1);
    assert(c.hour == 0 && c.minute == 0);
    date::step(c, F::Hour, -1), date::step(c, F::Minute, -1);
    assert(c.hour == 23 && c.minute == 59);
    c = {2028, 2, 29, 0, 0, 0};
    date::step(c, F::Year, 1);
    assert(c.year == 2029 && c.day == 28);
    for (int i = 0; i < 200; i++) date::step(c, F::Year, 1);
    assert(c.year == date::kLastYear && valid(c));
    for (int i = 0; i < 200; i++) date::step(c, F::Year, -1);
    assert(c.year == date::kFirstYear && valid(c));

    const Civil b = date::built("Dec  2 2026");
    assert(b.year == 2026 && b.month == 12 && b.day == 2 && b.hour == 12);
    assert(date::built("nonsense").year == date::kFirstYear);
    assert(valid(date::built(__DATE__)));
}

void words() {
    char s[40];
    const Civil c{2026, 12, 2, 9, 5, 0};
    date::shortText(c, s, sizeof(s));
    assert(!strcmp(s, "Mi 02.12.2026, 09:05"));
    date::longText(Civil{2026, 9, 30, 0, 0, 0}, s, sizeof(s));
    assert(!strcmp(s, "Mittwoch, 30. September 2026"));
    const char* const want[date::kFields] = {"Mi, 2.", "Dezember", "2026", "9 Uhr", "05"};
    for (uint8_t i = 0; i < date::kFields; i++) {
        date::fieldText(c, (date::Field)i, s, sizeof(s));
        assert(!strcmp(s, want[i]));
    }
}

}  // namespace

int main() {
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    calendar();
    registers();
    sources();
    byHand();
    words();
    puts("hub_clock_test ok");
}
