// Host test: the shares of the Ergebnisbalken (src/display/HubShares.h):
// whole percent that add up to 100.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_shares_test.cpp -o /tmp/hsh && /tmp/hsh
#include <assert.h>
#include <stdio.h>

#include "../../src/display/HubShares.h"

int main() {
    uint8_t pct[5] = {9, 9, 9, 9, 9};
    const uint16_t none[4] = {0, 0, 0, 0};
    display::shares(none, 4, pct);
    assert(!pct[0] && !pct[1] && !pct[2] && !pct[3] && pct[4] == 9);

    const uint16_t thirds[3] = {1, 1, 1};
    display::shares(thirds, 3, pct);
    assert(pct[0] == 34 && pct[1] == 33 && pct[2] == 33);

    const uint16_t one[2] = {0, 7};
    display::shares(one, 2, pct);
    assert(pct[0] == 0 && pct[1] == 100);

    // Every mix of up to 12 answers on five keys adds up.
    for (uint16_t a = 0; a <= 12; a++)
        for (uint16_t b = 0; a + b <= 12; b++)
            for (uint16_t c = 0; a + b + c <= 12; c++) {
                const uint16_t n[5] = {a, b, c, (uint16_t)(12 - a - b - c), 1};
                display::shares(n, 5, pct);
                assert(pct[0] + pct[1] + pct[2] + pct[3] + pct[4] == 100);
            }
    puts("ok");
    return 0;
}
