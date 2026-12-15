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
    using display::hubname::factoryName;
    using display::hubname::kNameCount;
    using display::hubname::kNames;
    // Hubert and Hubi keep their names; the S3 hub gets one of its own.
    const uint8_t hubert[6] = {0x10, 0x20, 0x30, 0xf3, 0xc3, 0x64};
    const uint8_t hubi[6] = {0x10, 0x20, 0x30, 0xf3, 0xc5, 0x68};
    const uint8_t s3[6] = {0x84, 0xc7, 0xbb, 0x74, 0xd5, 0x94};
    assert(strcmp(factoryName(hubert), "Hubert") == 0);
    assert(strcmp(factoryName(hubi), "Hubi") == 0);
    assert(strcmp(factoryName(s3), "Hubbel") == 0);
    for (uint8_t i = 0; i < kNameCount; i++) {
        assert(display::hubname::valid(kNames[i]));
        for (uint8_t j = 0; j < i; j++) assert(strcmp(kNames[i], kNames[j]) != 0);
    }
    // Neighbouring MACs, one apart and four apart (a chip's own MACs), get
    // different names.
    for (uint8_t step = 1; step <= 4; step += 3) {
        uint8_t mac[6] = {0x10, 0x20, 0x30, 0xf3, 0xc3, 0x00};
        const char* seen[kNameCount] = {};
        for (uint8_t i = 0; i < kNameCount; i++) {
            mac[5] = (uint8_t)(0x10 + i * step);
            seen[i] = factoryName(mac);
            for (uint8_t j = 0; j < i; j++) assert(seen[i] != seen[j]);
        }
    }
}

void startNames() {
    using display::hubname::startName;
    const uint8_t hubert[6] = {0x10, 0x20, 0x30, 0xf3, 0xc3, 0x64};
    const uint8_t s3[6] = {0x84, 0xc7, 0xbb, 0x74, 0xd5, 0x94};
    const char* defHubert = "light-f3c364";
    const char* defS3 = "light-74d594";
    // The default name takes the factory name, with and without renew.
    assert(strcmp(startName(defS3, defS3, s3, false), "Hubbel") == 0);
    assert(strcmp(startName(defS3, defS3, s3, true), "Hubbel") == 0);
    // The first factory name gives way once: the S3 hub stored "Hubert".
    assert(strcmp(startName("Hubert", defS3, s3, true), "Hubbel") == 0);
    assert(startName("Hubert", defS3, s3, false) == nullptr);
    // Hubert's first factory name is its current one.
    assert(startName("Hubert", defHubert, hubert, true) == nullptr);
    // A name given by hand stays.
    assert(startName("Bühne", defS3, s3, true) == nullptr);
    assert(startName("Hubi", defS3, s3, true) == nullptr);
}

void cardNames() {
    using display::hubname::cardName;
    using display::hubname::listName;
    const uint8_t s3[6] = {0x84, 0xc7, 0xbb, 0x74, 0xd5, 0x94};  // factory name Hubbel
    const char* def = "light-74d594";
    const char* const names[] = {"Hub Nord", "Hub Süd", "Hub Ost", "Hub West"};
    // 0x74d594 % 4 = 0
    assert(strcmp(listName(s3, names, 4), "Hub Nord") == 0);
    assert(listName(s3, names, 0) == nullptr);
    // The list name replaces the default and the factory name.
    assert(strcmp(cardName(def, def, s3, "", names, 4), "Hub Nord") == 0);
    assert(strcmp(cardName("Hubbel", def, s3, "", names, 4), "Hub Nord") == 0);
    // Already that name: nothing to do.
    assert(cardName("Hub Nord", def, s3, "Hub Nord", names, 4) == nullptr);
    // A name from an earlier card gives way to the next card's.
    const char* const other[] = {"Bühne links", "Bühne rechts"};
    assert(strcmp(cardName("Hub Nord", def, s3, "Hub Nord", other, 2), "Bühne links") == 0);
    // Back to the factory list: the same name as factoryName.
    const char* const* factory = display::hubname::kNames;
    assert(strcmp(cardName("Bühne links", def, s3, "Bühne links", factory, display::hubname::kNameCount), "Hubbel") == 0);
    // A name given by hand stays, also when a card gave one before.
    assert(cardName("Bühne", def, s3, "", names, 4) == nullptr);
    assert(cardName("Bühne", def, s3, "Hub Nord", names, 4) == nullptr);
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
    startNames();
    cardNames();
    validNames();
    printf("hub_name_test: ok\n");
    return 0;
}
