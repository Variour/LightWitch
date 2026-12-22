#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../timesync/ClockChip.h"

namespace display {

// Einstellungen > Datum und Uhrzeit: the date and time picked by hand, in
// the hub's local time (TZ, TimeSync::begin), and its words. Plain C++,
// tested on the host (hub_clock_test.cpp).
namespace hubdate {

using timesync::Civil;

enum class Field : uint8_t { Day, Month, Year, Hour, Minute };
static constexpr uint8_t kFields = 5;
static constexpr uint16_t kFirstYear = 2024, kLastYear = 2099;

// One step up or down: every field goes round on its own, the year stops at
// its ends, the day follows the length of the month.
inline void step(Civil& c, Field f, int8_t dir) {
    auto round = [dir](uint8_t v, uint8_t first, uint8_t last) -> uint8_t {
        if (dir > 0) return v >= last ? first : (uint8_t)(v + 1);
        return v <= first ? last : (uint8_t)(v - 1);
    };
    switch (f) {
        case Field::Day:
            c.day = round(c.day, 1, timesync::monthDays(c.year, c.month));
            break;
        case Field::Month:
            c.month = round(c.month, 1, 12);
            break;
        case Field::Year:
            if (dir > 0 ? c.year < kLastYear : c.year > kFirstYear)
                c.year = (uint16_t)(c.year + dir);
            break;
        case Field::Hour:
            c.hour = round(c.hour, 0, 23);
            break;
        case Field::Minute:
            c.minute = round(c.minute, 0, 59);
            break;
    }
    const uint8_t days = timesync::monthDays(c.year, c.month);
    if (c.day > days) c.day = days;
}

inline Civil local(time_t epoch) {
    struct tm t = {};
    localtime_r(&epoch, &t);
    return {(uint16_t)(t.tm_year + 1900), (uint8_t)(t.tm_mon + 1), (uint8_t)t.tm_mday,
            (uint8_t)t.tm_hour,           (uint8_t)t.tm_min,       (uint8_t)t.tm_sec};
}
// Summer time as the zone has it on that day.
inline uint32_t epoch(const Civil& c) {
    struct tm t = {};
    t.tm_year = c.year - 1900;
    t.tm_mon = c.month - 1;
    t.tm_mday = c.day;
    t.tm_hour = c.hour;
    t.tm_min = c.minute;
    t.tm_sec = c.second;
    t.tm_isdst = -1;
    return (uint32_t)mktime(&t);
}

// The day the firmware was built (__DATE__, "Dec 22 2026"), at noon: where
// the picking starts on a hub without a time.
inline Civil built(const char* date) {
    static const char kMonths[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    Civil c{kFirstYear, 1, 1, 12, 0, 0};
    char mon[4] = "";
    unsigned day = 0, year = 0;
    if (sscanf(date, "%3s %u %u", mon, &day, &year) != 3) return c;
    const char* at = strstr(kMonths, mon);
    Civil b{(uint16_t)year, (uint8_t)(at ? (at - kMonths) / 3 + 1 : 0), (uint8_t)day, 12, 0, 0};
    return timesync::valid(b) && b.year >= kFirstYear ? b : c;
}

inline uint8_t weekday(const Civil& c) {
    return timesync::weekday(timesync::dayNumber(c.year, c.month, c.day));
}
inline const char* dayShort(const Civil& c) {
    static const char* const kDay[7] = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};
    return kDay[weekday(c)];
}
inline const char* dayName(const Civil& c) {
    static const char* const kDay[7] = {"Sonntag",    "Montag",  "Dienstag", "Mittwoch",
                                        "Donnerstag", "Freitag", "Samstag"};
    return kDay[weekday(c)];
}
inline const char* monthName(const Civil& c) {
    static const char* const kMonth[12] = {"Januar",    "Februar", "März",     "April",
                                           "Mai",       "Juni",    "Juli",     "August",
                                           "September", "Oktober", "November", "Dezember"};
    return kMonth[(c.month + 11) % 12];
}
// A field as its row shows it; the day with its name, a check on the date.
inline void fieldText(const Civil& c, Field f, char* out, size_t len) {
    switch (f) {
        case Field::Day:
            snprintf(out, len, "%s, %u.", dayShort(c), c.day);
            return;
        case Field::Month:
            snprintf(out, len, "%s", monthName(c));
            return;
        case Field::Year:
            snprintf(out, len, "%u", c.year);
            return;
        case Field::Hour:
            snprintf(out, len, "%u Uhr", c.hour);
            return;
        case Field::Minute:
            snprintf(out, len, "%02u", c.minute);
            return;
    }
}
// "Dienstag, 22. Dezember 2026"
inline void longText(const Civil& c, char* out, size_t len) {
    snprintf(out, len, "%s, %u. %s %u", dayName(c), c.day, monthName(c), c.year);
}
// "Di 22.12.2026, 14:05"
inline void shortText(const Civil& c, char* out, size_t len) {
    snprintf(out, len, "%s %02u.%02u.%u, %02u:%02u", dayShort(c), c.day, c.month, c.year, c.hour,
             c.minute);
}

}  // namespace hubdate
}  // namespace display
