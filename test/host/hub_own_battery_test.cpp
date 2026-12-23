// Host test: the hub's own battery (src/display/HubBattery.h): the runtime
// left from the fuel gauge's steps on battery, none on the cable or while
// charging, none before kMinSpanMs and kMinDropPct, the recent drain within
// kWindowMs, older steps for a slow drain, a level that rises again on
// battery is no step.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -Werror -I src test/host/hub_own_battery_test.cpp -o /tmp/hob
//   /tmp/hob
#include <assert.h>
#include <stdio.h>

#include "../../src/display/HubBattery.h"

using display::HubBattery;

namespace {

constexpr uint32_t kMin = 60000;

HubBattery::Reading onBattery(uint8_t percent) {
    HubBattery::Reading r;
    r.present = true;
    r.percent = percent;
    r.mv = 3800;
    return r;
}

// A level that falls one percent every perPct minutes from start, read
// every 5 s from `from` on.
struct Drain {
    HubBattery& b;
    uint32_t from;
    uint8_t start;
    uint32_t perPct;
    uint32_t e = 0;

    // Feeds the readings up to `minutes` after `from`.
    void to(uint32_t minutes) {
        for (; e < minutes * kMin; e += 5000) {
            uint32_t steps = e / (perPct * kMin);
            b.feed(onBattery((uint8_t)(start > steps ? start - steps : 0)), from + e);
        }
    }
    uint32_t now() const { return from + e; }
};

}  // namespace

int main() {
    {
        // No reading yet.
        HubBattery b;
        assert(!b.state().known && b.state().runtimeMin == 0);
    }
    {
        // No cell: known, but no runtime.
        HubBattery b;
        HubBattery::Reading r;
        r.usb = true;
        b.feed(r, 1000);
        assert(b.state().known && !b.state().r.present && b.state().runtimeMin == 0);
    }
    {
        // One percent every 3 min from 80 %: the first step at 3 min, the
        // runtime once the steps span 10 min (3 to 15 min).
        HubBattery b;
        Drain d{b, 1000, 80, 3};
        d.to(15);
        assert(b.state().r.percent == 76 && b.state().runtimeMin == 0);
        d.to(16);
        assert(b.state().r.percent == 75 && b.state().runtimeMin == 75 * 3);
        // On for an hour: the steps of the last 30 min.
        d.to(60);
        assert(b.state().r.percent == 61 && b.state().runtimeMin == 61 * 3);
    }
    {
        // The drain doubles after 30 min: the runtime follows within 30 min.
        HubBattery b;
        Drain d{b, 1000, 90, 6};
        d.to(30);
        assert(b.state().r.percent == 86 && b.state().runtimeMin == 86 * 6);
        Drain fast{b, d.now(), 86, 3};
        fast.to(32);
        assert(b.state().r.percent == 76 && b.state().runtimeMin == 76 * 3);
    }
    {
        // A slow drain, one percent every 20 min: steps older than the
        // window once the window has too few.
        HubBattery b;
        Drain d{b, 1000, 50, 20};
        d.to(41);
        assert(b.state().r.percent == 48 && b.state().runtimeMin == 0);
        d.to(61);
        assert(b.state().r.percent == 47 && b.state().runtimeMin == 47 * 20);
    }
    {
        // A level that rises again on battery is no step; the runtime counts
        // from the lowest level.
        HubBattery b;
        Drain d{b, 1000, 80, 3};
        d.to(16);
        assert(b.state().runtimeMin == 75 * 3);
        b.feed(onBattery(78), d.now());
        assert(b.state().runtimeMin == 75 * 3);
        b.feed(onBattery(77), d.now() + 5000);
        assert(b.state().runtimeMin == 75 * 3);
    }
    {
        // On the cable and while charging: no runtime, the steps start anew.
        HubBattery b;
        Drain d{b, 1000, 80, 3};
        d.to(16);
        assert(b.state().runtimeMin);
        const uint32_t t = d.now();
        HubBattery::Reading r = onBattery(75);
        r.usb = true;
        r.charging = true;
        b.feed(r, t);
        assert(b.state().runtimeMin == 0 && b.state().r.charging && b.state().r.usb);
        r.charging = false;  // full, still on the cable
        b.feed(r, t + 5000);
        assert(b.state().runtimeMin == 0);
        // Back on battery: a new start, nothing from the old steps.
        Drain again{b, t + 10000, 75, 3};
        again.to(15);
        assert(b.state().r.percent == 71 && b.state().runtimeMin == 0);
        again.to(16);
        assert(b.state().r.percent == 70 && b.state().runtimeMin == 70 * 3);
    }
    {
        // Charging without USB power (as the PMU reports it): no runtime.
        HubBattery b;
        HubBattery::Reading r = onBattery(50);
        r.charging = true;
        b.feed(r, 1000);
        assert(b.state().runtimeMin == 0);
    }
    {
        // millis() wraps.
        HubBattery b;
        Drain d{b, 0xFFFFFFFFu - 5 * kMin, 80, 3};
        d.to(16);
        assert(b.state().runtimeMin == 75 * 3);
    }
    puts("hub_own_battery_test: ok");
    return 0;
}
