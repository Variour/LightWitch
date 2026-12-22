#pragma once
#include <stdint.h>

// The hub's clock without WiFi (docs/hub.md "Date and time"): which source
// of the time counts, the calendar, and the registers of the clock chip on
// both hub boards. Plain C++, tested on the host (hub_clock_test.cpp).
namespace timesync {

// Where the device's time comes from, the more trusted the higher.
enum class Source : uint8_t {
    None,
    Chip,    // the hub's clock chip at the start
    Laptop,  // the program on the cable (`link hello` "time")
    Hand,    // Einstellungen > Datum und Uhrzeit: a laptop with a wrong clock does not undo it
    Peer,    // a device of the mesh with NTP
    Ntp,
};

// Whether a time from `from` replaces the one from `have`.
inline bool takes(Source have, Source from) { return from != Source::None && from >= have; }

// 2023-11-14 to 2099-12-31: no hub is older, and the chip has two digits
// for the year.
static constexpr uint32_t kEarliest = 1700000000u;
static constexpr uint32_t kLatest = 4102444799u;
inline bool plausible(uint32_t epoch) { return epoch > kEarliest && epoch <= kLatest; }

struct Civil {
    uint16_t year;
    uint8_t month;  // 1-12
    uint8_t day;    // 1-31
    uint8_t hour, minute, second;
};

inline bool leapYear(uint16_t y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
inline uint8_t monthDays(uint16_t y, uint8_t m) {
    static constexpr uint8_t kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && leapYear(y) ? 29 : m >= 1 && m <= 12 ? kDays[m - 1] : 31;
}
inline bool valid(const Civil& c) {
    return c.year >= 2000 && c.year <= 2099 && c.month >= 1 && c.month <= 12 && c.day >= 1 &&
           c.day <= monthDays(c.year, c.month) && c.hour < 24 && c.minute < 60 && c.second < 60;
}

// Days since 1970-01-01, for 2000 to 2099.
inline uint32_t dayNumber(uint16_t y, uint8_t m, uint8_t d) {
    uint32_t n = 10957u + 365u * (y - 2000u) + (y - 2000u + 3u) / 4u;
    for (uint8_t k = 1; k < m; k++) n += monthDays(y, k);
    return n + d - 1u;
}
// 0 Sunday to 6 Saturday, as the chip and tm_wday count.
inline uint8_t weekday(uint32_t dayNo) { return (uint8_t)((dayNo + 4) % 7); }

inline uint32_t utcEpoch(const Civil& c) {
    return dayNumber(c.year, c.month, c.day) * 86400u + c.hour * 3600u + c.minute * 60u + c.second;
}
inline Civil utcCivil(uint32_t epoch) {
    const uint32_t s = epoch % 86400u;
    uint32_t day = epoch / 86400u - 10957u;
    Civil c{2000, 1, 1, (uint8_t)(s / 3600), (uint8_t)(s / 60 % 60), (uint8_t)(s % 60)};
    for (uint16_t n; day >= (n = leapYear(c.year) ? 366 : 365); day -= n) c.year++;
    for (uint8_t n; day >= (n = monthDays(c.year, c.month)); day -= n) c.month++;
    c.day = (uint8_t)(day + 1);
    return c;
}

// NXP PCF85063A on the I2C bus of both hub boards. It keeps UTC, so summer
// time follows from the hub's time zone as with NTP. Registers as in the
// Linux driver rtc-pcf85063.c and SensorLib's PCF85063Constants.h.
namespace pcf85063 {

static constexpr uint8_t kAddr = 0x51;
static constexpr uint8_t kRegControl = 0x00;  // Control_1
static constexpr uint8_t kStop = 0x20;        // the clock stands still
static constexpr uint8_t kExtTest = 0x80;     // external clock test mode
static constexpr uint8_t k12Hour = 0x02;
static constexpr uint8_t kRegTime =
    0x04;  // seconds; then minutes, hours, day, weekday, month, year
static constexpr uint8_t kTimeRegs = 7;
// In the seconds: the oscillator stopped or was too low on voltage, the
// time is not to be trusted.
static constexpr uint8_t kLost = 0x80;

inline uint8_t toBcd(uint8_t v) { return (uint8_t)(v / 10 << 4 | v % 10); }
inline bool fromBcd(uint8_t b, uint8_t& v) {
    v = (uint8_t)((b >> 4) * 10 + (b & 0x0F));
    return (b & 0x0F) < 10 && b < 0xA0;
}

// The time registers for a UTC time; kLost goes with them.
inline void encode(uint32_t epoch, uint8_t (&reg)[kTimeRegs]) {
    const Civil c = utcCivil(epoch);
    reg[0] = toBcd(c.second);
    reg[1] = toBcd(c.minute);
    reg[2] = toBcd(c.hour);
    reg[3] = toBcd(c.day);
    reg[4] = weekday(epoch / 86400u);
    reg[5] = toBcd(c.month);
    reg[6] = toBcd((uint8_t)(c.year - 2000));
}

// false: the chip lost its time (kLost), or the registers hold none.
inline bool decode(const uint8_t (&reg)[kTimeRegs], uint32_t& epoch) {
    if (reg[0] & kLost) return false;
    Civil c{};
    uint8_t year = 0;
    const bool digits = fromBcd(reg[0] & 0x7F, c.second) && fromBcd(reg[1] & 0x7F, c.minute) &&
                        fromBcd(reg[2] & 0x3F, c.hour) && fromBcd(reg[3] & 0x3F, c.day) &&
                        fromBcd(reg[5] & 0x1F, c.month) && fromBcd(reg[6], year);
    c.year = (uint16_t)(2000 + year);
    if (!digits || !valid(c)) return false;
    epoch = utcEpoch(c);
    return plausible(epoch);
}

}  // namespace pcf85063
}  // namespace timesync
