// Host test of the settings a device reports to the hub
// (src/fleet/SettingsReport.h): the vibration level rides in flags beside
// the known and piezo bits, and a report of older firmware has none.
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/settings_report_test.cpp -o /tmp/srt
//   /tmp/srt
#include <assert.h>
#include <stdio.h>

#include "../../src/fleet/SettingsReport.h"

int main() {
    // Older firmware: known and piezo, no driver, no level.
    fleet::SettingsReport old{};
    old.flags = fleet::kSetKnown | fleet::kSetPiezo;
    assert(!(old.flags & fleet::kSetVibe) && fleet::vibeLevel(old.flags) == 0);

    // Each level 0-3 comes back; a new level replaces the one before.
    for (uint8_t l = 0; l <= 3; l++) {
        fleet::SettingsReport r{};
        r.flags = fleet::kSetKnown | fleet::kSetPiezo;
        fleet::setVibe(r, 3);
        fleet::setVibe(r, l);
        assert((r.flags & fleet::kSetKnown) && (r.flags & fleet::kSetPiezo));
        assert((r.flags & fleet::kSetVibe) && fleet::vibeLevel(r.flags) == l);
    }

    // The level keeps to its two bits.
    fleet::SettingsReport r{};
    fleet::setVibe(r, 7);
    assert(fleet::vibeLevel(r.flags) == 3);
    assert(!(r.flags & (fleet::kSetKnown | fleet::kSetPiezo)) && !(r.flags & 0xE0));

    printf("settings_report_test: ok\n");
    return 0;
}
