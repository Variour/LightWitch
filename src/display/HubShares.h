#pragma once
#include <stdint.h>

namespace display {

// The shares of n answers (at most 5) in whole percent that add up to 100
// (largest remainder); without an answer all 0. For the Ergebnisbalken of
// the round in Jetzt and of a round that is over.
inline void shares(const uint16_t* count, uint8_t n, uint8_t* pct) {
    uint32_t all = 0, rest[5] = {};
    if (n > 5) n = 5;
    for (uint8_t i = 0; i < n; i++) {
        pct[i] = 0;
        all += count[i];
    }
    if (!all) return;
    int16_t left = 100;
    for (uint8_t i = 0; i < n; i++) {
        pct[i] = (uint8_t)(count[i] * 100u / all);
        rest[i] = count[i] * 100u % all;
        left -= pct[i];
    }
    for (; left > 0; left--) {
        uint8_t b = 0;
        for (uint8_t i = 1; i < n; i++)
            if (rest[i] > rest[b]) b = i;
        pct[b]++;
        rest[b] = 0;
    }
}

}  // namespace display
