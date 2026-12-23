#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>

// The TMC2300's single-wire UART (datasheet rev 1.08, "UART Single Wire
// Interface") and the register values for a DC motor on coil B, J8 pins
// 3/4 (docs/vibration.md, "Drive"). Pure: the bus comes in through Bus,
// the host checks talk to a fake chip.
namespace vibration {
namespace tmc {

static constexpr uint8_t kSync = 0x05;
static constexpr uint8_t kReplyAddr = 0xFF;  // a reply's address byte
static constexpr uint8_t kWriteBit = 0x80;

// Registers.
static constexpr uint8_t kGconf = 0x00;
static constexpr uint8_t kGstat = 0x01;
static constexpr uint8_t kIfcnt = 0x02;
static constexpr uint8_t kIoin = 0x06;
static constexpr uint8_t kIholdIrun = 0x10;
static constexpr uint8_t kVactual = 0x22;
static constexpr uint8_t kMscnt = 0x6A;
static constexpr uint8_t kChopconf = 0x6C;
static constexpr uint8_t kDrvStatus = 0x6F;
static constexpr uint8_t kPwmconf = 0x70;

static constexpr uint8_t kVersion = 0x40;  // IOIN bits 31-24

// CRC8 over n bytes, polynomial x^8 + x^2 + x + 1, each byte LSB first
// (datasheet, "CRC Calculation").
inline uint8_t crc8(const uint8_t* d, size_t n) {
    uint8_t crc = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = d[i];
        for (uint8_t j = 0; j < 8; j++) {
            if ((crc >> 7) ^ (b & 0x01))
                crc = (uint8_t)((crc << 1) ^ 0x07);
            else
                crc = (uint8_t)(crc << 1);
            b >>= 1;
        }
    }
    return crc;
}

// A write datagram: sync, address, register with the write bit, the value
// highest byte first, CRC.
inline void writeFrame(uint8_t addr, uint8_t reg, uint32_t v, uint8_t out[8]) {
    out[0] = kSync;
    out[1] = addr;
    out[2] = (uint8_t)(reg | kWriteBit);
    out[3] = (uint8_t)(v >> 24);
    out[4] = (uint8_t)(v >> 16);
    out[5] = (uint8_t)(v >> 8);
    out[6] = (uint8_t)v;
    out[7] = crc8(out, 7);
}

// A read request: sync, address, register, CRC.
inline void readRequest(uint8_t addr, uint8_t reg, uint8_t out[4]) {
    out[0] = kSync;
    out[1] = addr;
    out[2] = (uint8_t)(reg & 0x7F);
    out[3] = crc8(out, 3);
}

// The reply to a read of reg anywhere in buf[0..n), after the echo of the
// request: true with its value.
inline bool findReply(const uint8_t* buf, size_t n, uint8_t reg, uint32_t& v) {
    for (size_t i = 0; i + 8 <= n; i++) {
        const uint8_t* f = buf + i;
        if (f[0] != kSync || f[1] != kReplyAddr || f[2] != (reg & 0x7F)) continue;
        if (crc8(f, 7) != f[7]) continue;
        v = ((uint32_t)f[3] << 24) | ((uint32_t)f[4] << 16) | ((uint32_t)f[5] << 8) | f[6];
        return true;
    }
    return false;
}

// Register values for an ERM on coil B.
// IHOLD 31, IRUN 31, IHOLDDELAY 1: full scale at rest too, so CS stays 31.
static constexpr uint32_t kIholdIrunValue = (1u << 16) | (31u << 8) | 31u;
// intpol, MRES %0000 (256 microsteps: MSCNT +1 per microstep), TBL %01,
// enabledrv.
static constexpr uint32_t kChopconfValue = 0x10008001u;
// PWM_LIM 12, PWM_REG 4, freewheel normal, pwm_autograd and pwm_autoscale
// off (voltage mode), pwm_freq %01 (2/683 fCLK: 26-44 kHz, silent),
// PWM_GRAD 0; PWM_OFS in bits 7-0 sets the voltage.
static constexpr uint32_t kPwmconfBase = 0xC4010000u;
inline uint32_t pwmconf(uint8_t ofs) { return kPwmconfBase | ofs; }

// After a reset MSCNT is 0: coil A (J8 pins 1/2) at full scale, coil B
// (J8 pins 3/4) at zero, as the first rev 2 board showed. VACTUAL for
// kTurnMs moves the sine table to kTurnTarget, coil B at full scale.
// VACTUAL counts microsteps per 2^24 clocks: 17896 at the typical 12 MHz is
// 12,800 microsteps/s, 256 in 20 ms.
static constexpr int32_t kTurnVactual = 17896;
static constexpr uint32_t kTurnMs = 20;
static constexpr uint16_t kTurnTarget = 256;

// Coil B's share of full scale at microstep position mscnt, in permille:
// |sin| over the sine table (MSCNT 0-1023 is one electrical turn).
inline uint16_t ampPermille(uint16_t mscnt) {
    static constexpr double kPi = 3.14159265358979323846;
    double s = sin(2.0 * kPi * (double)(mscnt & 1023) / 1024.0);
    if (s < 0) s = -s;
    return (uint16_t)(s * 1000.0 + 0.5);
}

// The turn needs no correction where coil B gets at least this share.
static constexpr uint16_t kTurnAmpGood = 950;

// One correction after the turn: VACTUAL (with its sign) for ms brings the
// sine table to the nearest peak of coil B (256 or 768).
struct TurnFix {
    int32_t vactual = 0;
    uint32_t ms = 0;
};

// The correction after the turn moved the table from `from` to mscnt in
// usRan microseconds at kTurnVactual. Both ways of counting end near a peak
// (192-320 or 704-832 for a clock of 9-15 MHz); the reading tells which way
// the table counts. False if no correction is due.
inline bool turnFix(uint16_t from, uint16_t mscnt, uint32_t usRan, TurnFix& fix) {
    if (ampPermille(mscnt) >= kTurnAmpGood) return false;
    uint16_t up = (uint16_t)((mscnt - from) & 1023);
    uint16_t down = (uint16_t)((from - mscnt) & 1023);
    bool countsUp = up <= down;  // a positive VACTUAL counts MSCNT up
    uint16_t moved = countsUp ? up : down;
    if (moved == 0 || usRan == 0) return false;
    // Signed distance to the nearest peak in counts, -256..255.
    int d = ((256 - (int)(mscnt & 1023)) % 512 + 512 + 256) % 512 - 256;
    uint32_t dist = (uint32_t)(d < 0 ? -d : d);
    uint32_t ms = (uint32_t)((uint64_t)usRan * dist / moved / 1000);
    fix.ms = ms ? ms : 1;
    fix.vactual = ((d > 0) == countsUp) ? kTurnVactual : -kTurnVactual;
    return true;
}

// Coil B's voltage at PWM_OFS ofs (CS 31, no PWM_GRAD at rest): VS times
// ofs/256 times the sine table's peak 248/256 times the share amp.
inline uint16_t coilMv(uint8_t ofs, uint16_t vsMv, uint16_t ampPermille) {
    uint64_t mv = (uint64_t)vsMv * ofs * 248u * ampPermille / (65536ull * 1000ull);
    return (uint16_t)mv;
}

// The highest PWM_OFS whose coil B voltage stays at or below mv, at most 255.
inline uint8_t pwmOfs(uint16_t mv, uint16_t vsMv, uint16_t ampPermille) {
    if (mv == 0 || vsMv == 0 || ampPermille == 0) return 0;
    uint64_t num = (uint64_t)mv * 65536ull * 1000ull;
    uint64_t den = (uint64_t)vsMv * 248ull * ampPermille;
    uint64_t ofs = num / den;
    return ofs > 255 ? 255 : (uint8_t)ofs;
}

// The single-wire UART to the chip. The line carries the own bytes back
// (echo); reads skip them.
class Bus {
   public:
    virtual ~Bus() = default;
    // Sends n bytes and returns once they are out.
    virtual void send(const uint8_t* d, size_t n) = 0;
    // Drops what was received so far.
    virtual void drain() = 0;
    // Receives up to n bytes within timeoutMs; returns the count.
    virtual size_t receive(uint8_t* d, size_t n, uint32_t timeoutMs) = 0;
};

// Register access at one slave address (MS1/MS2; 0 on the Buzzerboard).
class Chip {
   public:
    static constexpr uint32_t kReplyTimeoutMs = 5;

    explicit Chip(Bus& bus, uint8_t addr = 0) : _bus(bus), _addr(addr) {}

    void write(uint8_t reg, uint32_t v) {
        uint8_t f[8];
        writeFrame(_addr, reg, v, f);
        _bus.send(f, sizeof(f));
    }

    // False without a valid reply.
    bool read(uint8_t reg, uint32_t& v) {
        uint8_t q[4];
        readRequest(_addr, reg, q);
        _bus.drain();
        _bus.send(q, sizeof(q));
        uint8_t buf[12];  // the echo of the request, then the reply
        size_t n = _bus.receive(buf, sizeof(buf), kReplyTimeoutMs);
        return findReply(buf, n, reg, v);
    }

   private:
    Bus& _bus;
    uint8_t _addr;
};

}  // namespace tmc
}  // namespace vibration
