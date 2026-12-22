// Host test of the buzzers a hub knows (src/display/HubKnown.h): the list
// over restarts, and the words without a buzzer in reach.
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "display/HubKnown.h"

using display::HubKnown;
namespace known = display::hubknown;

namespace {

struct Mac {
    uint8_t m[6];
    explicit Mac(uint8_t n) : m{2, 0, 0, 0, 0, n} {}
};

// The hub starts anew with what it stored.
HubKnown restart(const HubKnown& k) {
    HubKnown n;
    n.load(k.data(), k.bytes());
    return n;
}

void remembers() {
    HubKnown k;
    assert(k.count() == 0 && k.boards() == 0);
    assert(k.here(Mac(1).m, HubKnown::kRev1));
    assert(k.here(Mac(2).m, 0));                 // its firmware reports no board yet
    assert(!k.here(Mac(1).m, HubKnown::kRev1));  // nothing new to store
    assert(k.boards() == HubKnown::kRev1);
    assert(k.here(Mac(2).m, HubKnown::kRev2) && !k.here(Mac(2).m, 0));
    assert(k.count() == 2 && k.boards() == (HubKnown::kRev1 | HubKnown::kRev2));
    k = restart(k);
    assert(k.count() == 2 && k.boards() == (HubKnown::kRev1 | HubKnown::kRev2));
}

void forgets() {
    HubKnown k;
    k.here(Mac(1).m, HubKnown::kRev1);
    k.here(Mac(2).m, HubKnown::kRev2);
    // Starts without any buzzer count for none: the kit was in its case.
    for (int i = 0; i < 20; i++) k = restart(k);
    assert(k.count() == 2);
    // Buzzer 2 stays away while 1 is there: gone after kMisses starts.
    for (int i = 1; i < HubKnown::kMisses; i++) {
        k = restart(k);
        k.here(Mac(1).m, HubKnown::kRev1);
        assert(k.count() == 2);
    }
    k = restart(k);
    k.here(Mac(1).m, HubKnown::kRev1);
    assert(k.count() == 1 && k.boards() == HubKnown::kRev1);
    // Back in time: it counts from the start again.
    k.here(Mac(3).m, HubKnown::kRev2);
    k = restart(k);
    k.here(Mac(1).m, HubKnown::kRev1);
    assert(k.here(Mac(3).m, HubKnown::kRev2));
    k = restart(k);
    k.here(Mac(1).m, HubKnown::kRev1);
    assert(k.count() == 2);
}

void leaves() {
    // Netz verlassen: off the list at once, also while the hub still hears it.
    HubKnown k;
    k.here(Mac(1).m, HubKnown::kRev1);
    k.here(Mac(2).m, HubKnown::kRev2);
    assert(k.leave(Mac(2).m) && !k.leave(Mac(9).m));
    assert(!k.here(Mac(2).m, HubKnown::kRev2) && k.count() == 1);
    assert(k.boards() == HubKnown::kRev1);
    k = restart(k);
    assert(k.count() == 1);
    k.here(Mac(1).m, HubKnown::kRev1);
    assert(k.count() == 1);
}

void full() {
    HubKnown k;
    for (int i = 0; i < HubKnown::kMax; i++) k.here(Mac((uint8_t)i).m, HubKnown::kRev2);
    k = restart(k);
    for (int i = 1; i < HubKnown::kMax; i++) k.here(Mac((uint8_t)i).m, HubKnown::kRev2);
    // The one that is away makes room.
    assert(k.here(Mac(200).m, HubKnown::kRev1) && k.count() == HubKnown::kMax);
    assert(!k.here(Mac(200).m, HubKnown::kRev1) && !k.here(Mac(1).m, HubKnown::kRev2));
    // What a longer list of another firmware leaves is cut.
    uint8_t big[HubKnown::kBytes + 80] = {};
    HubKnown b;
    b.load(big, sizeof(big));
    assert(b.count() == HubKnown::kMax);
}

void words() {
    char s[48];
    known::awake(12, 12, 12, s, sizeof(s));
    assert(!strcmp(s, "12 Geräte in Reichweite"));
    known::awake(1, 1, 0, s, sizeof(s));
    assert(!strcmp(s, "1 Gerät in Reichweite"));
    known::awake(4, 4, 12, s, sizeof(s));
    assert(!strcmp(s, "4 von 12 Buzzern wach"));
    // A lamp in reach is no buzzer.
    known::awake(2, 0, 12, s, sizeof(s));
    assert(!strcmp(s, "0 von 12 Buzzern wach"));
    known::awake(13, 12, 12, s, sizeof(s));
    assert(!strcmp(s, "13 Geräte in Reichweite"));
    assert(strcmp(known::title(true), known::title(false)) != 0);
    // Jetzt schmal takes the title in 40 bytes (HubUi::_nowNarrow).
    assert(strlen(known::title(true)) < 40 && strlen(known::title(false)) < 40);
    assert(strstr(known::kWake, "Ein-Taste") && strstr(known::kWake, "Ladekabel"));
}

}  // namespace

int main() {
    remembers();
    forgets();
    leaves();
    full();
    words();
    puts("hub_known_test ok");
}
