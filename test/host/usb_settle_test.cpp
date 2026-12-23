// Host test: USB power counts once the charger's power-good bit held
// fleet::kUsbSettleMs (fleet/UsbSettle.h, #580).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/usb_settle_test.cpp -o /tmp/us
//   /tmp/us
#include <assert.h>
#include <stdio.h>

#include "../../src/fleet/UsbSettle.h"

using fleet::kUsbSettleMs;
using fleet::UsbSettle;

int main() {
    // The first reading counts at once: a device started on the cable.
    {
        UsbSettle u;
        assert(u.feed(true, 1000));
        UsbSettle v;
        assert(!v.feed(false, 1000));
    }
    // Plugged in: USB counts after kUsbSettleMs, not before.
    {
        UsbSettle u;
        uint32_t t = 0;
        assert(!u.feed(false, t));
        t += 100;
        assert(!u.feed(true, t));
        assert(!u.feed(true, t + kUsbSettleMs - 1));
        assert(u.feed(true, t + kUsbSettleMs));
        // Pulled: the same wait the other way.
        t += kUsbSettleMs + 100;
        assert(u.feed(false, t));
        assert(u.feed(false, t + kUsbSettleMs - 1));
        assert(!u.feed(false, t + kUsbSettleMs));
    }
    // Wal's loose plug (#580): power good toggles every 200-600 ms. The
    // settled value never changes.
    {
        UsbSettle u;
        uint32_t t = 0;
        assert(!u.feed(false, t));
        const uint32_t gaps[] = {200, 600, 350, 420, 250, 590, 300, 480};
        bool raw = false;
        for (int round = 0; round < 20; round++) {
            for (uint32_t g : gaps) {
                // Polled every 50 ms between the edges.
                for (uint32_t s = 0; s < g; s += 50) assert(!u.feed(raw, t + s));
                t += g;
                raw = !raw;
            }
        }
        // Once it stays in, it counts.
        assert(!u.feed(true, t));
        assert(u.feed(true, t + kUsbSettleMs));
    }
    // A short drop while plugged in keeps USB.
    {
        UsbSettle u;
        assert(u.feed(true, 0));
        assert(u.feed(false, 5000));
        assert(u.feed(false, 5000 + kUsbSettleMs - 1));
        assert(u.feed(true, 5000 + kUsbSettleMs));
        assert(u.feed(true, 5000 + 3 * kUsbSettleMs));
    }
    printf("usb_settle_test: ok\n");
    return 0;
}
