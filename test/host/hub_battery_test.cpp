// Host test: one rule for a device that runs low on the hub
// (HubView::batteryLow, src/display/HubView.h). The header's count, the
// device list's amber battery and the tutor hubs' count all take it.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/display/HubView.h"

using display::HubDev;
using display::HubView;

namespace {

HubDev dev(uint8_t battery) {
    HubDev d;
    memset(&d, 0, sizeof(d));
    d.state = HubDev::State::Playing;
    d.battery = battery;
    return d;
}

}  // namespace

int main() {
    assert(HubView::batteryLow(dev(HubView::kLowBattery - 1)));
    assert(!HubView::batteryLow(dev(HubView::kLowBattery)));
    assert(!HubView::batteryLow(dev(game::kNoBattery)));

    // On a cable: USB power, a computer on the data lines, charging mode.
    HubDev d = dev(5);
    d.usb = true;
    assert(!HubView::batteryLow(d) && d.onUsb());
    d = dev(5);
    d.usbData = true;
    assert(!HubView::batteryLow(d) && d.onUsb());
    d = dev(5);
    d.state = HubDev::State::Charging;
    assert(!HubView::batteryLow(d) && d.onUsb());

    // Not heard for a while: its last level counts no more.
    d = dev(5);
    d.state = HubDev::State::Gone;
    assert(!HubView::batteryLow(d));
    // Away from the session, still heard by the fleet: it counts.
    d = dev(5);
    d.state = HubDev::State::Away;
    assert(HubView::batteryLow(d));

    puts("hub_battery_test: ok");
    return 0;
}
