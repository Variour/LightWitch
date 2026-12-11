#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A WS2812/SK6812 frame as an SPI bit stream, for an output that sends the
// whole frame by DMA (SpiLedOutput). At kClockHz one SPI bit lasts 400 ns;
// each data bit goes out as three of them, MSB first: 1 = 110 (800 ns high,
// 400 ns low), 0 = 100 (400 ns high, 800 ns low), the timing the RMT output
// of Adafruit NeoPixel sends (10 MHz, 8 + 4 and 4 + 8 ticks). The stream
// starts with kLeadBytes zero bytes, a reset-length low, and ends low.
namespace spiwire {

static constexpr uint32_t kClockHz = 2500000;
static constexpr uint32_t kBitNs = 400;      // one SPI bit at kClockHz
static constexpr size_t kBytesPerByte = 3;   // SPI bytes per data byte
static constexpr size_t kLeadBytes = 32;     // 32 x 8 x 400 ns = 102.4 us low
static constexpr uint32_t kResetNs = 80000;  // SK6812 reset: low for 80 us or more
static_assert(kLeadBytes * 8 * kBitNs >= kResetNs, "the lead is a reset");

// SPI bytes for a frame of n data bytes.
constexpr size_t frameBytes(size_t n) { return kLeadBytes + n * kBytesPerByte; }

// Data byte v as kBytesPerByte SPI bytes.
inline void encodeByte(uint8_t v, uint8_t* out) {
    uint32_t bits = 0;
    for (int k = 7; k >= 0; k--) bits = (bits << 3) | (((v >> k) & 1u) ? 0b110u : 0b100u);
    out[0] = (uint8_t)(bits >> 16);
    out[1] = (uint8_t)(bits >> 8);
    out[2] = (uint8_t)bits;
}

// n data bytes in wire order into out (frameBytes(n) bytes).
inline void encode(const uint8_t* data, size_t n, uint8_t* out) {
    memset(out, 0, kLeadBytes);
    for (size_t i = 0; i < n; i++) encodeByte(data[i], out + kLeadBytes + i * kBytesPerByte);
}

}  // namespace spiwire
