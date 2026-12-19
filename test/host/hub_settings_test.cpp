// Host test for the client's settings on the hub (src/display/HubSettings.h):
// steps, a value picked at the hub, the client's answer and the fallback.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/display/HubSettings.h"

using display::HubSetting;
using display::HubSettings;

namespace {

HubSetting& add(HubSettings& s, const char* key, HubSetting::Type type, int16_t value) {
    HubSetting& x = s.item[s.count++];
    x = {};
    strncpy(x.key, key, sizeof(x.key) - 1);
    x.type = type;
    x.value = value;
    return x;
}

void steps() {
    HubSettings s;
    s.on = true;
    add(s, "voting", HubSetting::Type::Switch, 1);
    HubSetting& n = add(s, "perRound", HubSetting::Type::Number, 4);
    n.min = 1;
    n.max = 20;
    n.step = 2;
    HubSetting& c = add(s, "time", HubSetting::Type::Choice, 0);
    c.optCount = 3;
    assert(s.stepped(0, 1) == 0 && s.stepped(0, -1) == 0);
    assert(s.stepped(1, 1) == 6 && s.stepped(1, -1) == 2);
    n.value = 19;
    assert(s.stepped(1, 1) == 20);
    n.value = 2;
    assert(s.stepped(1, -1) == 1);
    assert(s.stepped(2, -1) == 0 && s.stepped(2, 1) == 1);
    c.value = 2;
    assert(s.stepped(2, 1) == 2);
    assert(HubSettings::clamp(c, 9) == 2 && HubSettings::clamp(c, -1) == 0);
    assert(s.indexOf("time") == 2 && s.indexOf("nope") == -1);
}

void pickAndAnswer() {
    HubSettings s;
    s.on = true;
    add(s, "voting", HubSetting::Type::Switch, 1);
    // Picked at the hub: shown at once, waiting for the client.
    assert(s.pick(0, 0, 1000));
    assert(s.item[0].waiting && s.shown(0) == 0 && s.item[0].value == 1);
    assert(!s.pick(0, 0, 1100));  // the same value again changes nothing
    // The client takes it.
    s.confirm(0, 0);
    assert(!s.item[0].waiting && s.shown(0) == 0);
    // The client turns the next one down: its value stays.
    assert(s.pick(0, 1, 2000));
    s.confirm(0, 0);
    assert(!s.item[0].waiting && s.shown(0) == 0);
    // No answer: back to the client's value after kWaitMs.
    assert(s.pick(0, 1, 3000));
    assert(!s.expire(3000 + HubSettings::kWaitMs - 1) && s.shown(0) == 1);
    assert(s.expire(3000 + HubSettings::kWaitMs) && s.shown(0) == 0);
    // Out of range or past the list: nothing.
    assert(!s.pick(5, 1, 4000));
    uint16_t gen = s.gen;
    s.clear();
    assert(!s.on && s.count == 0 && s.gen != gen);
}

}  // namespace

int main() {
    steps();
    pickAndAnswer();
    printf("hub_settings_test: ok\n");
    return 0;
}
