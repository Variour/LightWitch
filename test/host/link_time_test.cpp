// Host test: the laptop's time in `link hello` (docs/usb-link.md). A hub hands
// it on as seconds since 1970; without the field, or with something else in
// it, the hub's clock stays as it is and the hello is answered all the same.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src
//       test/host/link_time_test.cpp -lmbedcrypto -o /tmp/ltt
//   /tmp/ltt
#define FEATURE_DISPLAY 1  // the field is the hub's
#include <assert.h>
#include <stdio.h>

#include <string>
#include <vector>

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
    std::vector<uint32_t> heard;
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
    lio.wallTime = [&](uint32_t t) { heard.push_back(t); };
    bridge.begin(bio, &link);
    link.begin(&bridge, &port, lio, kGwMac);

    auto hello = [&](const char* more) {
        port.out.clear();
        const std::string line =
            std::string("{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0,\"id\":1") + more + "}\n";
        for (char c : line) link.feedByte((uint8_t)c, now);
        now += 20;
        link.tick(now);
        assert(port.out.find("\"ev\":\"hello\"") != std::string::npos);
    };

    hello(",\"time\":1797897600");
    assert(heard.size() == 1 && heard[0] == 1797897600u);
    // Each hello counts, a cable that stays plugged in keeps the clock right.
    hello(",\"client\":\"buzzer-bridge\",\"time\":1797897660");
    assert(heard.size() == 2 && heard[1] == 1797897660u);
    // Left out, a word, a negative number, nothing.
    hello("");
    hello(",\"time\":\"12:00\"");
    hello(",\"time\":-5");
    hello(",\"time\":null");
    assert(heard.size() == 2);

    printf("link time ok\n");
    return 0;
}
