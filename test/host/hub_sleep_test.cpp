// Host test of the hub that dims and switches itself off
// (src/display/HubSleep.h).
#include <assert.h>
#include <stdio.h>

#include "display/HubSleep.h"

using display::HubSleep;
using In = HubSleep::In;
using S = HubSleep::State;

namespace {

constexpr uint32_t kMin = 60000, kHour = 60 * kMin;

In onCell() {
    In in;
    in.cell = true;
    return in;
}

// Ticks once a second from `from` for ms, the last state.
S run(HubSleep& h, const In& in, uint32_t from, uint32_t ms) {
    S s = S::Awake;
    for (uint32_t t = 0; t <= ms; t += 1000) s = h.tick(in, from + t);
    return s;
}

void wholeWay(uint32_t t0) {
    HubSleep h;
    const In in = onCell();
    h.tick(in, t0);
    assert(h.tick(in, t0 + HubSleep::kDimMs - 1) == S::Awake);
    assert(h.tick(in, t0 + HubSleep::kDimMs) == S::Dim);
    assert(h.tick(in, t0 + HubSleep::kOffMs - HubSleep::kLastMs - 1) == S::Dim);
    assert(h.tick(in, t0 + HubSleep::kOffMs - HubSleep::kLastMs) == S::Last);
    assert(h.left(t0 + HubSleep::kOffMs - HubSleep::kLastMs) == 60);
    assert(h.left(t0 + HubSleep::kOffMs - 1) == 1);
    assert(h.tick(in, t0 + HubSleep::kOffMs - 1) == S::Last);
    assert(h.tick(in, t0 + HubSleep::kOffMs) == S::Off);
    assert(h.left(t0 + HubSleep::kOffMs) == 0);
    // The board stayed on: from the start.
    h.touch(t0 + HubSleep::kOffMs + 5);
    assert(h.tick(in, t0 + HubSleep::kOffMs + 1000) == S::Awake);
}

void touches() {
    HubSleep h;
    const In in = onCell();
    h.tick(in, 0);
    assert(!h.touch(5000));  // a normal tap
    assert(h.tick(in, 5000 + HubSleep::kDimMs) == S::Dim);
    assert(h.touch(5001 + HubSleep::kDimMs));   // only wakes
    assert(!h.touch(5002 + HubSleep::kDimMs));  // the next one taps
    const uint32_t t = 5002 + HubSleep::kDimMs;
    assert(h.tick(in, t + HubSleep::kOffMs - 1) == S::Last);
    assert(h.touch(t + HubSleep::kOffMs - 1) && h.state() == S::Awake);
}

void sessionStaysOn() {
    HubSleep h;
    In in = onCell();
    in.session = true;
    assert(run(h, in, 0, 9 * kMin) == S::Awake);
    assert(run(h, in, 9 * kMin, 26 * kHour) == S::Dim);
    // A round, a call: bright at once, and dark again 10 minutes after it.
    in.round = true;
    assert(run(h, in, 30 * kHour, 3 * kHour) == S::Awake);
    in.round = false;
    assert(run(h, in, 33 * kHour, 9 * kMin) == S::Awake);
    assert(run(h, in, 33 * kHour + 9 * kMin, 2 * kMin) == S::Dim);
    in.calls++;
    assert(h.tick(in, 34 * kHour) == S::Awake);
    // The two hours run from its end.
    assert(run(h, in, 34 * kHour, 5 * kHour) == S::Dim);
    in.session = false;
    assert(h.tick(in, 40 * kHour) == S::Awake);
    assert(run(h, in, 40 * kHour, 2 * kHour - kMin - 1000) == S::Dim);
    assert(run(h, in, 42 * kHour - kMin, 30000) == S::Last);
}

void keepsAwake() {
    // A laptop, an update, deleting, the USB drive: bright all the time.
    HubSleep h;
    In in = onCell();
    in.busy = true;
    assert(run(h, in, 0, 5 * kHour) == S::Awake);
    in.busy = false;
    assert(run(h, in, 5 * kHour, 9 * kMin) == S::Awake);
    // On the charger a hub with a battery stays bright; the pull starts the
    // time.
    in.usb = true;
    assert(run(h, in, 6 * kHour, 5 * kHour) == S::Awake);
    in.usb = false;
    assert(run(h, in, 11 * kHour, 11 * kMin) == S::Dim);
    // Something comes in the last minute: it stays on.
    assert(run(h, in, 11 * kHour + 11 * kMin, 2 * kHour - 11 * kMin - 5000) == S::Last);
    in.busy = true;
    assert(h.tick(in, 13 * kHour) == S::Awake);
}

void withoutBattery() {
    // On the cable only: dark, never off, also past the wrap of millis().
    HubSleep h;
    In in;
    in.usb = true;
    uint32_t t = 0xFFFFFFFFu - 3 * kHour;
    h.tick(in, t);
    assert(run(h, in, t, 9 * kMin) == S::Awake);
    for (uint32_t i = 0; i < 60 * 24 * 60; i++) {  // 60 days
        t += kMin;
        const S s = h.tick(in, t);
        assert(s == (i < 9 ? S::Awake : S::Dim));
    }
    assert(h.touch(t));
}

}  // namespace

int main() {
    wholeWay(0);
    wholeWay(1234567);
    wholeWay(0xFFFFFFFFu - 5 * kMin);  // millis() wraps on the way
    wholeWay(0xFFFFFFFFu - HubSleep::kOffMs + 30000);
    touches();
    sessionStaysOn();
    keepsAwake();
    withoutBattery();
    puts("hub_sleep_test ok");
}
