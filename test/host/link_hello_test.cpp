// Host test: the `link hello` reply of a hub reaches the port. It is the
// longest queued event line (game::kEventLineMax); the extension here names
// as many namespaces and caps as the hub's link chain (hub, config, fleet,
// test, core, mesh; cap settings) plus one of each to spare, with the
// longest id, version, board and uptime.
// Build and run from the repository root (ArduinoJson 7 on the include path):
//   g++ -std=c++17 -Wall -Wextra -I src -I <ArduinoJson>/src test/host/link_hello_test.cpp -o /tmp/lht
//   /tmp/lht
#include <assert.h>
#include <stdio.h>
#include <string.h>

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

// The hub's link chain as far as the hello reply goes, and one more of each.
struct HubLike : Link::Extension {
    Scope scope(const char* ns) const override {
        return strcmp(ns, "hub") == 0 ? Scope::Bridge : Scope::None;
    }
    const char* names() const override { return "hub, config, fleet, test, core, mesh, spare"; }
    void addSpaces(JsonObject spaces) override {
        for (const char* ns : {"hub", "config", "fleet", "test", "core", "mesh", "spare"})
            spaces[ns] = 255;
    }
    void addCaps(JsonArray caps) override {
        caps.add("settings");
        caps.add("sparecap");
    }
    void command(Link&, const char*, const char*, JsonObjectConst, const ReqId&,
                 uint32_t) override {}
    void onHello() override {}
    void flushTable(Link&, uint32_t) override {}
};

// The line of the hello reply in what the port got, "" when none came.
std::string helloLine(const std::string& out) {
    size_t at = out.find("{\"ns\":\"link\",\"ev\":\"hello\"");
    if (at == std::string::npos) return "";
    size_t end = out.find('\n', at);
    return out.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

}  // namespace

int main() {
    static const uint8_t kMac[6] = {0x10, 0xbd, 0xa3, 0xf3, 0xc5, 0x68};
    Bridge bridge;
    Bridge::Io bio;
    bio.send = [](const uint8_t*, size_t) {};
    bio.setChannel = [](uint8_t) {};
    bio.enterQuiet = [] {};
    bio.leaveQuiet = [] {};
    bio.randomRange = [](uint32_t lo, uint32_t) { return lo; };

    Link link;
    Port port;
    HubLike ext;
    caps::Ident ident{};
    ident.fw.major = 255;
    ident.fw.minor = 255;
    ident.fw.patch = 255;
    ident.fw.channel = (uint8_t)fwver::Channel::Pr;
    ident.fw.pr = 65535;
    ident.fw.run = 4294967295u;
    ident.board = caps::kBoardHubC5;
    ident.caps = 0xFFFFFFFFu;
    Link::Io lio;
    lio.fwBuild = [] { return 0xFFFFFFFFu; };
    lio.ident = [&ident]() -> const caps::Ident& { return ident; };
    bridge.begin(bio, &link);
    link.begin(&bridge, &port, lio, kMac);
    link.setExtension(&ext);
    link.setHub(true);

    // A string id of the longest kind, at the longest uptime.
    const char cmd[] = "{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0,\"id\":\"abcdefghijklmnop\"}\n";
    const uint32_t now = 4294967295u;
    for (const char* c = cmd; *c; c++) link.feedByte((uint8_t)*c, now);
    link.tick(now);

    std::string line = helloLine(port.out);
    printf("hello reply: %zu bytes, limit %u\n", line.size(), (unsigned)kEventLineMax);
    assert(!line.empty() && "the hello reply reaches the port");
    assert(link.helloDone());
    assert(link.dropped() == 0);
    assert(line.find("\"settings\"") != std::string::npos);
    assert(line.find("\"spare\"") != std::string::npos);
    // Room to grow: the reply stays 64 bytes below the limit.
    assert(line.size() + 64 <= kEventLineMax);

    // The mode the program names (docs/usb-link.md); "powerpoint" is read as
    // Präsentation, anything else as none.
    assert(link.mode() == Link::Mode::None);
    struct Case {
        const char* mode;
        Link::Mode want;
    };
    for (const Case& c :
         {Case{"presentation", Link::Mode::Presentation},
          Case{"powerpoint", Link::Mode::Presentation}, Case{"showtime", Link::Mode::Showtime},
          Case{"api", Link::Mode::Api}, Case{"direct", Link::Mode::None}}) {
        std::string again = "{\"ns\":\"link\",\"cmd\":\"hello\",\"link\":0,\"id\":2,\"mode\":\"";
        again += c.mode;
        again += "\"}\n";
        for (char ch : again) link.feedByte((uint8_t)ch, now);
        link.tick(now);
        assert(link.mode() == c.want);
    }
    printf("link_hello_test: ok\n");
    return 0;
}
