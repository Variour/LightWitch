// Host test: WS2812/SK6812 frames as an SPI bit stream (led/SpiWire.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/spi_wire_test.cpp -o /tmp/swt
//   /tmp/swt
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include <vector>

#include "../../src/led/SpiWire.h"

// The RMT output of Adafruit NeoPixel (esp.c, 10 MHz): 1 = 8 ticks high,
// 4 low; 0 = 4 high, 8 low.
static constexpr uint32_t kRmtTickNs = 100;
static constexpr uint32_t kOneHighNs = 8 * kRmtTickNs, kOneLowNs = 4 * kRmtTickNs;
static constexpr uint32_t kZeroHighNs = 4 * kRmtTickNs, kZeroLowNs = 8 * kRmtTickNs;

// SK6812MINI-E data sheet: a high pulse up to 450 ns is a 0, from 450 ns a 1.
static constexpr uint32_t kOneFromNs = 450;

// The line level of every SPI bit, MSB first.
static std::vector<uint8_t> levels(const std::vector<uint8_t>& spi) {
    std::vector<uint8_t> l;
    for (uint8_t b : spi)
        for (int k = 7; k >= 0; k--) l.push_back((b >> k) & 1);
    return l;
}

// Reads the line like the first LED: a reset low first, then one bit per
// high pulse. Checks each pulse against the RMT timing and returns the bytes.
static std::vector<uint8_t> decode(const std::vector<uint8_t>& spi) {
    std::vector<uint8_t> l = levels(spi);
    size_t i = 0;
    while (i < l.size() && l[i] == 0) i++;
    assert(i * spiwire::kBitNs >= spiwire::kResetNs);  // a reset before the first bit
    std::vector<uint8_t> out;
    uint8_t byte = 0;
    int nbits = 0;
    while (i < l.size()) {
        size_t hi = 0, lo = 0;
        while (i < l.size() && l[i] == 1) hi++, i++;
        while (i < l.size() && l[i] == 0) lo++, i++;
        uint32_t hiNs = (uint32_t)hi * spiwire::kBitNs, loNs = (uint32_t)lo * spiwire::kBitNs;
        bool one = hiNs >= kOneFromNs;
        if (one)
            assert(hiNs == kOneHighNs && loNs >= kOneLowNs);
        else
            assert(hiNs == kZeroHighNs && loNs >= kZeroLowNs);
        if (i < l.size()) assert(hiNs + loNs == kOneHighNs + kOneLowNs);  // 1.2 us a bit
        byte = (uint8_t)(byte << 1 | (one ? 1 : 0));
        if (++nbits == 8) {
            out.push_back(byte);
            byte = 0;
            nbits = 0;
        }
    }
    assert(nbits == 0);
    assert(l.back() == 0);  // the line stays low after the frame
    return out;
}

int main() {
    static_assert(kZeroHighNs == spiwire::kBitNs, "0: one SPI bit high");
    static_assert(kOneHighNs == 2 * spiwire::kBitNs, "1: two SPI bits high");
    static_assert(1000000000u / spiwire::kClockHz == spiwire::kBitNs, "bit time");

    // Every byte value.
    for (int v = 0; v < 256; v++) {
        uint8_t d = (uint8_t)v;
        std::vector<uint8_t> spi(spiwire::frameBytes(1));
        spiwire::encode(&d, 1, spi.data());
        std::vector<uint8_t> back = decode(spi);
        assert(back.size() == 1 && back[0] == d);
    }

    // A frame of 34 LEDs, at random, and a dark one.
    srand(7);
    for (int run = 0; run < 200; run++) {
        std::vector<uint8_t> data(34 * 3);
        for (uint8_t& b : data) b = run == 0 ? 0 : (uint8_t)rand();
        std::vector<uint8_t> spi(spiwire::frameBytes(data.size()));
        spiwire::encode(data.data(), data.size(), spi.data());
        assert(spi.size() == spiwire::kLeadBytes + 34 * 3 * 3);
        assert(decode(spi) == data);
    }

    printf("spi wire: ok\n");
    return 0;
}
