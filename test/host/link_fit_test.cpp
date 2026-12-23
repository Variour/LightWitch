// Host test: which part is older, the hub or the program on its cable
// (src/game/LinkFit.h, docs/usb-link.md "Which part is older"): from `link`,
// `needs` and `caps` of `link hello`, only where something does not fit.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/link_fit_test.cpp -lmbedcrypto -o /tmp/lft
//   /tmp/lft
#define FEATURE_DISPLAY 1  // the hub says it
#include <assert.h>
#include <stdio.h>

#include <string>

#include "../../src/game/Bridge.h"
#include "../../src/game/Link.h"

using namespace game;

namespace {

struct Port : Link::Writer {
    std::string out;
    int availableForWrite() override { return 4096; }
    void write(const char* data, size_t len) override { out.append(data, len); }
};

const uint8_t kGwMac[6] = {0x02, 0, 0, 0, 0, 0x01};

}  // namespace

int main() {
    Bridge bridge;
    Link link;
    Port port;
    uint32_t now = 1000;

    Bridge::Io bio;
    bio.send = [](const uint8_t*, size_t) {};
    bio.setChannel = [](uint8_t) {};
    bio.enterQuiet = [] {};
    bio.leaveQuiet = [] {};
    bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };
    Link::Io lio;
    lio.fwBuild = [] { return 1u; };
    static caps::Ident ident{};
    lio.ident = []() -> const caps::Ident& { return ident; };
    bridge.begin(bio, &link);
    link.begin(&bridge, &port, lio, kGwMac);

    auto say = [&](const std::string& line) {
        port.out.clear();
        for (char c : line + "\n") link.feedByte((uint8_t)c, now);
        now += 20;
        link.tick(now);
        return port.out;
    };
    auto hello = [&](const std::string& more, int version = 0) {
        say("{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":" + std::to_string(version) + ",\"id\":1" +
            more + "}");
        return link.fit(now);
    };

    // Nothing said yet.
    assert(link.fit(now) == LinkFit::Ok);
    // A program from before the fields, or with something else in them.
    assert(hello("") == LinkFit::Ok);
    assert(hello(",\"client\":\"game-console\",\"mode\":\"showtime\"") == LinkFit::Ok);
    assert(hello(",\"needs\":\"pause\",\"caps\":7") == LinkFit::Ok);
    assert(hello(",\"needs\":[],\"caps\":null") == LinkFit::Ok);
    assert(hello(",\"needs\":[3,null]") == LinkFit::Ok);
    // What it needs is there; a word it only knows may be missing here.
    assert(hello(",\"needs\":[\"pause\",\"multi\"]") == LinkFit::Ok);
    assert(hello(",\"caps\":[\"pause\",\"share\",\"later\"]") == LinkFit::Ok);
    // It needs a word this hub does not have: the hub is older, and the hello
    // is answered all the same.
    assert(hello(",\"needs\":[\"pause\",\"later\"],\"caps\":[\"pause\",\"share\"]") ==
           LinkFit::HubOld);
    assert(port.out.find("\"ev\":\"hello\"") != std::string::npos);
    assert(link.active());
    // It lists its words and does not know what the hub's keys do.
    assert(hello(",\"caps\":[\"pause\",\"votes\"]") == LinkFit::ProgramOld);
    assert(hello(",\"caps\":[]") == LinkFit::ProgramOld);
    // Both: the program stops on what it needs, that one counts.
    assert(hello(",\"needs\":[\"later\"],\"caps\":[]") == LinkFit::HubOld);
    // The next hello says it anew.
    assert(hello(",\"caps\":[\"pause\",\"share\"]") == LinkFit::Ok);

    // A program that stops on it says bye: named for two minutes more.
    assert(hello(",\"needs\":[\"later\"]") == LinkFit::HubOld);
    say("{\"ns\":\"link\",\"cmd\":\"bye\",\"id\":2}");
    for (int i = 0; i < 20 && link.active(); i++) link.tick(now += 50);
    assert(!link.active());
    assert(link.fit(now) == LinkFit::HubOld);
    assert(link.fit(now + 110000) == LinkFit::HubOld);
    assert(link.fit(now + 125000) == LinkFit::Ok);

    // Another link version gets its error, and the newer one is the program.
    now += 200000;
    link.tick(now);
    assert(hello("", 1) == LinkFit::HubOld);
    assert(port.out.find("\"code\":\"version\"") != std::string::npos);
    assert(!link.active());
    assert(hello("") == LinkFit::Ok && link.active());

    printf("link fit ok\n");
    return 0;
}
