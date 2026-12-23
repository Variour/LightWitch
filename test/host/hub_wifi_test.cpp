// Host test: when a hub tries its stored WiFi networks (src/mesh/HubWifi.h).
// Build and run from the repository root:
//   g++ -std=c++17 -Wall -Wextra -I src test/host/hub_wifi_test.cpp -o /tmp/hwt
//   /tmp/hwt
#include <assert.h>
#include <stdio.h>

#include <vector>

#include "../../src/mesh/HubWifi.h"

using hubwifi::Env;
using hubwifi::Retry;

namespace {

// Runs t ms in 100 ms steps; each started round takes roundMs. Returns the
// start times of the rounds.
std::vector<uint32_t> run(Retry& r, uint32_t& now, uint32_t ms, uint32_t roundMs, bool may = true,
                          bool connectAtRound = false) {
    std::vector<uint32_t> starts;
    uint32_t roundEnd = 0;
    bool connected = false;
    for (uint32_t end = now + ms; now < end; now += 100) {
        Env e;
        e.connected = connected;
        e.trying = roundEnd && now <= roundEnd;
        e.may = may;
        if (r.tick(e, now)) {
            starts.push_back(now);
            roundEnd = now + roundMs;
            if (connectAtRound) connected = true;
        }
    }
    return starts;
}

}  // namespace

int main() {
    // Never at start: the first round 5 s after it.
    {
        Retry r;
        uint32_t now = 1000;
        r.begin(now);
        std::vector<uint32_t> s = run(r, now, 4800, 0);
        assert(s.empty());
        s = run(r, now, 400, 0);
        assert(s.size() == 1 && s[0] == 6000);
    }
    // Often at first, then less often; the pause counts from the end of a round.
    {
        Retry r;
        uint32_t now = 0;
        r.begin(now);
        std::vector<uint32_t> s = run(r, now, 3600000, 10000);
        assert(s.size() >= 7);
        assert(s[0] == 5000);
        assert(s[1] == s[0] + 10000 + 30000);
        assert(s[2] == s[1] + 10000 + 30000);
        assert(s[3] == s[2] + 10000 + 60000);
        assert(s[4] == s[3] + 10000 + 120000);
        assert(s[5] == s[4] + 10000 + 300000);
        assert(s[6] == s[5] + 10000 + 600000);
        assert(s[7] == s[6] + 10000 + 600000);
    }
    // Not while it may not (session, better hub, busy radio): the due round
    // starts once it may.
    {
        Retry r;
        uint32_t now = 0;
        r.begin(now);
        std::vector<uint32_t> s = run(r, now, 60000, 1000, false);
        assert(s.empty());
        s = run(r, now, 1000, 1000, true);
        assert(s.size() == 1 && s[0] == 60000);
    }
    // Connected: no rounds; a dropped connection starts often again.
    {
        Retry r;
        uint32_t now = 0;
        r.begin(now);
        std::vector<uint32_t> s = run(r, now, 600000, 10000, true, true);
        assert(s.size() == 1);
        s = run(r, now, 4900, 10000);
        assert(s.empty());
        s = run(r, now, 100000, 10000);
        assert(s.size() >= 2 && s[1] == s[0] + 10000 + 30000);
    }
    printf("hub_wifi_test: ok\n");
    return 0;
}
