// Host test for the hub's factory name and the host name from a device name.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../../src/config/HostName.h"
#include "../../src/display/HubName.h"

namespace {

void host(const char* name, const char* want) {
    char out[64];
    hostname::fromName(name, out, sizeof(out));
    if (strcmp(out, want) != 0) {
        printf("host(\"%s\") = \"%s\", want \"%s\"\n", name, out, want);
        assert(false);
    }
}

void hostNames() {
    host("light-f3c364", "light-f3c364");
    host("Hubi", "hubi");
    host("HubiQui", "hubiqui");
    host("Hübi Zwei", "huebi-zwei");
    host("Löwe", "loewe");
    host("Straße", "strasse");
    host(" -Hub_ 2.- ", "hub-2");
    host("Hub 🙂", "hub");
    host("éé", "lightwitch");
    host("", "lightwitch");
    char small[5];
    hostname::fromName("Hubertine", small, sizeof(small));
    assert(strcmp(small, "hube") == 0);
}

void factoryNames() {
    const uint8_t a[6] = {0x10, 0x20, 0x30, 0xf3, 0xc3, 0x64};
    const uint8_t b[6] = {0x10, 0x20, 0x30, 0xf3, 0xc5, 0x68};
    assert(strcmp(display::hubname::factoryName(a), "Hubert") == 0);
    assert(strcmp(display::hubname::factoryName(b), "Hubi") == 0);
    for (uint8_t i = 0; i < display::hubname::kNameCount; i++)
        assert(display::hubname::valid(display::hubname::kNames[i]));
}

void validNames() {
    using display::hubname::valid;
    assert(valid("Hubi"));
    assert(valid("Hübi Zwei"));
    assert(valid("123456789012345"));
    assert(!valid("1234567890123456"));
    assert(!valid(""));
    assert(!valid(" Hubi"));
    assert(!valid("Hubi "));
    assert(!valid("Hu\tbi"));
}

}  // namespace

int main() {
    hostNames();
    factoryNames();
    validNames();
    printf("hub_name_test: ok\n");
    return 0;
}
