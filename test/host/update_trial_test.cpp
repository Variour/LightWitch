// Host test of a new firmware's trial (src/update/Trial.h) and of the rule
// which filesystem belongs to a firmware (src/update/WebUi.h).
#include <assert.h>
#include <stdio.h>

#include "update/Trial.h"
#include "update/WebUi.h"

using upd::Trial;
using End = Trial::End;

namespace {

constexpr uint8_t kHub = upd::kPartRadio | upd::kPartScreen | upd::kPartTouch;

void passesOnceEverythingAnswered() {
    Trial t;
    assert(t.tick(kHub, upd::kPartRadio, 1000) == End::Running);
    assert(t.tick(kHub, upd::kPartScreen, 5000) == End::Running);
    assert(t.tick(kHub, upd::kPartTouch, 19999) == End::Running);
    // Each part once is enough.
    assert(t.tick(kHub, 0, 20000) == End::Passed);
    assert(t.seen() == kHub);
}

void aLatePartIsWaitedFor() {
    Trial t;
    assert(t.tick(kHub, upd::kPartRadio | upd::kPartScreen, 20000) == End::Running);
    assert(t.tick(kHub, 0, 59999) == End::Running);
    assert(t.tick(kHub, upd::kPartTouch, 60000) == End::Passed);
    Trial u;
    assert(u.tick(kHub, upd::kPartRadio | upd::kPartScreen, 60000) == End::Failed);
}

void onlyWhatWorkedBefore() {
    // The previous firmware did not say: what the board has for certain.
    assert(Trial::needs(0xFF, kHub) == kHub);
    // A hub without working touch, a Rev 2 without Hall sensors.
    assert(Trial::needs(upd::kPartRadio | upd::kPartScreen, kHub) ==
           (upd::kPartRadio | upd::kPartScreen));
    const uint8_t keys = upd::kPartRadio | upd::kPartKeys;
    Trial t;
    assert(t.tick(Trial::needs(keys, keys), keys, 20000) == End::Passed);
    Trial u;
    assert(u.tick(Trial::needs(keys | upd::kPartHall, keys), keys, 60000) == End::Failed);
}

void whichFilesystemIsMissing() {
    // The version file (CI) next to the web UI's page.
    assert(!upd::webUiMissing("1.1.0", "1.1.0", true));
    assert(!upd::webUiMissing("1.1.0", "1.1.0\n", true));
    assert(upd::webUiMissing("1.1.0", "1.0.0", true));  // still the old one
    assert(upd::webUiMissing("1.1.0", "", false));      // cut off, formatted
    assert(!upd::webUiMissing("1.1.0", "", true));      // written before there was the file
    assert(upd::webUiMissing("1.0.0-pr.618.508", "1.0.0-pr.618.507", true));
    // A local build has no release to load it from.
    assert(!upd::webUiMissing("1.0.0-dev", "1.0.0", true));
    assert(!upd::webUiMissing("1.0.0-dev", "", false));
}

}  // namespace

int main() {
    passesOnceEverythingAnswered();
    aLatePartIsWaitedFor();
    onlyWhatWorkedBefore();
    whichFilesystemIsMissing();
    printf("update_trial_test ok\n");
    return 0;
}
