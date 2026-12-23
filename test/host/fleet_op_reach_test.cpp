// Host test: which fleet commands a device acts on in a game session and
// parked (fleet::opReaches, src/fleet/FleetFrames.h). The hub's Ausschalten
// on a device's card reaches the device in a session and parked; the hub's
// Ausschalten for every device stays off in a session.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/fleet_op_reach_test.cpp -o /tmp/fort
//   /tmp/fort
#include <assert.h>
#include <stdio.h>

#include "../../src/fleet/FleetFrames.h"

using fleet::Op;
using fleet::opReaches;

static void outside() {
    // Active, not parked: every op.
    for (uint8_t o = 1; o <= fleet::kOpLast; o++) {
        assert(opReaches((Op)o, false, false, false));
        assert(opReaches((Op)o, false, false, true));
    }
}

static void inSession() {
    // Off aimed at the device (its card at the hub) reaches it; to every
    // device it does not.
    assert(opReaches(Op::Off, true, false, true));
    assert(!opReaches(Op::Off, true, false, false));
    // As before: brightness and the hub's ops except join.
    assert(opReaches(Op::Brightness, true, false, false));
    assert(opReaches(Op::Identify, true, false, true));
    assert(opReaches(Op::Reboot, true, false, true));
    assert(opReaches(Op::Forget, true, false, true));
    assert(!opReaches(Op::Join, true, false, true));
    assert(!opReaches(Op::Update, true, false, false));
    assert(!opReaches(Op::Charge, true, false, false));
    assert(!opReaches(Op::Ap, true, false, false));
    // The vibration level like the volume: to every device in a session too.
    assert(opReaches(Op::Vibration, true, false, false));
    assert(opReaches(Op::Volume, true, false, false));
}

static void parked() {
    // Off reaches a parked device, aimed or to every device.
    assert(opReaches(Op::Off, false, true, true));
    assert(opReaches(Op::Off, false, true, false));
    // As before: the hub's ops and update.
    assert(opReaches(Op::Update, false, true, false));
    assert(opReaches(Op::Park, false, true, true));
    assert(opReaches(Op::Identify, false, true, true));
    assert(!opReaches(Op::Charge, false, true, false));
    assert(!opReaches(Op::Brightness, false, true, false));
    assert(!opReaches(Op::Ap, false, true, false));
    assert(opReaches(Op::Vibration, false, true, false));
}

int main() {
    outside();
    inSession();
    parked();
    printf("fleet_op_reach_test: ok\n");
    return 0;
}
