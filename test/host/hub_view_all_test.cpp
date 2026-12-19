// Host test: the devices and the other hubs as one list (src/display/HubView.h),
// as the technical log and the cards look them up.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_view_all_test.cpp -o /tmp/hva
//   /tmp/hva
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/display/HubView.h"

using display::HubDev;
using display::HubView;

static HubDev dev(uint8_t last, uint16_t n) {
    HubDev d;
    memset(&d, 0, sizeof(d));
    static const uint8_t base[6] = {0xA0, 0xB1, 0xC2, 0xD3, 0xE4, 0x00};
    memcpy(d.mac, base, 6);
    d.mac[5] = last;
    d.n = n;
    return d;
}

int main() {
    HubView v;
    v.devCount = 0;
    v.hubCount = 0;
    assert(v.allCount() == 0);
    v.dev[v.devCount++] = dev(1, 1);
    v.dev[v.devCount++] = dev(2, 2);
    v.hubs[v.hubCount++] = dev(9, 0);
    assert(v.allCount() == 3);
    assert(v.all(0).mac[5] == 1 && v.all(1).mac[5] == 2 && v.all(2).mac[5] == 9);
    // A hub is found by anyByMac, not by byMac.
    assert(!v.byMac(v.hubs[0].mac));
    assert(v.anyByMac(v.hubs[0].mac) == &v.hubs[0]);
    assert(v.anyByMac(v.dev[1].mac) == &v.dev[1]);
    const uint8_t none[6] = {1, 2, 3, 4, 5, 6};
    assert(!v.anyByMac(none));
    printf("hub_view_all_test: ok\n");
    return 0;
}
