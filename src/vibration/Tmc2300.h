#pragma once
#include <math.h>
#include <stddef.h>
#include <stdint.h>

#include "Coil.h"

// The TMC2300's single-wire UART (datasheet rev 1.08, "UART Single Wire
// Interface") and the register values for DC motors on coil B, J8 pins 3/4,
// and coil A, J8 pins 1/2 (docs/vibration.md, "Drive"). Pure: the bus comes
// in through Bus, the host checks talk to a fake chip.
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
// (J8 pins 3/4) at zero, as the first rev 2 board showed. Coil B has its
// peaks at MSCNT 256 and 768, coil A at 0 and 512, and both coils share the
// voltage at 128, 384, 640 and 896 (each 71 %). Half a turn (512) keeps
// the coil and reverses its polarity. VACTUAL counts microsteps per 2^24
// clocks: kTurnVactual at the typical 12 MHz is 12,800 microsteps/s, 256 in
// kTurnMs; the clock may lie anywhere from 9 to 15 MHz, so every turn reads
// MSCNT back and corrects once at the rate it saw.
static constexpr int32_t kTurnVactual = 17896;
static constexpr uint32_t kTurnMs = 20;
static constexpr uint16_t kTurnBy = 256;
static constexpr uint32_t kStepNs = 78125;  // per microstep at kTurnVactual and 12 MHz
// The reversal (a brake) runs at eight times the rate, timed in
// microseconds: half a turn in about 5 ms.
static constexpr int32_t kFlipVactual = 8 * kTurnVactual;
static constexpr uint16_t kFlipBy = 512;

// A turn needs no correction where it ends within this many microsteps of
// the coil's spot: one coil then gets at least 99.5 % and the other at most
// 10 %, both at once 63-77 % each.
static constexpr uint16_t kTurnTolerance = 16;

// Signed distance in microsteps from mscnt to the nearest spot of coil c,
// -256..255 (both at once: -128..127).
inline int turnDistance(uint16_t mscnt, Coil c) {
    int first = c == Coil::A ? 0 : c == Coil::B ? 256 : 128;
    int period = c == Coil::AB ? 256 : 512;
    int m = (int)(mscnt & 1023);
    return ((first - m) % period + period + period / 2) % period - period / 2;
}

// The share of full scale at microstep position mscnt, in permille: |sin|
// for coil B, |cos| for coil A, for both at once the larger of the two.
// PWM_OFS for a voltage divides by it, so no coil gets more than asked.
inline uint16_t ampPermille(uint16_t mscnt, Coil c) {
    static constexpr double kPi = 3.14159265358979323846;
    double a = 2.0 * kPi * (double)(mscnt & 1023) / 1024.0;
    double s = sin(a), k = cos(a);
    if (s < 0) s = -s;
    if (k < 0) k = -k;
    double v = c == Coil::A ? k : c == Coil::B ? s : (s > k ? s : k);
    return (uint16_t)(v * 1000.0 + 0.5);
}

// Microsteps between two positions, the short way round.
inline uint16_t stepsBetween(uint16_t a, uint16_t b) {
    uint16_t up = (uint16_t)((b - a) & 1023);
    uint16_t down = (uint16_t)((a - b) & 1023);
    return up < down ? up : down;
}

// Which way a positive VACTUAL counts MSCNT, from a move with VACTUAL
// vactual from `from` to `to` (shorter than half a turn): +1 up, -1 down,
// 0 if the table did not move.
inline int8_t countDir(uint16_t from, uint16_t to, int32_t vactual) {
    uint16_t up = (uint16_t)((to - from) & 1023);
    uint16_t down = (uint16_t)((from - to) & 1023);
    if (up == 0 || vactual == 0) return 0;
    return ((up <= down) == (vactual > 0)) ? 1 : -1;
}

// A move: VACTUAL (with its sign) for ms.
struct Move {
    int32_t vactual = 0;
    uint32_t ms = 0;
};

// The move that brings MSCNT d microsteps on (d > 0: up) at kTurnVactual,
// which takes stepNs per microstep. dir is the way a positive VACTUAL
// counts (countDir; 0 = not known yet, taken as up). At least 1 ms; none
// for d 0.
inline Move moveBy(int d, int8_t dir, uint32_t stepNs) {
    Move m;
    if (d == 0) return m;
    bool up = d > 0;
    m.vactual = (up == (dir >= 0)) ? kTurnVactual : -kTurnVactual;
    uint64_t dist = (uint64_t)(up ? d : -d);
    uint64_t ms = (dist * stepNs + 500000ull) / 1000000ull;
    m.ms = ms ? (uint32_t)ms : 1;
    return m;
}

// What the driver knows of the sine table between turns: where it stands,
// which way a positive VACTUAL counts (countDir, 0 = not known yet) and
// the rate the last turn showed. A move of at least kRateMinSteps gives
// the rate; it lies between the rates of a 15 and a 9 MHz clock, 62,500
// and 104,167 ns per microstep, with room for the timing of the move.
struct Table {
    uint16_t mscnt = 0;
    int8_t dir = 0;
    uint32_t stepNs = kStepNs;
};
static constexpr uint16_t kRateMinSteps = 64;
static constexpr uint32_t kStepNsMin = 50000;
static constexpr uint32_t kStepNsMax = 125000;

inline bool withinTolerance(int d) { return d <= (int)kTurnTolerance && d >= -(int)kTurnTolerance; }

// Turns the table to the nearest spot of coil c unless it stands within
// kTurnTolerance of one: a move at t.stepNs, MSCNT read back, then one
// correction at the rate that move showed; learns t.dir and t.stepNs.
// move(vactual, ms) runs VACTUAL for about ms and returns the microseconds
// it ran; read(v) reads MSCNT. False if MSCNT could not be read (t.mscnt
// is then the nominal end).
template <typename MoveFn, typename ReadFn>
bool turnTo(Table& t, Coil c, MoveFn move, ReadFn read) {
    int d = turnDistance(t.mscnt, c);
    if (withinTolerance(d)) return true;
    uint16_t from = t.mscnt;
    Move m = moveBy(d, t.dir, t.stepNs);
    uint32_t us = move(m.vactual, m.ms);
    uint32_t v = 0;
    if (!read(v)) {
        t.mscnt = (uint16_t)((from + d) & 1023);
        return false;
    }
    t.mscnt = (uint16_t)(v & 1023);
    uint16_t moved = stepsBetween(from, t.mscnt);
    int8_t dir = countDir(from, t.mscnt, m.vactual);
    if (dir != 0) t.dir = dir;
    if (moved >= kRateMinSteps && us != 0) {
        uint32_t ns = (uint32_t)((uint64_t)us * 1000u / moved);
        if (ns >= kStepNsMin && ns <= kStepNsMax) t.stepNs = ns;
    }
    int left = turnDistance(t.mscnt, c);
    if (withinTolerance(left)) return true;
    Move fix = moveBy(left, t.dir, t.stepNs);
    move(fix.vactual, fix.ms);
    if (!read(v)) {
        t.mscnt = (uint16_t)((t.mscnt + left) & 1023);
        return false;
    }
    t.mscnt = (uint16_t)(v & 1023);
    return true;
}

// The run time of a reversal: half a turn at kFlipVactual, in microseconds.
inline uint32_t flipUs(uint32_t stepNs) {
    return (uint32_t)((uint64_t)kFlipBy * stepNs * kTurnVactual / kFlipVactual / 1000u);
}

// A coil's voltage at PWM_OFS ofs (CS 31, no PWM_GRAD at rest): VS times
// ofs/256 times the sine table's peak 248/256 times the coil's share amp.
inline uint16_t coilMv(uint8_t ofs, uint16_t vsMv, uint16_t ampPermille) {
    uint64_t mv = (uint64_t)vsMv * ofs * 248u * ampPermille / (65536ull * 1000ull);
    return (uint16_t)mv;
}

// The highest PWM_OFS whose coil voltage stays at or below mv, at most 255.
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
